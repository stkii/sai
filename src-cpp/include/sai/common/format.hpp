#pragma once

#include <string>

namespace sai {

// 表示用の数値整形。有効4桁を保ち、整数部が4桁を超える値は整数に丸めて指数表記にしない。
// 絶対値が 1e-4 未満の値だけは指数表記にする。NaN は欠測として "NA" にする。
std::string FormatNumber(double value);

// 有意確率の表示。小数 3 桁で、0.001 未満は "< 0.001"。丸めた表示が有意水準をまたいで
// 見えるとき (0.0497 が "0.050" になるなど) は桁を増やす。NaN は "NA"。
std::string FormatP(double p);

// 有意水準の印。p < .001 は "***"、p < .01 は "**"、p < .05 は "*"、それ以外と NaN は空。
const char* Stars(double p) noexcept;

}  // namespace sai
