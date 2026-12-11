#include "sai/methods/factor.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <string>

#include "sai/common/format.hpp"
#include "sai/common/report.hpp"
#include "sai/stats/correlation.hpp"
#include "sai/stats/factor_extraction.hpp"
#include "sai/stats/factor_rotation.hpp"
#include "sai/stats/matrix.hpp"

namespace sai {
namespace {

using nlohmann::json;
using linalg::Matrix;

// この絶対値以上の負荷量は強調し、並べ替えではその因子の変数とみなす。
constexpr double kSalientLoading = 0.40;
// 共通性がこれ以上の変数は、独自分散がないとみなして通知する。
constexpr double kHeywoodCommunality = 0.999;
// 整数への変換で扱える範囲を超える指定を、変換の前に拒否する。
constexpr double kLargestFactorCount = 1e6;

enum class Retention { kEigenvalue, kFixed };
enum class Rotation { kNone, kVarimax, kPromax };
enum class MissingMode { kListwise, kPairwise };

struct Options {
    factor::Extraction extraction;
    Retention retention;
    // retention が kFixed のときだけ意味を持つ
    std::size_t factors;
    Rotation rotation;
    MissingMode missing;
    bool sort;
};

// 分析に使う相関行列と、観測の扱い
struct Correlations {
    Matrix r;
    std::size_t n;
    std::string note;
};

// 回転後 (回転しないときは抽出した) の解
struct Solution {
    Matrix loadings;
    // 斜交回転のときだけ、構造行列と因子間相関を持つ
    bool oblique = false;
    Matrix structure;
    Matrix correlations;
    bool rotation_converged = true;
};

std::string RequireChoice(const json& options, const char* key, const char* label) {
    const auto found = options.find(key);
    if (found == options.end() || found->is_null()) {
        throw std::runtime_error(std::string(label) + "が指定されていません");
    }
    return found->is_string() ? found->get<std::string>() : found->dump();
}

factor::Extraction ParseExtraction(const json& options) {
    const std::string name = RequireChoice(options, "method", "抽出法");
    if (name == "PAF") return factor::Extraction::kPrincipalAxis;
    if (name == "ML") return factor::Extraction::kMaximumLikelihood;
    if (name == "ULS") return factor::Extraction::kUnweightedLeastSquares;
    throw std::runtime_error("未対応の抽出法: " + name);
}

Rotation ParseRotation(const json& options) {
    const std::string name = RequireChoice(options, "rotation", "回転");
    if (name == "none") return Rotation::kNone;
    if (name == "varimax") return Rotation::kVarimax;
    if (name == "promax") return Rotation::kPromax;
    throw std::runtime_error("未対応の回転: " + name);
}

MissingMode ParseMissing(const json& options) {
    const std::string name = RequireChoice(options, "na", "欠測値の扱い");
    if (name == "complete.obs") return MissingMode::kListwise;
    if (name == "pairwise.complete.obs") return MissingMode::kPairwise;
    throw std::runtime_error("未対応の欠測値処理: " + name);
}

Retention ParseRetention(const json& options) {
    const std::string name = RequireChoice(options, "nfactorsMode", "因子数の決め方");
    if (name == "guttman") return Retention::kEigenvalue;
    if (name == "fixed") return Retention::kFixed;
    throw std::runtime_error("未対応の因子数の決め方: " + name);
}

std::size_t ParseFactorCount(const json& options) {
    const auto found = options.find("nfactors");
    if (found == options.end() || found->is_null()) {
        throw std::runtime_error("因子数が指定されていません");
    }
    if (!found->is_number()) throw std::runtime_error("因子数は整数で指定してください");
    const double value = found->get<double>();
    if (value != std::floor(value)) throw std::runtime_error("因子数は整数で指定してください");
    if (value < 1) throw std::runtime_error("因子数は1以上で指定してください");
    if (value > kLargestFactorCount) throw std::runtime_error("因子数が大きすぎます");
    return static_cast<std::size_t>(value);
}

bool ParseSort(const json& options) {
    const auto found = options.find("sortByFactor");
    if (found == options.end() || found->is_null()) return false;
    if (!found->is_boolean()) throw std::runtime_error("真偽値ではないオプション: sortByFactor");
    return found->get<bool>();
}

Options ParseOptions(const json& input) {
    const json object = OptionsObject(input);
    Options options{ParseExtraction(object), ParseRetention(object), 0,
                    ParseRotation(object),   ParseMissing(object),   ParseSort(object)};
    if (options.retention == Retention::kFixed) options.factors = ParseFactorCount(object);
    return options;
}

void RejectUnusableColumns(const std::vector<NumericColumn>& columns) {
    for (const auto& column : columns) {
        double first = std::nan("");
        bool varies = false;
        for (const double value : column.values) {
            if (std::isnan(value)) continue;
            if (std::isinf(value)) {
                throw std::runtime_error("無限大を含むため因子分析を実行できません: " + column.name);
            }
            if (std::isnan(first)) first = value;
            varies = varies || value != first;
        }
        if (!varies) {
            throw std::runtime_error("値がすべて同じ変数は因子分析に使えません: " + column.name);
        }
    }
}

Matrix CorrelationMatrix(const std::vector<NumericColumn>& columns) {
    const std::size_t size = columns.size();
    Matrix r(size, size);
    for (std::size_t i = 0; i < size; ++i) {
        r(i, i) = 1;
        for (std::size_t j = i + 1; j < size; ++j) {
            const double value = correlation::Correlate(columns[i].values, columns[j].values,
                                                        correlation::Method::kPearson)
                                     .r;
            if (!std::isfinite(value)) {
                throw std::runtime_error("相関行列を計算できません (" + columns[i].name + " と " +
                                         columns[j].name +
                                         " の共通の観測で、値がすべて同じになります)");
            }
            r(i, j) = value;
            r(j, i) = value;
        }
    }
    return r;
}

// すべての変数の組のうち、両方が観測されているケースが最も少ない組の件数
std::size_t SmallestPairCount(const std::vector<NumericColumn>& columns, std::size_t rows) {
    std::size_t smallest = rows;
    for (std::size_t i = 0; i < columns.size(); ++i) {
        for (std::size_t j = i; j < columns.size(); ++j) {
            std::size_t count = 0;
            for (std::size_t k = 0; k < rows; ++k) {
                if (!std::isnan(columns[i].values[k]) && !std::isnan(columns[j].values[k])) ++count;
            }
            smallest = std::min(smallest, count);
        }
    }
    return smallest;
}

Correlations Correlate(const std::vector<NumericColumn>& columns, std::size_t rows,
                       MissingMode missing) {
    if (missing == MissingMode::kPairwise) {
        if (SmallestPairCount(columns, rows) < columns.size() + 1) {
            throw std::runtime_error(
                "有効な観測が不足しています (ペアワイズの共通観測が少なすぎます)");
        }
        RejectUnusableColumns(columns);
        return {CorrelationMatrix(columns), rows,
                "ペアワイズ削除のため、変数ペアごとにサンプルサイズが異なる場合があります"};
    }
    const CompleteCases complete = DropIncompleteCases(columns, rows);
    const std::size_t valid = complete.rows.size();
    if (valid < columns.size() + 1) {
        throw std::runtime_error("有効な観測が不足しています (リストワイズ削除後)");
    }
    RejectUnusableColumns(complete.columns);
    return {CorrelationMatrix(complete.columns), valid, ListwiseNote(rows - valid)};
}

// 推定可能性の条件 (p - m)² >= p + m を満たす最大の因子数
std::size_t MaxIdentifiedFactors(std::size_t variables) {
    const double p = static_cast<double>(variables);
    return static_cast<std::size_t>(std::floor((2 * p + 1 - std::sqrt(8 * p + 1)) / 2));
}

// Kaiser–Guttman 基準: 相関行列の固有値が 1 を超える数を因子数にする。
std::size_t CountByEigenvalue(const std::vector<double>& eigenvalues) {
    const auto count = static_cast<std::size_t>(std::count_if(
        eigenvalues.begin(), eigenvalues.end(), [](double value) { return value > 1; }));
    if (count < 1) {
        throw std::runtime_error("固有値が1を超える因子がありません。因子数の指定を見直してください");
    }
    const std::size_t limit = MaxIdentifiedFactors(eigenvalues.size());
    if (count > limit) {
        throw std::runtime_error("固有値が1を超える因子は" + std::to_string(count) + "個ですが、" +
                                 std::to_string(eigenvalues.size()) + "変数で推定可能な上限は" +
                                 std::to_string(limit) +
                                 "因子です。変数の選択または因子数の指定を見直してください");
    }
    return count;
}

std::size_t DecideFactors(const Options& options, const std::vector<double>& eigenvalues) {
    if (options.retention == Retention::kEigenvalue) return CountByEigenvalue(eigenvalues);
    if (options.factors >= eigenvalues.size()) {
        throw std::runtime_error("因子数は変数の数 (" + std::to_string(eigenvalues.size()) +
                                 ") より少なく指定してください");
    }
    return options.factors;
}

factor::Extracted ExtractFactors(const Matrix& r, std::size_t factors, factor::Extraction method) {
    try {
        return factor::Extract(r, factors, method);
    } catch (const std::domain_error&) {
        throw std::runtime_error(
            "相関行列が特異か正定値ではないため、因子を抽出できません。"
            "他の変数の合計になっている変数がないか確認してください");
    }
}

Solution Rotate(const Matrix& loadings, Rotation rotation) {
    if (rotation == Rotation::kNone || loadings.Cols() < 2) {
        return {loadings, false, {}, {}, true};
    }
    try {
        if (rotation == Rotation::kVarimax) {
            factor::Varimax varimax = factor::RotateVarimax(loadings);
            return {std::move(varimax.loadings), false, {}, {}, varimax.converged};
        }
        factor::Promax promax = factor::RotatePromax(loadings);
        return {std::move(promax.pattern), true, std::move(promax.structure),
                std::move(promax.correlations), promax.converged};
    } catch (const std::domain_error&) {
        throw std::runtime_error("回転の行列が特異になりました。因子数を減らしてください");
    }
}

std::vector<std::string> FactorLabels(std::size_t factors) {
    std::vector<std::string> labels;
    for (std::size_t j = 1; j <= factors; ++j) labels.push_back("F" + std::to_string(j));
    return labels;
}

json Headers(const char* first, const std::vector<std::string>& labels) {
    json headers = {first};
    for (const auto& label : labels) headers.push_back(label);
    return headers;
}

json EigenTable(const std::vector<double>& eigenvalues) {
    const double total = static_cast<double>(eigenvalues.size());
    json rows = json::array();
    double cumulative = 0;
    bool negative = false;
    for (std::size_t i = 0; i < eigenvalues.size(); ++i) {
        const double proportion = eigenvalues[i] / total;
        cumulative += proportion;
        negative = negative || eigenvalues[i] < 0;
        rows.push_back({std::to_string(i + 1), FormatNumber(eigenvalues[i]),
                        FormatNumber(proportion), FormatNumber(cumulative)});
    }
    json table = {{"headers", {"成分", "固有値", "寄与率", "累積寄与率"}},
                  {"rows", std::move(rows)}};
    if (negative) table["note"] = "相関行列が正定値ではないため、負の固有値が含まれます";
    return table;
}

// 表に並べる変数の順。主因子 (絶対値が最大の因子) ごとにまとめ、群の中は絶対値の大きい順。
// どの因子の負荷量も基準に届かない変数は最後に置く。
std::vector<std::size_t> VariableOrder(const Matrix& loadings, bool sort) {
    std::vector<std::size_t> order(loadings.Rows());
    std::iota(order.begin(), order.end(), std::size_t{0});
    if (!sort) return order;

    std::vector<std::size_t> group(loadings.Rows());
    std::vector<double> largest(loadings.Rows(), 0.0);
    for (std::size_t i = 0; i < loadings.Rows(); ++i) {
        for (std::size_t j = 0; j < loadings.Cols(); ++j) {
            if (std::fabs(loadings(i, j)) > largest[i]) {
                largest[i] = std::fabs(loadings(i, j));
                group[i] = j;
            }
        }
        if (largest[i] < kSalientLoading) group[i] = loadings.Cols();
    }
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return group[a] != group[b] ? group[a] < group[b] : largest[a] > largest[b];
    });
    return order;
}

json LoadingTable(const Matrix& loadings, const std::vector<NumericColumn>& columns,
                  const std::vector<std::size_t>& order) {
    json rows = json::array();
    for (const std::size_t i : order) {
        json row = {columns[i].name};
        for (std::size_t j = 0; j < loadings.Cols(); ++j) {
            const std::string cell = FormatNumber(loadings(i, j));
            row.push_back(std::fabs(loadings(i, j)) >= kSalientLoading ? "**" + cell + "**" : cell);
        }
        rows.push_back(std::move(row));
    }
    return {{"headers", Headers("変数", FactorLabels(loadings.Cols()))}, {"rows", std::move(rows)}};
}

// 直交解の負荷量平方和は列の二乗和。斜交解は因子間相関を含めた diag(Φ P'P) で、
// 因子が重なるため寄与率は出さない。
json VarianceTable(const Solution& solution) {
    const Matrix& l = solution.loadings;
    Matrix cross = linalg::Multiply(linalg::Transpose(l), l);
    if (solution.oblique) cross = linalg::Multiply(solution.correlations, cross);

    json sums = {"負荷量平方和"};
    json proportions = {"寄与率"};
    json cumulatives = {"累積寄与率"};
    double cumulative = 0;
    for (std::size_t j = 0; j < l.Cols(); ++j) {
        const double proportion = cross(j, j) / static_cast<double>(l.Rows());
        cumulative += proportion;
        sums.push_back(FormatNumber(cross(j, j)));
        proportions.push_back(FormatNumber(proportion));
        cumulatives.push_back(FormatNumber(cumulative));
    }
    json table = {{"headers", Headers("指標", FactorLabels(l.Cols()))},
                  {"rows", json::array({std::move(sums)})}};
    if (solution.oblique) {
        table["note"] = "因子が相関するため、負荷量平方和を加算して総分散を求めることはできません";
    } else {
        table["rows"].push_back(std::move(proportions));
        table["rows"].push_back(std::move(cumulatives));
    }
    return table;
}

json Section(const char* title, json table) {
    return {{"title", title}, {"table", std::move(table)}};
}

json Sections(const std::vector<double>& eigenvalues, const Solution& solution,
              const std::vector<NumericColumn>& columns, bool sort) {
    const std::vector<std::size_t> order = VariableOrder(solution.loadings, sort);
    json sections = json::array({Section("初期の固有値", EigenTable(eigenvalues))});
    sections.push_back(Section(solution.oblique ? "パターン行列" : "因子行列",
                               LoadingTable(solution.loadings, columns, order)));
    if (solution.oblique) {
        sections.push_back(Section("構造行列", LoadingTable(solution.structure, columns, order)));
        const auto cell = [&](std::size_t i, std::size_t j) {
            return FormatNumber(solution.correlations(i, j));
        };
        sections.push_back(Section(
            "因子間相関", UpperTriTable(FactorLabels(solution.loadings.Cols()), "", cell)));
    }
    sections.push_back(Section("因子寄与", VarianceTable(solution)));
    return sections;
}

std::string ConvergenceNote(factor::Convergence convergence) {
    switch (convergence) {
        case factor::Convergence::kConverged:
            return "";
        case factor::Convergence::kIterationLimit:
            return "因子の抽出が" + std::to_string(factor::kMaxExtractionIterations) +
                   "回の反復で収束しませんでした。結果は解釈できない可能性があります";
        case factor::Convergence::kNoDecrease:
            return "当てはまりをそれ以上改善できないため、因子の抽出を打ち切りました。"
                   "結果は解釈できない可能性があります";
    }
    return "";
}

std::string HeywoodNote(const factor::Extracted& extracted,
                        const std::vector<NumericColumn>& columns) {
    std::string names;
    for (std::size_t i = 0; i < columns.size(); ++i) {
        if (extracted.communalities[i] < kHeywoodCommunality) continue;
        names += (names.empty() ? "" : ", ") + columns[i].name;
    }
    if (names.empty()) return "";
    return "共通性が1に達したか超えた変数があります (Heywood ケース): " + names +
           "。結果は解釈できない可能性があります";
}

std::string IdentificationNote(std::size_t factors, std::size_t variables) {
    const std::size_t limit = MaxIdentifiedFactors(variables);
    if (factors <= limit) return "";
    return "因子数が、" + std::to_string(variables) + "変数で推定可能な上限 (" +
           std::to_string(limit) + ") を超えています。解が一意に定まらないため、"
           "結果は解釈できない可能性があります";
}

std::string RotationNote(const Options& options, const Solution& solution, std::size_t factors) {
    if (options.rotation != Rotation::kNone && factors < 2) {
        return "因子が1つのため、回転していません";
    }
    if (solution.rotation_converged) return "";
    return "回転が" + std::to_string(factor::kMaxRotationIterations) +
           "回の反復で収束しませんでした。結果は解釈できない可能性があります";
}

}  // namespace

nlohmann::json RunFactor(const std::vector<NumericColumn>& columns, std::size_t rows,
                         const nlohmann::json& options_input) {
    const Options options = ParseOptions(options_input);
    if (columns.size() < 2) throw std::runtime_error("因子分析には2つ以上の変数が必要です");
    const Correlations data = Correlate(columns, rows, options.missing);

    const std::vector<double> eigenvalues = linalg::SymmetricEigen(data.r).values;
    const std::size_t factors = DecideFactors(options, eigenvalues);
    const factor::Extracted extracted = ExtractFactors(data.r, factors, options.extraction);
    const Solution solution = Rotate(extracted.loadings, options.rotation);

    json result = {{"sections", Sections(eigenvalues, solution, columns, options.sort)},
                   {"n", data.n}};
    const std::string note = MergeNotes({
        data.note,
        IdentificationNote(factors, columns.size()),
        ConvergenceNote(extracted.convergence),
        HeywoodNote(extracted, columns),
        extracted.empty_factor ? "因子数が多すぎるため、負荷量がすべて0の因子があります" : "",
        RotationNote(options, solution, factors),
    });
    if (!note.empty()) result["n_note"] = note;
    return result;
}

}  // namespace sai
