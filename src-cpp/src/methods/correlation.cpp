#include "sai/methods/correlation.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

#include "sai/common/format.hpp"
#include "sai/stats/correlation.hpp"

namespace sai {
namespace {

using nlohmann::json;

enum class MissingMode { kListwise, kPairwise };

struct Options {
    correlation::Method method = correlation::Method::kPearson;
    MissingMode missing = MissingMode::kListwise;
};

// 指定がなければ fallback。文字列でない値は、そのままエラーメッセージに載せる。
std::string ParseChoice(const json& options, const char* key, const char* fallback) {
    const auto found = options.find(key);
    if (found == options.end() || found->is_null()) return fallback;
    return found->is_string() ? found->get<std::string>() : found->dump();
}

Options ParseOptions(const json& input) {
    Options options;
    if (input.is_null() || (input.is_array() && input.empty())) return options;
    if (!input.is_object()) throw std::runtime_error("options がオブジェクトではありません");

    const std::string method = ParseChoice(input, "method", "pearson");
    if (method == "pearson") {
        options.method = correlation::Method::kPearson;
    } else if (method == "spearman") {
        options.method = correlation::Method::kSpearman;
    } else if (method == "kendall") {
        options.method = correlation::Method::kKendall;
    } else {
        throw std::runtime_error("未対応の相関係数: " + method);
    }

    const std::string missing = ParseChoice(input, "na", "complete.obs");
    if (missing == "complete.obs") {
        options.missing = MissingMode::kListwise;
    } else if (missing == "pairwise.complete.obs") {
        options.missing = MissingMode::kPairwise;
    } else {
        throw std::runtime_error("未対応の欠測値処理: " + missing);
    }
    return options;
}

// どの変数にも欠測がないケースだけを残す。
std::vector<NumericColumn> CompleteCases(const std::vector<NumericColumn>& columns,
                                         std::size_t rows) {
    std::vector<NumericColumn> complete;
    complete.reserve(columns.size());
    for (const auto& column : columns) complete.push_back({column.name, {}, column.failed});

    for (std::size_t i = 0; i < rows; ++i) {
        const bool missing = std::any_of(columns.begin(), columns.end(), [i](const auto& column) {
            return std::isnan(column.values[i]);
        });
        if (missing) continue;
        for (std::size_t j = 0; j < columns.size(); ++j) {
            complete[j].values.push_back(columns[j].values[i]);
        }
    }
    return complete;
}

const char* Stars(double p) {
    // NaN はどの比較も偽になり、星を付けない。
    if (p < 0.001) return "***";
    if (p < 0.01) return "**";
    if (p < 0.05) return "*";
    return "";
}

// 上三角だけに係数と有意水準の星を並べる。対角は "—"、下三角は空欄。
json Table(const std::vector<NumericColumn>& columns, correlation::Method method) {
    json headers = {"変数"};
    for (const auto& column : columns) headers.push_back(column.name);

    json rows = json::array();
    for (std::size_t i = 0; i < columns.size(); ++i) {
        json row = {columns[i].name};
        for (std::size_t j = 0; j < columns.size(); ++j) {
            if (i == j) {
                row.push_back("—");
            } else if (i > j) {
                row.push_back("");
            } else {
                const auto result =
                    correlation::Correlate(columns[i].values, columns[j].values, method);
                row.push_back(FormatNumber(result.r) + Stars(result.p));
            }
        }
        rows.push_back(std::move(row));
    }
    return {{"headers", std::move(headers)},
            {"rows", std::move(rows)},
            {"note", "*** p < .001, ** p < .01, * p < .05"}};
}

json Result(json table, std::size_t n, const std::string& note) {
    json result = {
        {"sections", json::array({{{"title", "相関行列"}, {"table", std::move(table)}}})},
        {"n", n}};
    if (!note.empty()) result["n_note"] = note;
    return result;
}

}  // namespace

nlohmann::json RunCorrelation(const std::vector<NumericColumn>& columns, std::size_t rows,
                              const nlohmann::json& options_input) {
    if (columns.size() < 2) throw std::runtime_error("相関分析には2つ以上の変数が必要です");
    const Options options = ParseOptions(options_input);

    if (options.missing == MissingMode::kPairwise) {
        return Result(Table(columns, options.method), rows,
                      "ペアワイズ削除のため、変数ペアごとにサンプルサイズが異なる場合があります");
    }

    const std::vector<NumericColumn> complete = CompleteCases(columns, rows);
    const std::size_t valid = complete.front().values.size();
    if (valid < 3) throw std::runtime_error("有効な観測が不足しています (リストワイズ削除後)");
    const std::string note =
        valid == rows ? ""
                      : "リストワイズ削除により、" + std::to_string(rows - valid) +
                            "件の観測が除外されました";
    return Result(Table(complete, options.method), valid, note);
}

}  // namespace sai
