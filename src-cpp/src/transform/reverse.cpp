#include "sai/transform/reverse.hpp"

#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "sai/common/table.hpp"

namespace sai {
namespace {

using nlohmann::json;

struct Scale {
    double min;
    double max;
};

double ScaleBound(const json& options, const char* key) {
    const auto found = options.find(key);
    if (found == options.end() || !found->is_number() || !std::isfinite(found->get<double>())) {
        throw std::runtime_error("尺度の最小値と最大値を数値で指定してください");
    }
    return found->get<double>();
}

Scale ParseScale(const json& options) {
    const Scale scale{ScaleBound(options, "scale_min"), ScaleBound(options, "scale_max")};
    if (scale.min >= scale.max) throw std::runtime_error("尺度の最小値は最大値より小さい必要があります");
    return scale;
}

NumericColumn ParseColumn(const std::string& name, const json& cells) {
    if (!cells.is_array()) throw std::runtime_error("列の値が配列ではありません: " + name);
    NumericColumn column{name, {}, 0};
    column.values.reserve(cells.size());
    for (const auto& cell : cells) {
        if (cell.is_null()) {
            column.values.push_back(std::numeric_limits<double>::quiet_NaN());
            continue;
        }
        if (!cell.is_string()) throw std::runtime_error("セルが文字列ではありません");
        const ParsedNumber parsed = ParseNumber(cell.get<std::string>());
        column.values.push_back(parsed.value);
        if (parsed.failed) ++column.failed;
    }
    return column;
}

std::vector<NumericColumn> ParseColumns(const json& options) {
    const auto found = options.find("columns");
    if (found == options.end() || !found->is_object() || found->empty()) {
        throw std::runtime_error("逆転する項目が指定されていません");
    }
    std::vector<NumericColumn> columns;
    for (const auto& [name, cells] : found->items()) columns.push_back(ParseColumn(name, cells));
    return columns;
}

// 範囲外の値は尺度の範囲の指定ミスか入力ミスである。反転すると範囲外の値 (負の値など) が
// 気づかれないまま混ざるため、変換せずに全項目分を報告する。
void RejectOutside(const std::vector<NumericColumn>& columns, const Scale& scale) {
    std::string hits;
    for (const auto& column : columns) {
        std::size_t outside = 0;
        for (const double value : column.values) {
            // 欠測 (NaN) はどちらの比較も偽になり、数えない。
            if (value < scale.min || value > scale.max) ++outside;
        }
        if (outside == 0) continue;
        if (!hits.empty()) hits += ", ";
        hits += column.name + " (" + std::to_string(outside) + "件)";
    }
    if (hits.empty()) return;
    throw std::runtime_error("指定した尺度範囲 (" + NumberToText(scale.min) + "〜" + NumberToText(scale.max) +
                             ") 外の値があります: " + hits);
}

json Reversed(const NumericColumn& column, const Scale& scale) {
    json values = json::array();
    // NaN は計算しても NaN のままで、NumberToText が空文字にする。
    for (const double value : column.values) values.push_back(NumberToText(scale.min + scale.max - value));
    return values;
}

}  // namespace

json ReverseItems(const json& options) {
    const std::vector<NumericColumn> columns = ParseColumns(options);
    const Scale scale = ParseScale(options);
    RejectOutside(columns, scale);

    json reversed = json::object();
    for (const auto& column : columns) reversed[column.name] = Reversed(column, scale);

    json result = {{"columns", std::move(reversed)}};
    const std::string note = CoercionNote(columns);
    if (!note.empty()) result["note"] = note;
    return result;
}

}  // namespace sai
