#pragma once

#include <cstddef>
#include <vector>

#include "sai/stats/matrix.hpp"

namespace sai::factor {

// 反復の上限と、収束とみなす変化量。主因子法は共通性の最大変化、最尤法と最小二乗法は
// Newton 法の更新量の最大値がこの値を下回れば収束。
inline constexpr std::size_t kMaxExtractionIterations = 25;
inline constexpr double kExtractionCriterion = 1e-3;

enum class Extraction { kPrincipalAxis, kMaximumLikelihood, kUnweightedLeastSquares };

enum class Convergence {
    kConverged,
    // 反復の上限に達した
    kIterationLimit,
    // 目的関数をそれ以上減らせない。更新量を半分にし続けても減らないか、2 次微分が
    // 正定値でなく更新量を求められない (最尤法と最小二乗法)
    kNoDecrease,
};

struct Extracted {
    // 変数 × 因子。因子は固有値の大きい順で、列の和が負の因子は符号を反転する。
    linalg::Matrix loadings;
    std::vector<double> communalities;
    Convergence convergence;
    // 因子数が多すぎて、負荷量がすべて 0 になった因子がある (最尤法と最小二乗法)
    bool empty_factor;
};

// 相関行列 r から factors 個の因子を抽出する。1 <= factors < 変数の数。
// 範囲外は std::invalid_argument、r が特異または正定値でないときは std::domain_error。
Extracted Extract(const linalg::Matrix& r, std::size_t factors, Extraction method,
                  std::size_t max_iterations = kMaxExtractionIterations);

// 最尤法と最小二乗法が最小化する関数と、その微分。
struct Objective {
    double value;
    std::vector<double> gradient;
    linalg::Matrix hessian;
    // 固有ベクトルだけから作る 2 次微分の近似。常に半正定値。
    linalg::Matrix approximate_hessian;
};

// x は、最尤法では独自分散の対数、最小二乗法では独自分散の平方根。
// inverse は r の逆行列。method に主因子法を指定すると std::invalid_argument。
Objective EvaluateObjective(const linalg::Matrix& r, const linalg::Matrix& inverse,
                            const std::vector<double>& x, std::size_t factors, Extraction method);

}  // namespace sai::factor
