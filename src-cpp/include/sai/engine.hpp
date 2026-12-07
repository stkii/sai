#pragma once

#include <nlohmann/json.hpp>

namespace sai {

// request: { method, headers, rows, options }
// 戻り値: { sections, n?, n_note? }
// 失敗は std::exception で通知する。メッセージはそのままユーザーに表示される。
nlohmann::json Run(const nlohmann::json& request);

}  // namespace sai
