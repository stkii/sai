#include "sai/methods/distance.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <utility>

#include "sai/common/report.hpp"
#include "sai/stats/distance.hpp"

namespace sai {
namespace {

using nlohmann::json;
using distance::Measure;
using distance::Standardization;
using Series = std::vector<double>;

constexpr std::size_t kMinVariables = 2;
constexpr std::size_t kMinCases = 2;
// 表示の桁。行列内の最大値に有効 4 桁が残る小数桁を選び、全セルへ同じ桁数を使う。
constexpr double kSignificantDigits = 4;
constexpr double kMaxDecimals = 6;
// 0 でない有限の値がないときの小数桁
constexpr std::int32_t kDefaultDecimals = 3;

constexpr std::pair<const char*, Measure> kMeasures[] = {
    {"euclid", Measure::kEuclid},         {"seuclid", Measure::kSquaredEuclid},
    {"chebychev", Measure::kChebychev},   {"block", Measure::kBlock},
    {"minkowski", Measure::kMinkowski},   {"correlation", Measure::kCorrelation},
    {"cosine", Measure::kCosine},
};

constexpr std::pair<const char*, Standardization> kStandardizations[] = {
    {"none", Standardization::kNone},       {"z", Standardization::kZ},
    {"range", Standardization::kRange},     {"rescale", Standardization::kRescale},
    {"max", Standardization::kMax},         {"mean", Standardization::kMean},
    {"sd", Standardization::kSd},
};

struct Options {
    bool between_variables = true;
    Measure measure = Measure::kEuclid;
    Standardization standardization = Standardization::kNone;
    bool standardize_by_variable = true;
    // 指定された値のまま。Minkowski を使うときだけ検証する。
    json minkowski_p;
};

// 距離を測る対象 (変数またはケース) と、その表示名
struct Objects {
    std::vector<std::string> labels;
    std::vector<Series> series;
};

template <class Value, std::size_t Size>
Value Lookup(const std::pair<const char*, Value> (&table)[Size], const std::string& name,
             const char* error) {
    for (const auto& [key, value] : table) {
        if (name == key) return value;
    }
    throw std::runtime_error(error + name);
}

// 2 択の指定。first なら true、second なら false。
bool ParseEither(const json& options, const char* key, const char* first, const char* second,
                 const char* error) {
    const std::string value = ParseChoice(options, key, first);
    if (value != first && value != second) throw std::runtime_error(error + value);
    return value == first;
}

Options ParseOptions(const json& input) {
    const json object = OptionsObject(input);
    Options options;
    options.between_variables =
        ParseEither(object, "between", "variables", "cases", "未対応の計算対象: ");
    options.measure =
        Lookup(kMeasures, ParseChoice(object, "measure", "euclid"), "未対応の測度: ");
    options.standardization = Lookup(
        kStandardizations, ParseChoice(object, "standardize", "none"), "未対応の標準化: ");
    options.standardize_by_variable = ParseEither(object, "standardizeBy", "variable", "case",
                                                  "未対応の標準化の適用単位: ");
    options.minkowski_p = object.value("minkowskiP", json());
    return options;
}

double MinkowskiOrder(const json& value) {
    if (value.is_null()) return distance::kDefaultMinkowskiOrder;
    const double order = value.is_number() ? value.get<double>() : 0;
    if (!std::isfinite(order) || order <= 0) {
        throw std::runtime_error("Minkowski の次数 p は正の数で指定してください");
    }
    return order;
}

std::string Join(const std::vector<std::string>& items) {
    std::string joined;
    for (const auto& item : items) {
        if (!joined.empty()) joined += ", ";
        joined += item;
    }
    return joined;
}

// 無限大があると、差が定義できない組や標準化できない系列ができるため、計算しない。
void RejectInfinity(const std::vector<NumericColumn>& columns) {
    std::vector<std::string> names;
    for (const auto& column : columns) {
        const bool infinite = std::any_of(column.values.begin(), column.values.end(),
                                          [](double value) { return std::isinf(value); });
        if (infinite) names.push_back(column.name);
    }
    if (!names.empty()) {
        throw std::runtime_error("無限大を含むため距離を計算できません: " + Join(names));
    }
}

Objects Variables(const CompleteCases& data) {
    Objects variables;
    for (const auto& column : data.columns) {
        variables.labels.push_back(column.name);
        variables.series.push_back(column.values);
    }
    return variables;
}

// ケースの表示名は、元データの行番号 (1 始まり)。
Objects Cases(const CompleteCases& data) {
    Objects cases;
    for (std::size_t i = 0; i < data.rows.size(); ++i) {
        cases.labels.push_back(std::to_string(data.rows[i] + 1));
        Series& series = cases.series.emplace_back();
        for (const auto& column : data.columns) series.push_back(column.values[i]);
    }
    return cases;
}

// 系列ごとに標準化し、代替式を使った系列の名前を返す。
std::vector<std::string> StandardizeEach(Objects& objects, Standardization method) {
    std::vector<std::string> degenerate;
    for (std::size_t i = 0; i < objects.series.size(); ++i) {
        if (distance::Standardize(objects.series[i], method)) {
            degenerate.push_back(objects.labels[i]);
        }
    }
    return degenerate;
}

// 行と列を入れ替える (変数ごとの系列とケースごとの系列を相互に変換する)。
std::vector<Series> Transpose(const std::vector<Series>& series) {
    std::vector<Series> transposed(series.front().size(), Series(series.size()));
    for (std::size_t i = 0; i < series.size(); ++i) {
        for (std::size_t j = 0; j < series[i].size(); ++j) transposed[j][i] = series[i][j];
    }
    return transposed;
}

// 標準化の単位は、距離を測る対象とは独立に選べる。
std::pair<Objects, std::vector<std::string>> Prepare(const CompleteCases& data,
                                                     const Options& options) {
    Objects variables = Variables(data);
    Objects cases = Cases(data);
    Objects& unit = options.standardize_by_variable ? variables : cases;
    std::vector<std::string> degenerate = StandardizeEach(unit, options.standardization);

    if (options.between_variables == options.standardize_by_variable) {
        return {std::move(unit), std::move(degenerate)};
    }
    Objects& target = options.between_variables ? variables : cases;
    target.series = Transpose(unit.series);
    return {std::move(target), std::move(degenerate)};
}

// 対称な近接行列。対角は同じ対象どうしなので、類似度は 1、距離は 0。
std::vector<Series> ProximityMatrix(const Objects& objects, const Options& options) {
    const bool similarity = distance::IsSimilarity(options.measure);
    const double order = options.measure == Measure::kMinkowski
                             ? MinkowskiOrder(options.minkowski_p)
                             : distance::kDefaultMinkowskiOrder;
    const std::size_t size = objects.series.size();
    std::vector<Series> matrix(size, Series(size, similarity ? 1 : 0));
    for (std::size_t i = 0; i < size; ++i) {
        for (std::size_t j = i + 1; j < size; ++j) {
            const double value = distance::Proximity(objects.series[i], objects.series[j],
                                                     options.measure, order);
            if (similarity && std::isnan(value)) {
                throw std::runtime_error(
                    options.measure == Measure::kCosine
                        ? "コサインを計算できない対象があります (値がすべて0の系列)"
                        : "相関を計算できない対象があります (値がすべて同一の系列)");
            }
            matrix[i][j] = value;
            matrix[j][i] = value;
        }
    }
    return matrix;
}

std::int32_t Decimals(const std::vector<Series>& matrix) {
    double largest = 0;
    for (const auto& row : matrix) {
        for (const double value : row) {
            if (std::isfinite(value)) largest = std::max(largest, std::fabs(value));
        }
    }
    if (largest == 0) return kDefaultDecimals;
    const double integer_digits = std::floor(std::log10(largest)) + 1;
    return static_cast<std::int32_t>(std::clamp(kSignificantDigits - integer_digits, 0.0, kMaxDecimals));
}

std::string FormatProximity(double value, std::int32_t decimals) {
    if (std::isnan(value)) return "NA";
    if (std::isinf(value)) return value > 0 ? "Inf" : "-Inf";
    const auto length = std::snprintf(nullptr, 0, "%.*f", decimals, value);
    std::string text(static_cast<std::size_t>(length) + 1, '\0');
    std::snprintf(text.data(), text.size(), "%.*f", decimals, value);
    text.pop_back();
    return text;
}

json Table(const Objects& objects, const Options& options) {
    const std::vector<Series> matrix = ProximityMatrix(objects, options);
    const auto decimals = Decimals(matrix);
    return UpperTriTable(objects.labels, options.between_variables ? "変数" : "ケース",
                         [&](std::size_t i, std::size_t j) {
                             return FormatProximity(matrix[i][j], decimals);
                         });
}

std::string StandardizeNote(const std::vector<std::string>& degenerate, bool by_variable) {
    if (degenerate.empty()) return "";
    return std::string("分散または範囲が0のため通常の式で標準化できない") +
           (by_variable ? "変数" : "ケース") + "があり、代替式を適用しました: " +
           Join(degenerate);
}

std::string Notes(const Options& options, const std::vector<std::string>& degenerate,
                  std::size_t removed) {
    return MergeNotes({
        distance::IsSimilarity(options.measure)
            ? "この測度は類似度です。値が大きいほど似ていることを表します"
            : "",
        options.between_variables ? "" : "ケースの番号は元データの行番号です",
        StandardizeNote(degenerate, options.standardize_by_variable),
        ListwiseNote(removed),
    });
}

}  // namespace

nlohmann::json RunDistance(const std::vector<NumericColumn>& columns, std::size_t rows,
                           const nlohmann::json& options_input) {
    const Options options = ParseOptions(options_input);
    if (columns.size() < kMinVariables) {
        throw std::runtime_error("距離の算出には2つ以上の変数が必要です");
    }
    const CompleteCases data = DropIncompleteCases(columns, rows);
    const std::size_t valid = data.rows.size();
    if (valid < kMinCases) {
        throw std::runtime_error("有効な観測が不足しています (リストワイズ削除後)");
    }
    RejectInfinity(data.columns);

    const auto [objects, degenerate] = Prepare(data, options);
    const char* title = distance::IsSimilarity(options.measure) ? "類似度行列" : "距離行列";
    json result = {
        {"sections", json::array({{{"title", title}, {"table", Table(objects, options)}}})},
        {"n", valid}};
    const std::string note = Notes(options, degenerate, rows - valid);
    if (!note.empty()) result["n_note"] = note;
    return result;
}

}  // namespace sai
