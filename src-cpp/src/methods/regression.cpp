#include "sai/methods/regression.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>

#include "sai/common/format.hpp"
#include "sai/common/report.hpp"
#include "sai/stats/regression.hpp"

namespace sai {
namespace {

using nlohmann::json;
// 交互作用を作る 2 変数の、独立変数の中の添字。first < second。
using Pair = std::pair<std::size_t, std::size_t>;

constexpr std::size_t kMinCases = 2;

struct Options {
    // 列の添字
    std::size_t dependent;
    std::vector<std::size_t> predictors;
    std::vector<Pair> interactions;
};

// モデルの項 (主効果と交互作用)。表示名と値の並びは同じ順。
struct Terms {
    std::vector<std::string> names;
    std::vector<std::vector<double>> values;
};

std::size_t ParseDependent(const json& options, const std::vector<NumericColumn>& columns) {
    const auto found = options.find("dependent");
    if (found == options.end() || !found->is_string() || found->get<std::string>().empty()) {
        throw std::runtime_error("目的変数が指定されていません");
    }
    const std::string name = found->get<std::string>();
    for (std::size_t i = 0; i < columns.size(); ++i) {
        if (columns[i].name == name) return i;
    }
    throw std::runtime_error("目的変数 '" + name + "' がデータにありません");
}

bool ParseAllInteractions(const json& options) {
    const auto found = options.find("allInteractions");
    if (found == options.end() || found->is_null()) return false;
    if (!found->is_boolean()) {
        throw std::runtime_error("真偽値ではないオプション: allInteractions");
    }
    return found->get<bool>();
}

// 指定された 1 組を、独立変数の添字の組にする。
Pair ParsePair(const json& input, const std::vector<std::string>& predictors) {
    if (!input.is_array() || input.size() != 2 || !input[0].is_string() || !input[1].is_string()) {
        throw std::runtime_error("交互作用の指定が不正です (2変数のペアが必要です)");
    }
    const std::string first = input[0].get<std::string>();
    const std::string second = input[1].get<std::string>();
    const auto index = [&](const std::string& name) {
        const auto found = std::find(predictors.begin(), predictors.end(), name);
        if (found == predictors.end()) {
            throw std::runtime_error("交互作用 '" + first + " × " + second + "' の変数 '" + name +
                                     "' が独立変数に含まれていません");
        }
        return static_cast<std::size_t>(found - predictors.begin());
    };
    const Pair pair = std::minmax(index(first), index(second));
    if (pair.first == pair.second) {
        throw std::runtime_error("交互作用の指定が不正です (異なる2変数が必要です)");
    }
    return pair;
}

// 同じ組の重複は 1 つにする。指定の順は保つ。
std::vector<Pair> ParsePairs(const json& options, const std::vector<std::string>& predictors) {
    const auto found = options.find("interactions");
    if (found == options.end() || found->is_null()) return {};
    if (!found->is_array()) {
        throw std::runtime_error("交互作用の指定が不正です (2変数のペアが必要です)");
    }
    std::vector<Pair> pairs;
    std::set<Pair> seen;
    for (const auto& item : *found) {
        const Pair pair = ParsePair(item, predictors);
        if (seen.insert(pair).second) pairs.push_back(pair);
    }
    return pairs;
}

std::vector<Pair> EveryPair(std::size_t size) {
    std::vector<Pair> pairs;
    for (std::size_t i = 0; i < size; ++i) {
        for (std::size_t j = i + 1; j < size; ++j) pairs.emplace_back(i, j);
    }
    return pairs;
}

Options ParseOptions(const json& input, const std::vector<NumericColumn>& columns) {
    const json object = OptionsObject(input);
    Options options{ParseDependent(object, columns), {}, {}};
    if (columns.size() < 2) throw std::runtime_error("説明変数が必要です");

    std::vector<std::string> names;
    for (std::size_t i = 0; i < columns.size(); ++i) {
        if (i == options.dependent) continue;
        options.predictors.push_back(i);
        names.push_back(columns[i].name);
    }
    const bool every = ParseAllInteractions(object);
    // すべての交互作用を投入するときも、個別の指定は検証する。
    options.interactions = ParsePairs(object, names);
    if (every) options.interactions = EveryPair(names.size());
    return options;
}

// 主効果を独立変数の順に並べ、続けて交互作用 (中心化しない積) を置く。
Terms BuildTerms(const std::vector<NumericColumn>& data, const Options& options) {
    Terms terms;
    for (const std::size_t i : options.predictors) {
        terms.names.push_back(data[i].name);
        terms.values.push_back(data[i].values);
    }
    for (const auto& [first, second] : options.interactions) {
        const NumericColumn& a = data[options.predictors[first]];
        const NumericColumn& b = data[options.predictors[second]];
        terms.names.push_back(a.name + " × " + b.name);
        std::vector<double>& product = terms.values.emplace_back(a.values.size());
        std::transform(a.values.begin(), a.values.end(), b.values.begin(), product.begin(),
                       std::multiplies<>());
    }
    return terms;
}

void RejectInfinity(const std::vector<std::string>& names,
                    const std::vector<const std::vector<double>*>& series) {
    std::vector<std::string> infinite;
    for (std::size_t i = 0; i < series.size(); ++i) {
        const bool found = std::any_of(series[i]->begin(), series[i]->end(),
                                       [](double value) { return std::isinf(value); });
        if (found) infinite.push_back(names[i]);
    }
    if (infinite.empty()) return;
    std::string joined;
    for (const auto& name : infinite) joined += (joined.empty() ? "" : ", ") + name;
    throw std::runtime_error("無限大を含むため回帰分析を実行できません: " + joined);
}

void CheckValues(const NumericColumn& dependent, const Terms& terms) {
    std::vector<std::string> names = {dependent.name};
    std::vector<const std::vector<double>*> series = {&dependent.values};
    names.insert(names.end(), terms.names.begin(), terms.names.end());
    for (const auto& values : terms.values) series.push_back(&values);
    RejectInfinity(names, series);

    const auto& y = dependent.values;
    if (std::adjacent_find(y.begin(), y.end(), std::not_equal_to<>()) == y.end()) {
        throw std::runtime_error("目的変数 '" + dependent.name +
                                 "' の値がすべて同じため、回帰分析を実行できません");
    }
}

std::string PCell(double p) { return FormatP(p) + Stars(p); }

// 切片には標準化係数がない。
constexpr const char* kNoBeta = "—";

json Row(const std::string& name, const regression::Coefficient& c, const std::string& beta) {
    return {name, FormatNumber(c.estimate), FormatNumber(c.standard_error), beta,
            FormatNumber(c.t), PCell(c.p)};
}

json CoefficientTable(const regression::Fit& fit, const Terms& terms) {
    json rows = json::array({Row("(Intercept)", fit.intercept, kNoBeta)});
    for (std::size_t i = 0; i < fit.predictors.size(); ++i) {
        if (fit.predictors[i].status != regression::Status::kEntered) continue;
        const regression::Coefficient& c = fit.predictors[i].coefficient;
        rows.push_back(Row(terms.names[i], c, FormatNumber(c.beta)));
    }
    return {{"headers", {"#", "推定値", "標準誤差", "標準化係数", "t値", "p値"}},
            {"rows", std::move(rows)},
            {"note", "*** p < .001, ** p < .01, * p < .05"}};
}

// 統計量を列に取った横一行の表。独立変数がなければ F 検定の列を置かない。
json FitTable(const regression::Fit& fit) {
    json headers = {"R²", "調整済みR²", "残差標準誤差"};
    json cells = {FormatNumber(fit.r_squared), FormatNumber(fit.adjusted_r_squared),
                  FormatNumber(fit.standard_error)};
    if (fit.entered > 0) {
        for (const char* header : {"F値", "自由度", "p値"}) headers.push_back(header);
        cells.push_back(FormatNumber(fit.f));
        cells.push_back(std::to_string(fit.entered) + ", " + std::to_string(fit.residual_df));
        cells.push_back(PCell(fit.f_p));
    }
    return {{"headers", std::move(headers)}, {"rows", json::array({std::move(cells)})}};
}

// 指定した理由で除いた項の注記。なければ空文字。
std::string ExclusionNote(const regression::Fit& fit, const Terms& terms,
                          regression::Status status, const char* reason) {
    std::string names;
    for (std::size_t i = 0; i < fit.predictors.size(); ++i) {
        if (fit.predictors[i].status != status) continue;
        names += (names.empty() ? "" : ", ") + terms.names[i];
    }
    return names.empty() ? "" : reason + std::string("、次の項はモデルから除外されました: ") + names;
}

std::string Notes(const regression::Fit& fit, const Terms& terms, std::size_t removed) {
    return MergeNotes({
        ListwiseNote(removed),
        ExclusionNote(fit, terms, regression::Status::kConstant, "値が一定のため"),
        ExclusionNote(fit, terms, regression::Status::kLowTolerance,
                      "tolerance が基準 (0.0001) を満たさないため"),
        fit.exact ? "目的変数が独立変数で完全に説明され残差がないため、"
                    "標準誤差、t値、F値、p値は計算できません"
                  : "",
    });
}

void RequireResidualDf(const regression::Fit& fit, std::size_t valid) {
    if (fit.residual_df > 0) return;
    throw std::runtime_error(
        "観測数に対してモデルの項が多すぎます (有効な観測 " + std::to_string(valid) +
        "件に対し、推定する係数 " + std::to_string(fit.entered + 1) +
        "個)。独立変数または交互作用を減らしてください");
}

}  // namespace

nlohmann::json RunRegression(const std::vector<NumericColumn>& columns, std::size_t rows,
                             const nlohmann::json& options_input) {
    const Options options = ParseOptions(options_input, columns);
    const CompleteCases data = DropIncompleteCases(columns, rows);
    const std::size_t valid = data.rows.size();
    if (valid < kMinCases) {
        throw std::runtime_error("有効な観測が不足しています (リストワイズ削除後)");
    }
    const NumericColumn& dependent = data.columns[options.dependent];
    const Terms terms = BuildTerms(data.columns, options);
    CheckValues(dependent, terms);

    const regression::Fit fit = regression::Regress(dependent.values, terms.values);
    RequireResidualDf(fit, valid);

    json result = {{"sections",
                    json::array({{{"title", "係数表"}, {"table", CoefficientTable(fit, terms)}},
                                 {{"title", "モデル適合度"}, {"table", FitTable(fit)}}})},
                   {"n", valid}};
    const std::string note = Notes(fit, terms, rows - valid);
    if (!note.empty()) result["n_note"] = note;
    return result;
}

}  // namespace sai
