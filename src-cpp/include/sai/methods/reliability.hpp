#pragma once

#include <cstddef>
#include <vector>

#include <nlohmann/json.hpp>

#include "sai/common/table.hpp"

namespace sai {

// 戻り値は { sections, n, n_note? }。rows は読み込んだ総行数。
nlohmann::json RunReliability(const std::vector<NumericColumn>& columns, std::size_t rows,
                              const nlohmann::json& options);

}  // namespace sai
