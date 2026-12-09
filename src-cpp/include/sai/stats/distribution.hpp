#pragma once

namespace sai::distribution {

// 正則化不完全ベータ関数 I_x(a, b)。y = 1 - x は、x が 1 に近いときの桁落ちを避けるため
// 呼び出し側が別に計算して渡す。収束しないときは std::runtime_error。
double RegularizedBeta(double a, double b, double x, double y);

// 自由度 df の t 分布の両側確率。t が NaN なら NaN。
double TwoSidedT(double t, double df);

// 自由度 (df1, df2) の F 分布の上側確率。f が NaN なら NaN。
double UpperF(double f, double df1, double df2);

// 自由度 df のカイ 2 乗分布の上側確率。x が NaN なら NaN。収束しないときは std::runtime_error。
double UpperChiSquare(double x, double df);

}  // namespace sai::distribution
