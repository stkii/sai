#include "sai/methods/correlation.hpp"

#include <stdexcept>
#include <string>

#include "sai/common/format.hpp"
#include "sai/common/report.hpp"
#include "sai/stats/correlation.hpp"

namespace sai {
namespace {

using nlohmann::json;

enum class MissingMode { kListwise, kPairwise };

struct Options {
    correlation::Method method = correlation::Method::kPearson;
    MissingMode missing = MissingMode::kListwise;
};

Options ParseOptions(const json& input) {
    Options options;
    const json object = OptionsObject(input);
    const std::string method = ParseChoice(object, "method", "pearson");
    if (method == "pearson") {
        options.method = correlation::Method::kPearson;
    } else if (method == "spearman") {
        options.method = correlation::Method::kSpearman;
    } else if (method == "kendall") {
        options.method = correlation::Method::kKendall;
    } else {
        throw std::runtime_error("未対応の相関係数: " + method);
    }

    const std::string missing = ParseChoice(object, "na", "complete.obs");
    if (missing == "complete.obs") {
        options.missing = MissingMode::kListwise;
    } else if (missing == "pairwise.complete.obs") {
        options.missing = MissingMode::kPairwise;
    } else {
        throw std::runtime_error("未対応の欠測値処理: " + missing);
    }
    return options;
}

const char* Stars(double p) {
    // NaN はどの比較も偽になり、星を付けない。
    if (p < 0.001) return "***";
    if (p < 0.01) return "**";
    if (p < 0.05) return "*";
    return "";
}

// 上三角だけに係数と有意水準の星を並べる。
json Table(const std::vector<NumericColumn>& columns, correlation::Method method) {
    std::vector<std::string> names;
    for (const auto& column : columns) names.push_back(column.name);

    json table = UpperTriTable(names, "変数", [&](std::size_t i, std::size_t j) {
        const auto result = correlation::Correlate(columns[i].values, columns[j].values, method);
        return FormatNumber(result.r) + Stars(result.p);
    });
    table["note"] = "*** p < .001, ** p < .01, * p < .05";
    return table;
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

    const CompleteCases complete = DropIncompleteCases(columns, rows);
    const std::size_t valid = complete.rows.size();
    if (valid < 3) throw std::runtime_error("有効な観測が不足しています (リストワイズ削除後)");
    return Result(Table(complete.columns, options.method), valid, ListwiseNote(rows - valid));
}

}  // namespace sai
