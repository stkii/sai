#include "sai/engine.hpp"

#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "sai/common/table.hpp"
#include "sai/io/sav.hpp"
#include "sai/methods/anova.hpp"
#include "sai/methods/correlation.hpp"
#include "sai/methods/describe.hpp"
#include "sai/methods/distance.hpp"
#include "sai/methods/factor.hpp"
#include "sai/methods/mds.hpp"
#include "sai/methods/regression.hpp"
#include "sai/methods/reliability.hpp"
#include "sai/transform/reverse.hpp"

namespace sai {
namespace {

using nlohmann::json;
using Method = json (*)(const std::vector<NumericColumn>&, std::size_t, const json&);

Method FindMethod(const json& name) {
    if (name == "describe") return RunDescribe;
    if (name == "correlation") return RunCorrelation;
    if (name == "distance") return RunDistance;
    if (name == "regression") return RunRegression;
    if (name == "factor") return RunFactor;
    if (name == "reliability") return RunReliability;
    if (name == "mds") return RunMds;
    throw std::runtime_error("未対応の分析メソッド: " +
                             (name.is_string() ? name.get<std::string>() : name.dump()));
}

const json& Field(const json& request, const char* key) {
    const auto found = request.find(key);
    if (found == request.end()) throw std::runtime_error(std::string("入力に項目がありません: ") + key);
    return *found;
}

std::vector<std::string> ParseHeaders(const json& input) {
    if (!input.is_array()) throw std::runtime_error("headers が配列ではありません");
    std::vector<std::string> headers;
    std::set<std::string> seen;
    for (const auto& header : input) {
        if (!header.is_string()) throw std::runtime_error("列名が文字列ではありません");
        headers.push_back(header.get<std::string>());
        // 同じ名前が並ぶと、結果の行がどの列のものか区別できない。
        if (!seen.insert(headers.back()).second) {
            throw std::runtime_error("列名が重複しています: " + headers.back());
        }
    }
    return headers;
}

Rows ParseRows(const json& input) {
    if (!input.is_array()) throw std::runtime_error("rows が配列ではありません");
    Rows rows;
    rows.reserve(input.size());
    for (const auto& source : input) {
        if (!source.is_array()) throw std::runtime_error("行が配列ではありません");
        auto& row = rows.emplace_back();
        row.reserve(source.size());
        for (const auto& cell : source) {
            if (cell.is_null()) {
                row.emplace_back(std::nullopt);
            } else if (cell.is_string()) {
                row.emplace_back(cell.get<std::string>());
            } else {
                throw std::runtime_error("セルが文字列ではありません");
            }
        }
    }
    return rows;
}

}  // namespace

nlohmann::json Run(const nlohmann::json& request) {
    if (!request.is_object()) throw std::runtime_error("入力がオブジェクトではありません");
    // ファイルの読込は分析ではなく、データの行と列を持たない。
    if (Field(request, "method") == "read_sav") return ReadSav(request.value("options", json::object()).value("path", ""));
    // 派生列の作成も分析ではなく、列ごとの値を返す。
    if (Field(request, "method") == "reverse_items") return ReverseItems(request.value("options", json::object()));
    // 分散分析は要因の文字列をそのまま使うため、数値化した列ではなく読み込んだ行を受け取る。
    const bool reads_text = Field(request, "method") == "anova";
    const Method method = reads_text ? nullptr : FindMethod(Field(request, "method"));

    const std::vector<std::string> headers = ParseHeaders(Field(request, "headers"));
    const Rows rows = ParseRows(Field(request, "rows"));
    const json options = request.value("options", json::object());
    if (reads_text) return RunAnova(headers, rows, options);

    const std::vector<NumericColumn> columns = ToNumericColumns(headers, rows);
    const std::string coercion = CoercionNote(columns);

    json result;
    try {
        result = method(columns, rows.size(), options);
    } catch (const std::exception& e) {
        // 数値化の失敗は後続のエラーの原因になりうるため、メッセージに添える。
        throw std::runtime_error(MergeNotes({e.what(), coercion}));
    }

    const std::string note = MergeNotes({result.value("n_note", ""), coercion});
    if (!note.empty()) result["n_note"] = note;
    return result;
}

}  // namespace sai
