#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "sai/common/table.hpp"

namespace sai {

// 分散分析。要因と被験者 ID は文字列の列なので、数値化した列ではなく読み込んだ行を受け取る。
// 数値化するのは従属変数 (ワイド形式では条件の列) だけで、その失敗の注記もこの関数が返す。
// 戻り値は { sections, n, n_note? }。
nlohmann::json RunAnova(const std::vector<std::string>& headers, const Rows& rows,
                        const nlohmann::json& options);

}  // namespace sai
