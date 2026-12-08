#include "sai/common/report.hpp"

#include <stdexcept>

namespace sai {

using nlohmann::json;

json OptionsObject(const json& options) {
    if (options.is_null() || (options.is_array() && options.empty())) return json::object();
    if (!options.is_object()) throw std::runtime_error("options がオブジェクトではありません");
    return options;
}

std::string ParseChoice(const json& options, const char* key, const char* fallback) {
    const auto found = options.find(key);
    if (found == options.end() || found->is_null()) return fallback;
    return found->is_string() ? found->get<std::string>() : found->dump();
}

json UpperTriTable(const std::vector<std::string>& labels, const std::string& corner,
                   const std::function<std::string(std::size_t, std::size_t)>& cell) {
    json headers = {corner};
    for (const auto& label : labels) headers.push_back(label);

    json rows = json::array();
    for (std::size_t i = 0; i < labels.size(); ++i) {
        json row = {labels[i]};
        for (std::size_t j = 0; j < labels.size(); ++j) {
            if (i == j) {
                row.push_back("—");
            } else if (i > j) {
                row.push_back("");
            } else {
                row.push_back(cell(i, j));
            }
        }
        rows.push_back(std::move(row));
    }
    return {{"headers", std::move(headers)}, {"rows", std::move(rows)}};
}

std::string ListwiseNote(std::size_t removed) {
    if (removed == 0) return "";
    return "リストワイズ削除により、" + std::to_string(removed) + "件の観測が除外されました";
}

}  // namespace sai
