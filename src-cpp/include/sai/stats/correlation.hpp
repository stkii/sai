#pragma once

#include <cstddef>
#include <span>

namespace sai::correlation {

enum class Method { kPearson, kSpearman, kKendall };

// 計算できない値は NaN。
struct Correlation {
    // x と y の両方が観測されているケースの数
    std::size_t n;
    // 相関係数。Pearson の r、Spearman の ρ、Kendall の τ-b。
    double r;
    // 両側の有意確率
    double p;
};

// x と y は同じ長さで、欠測は NaN。どちらかが欠測のケースはこのペアの計算から除き、
// 順位は残ったケースで付ける。リストワイズ削除は、呼び出し側が先にケースを絞る。
// 係数は、n < 2 または片方の値がすべて同じときは NaN。Pearson は無限大を含むときも NaN。
// 有意確率は、係数が NaN または n < 3 のときは NaN。
// 長さが異なるときは std::invalid_argument を送出する。
Correlation Correlate(std::span<const double> x, std::span<const double> y, Method method);

// 無相関のとき t = r √((n - 2) / (1 - r²)) が自由度 n - 2 の t 分布に従うことによる両側確率。
// Pearson と Spearman の検定に使う。r が NaN または n < 3 のときは NaN、|r| = 1 のときは 0。
double SignificanceOfR(double r, std::size_t n);

}  // namespace sai::correlation
