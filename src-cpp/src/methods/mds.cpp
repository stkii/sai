#include "sai/methods/mds.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

#include "sai/common/format.hpp"
#include "sai/common/report.hpp"
#include "sai/methods/proximity.hpp"
#include "sai/stats/mds.hpp"

namespace sai {
namespace {

using nlohmann::json;
using linalg::Matrix;
using mds::Ties;
using mds::Transformation;

constexpr std::size_t kMinObjects = 3;
constexpr std::size_t kMinVariables = 2;
constexpr std::size_t kMinCases = 2;
constexpr double kDefaultDimensions = 2;
// 上三角と下三角の差が、値の大きさ (1 未満なら 1) のこの割合を超えれば、一致しないとみなす。
constexpr double kSymmetryTolerance = 1e-8;
// 対象の数が「次元数の 4 倍 + 1」を下回ると、ストレスは当てはまりと関係なく小さくなる。
constexpr std::size_t kObjectsPerDimension = 4;

struct Options {
    bool from_matrix = false;
    Transformation transformation = Transformation::kRatio;
    Ties ties = Ties::kKeep;
    // 整数。対象の数より小さいかは、対象の数が決まってから調べる。
    double dimensions = kDefaultDimensions;
    // 生データから距離を作るときの指定
    json raw;
};

struct Input {
    // 下三角が非類似度
    Matrix dissimilarities;
    std::vector<std::string> labels;
    // 分析に使ったケース数。行列を入力したときは対象の数。
    std::size_t n;
    std::string note;
};

Transformation ParseTransformation(const std::string& name) {
    if (name == "ratio") return Transformation::kRatio;
    if (name == "interval") return Transformation::kInterval;
    if (name == "ordinal") return Transformation::kOrdinal;
    throw std::runtime_error("未対応の変換: " + name);
}

Ties ParseTies(const std::string& name) {
    if (name == "secondary") return Ties::kKeep;
    if (name == "primary") return Ties::kUntie;
    throw std::runtime_error("未対応の同順位の扱い: " + name);
}

double ParseDimensions(const json& options) {
    const auto found = options.find("ndim");
    if (found == options.end() || found->is_null()) return kDefaultDimensions;
    const double value = found->is_number() ? found->get<double>() : 0;
    if (!(value >= 1)) throw std::runtime_error("次元数は1以上で指定してください");
    if (value != std::floor(value)) throw std::runtime_error("次元数は整数で指定してください");
    return value;
}

Options ParseOptions(const json& input) {
    const json object = OptionsObject(input);
    const std::string source = ParseChoice(object, "source", "raw");
    if (source != "raw" && source != "matrix") {
        throw std::runtime_error("未対応のデータ形式: " + source);
    }
    Options options;
    options.from_matrix = source == "matrix";
    options.transformation = ParseTransformation(ParseChoice(object, "type", "ratio"));
    options.ties = ParseTies(ParseChoice(object, "ties", "secondary"));
    options.dimensions = ParseDimensions(object);
    options.raw = object;
    return options;
}

void RequireObjects(std::size_t objects) {
    if (objects < kMinObjects) {
        throw std::runtime_error("多次元尺度構成法には3つ以上の対象が必要です");
    }
}

bool Differs(double upper, double lower) noexcept {
    return std::isnan(upper) ||
           std::fabs(upper - lower) > kSymmetryTolerance * std::max(1.0, std::fabs(lower));
}

// 非類似度行列の入力。下三角だけを使い、対角は読まない。
Input FromMatrix(const std::vector<NumericColumn>& columns, std::size_t rows) {
    const std::size_t size = columns.size();
    if (rows != size) {
        throw std::runtime_error("非類似度行列は行数と列数が一致している必要があります (行 " +
                                 std::to_string(rows) + "、列 " + std::to_string(size) + ")");
    }
    RequireObjects(size);
    Input input{Matrix(size, size), {}, size, ""};
    bool ignored = false;
    for (std::size_t i = 0; i < size; ++i) {
        input.labels.push_back(columns[i].name);
        for (std::size_t j = 0; j < i; ++j) {
            const double lower = columns[j].values[i];
            if (std::isnan(lower)) {
                throw std::runtime_error("非類似度行列の下三角に欠測があります");
            }
            if (lower < 0) throw std::runtime_error("非類似度に負の値が含まれています");
            input.dissimilarities(i, j) = lower;
            ignored = ignored || Differs(columns[i].values[j], lower);
        }
    }
    if (ignored) {
        input.note = "非類似度行列の上三角が下三角と一致しないため、下三角の値だけを使いました";
    }
    return input;
}

// 類似度の符号を反転し、最小の非類似度が 0 になるように平行移動する。
void ToDissimilarities(std::vector<std::vector<double>>& matrix) {
    double largest = matrix[1][0];
    for (std::size_t i = 1; i < matrix.size(); ++i) {
        for (std::size_t j = 0; j < i; ++j) largest = std::max(largest, matrix[i][j]);
    }
    for (std::size_t i = 1; i < matrix.size(); ++i) {
        for (std::size_t j = 0; j < i; ++j) matrix[i][j] = largest - matrix[i][j];
    }
}

// 生データから距離を計算して非類似度にする。
Input FromData(const std::vector<NumericColumn>& columns, std::size_t rows, const json& options) {
    const std::string between = ParseChoice(options, "between", "variables");
    if (between != "variables" && between != "cases") {
        throw std::runtime_error("未対応の計算対象: " + between);
    }
    const auto measure = proximity::ParseMeasure(ParseChoice(options, "measure", "euclid"));
    if (columns.size() < kMinVariables) {
        throw std::runtime_error("距離の算出には2つ以上の変数が必要です");
    }
    const CompleteCases data = DropIncompleteCases(columns, rows);
    const std::size_t valid = data.rows.size();
    if (valid < kMinCases) {
        throw std::runtime_error("有効な観測が不足しています (リストワイズ削除後)");
    }
    proximity::RejectInfinity(data.columns);
    const bool by_case = between == "cases";
    const proximity::Objects objects =
        by_case ? proximity::Cases(data) : proximity::Variables(data);
    const std::size_t size = objects.series.size();
    RequireObjects(size);

    auto matrix = proximity::Matrix(objects, measure, options.value("minkowskiP", json()));
    const bool similarity = distance::IsSimilarity(measure);
    if (similarity) ToDissimilarities(matrix);

    Input input{Matrix(size, size), objects.labels, valid, ""};
    for (std::size_t i = 0; i < size; ++i) {
        for (std::size_t j = 0; j < i; ++j) input.dissimilarities(i, j) = matrix[i][j];
    }
    input.note = MergeNotes({
        similarity ? "類似度を符号反転して非類似度に変換しました (最小の非類似度が0)" : "",
        by_case ? "ケースの番号は元データの行番号です" : "",
        ListwiseNote(rows - valid),
    });
    return input;
}

struct Range {
    double smallest;
    double largest;
};

// 非類似度の範囲。無限大があれば std::runtime_error。
Range CheckRange(const Matrix& dissimilarities) {
    Range range{dissimilarities(1, 0), dissimilarities(1, 0)};
    for (std::size_t i = 1; i < dissimilarities.Rows(); ++i) {
        for (std::size_t j = 0; j < i; ++j) {
            const double value = dissimilarities(i, j);
            if (!std::isfinite(value)) {
                throw std::runtime_error("非類似度に無限大が含まれています");
            }
            range.smallest = std::min(range.smallest, value);
            range.largest = std::max(range.largest, value);
        }
    }
    if (range.largest <= 0) {
        throw std::runtime_error("非類似度がすべて0のため、布置を求められません");
    }
    return range;
}

json ConfigurationTable(const Matrix& x, const std::vector<std::string>& labels) {
    json headers = json::array({"対象"});
    for (std::size_t a = 0; a < x.Cols(); ++a) {
        headers.push_back("次元" + std::to_string(a + 1));
    }
    json rows = json::array();
    for (std::size_t i = 0; i < x.Rows(); ++i) {
        json row = json::array({labels[i]});
        for (std::size_t a = 0; a < x.Cols(); ++a) row.push_back(FormatNumber(x(i, a)));
        rows.push_back(std::move(row));
    }
    return {{"headers", headers}, {"rows", rows}};
}

json FitTable(const mds::Solution& solution) {
    const mds::Fit& fit = solution.fit;
    const json rows = json::array({
        {"正規化された生ストレス", FormatNumber(fit.normalized_raw_stress)},
        {"Stress-I", FormatNumber(fit.stress1)},
        {"Stress-II", FormatNumber(fit.stress2)},
        {"S-Stress", FormatNumber(fit.s_stress)},
        {"分散説明率 (D.A.F.)", FormatNumber(fit.daf)},
        {"Tucker の一致係数", FormatNumber(fit.tucker)},
        {"反復回数", std::to_string(solution.iterations)},
    });
    return {{"headers", {"指標", "値"}}, {"rows", rows}};
}

std::string SparseNote(std::size_t objects, std::size_t dimensions) {
    if (objects >= kObjectsPerDimension * dimensions + 1) return "";
    return "対象が" + std::to_string(objects) + "個に対し" + std::to_string(dimensions) +
           "次元です。対象の数が次元数の4倍+1を下回るとストレスは小さく出ます";
}

std::string IterationNote(const mds::Solution& solution) {
    if (solution.converged) return "";
    return "反復が" + std::to_string(solution.iterations) +
           "回に達しても収束していません。最後の反復の値を表示しています";
}

}  // namespace

nlohmann::json RunMds(const std::vector<NumericColumn>& columns, std::size_t rows,
                      const nlohmann::json& options_input) {
    const Options options = ParseOptions(options_input);
    const Input input = options.from_matrix ? FromMatrix(columns, rows)
                                            : FromData(columns, rows, options.raw);
    const std::size_t objects = input.labels.size();
    if (options.dimensions >= static_cast<double>(objects)) {
        throw std::runtime_error("次元数は対象の数 (" + std::to_string(objects) +
                                 ") より小さくしてください");
    }
    const auto dimensions = static_cast<std::size_t>(options.dimensions);

    // 比変換は正の非類似度にしか定義できないため、0 があれば間隔変換にして通知する。
    const bool switched = CheckRange(input.dissimilarities).smallest <= 0 &&
                          options.transformation == Transformation::kRatio;
    const Transformation transformation =
        switched ? Transformation::kInterval : options.transformation;
    const mds::Solution solution =
        mds::Scale(input.dissimilarities, dimensions, transformation, options.ties);

    // id は布置図 (result.tsx) が節を特定するための鍵。title は表示名なので変わりうる。
    json sections = json::array(
        {{{"id", "configuration"},
          {"title", "布置座標"},
          {"table", ConfigurationTable(solution.configuration, input.labels)}},
         {{"title", "適合度"}, {"table", FitTable(solution)}}});
    json result = {{"sections", std::move(sections)}, {"n", input.n}};
    const std::string note = MergeNotes({
        input.note,
        options.from_matrix ? "n は対象の数です (" + std::to_string(objects) + "個)" : "",
        switched ? "非類似度に0があるため比変換は使えません。間隔変換で計算しました" : "",
        SparseNote(objects, dimensions),
        transformation == Transformation::kOrdinal
            ? "順序変換は初期布置により局所解へ収束する場合があります"
            : "",
        IterationNote(solution),
    });
    if (!note.empty()) result["n_note"] = note;
    return result;
}

}  // namespace sai
