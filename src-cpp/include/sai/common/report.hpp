#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace sai {

// 指定がない (null と空の配列を含む) options は空のオブジェクトにする。
// それ以外のオブジェクトでない値は std::runtime_error。
nlohmann::json OptionsObject(const nlohmann::json& options);

// 指定がなければ fallback。文字列でない値は、エラーメッセージに載せられるよう JSON 表記で返す。
std::string ParseChoice(const nlohmann::json& options, const char* key, const char* fallback);

// 対称な行列の表。対角は "—"、下三角は空欄、上三角は cell(i, j)。corner は左上の見出し。
nlohmann::json UpperTriTable(const std::vector<std::string>& labels, const std::string& corner,
                             const std::function<std::string(std::size_t, std::size_t)>& cell);

// リストワイズ削除の注記。除外がなければ空文字。
std::string ListwiseNote(std::size_t removed);

}  // namespace sai
