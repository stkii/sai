#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace sai::regression {

// 投入を認める tolerance の下限
inline constexpr double kMinTolerance = 1e-4;
// 残差の割合 1 - R² がこれ以下なら、残りは丸め誤差で、当てはまりは完全とみなす。
inline constexpr double kExactFitResidual = 1e-12;

enum class Status {
    kEntered,
    // 値がすべて同じで、相関が定義できない
    kConstant,
    // 投入すると、自身かモデル内の変数の tolerance が下限を満たさない
    kLowTolerance,
};

struct Coefficient {
    double estimate;
    double standard_error;
    double t;
    // 両側の有意確率
    double p;
    // 標準化係数 (ベータ)。切片では NaN。
    double beta;
};

struct Predictor {
    Status status;
    // status が kEntered のときだけ意味を持つ
    Coefficient coefficient;
};

// 計算できない値は NaN。
struct Fit {
    Coefficient intercept;
    // 引数の predictors と同じ順
    std::vector<Predictor> predictors;
    // モデルに入った独立変数の数
    std::size_t entered;
    // 0 のときは、切片、係数の標準誤差、適合度を計算しない。
    std::size_t residual_df;
    // 残差がない。標準誤差、t、F とその確率は定義できないため NaN。
    bool exact;
    double r_squared;
    double adjusted_r_squared;
    // 推定値の標準誤差 (残差の平均平方の平方根)
    double standard_error;
    // モデル全体の F と上側確率。独立変数が 1 つも入らなければ NaN。
    double f;
    double f_p;
};

// 切片のある重回帰を、相関行列の sweep 演算で解く。独立変数は強制投入し、tolerance が
// 最大のものから順に入れる。同じ tolerance では引数の順で先のものを選ぶ。
// y と各 predictors は同じ長さ (2 以上) の有限の値で、y は一定でないこと。
// 満たさないときは std::invalid_argument、値の大きさが極端で積和が計算できないときは
// std::range_error を送出する。
Fit Regress(std::span<const double> y, const std::vector<std::vector<double>>& predictors);

}  // namespace sai::regression
