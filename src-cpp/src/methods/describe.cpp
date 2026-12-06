#include "sai/methods/describe.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <stdexcept>
#include <string>

#include "sai/common/format.hpp"
#include "sai/stats/descriptive.hpp"

namespace sai {
namespace {

using nlohmann::json;

enum class SortMode { kDefault, kMeanDescending, kMeanAscending };

struct Options {
    SortMode sort = SortMode::kDefault;
    bool skewness = false;
    bool kurtosis = false;
};

struct Variable {
    std::string name;
    descriptive::Descriptives stats;
};

SortMode ParseSort(const json& options) {
    const auto found = options.find("sort");
    if (found == options.end() || found->is_null()) return SortMode::kDefault;
    const std::string mode = found->is_string() ? found->get<std::string>() : found->dump();
    if (mode == "default") return SortMode::kDefault;
    if (mode == "mean_desc") return SortMode::kMeanDescending;
    if (mode == "mean_asc") return SortMode::kMeanAscending;
    throw std::runtime_error("未対応の表示順: " + mode);
}

bool ParseFlag(const json& extras, const char* key) {
    const auto found = extras.find(key);
    if (found == extras.end() || found->is_null()) return false;
    if (!found->is_boolean()) {
        throw std::runtime_error(std::string("真偽値ではないオプション: extras.") + key);
    }
    return found->get<bool>();
}

Options ParseOptions(const json& input) {
    Options options;
    if (input.is_null() || (input.is_array() && input.empty())) return options;
    if (!input.is_object()) throw std::runtime_error("options がオブジェクトではありません");
    options.sort = ParseSort(input);
    const auto extras = input.find("extras");
    if (extras == input.end() || extras->is_null() || (extras->is_array() && extras->empty())) {
        return options;
    }
    if (!extras->is_object()) throw std::runtime_error("extras がオブジェクトではありません");
    options.skewness = ParseFlag(*extras, "skewness");
    options.kurtosis = ParseFlag(*extras, "kurtosis");
    return options;
}

// 同じ平均の変数は選択順を保ち、平均がない変数は向きによらず末尾に置く。
void SortByMean(std::vector<Variable>& variables, SortMode mode) {
    if (mode == SortMode::kDefault) return;
    const bool descending = mode == SortMode::kMeanDescending;
    std::stable_sort(variables.begin(), variables.end(),
                     [descending](const Variable& a, const Variable& b) {
                         const double x = a.stats.mean;
                         const double y = b.stats.mean;
                         if (std::isnan(x)) return false;
                         if (std::isnan(y)) return true;
                         return descending ? x > y : x < y;
                     });
}

json Table(const std::vector<Variable>& variables, const Options& options) {
    json headers = {"変数", "n", "平均", "標準偏差", "最小値", "中央値", "最大値"};
    if (options.skewness) headers.push_back("歪度");
    if (options.kurtosis) headers.push_back("尖度");

    json rows = json::array();
    for (const auto& [name, s] : variables) {
        json row = {name,
                    std::to_string(s.n),
                    FormatNumber(s.mean),
                    FormatNumber(s.sd),
                    FormatNumber(s.min),
                    FormatNumber(s.median),
                    FormatNumber(s.max)};
        if (options.skewness) row.push_back(FormatNumber(s.skewness));
        if (options.kurtosis) row.push_back(FormatNumber(s.kurtosis));
        rows.push_back(std::move(row));
    }
    return {{"headers", std::move(headers)}, {"rows", std::move(rows)}};
}

// 欠測は変数ごとに除かれるため、表示される n (総行数) はどの変数の有効数とも
// 一致しないことがある。ずれた変数と実際の n を添える。
std::string MissingNote(const std::vector<Variable>& variables, std::size_t total) {
    std::string hits;
    for (const auto& [name, s] : variables) {
        if (s.n >= total) continue;
        if (!hits.empty()) hits += ", ";
        hits += name + " (n = " + std::to_string(s.n) + ")";
    }
    if (hits.empty()) return "";
    return "欠測は変数ごとに除外しました。有効数が総行数 (" + std::to_string(total) +
           ") を下回る変数があります: " + hits;
}

// 値にばらつきがあるのに歪度・尖度が NA になる理由は、表の他の列からは分からない。
std::string VarianceFloorNote(const std::vector<Variable>& variables, const Options& options) {
    std::string hits;
    for (const auto& [name, s] : variables) {
        const bool tiny = s.variance > 0 && s.variance < descriptive::kShapeVarianceFloor;
        const bool requested = (options.skewness && s.n > 2) || (options.kurtosis && s.n > 3);
        if (!tiny || !requested) continue;
        if (!hits.empty()) hits += ", ";
        hits += name;
    }
    return hits.empty() ? "" : "分散が 1e-20 未満の変数は歪度・尖度を計算していません: " + hits;
}

}  // namespace

nlohmann::json RunDescribe(const std::vector<NumericColumn>& columns, std::size_t rows,
                           const nlohmann::json& options_input) {
    if (columns.empty()) throw std::runtime_error("変数が選択されていません");
    const Options options = ParseOptions(options_input);

    std::vector<Variable> variables;
    variables.reserve(columns.size());
    for (const auto& column : columns) {
        std::vector<double> observed;
        observed.reserve(column.values.size());
        std::copy_if(column.values.begin(), column.values.end(), std::back_inserter(observed),
                     [](double x) { return !std::isnan(x); });
        variables.push_back({column.name, descriptive::Describe(observed)});
    }
    SortByMean(variables, options.sort);

    json result = {
        {"sections",
         json::array({{{"title", "記述統計"}, {"table", Table(variables, options)}}})},
        {"n", rows}};
    const std::string note =
        MergeNotes({MissingNote(variables, rows), VarianceFloorNote(variables, options)});
    if (!note.empty()) result["n_note"] = note;
    return result;
}

}  // namespace sai
