#pragma once

#include <nlohmann/json.hpp>

namespace sai {

// 逆転項目の列を作る。尺度 [scale_min, scale_max] の値 x を scale_min + scale_max − x へ写す
// (1〜5 の尺度なら 6 − x)。
//
// options: { columns: { <元の列名>: [セル...] }, scale_min, scale_max }
// 戻り値: { columns: { <元の列名>: [文字列...] }, note? }。列名は入力のまま返し、欠測は空文字にする。
// 数値の読み取りは分析と同じ ParseNumber を使う。読めない値は欠測にし、件数を note で通知する。
// 尺度の範囲外の値があるときは、変換せずに std::runtime_error で全項目分をまとめて通知する。
nlohmann::json ReverseItems(const nlohmann::json& options);

}  // namespace sai
