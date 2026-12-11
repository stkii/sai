#pragma once

#include <span>

namespace sai::distance {

// 次数を指定しないときの Minkowski の次数。ユークリッド距離と同じになる。
inline constexpr double kDefaultMinkowskiOrder = 2;

enum class Measure {
    kEuclid,
    kSquaredEuclid,
    kChebychev,
    kBlock,
    kMinkowski,
    kCorrelation,
    kCosine,
};

enum class Standardization { kNone, kZ, kRange, kRescale, kMax, kMean, kSd };

// 値が大きいほど似ていることを表す測度。
bool IsSimilarity(Measure measure) noexcept;

// 1 系列 (1 変数または 1 ケース) を標準化する。値は有限で 2 個以上。
// 通常の式が定義できず代替式を使ったときは true を返す。
bool Standardize(std::span<double> values, Standardization method) noexcept;

// 同じ長さの 2 系列の距離または類似度。minkowski_p は Minkowski の次数で、他の測度では使わない。
// 定義できない値 (相関は値がすべて同じ系列、コサインはすべて 0 の系列) は NaN。
// 長さが異なるときは std::invalid_argument を送出する。
double Proximity(std::span<const double> x, std::span<const double> y, Measure measure,
                 double minkowski_p = kDefaultMinkowskiOrder);

}  // namespace sai::distance
