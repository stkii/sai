#pragma once

#include <string>

namespace sai {

// 表示用の数値整形。有効4桁を保ち、整数部が4桁を超える値は整数に丸めて指数表記にしない。
// 絶対値が 1e-4 未満の値だけは指数表記にする。NaN は欠測として "NA" にする。
std::string FormatNumber(double value);

}  // namespace sai
