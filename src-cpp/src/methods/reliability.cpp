#include "sai/methods/reliability.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>
#include <string>

#include "sai/common/format.hpp"
#include "sai/common/report.hpp"
#include "sai/stats/reliability.hpp"

namespace sai {
namespace {

using nlohmann::json;
using linalg::Matrix;

constexpr std::size_t kMinCases = 2;
constexpr std::size_t kMinAlphaItems = 2;
constexpr std::size_t kMinOmegaItems = 3;

enum class Coefficient { kAlpha, kOmega };

struct Estimates {
    double scale;
    // 項目を 1 つ除いたときの値。残る項目が足りないときは NaN。
    std::vector<double> deleted;
    // 項目を除いた値を求められる項目数がある
    bool has_deleted;
};

Coefficient ParseCoefficient(const json& input) {
    const json options = OptionsObject(input);
    const auto found = options.find("coefficient");
    if (found == options.end() || found->is_null()) {
        throw std::runtime_error("信頼性係数が指定されていません");
    }
    const std::string name = found->is_string() ? found->get<std::string>() : found->dump();
    if (name == "alpha") return Coefficient::kAlpha;
    if (name == "omega") return Coefficient::kOmega;
    throw std::runtime_error("未対応の信頼性係数: " + name);
}

std::string Join(const std::vector<std::string>& names) {
    std::string joined;
    for (const auto& name : names) joined += (joined.empty() ? "" : ", ") + name;
    return joined;
}

// 値が一定の項目を黙って除くと尺度の中身が変わるため、エラーにする。
void RejectUnusableItems(const std::vector<NumericColumn>& items, Coefficient coefficient) {
    std::vector<std::string> constant;
    for (const auto& item : items) {
        const auto& values = item.values;
        if (std::any_of(values.begin(), values.end(),
                        [](double value) { return std::isinf(value); })) {
            throw std::runtime_error("無限大を含むため信頼性分析を実行できません: " + item.name);
        }
        if (std::adjacent_find(values.begin(), values.end(), std::not_equal_to<>()) ==
            values.end()) {
            constant.push_back(item.name);
        }
    }
    if (constant.empty()) return;
    const char* label = coefficient == Coefficient::kAlpha ? "α" : "ω";
    throw std::runtime_error(std::string("値が一定の項目は ") + label +
                             "係数に使用できません: " + Join(constant));
}

void CheckSize(std::size_t items, std::size_t cases, Coefficient coefficient) {
    if (coefficient == Coefficient::kAlpha) {
        if (items < kMinAlphaItems) {
            throw std::runtime_error("信頼性分析には2つ以上の項目が必要です");
        }
        return;
    }
    if (items < kMinOmegaItems) throw std::runtime_error("ω係数の算出には3つ以上の項目が必要です");
    if (cases < items + 1) {
        throw std::runtime_error("ω係数の算出に対して有効な観測が不足しています");
    }
}

Estimates Estimate(const Matrix& v, Coefficient coefficient) {
    const bool alpha = coefficient == Coefficient::kAlpha;
    const auto value = alpha ? reliability::Alpha : reliability::Omega;
    const std::size_t minimum = alpha ? kMinAlphaItems : kMinOmegaItems;
    Estimates estimates{value(v), std::vector<double>(v.Rows(), std::nan("")),
                        v.Rows() > minimum};
    if (!estimates.has_deleted) return estimates;
    for (std::size_t i = 0; i < v.Rows(); ++i) {
        estimates.deleted[i] = value(reliability::Without(v, i));
    }
    return estimates;
}

// 負の共分散を持つ項目の名前。半数を超える相手と負になる項目があれば、逆転し忘れの
// 可能性が高いその項目だけを挙げ、なければ負の組がある項目をすべて挙げる。
std::vector<std::string> NegativeItems(const Matrix& v, const std::vector<NumericColumn>& items) {
    std::vector<std::string> any;
    std::vector<std::string> mostly;
    for (std::size_t i = 0; i < v.Rows(); ++i) {
        std::size_t negative = 0;
        for (std::size_t j = 0; j < v.Cols(); ++j) {
            if (i != j && v(i, j) < 0) ++negative;
        }
        if (negative > 0) any.push_back(items[i].name);
        if (2 * negative > v.Cols() - 1) mostly.push_back(items[i].name);
    }
    return mostly.empty() ? any : mostly;
}

std::string NegativeNote(const Matrix& v, const std::vector<NumericColumn>& items) {
    const std::vector<std::string> names = NegativeItems(v, items);
    if (names.empty()) return "";
    return "他の項目との間に負の相関がある項目があります: " + Join(names) +
           "。逆転項目の処理を確認してください";
}

// ω が値にならない、または信頼性係数の範囲を超えるときの注記。
std::string RangeNote(const Estimates& estimates) {
    std::vector<double> values = {estimates.scale};
    if (estimates.has_deleted) {
        values.insert(values.end(), estimates.deleted.begin(), estimates.deleted.end());
    }
    const bool undefined = std::any_of(values.begin(), values.end(),
                                       [](double value) { return std::isnan(value); });
    const bool above = std::any_of(values.begin(), values.end(),
                                   [](double value) { return value > 1; });
    return MergeNotes({
        undefined ? "負荷量を求められないため、ω が計算できない箇所は NA にしています" : "",
        above ? "1を超える ω があります。信頼性係数として解釈できません" : "",
    });
}

std::string AlphaNote(const Estimates& estimates) {
    const bool undefined =
        std::isnan(estimates.scale) ||
        (estimates.has_deleted &&
         std::any_of(estimates.deleted.begin(), estimates.deleted.end(),
                     [](double value) { return std::isnan(value); }));
    return undefined ? "合計得点の分散が0になるため、α が計算できない箇所は NA にしています" : "";
}

json Sections(const Estimates& estimates, const std::vector<NumericColumn>& items,
              Coefficient coefficient) {
    const bool alpha = coefficient == Coefficient::kAlpha;
    const char* label = alpha ? "Cronbachのアルファ" : "McDonaldのω";
    const char* deleted_label = alpha ? "削除時α" : "削除時ω";
    json rows = json::array();
    for (std::size_t i = 0; i < items.size(); ++i) {
        rows.push_back({items[i].name, FormatNumber(estimates.deleted[i])});
    }
    const json summary = {
        {"headers", {"項目数", label}},
        {"rows",
         json::array({{std::to_string(items.size()), FormatNumber(estimates.scale)}})}};
    const json deleted = {{"headers", {"項目", deleted_label}}, {"rows", std::move(rows)}};
    return json::array({{{"title", "信頼性統計"}, {"table", summary}},
                        {{"title", "項目削除時の信頼性"}, {"table", deleted}}});
}

}  // namespace

nlohmann::json RunReliability(const std::vector<NumericColumn>& columns, std::size_t rows,
                              const nlohmann::json& options_input) {
    const Coefficient coefficient = ParseCoefficient(options_input);
    const CompleteCases data = DropIncompleteCases(columns, rows);
    const std::size_t valid = data.rows.size();
    if (valid < kMinCases) {
        throw std::runtime_error("有効な観測が不足しています (リストワイズ削除後)");
    }
    CheckSize(columns.size(), valid, coefficient);
    RejectUnusableItems(data.columns, coefficient);

    std::vector<std::vector<double>> values;
    for (const auto& column : data.columns) values.push_back(column.values);
    const Matrix v = reliability::Covariance(values);
    const Estimates estimates = Estimate(v, coefficient);

    json result = {{"sections", Sections(estimates, data.columns, coefficient)}, {"n", valid}};
    const bool alpha = coefficient == Coefficient::kAlpha;
    const std::string note = MergeNotes({
        ListwiseNote(rows - valid),
        alpha ? AlphaNote(estimates) : NegativeNote(v, data.columns),
        alpha ? "" : RangeNote(estimates),
    });
    if (!note.empty()) result["n_note"] = note;
    return result;
}

}  // namespace sai
