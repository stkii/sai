#pragma once

#include <cstddef>

#include "sai/stats/matrix.hpp"

namespace sai::factor {

inline constexpr std::size_t kMaxRotationIterations = 25;
// varimax の基準値の変化がこれ以下なら収束。参照元の記述は 1e-5 だが、参照出力は
// 1e-4 で打ち切った値になっている (docs/methods/FACTOR.md)。
inline constexpr double kRotationCriterion = 1e-4;
// promax の目標行列を作る累乗
inline constexpr double kPromaxPower = 4;

struct Varimax {
    // 変数 × 因子。列の和が負の因子は反転し、負荷量平方和の大きい順に並べる。
    linalg::Matrix loadings;
    bool converged;
};

struct Promax {
    // パターン行列
    linalg::Matrix pattern;
    // 構造行列 (変数と因子の相関)
    linalg::Matrix structure;
    // 因子間相関
    linalg::Matrix correlations;
    // 出発点の varimax 回転が収束した
    bool converged;
};

// Kaiser の正規化を行う直交回転。loadings の列は 2 以上。そうでなければ std::invalid_argument。
Varimax RotateVarimax(const linalg::Matrix& loadings);

// varimax 解から目標行列を作り、斜交の解を最小二乗で求める。
// loadings の列は 2 以上 (そうでなければ std::invalid_argument)。
// 回転の行列が特異になるときは std::domain_error。
Promax RotatePromax(const linalg::Matrix& loadings);

}  // namespace sai::factor
