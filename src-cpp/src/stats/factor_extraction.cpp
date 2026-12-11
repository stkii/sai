#include "sai/stats/factor_extraction.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>

namespace sai::factor {
namespace {

using linalg::Matrix;
using Vector = std::vector<double>;

// 目的関数が減らないときに、更新量を半分にする回数の上限
constexpr std::size_t kMaxHalvings = 25;
// 更新量がすべてこれより大きい間は、2 次微分の近似を使う
constexpr double kLargeStep = 0.1;

struct Solution {
    Matrix loadings;
    Convergence convergence;
    bool empty_factor = false;
};

Matrix InverseOf(const Matrix& r) {
    auto inverse = linalg::InversePositiveDefinite(r);
    if (!inverse) throw std::domain_error("相関行列が特異か、正定値ではありません");
    return *inverse;
}

Vector RowSquares(const Matrix& loadings) {
    Vector sums(loadings.Rows(), 0.0);
    for (std::size_t i = 0; i < loadings.Rows(); ++i) {
        for (std::size_t j = 0; j < loadings.Cols(); ++j) sums[i] += loadings(i, j) * loadings(i, j);
    }
    return sums;
}

void ReflectNegativeColumns(Matrix& loadings) noexcept {
    for (std::size_t j = 0; j < loadings.Cols(); ++j) {
        double sum = 0;
        for (std::size_t i = 0; i < loadings.Rows(); ++i) sum += loadings(i, j);
        if (sum >= 0) continue;
        for (std::size_t i = 0; i < loadings.Rows(); ++i) loadings(i, j) = -loadings(i, j);
    }
}

// 対角に共通性を置いた相関行列の固有値分解を、共通性が変わらなくなるまで繰り返す。
// 負荷量は Ω_m |Γ_m|^(1/2)。初期の共通性は重相関係数の平方 1 - 1 / r^ii。
Solution PrincipalAxis(const Matrix& r, std::size_t factors, std::size_t max_iterations) {
    const std::size_t size = r.Rows();
    const Matrix inverse = InverseOf(r);
    Matrix reduced = r;
    for (std::size_t i = 0; i < size; ++i) reduced(i, i) = 1 - 1 / inverse(i, i);

    Solution solution{Matrix(size, factors), Convergence::kIterationLimit};
    for (std::size_t iteration = 0; iteration < max_iterations; ++iteration) {
        const linalg::Eigen eigen = linalg::SymmetricEigen(reduced);
        for (std::size_t i = 0; i < size; ++i) {
            for (std::size_t j = 0; j < factors; ++j) {
                solution.loadings(i, j) =
                    eigen.vectors(i, j) * std::sqrt(std::fabs(eigen.values[j]));
            }
        }
        const Vector communalities = RowSquares(solution.loadings);
        double change = 0;
        for (std::size_t i = 0; i < size; ++i) {
            change = std::max(change, std::fabs(communalities[i] - reduced(i, i)));
            reduced(i, i) = communalities[i];
        }
        if (change < kExtractionCriterion) {
            solution.convergence = Convergence::kConverged;
            break;
        }
    }
    return solution;
}

// 最尤法の固有値問題 ψR⁻¹ψ。x は ψ² の対数。固有値は小さい順に並べ替えて返す。
linalg::Eigen LikelihoodEigen(const Matrix& inverse, const Vector& x) {
    const std::size_t size = x.size();
    Matrix scaled(size, size);
    for (std::size_t i = 0; i < size; ++i) {
        for (std::size_t j = 0; j < size; ++j) {
            scaled(i, j) = std::exp(x[i] / 2) * inverse(i, j) * std::exp(x[j] / 2);
        }
    }
    const linalg::Eigen descending = linalg::SymmetricEigen(scaled);
    linalg::Eigen ascending{Vector(size), Matrix(size, size)};
    for (std::size_t j = 0; j < size; ++j) {
        ascending.values[j] = descending.values[size - 1 - j];
        for (std::size_t i = 0; i < size; ++i) {
            ascending.vectors(i, j) = descending.vectors(i, size - 1 - j);
        }
    }
    return ascending;
}

// 最小二乗法の固有値問題 R - ψ²。x は ψ。固有値は大きい順。
linalg::Eigen LeastSquaresEigen(const Matrix& r, const Vector& x) {
    Matrix reduced = r;
    for (std::size_t i = 0; i < x.size(); ++i) reduced(i, i) -= x[i] * x[i];
    return linalg::SymmetricEigen(reduced);
}

// 因子に使わない固有値 (添字 factors 以降) の寄与の和
double Value(const linalg::Eigen& eigen, std::size_t factors, Extraction method) noexcept {
    double sum = 0;
    for (std::size_t k = factors; k < eigen.values.size(); ++k) {
        const double g = eigen.values[k];
        sum += method == Extraction::kMaximumLikelihood ? std::log(g) + 1 / g - 1 : g * g / 2;
    }
    return sum;
}

// Σ_{k>m} ω_ik ω_jk
double ResidualProduct(const Matrix& w, std::size_t factors, std::size_t i, std::size_t j) {
    double sum = 0;
    for (std::size_t k = factors; k < w.Cols(); ++k) sum += w(i, k) * w(j, k);
    return sum;
}

// Σ_{k>m} ω_ik ω_jk Σ_{n<=m} weight(γ_k, γ_n) ω_in ω_jn
template <typename Weight>
double CrossTerm(const linalg::Eigen& eigen, std::size_t factors, std::size_t i, std::size_t j,
                 Weight weight) {
    const Matrix& w = eigen.vectors;
    double sum = 0;
    for (std::size_t k = factors; k < w.Cols(); ++k) {
        double inner = 0;
        for (std::size_t n = 0; n < factors; ++n) {
            inner += weight(eigen.values[k], eigen.values[n]) * w(i, n) * w(j, n);
        }
        sum += w(i, k) * w(j, k) * inner;
    }
    return sum;
}

Objective LikelihoodObjective(const Matrix& inverse, const Vector& x, std::size_t factors) {
    const std::size_t size = x.size();
    const linalg::Eigen eigen = LikelihoodEigen(inverse, x);
    Objective out{Value(eigen, factors, Extraction::kMaximumLikelihood), Vector(size, 0.0),
                  Matrix(size, size), Matrix(size, size)};
    for (std::size_t i = 0; i < size; ++i) {
        for (std::size_t k = factors; k < size; ++k) {
            const double w = eigen.vectors(i, k);
            out.gradient[i] += (1 - 1 / eigen.values[k]) * w * w;
        }
    }
    const auto weight = [](double gk, double gn) { return (gk + gn - 2) / (gk - gn); };
    for (std::size_t i = 0; i < size; ++i) {
        for (std::size_t j = 0; j < size; ++j) {
            const double product = ResidualProduct(eigen.vectors, factors, i, j);
            double second = CrossTerm(eigen, factors, i, j, weight);
            if (i == j) second += product - out.gradient[i];
            out.hessian(i, j) = second;
            out.approximate_hessian(i, j) = product * product;
        }
    }
    return out;
}

Objective LeastSquaresObjective(const Matrix& r, const Vector& x, std::size_t factors) {
    const std::size_t size = x.size();
    const linalg::Eigen eigen = LeastSquaresEigen(r, x);
    Objective out{Value(eigen, factors, Extraction::kUnweightedLeastSquares), Vector(size, 0.0),
                  Matrix(size, size), Matrix(size, size)};
    // Σ_{k>m} γ_k ω_ik²
    Vector weighted(size, 0.0);
    for (std::size_t i = 0; i < size; ++i) {
        for (std::size_t k = factors; k < size; ++k) {
            const double w = eigen.vectors(i, k);
            weighted[i] += eigen.values[k] * w * w;
        }
        // f = Σ γ²/2 を ψ_i で微分すると、∂γ_k/∂ψ_i = -2ψ_i ω_ik² より符号は負になる。
        out.gradient[i] = -2 * x[i] * weighted[i];
    }
    const auto weight = [](double gk, double gn) { return (gk + gn) / (gk - gn); };
    for (std::size_t i = 0; i < size; ++i) {
        for (std::size_t j = 0; j < size; ++j) {
            const double product = ResidualProduct(eigen.vectors, factors, i, j);
            double second = x[i] * x[j] * CrossTerm(eigen, factors, i, j, weight);
            if (i == j) second += x[i] * x[i] * product - weighted[i] / 2;
            out.hessian(i, j) = 4 * second;
            out.approximate_hessian(i, j) = 4 * x[i] * x[j] * product * product;
        }
    }
    return out;
}

// Newton 法の更新量 d (H d = 勾配)。厳密な 2 次微分が正定値でなければ近似を使う。
// 2 次微分の小さい変数を他と切り離す処理は入れない。独自分散が 0 から離れた変数も該当して
// 更新が進まなくなり、最小値に達しないまま収束と判定するため (docs/methods/FACTOR.md)。
std::optional<Vector> Step(const Objective& at, bool approximate) {
    if (!approximate) {
        auto d = linalg::SolvePositiveDefinite(at.hessian, at.gradient);
        if (d) return d;
    }
    return linalg::SolvePositiveDefinite(at.approximate_hessian, at.gradient);
}

double ObjectiveValue(const Matrix& r, const Matrix& inverse, const Vector& x, std::size_t factors,
                      Extraction method) {
    const linalg::Eigen eigen = method == Extraction::kMaximumLikelihood
                                    ? LikelihoodEigen(inverse, x)
                                    : LeastSquaresEigen(r, x);
    const double value = Value(eigen, factors, method);
    return std::isfinite(value) ? value : std::numeric_limits<double>::infinity();
}

double LargestMagnitude(const Vector& v) noexcept {
    double largest = 0;
    for (const double value : v) largest = std::max(largest, std::fabs(value));
    return largest;
}

bool AllLarge(const Vector& v) noexcept {
    return std::all_of(v.begin(), v.end(),
                       [](double value) { return std::fabs(value) > kLargeStep; });
}

// x - d で目的関数が減るまで d を半分にする。減らせれば x を進めて true。
bool Descend(const Matrix& r, const Matrix& inverse, Vector& x, Vector d, double current,
             std::size_t factors, Extraction method) {
    for (std::size_t halving = 0; halving <= kMaxHalvings; ++halving) {
        Vector next = x;
        for (std::size_t i = 0; i < x.size(); ++i) next[i] -= d[i];
        if (ObjectiveValue(r, inverse, next, factors, method) < current) {
            x = std::move(next);
            return true;
        }
        for (double& value : d) value /= 2;
    }
    return false;
}

Vector StartingPoint(const Matrix& inverse, std::size_t factors, Extraction method) {
    const std::size_t size = inverse.Rows();
    const double shrink = 1 - static_cast<double>(factors) / (2 * static_cast<double>(size));
    Vector x(size);
    for (std::size_t i = 0; i < size; ++i) {
        const double unique = shrink / inverse(i, i);
        x[i] = method == Extraction::kMaximumLikelihood ? std::log(unique) : std::sqrt(unique);
    }
    return x;
}

Convergence Minimize(const Matrix& r, const Matrix& inverse, Vector& x, std::size_t factors,
                     Extraction method, std::size_t max_iterations) {
    bool approximate = true;
    for (std::size_t iteration = 0; iteration < max_iterations; ++iteration) {
        const Objective at = EvaluateObjective(r, inverse, x, factors, method);
        const auto d = Step(at, approximate);
        if (!d) return Convergence::kNoDecrease;
        const bool small = LargestMagnitude(*d) < kExtractionCriterion;
        const bool moved = Descend(r, inverse, x, *d, at.value, factors, method);
        // 更新量が基準より小さければ、丸め誤差で目的関数が減らなくても収束している。
        if (small) return Convergence::kConverged;
        if (!moved) return Convergence::kNoDecrease;
        approximate = AllLarge(*d);
    }
    return Convergence::kIterationLimit;
}

// 最尤法の負荷量 ψ Ω_m (Γ_m⁻¹ - I)^(1/2)
Solution LikelihoodLoadings(const Matrix& inverse, const Vector& x, std::size_t factors) {
    const linalg::Eigen eigen = LikelihoodEigen(inverse, x);
    Solution solution{Matrix(x.size(), factors), Convergence::kConverged};
    for (std::size_t j = 0; j < factors; ++j) {
        const double scale = 1 / eigen.values[j] - 1;
        if (!(scale > 0)) {
            solution.empty_factor = true;
            continue;
        }
        for (std::size_t i = 0; i < x.size(); ++i) {
            solution.loadings(i, j) = std::exp(x[i] / 2) * eigen.vectors(i, j) * std::sqrt(scale);
        }
    }
    return solution;
}

// 最小二乗法の負荷量 Ω_m Γ_m^(1/2)
Solution LeastSquaresLoadings(const Matrix& r, const Vector& x, std::size_t factors) {
    const linalg::Eigen eigen = LeastSquaresEigen(r, x);
    Solution solution{Matrix(x.size(), factors), Convergence::kConverged};
    for (std::size_t j = 0; j < factors; ++j) {
        if (!(eigen.values[j] > 0)) {
            solution.empty_factor = true;
            continue;
        }
        for (std::size_t i = 0; i < x.size(); ++i) {
            solution.loadings(i, j) = eigen.vectors(i, j) * std::sqrt(eigen.values[j]);
        }
    }
    return solution;
}

Solution Newton(const Matrix& r, std::size_t factors, Extraction method,
                std::size_t max_iterations) {
    const Matrix inverse = InverseOf(r);
    Vector x = StartingPoint(inverse, factors, method);
    const Convergence convergence = Minimize(r, inverse, x, factors, method, max_iterations);
    Solution solution = method == Extraction::kMaximumLikelihood
                            ? LikelihoodLoadings(inverse, x, factors)
                            : LeastSquaresLoadings(r, x, factors);
    solution.convergence = convergence;
    return solution;
}

}  // namespace

Objective EvaluateObjective(const Matrix& r, const Matrix& inverse, const std::vector<double>& x,
                            std::size_t factors, Extraction method) {
    switch (method) {
        case Extraction::kMaximumLikelihood:
            return LikelihoodObjective(inverse, x, factors);
        case Extraction::kUnweightedLeastSquares:
            return LeastSquaresObjective(r, x, factors);
        case Extraction::kPrincipalAxis:
            break;
    }
    throw std::invalid_argument("主因子法には目的関数がありません");
}

Extracted Extract(const Matrix& r, std::size_t factors, Extraction method,
                  std::size_t max_iterations) {
    if (r.Rows() != r.Cols() || factors < 1 || factors >= r.Rows()) {
        throw std::invalid_argument("因子数は 1 以上、変数の数未満にしてください");
    }
    Solution solution = method == Extraction::kPrincipalAxis
                            ? PrincipalAxis(r, factors, max_iterations)
                            : Newton(r, factors, method, max_iterations);
    ReflectNegativeColumns(solution.loadings);
    Vector communalities = RowSquares(solution.loadings);
    return {std::move(solution.loadings), std::move(communalities), solution.convergence,
            solution.empty_factor};
}

}  // namespace sai::factor
