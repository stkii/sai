#pragma once

#include <nlohmann/json.hpp>

namespace sai {

// request: { method, headers, rows, options }
// 戻り値: { sections, n?, n_note? }
//
// method が "read_sav" のときは分析ではなく SPSS ファイルの読込で、headers と rows は要らない。
// request: { method, options: { path } }、戻り値: { headers, rows }
//
// method が "reverse_items" のときは逆転項目の列の作成で、入出力は transform/reverse.hpp を参照。
// 失敗は std::exception で通知する。メッセージはそのままユーザーに表示される。
nlohmann::json Run(const nlohmann::json& request);

}  // namespace sai
