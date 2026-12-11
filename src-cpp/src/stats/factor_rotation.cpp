#include "sai/stats/factor_rotation.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <vector>

namespace sai::factor {
namespace {

using linalg::Matrix;

// 回転角の正弦がこれ以下の組は回転しない
constexpr double kNegligibleSine = 1e-15;

// Σ_j ( n Σ_p λ_pj⁴ - (Σ_p λ_pj²)² )
double Criterion(const Matrix& a) noexcept {
    const double n = static_cast<double>(a.Rows());
    double total = 0;
    for (std::size_t j = 0; j < a.Cols(); ++j) {
        double squares = 0;
        double fourths = 0;
        for (std::size_t p = 0; p < a.Rows(); ++p) {
            const double square = a(p, j) * a(p, j);
            squares += square;
            fourths += square * square;
        }
        total += n * fourths - squares * squares;
    }
    return total;
}

// 列 j, k の組を、基準値が最大になる角度だけ回転する。
void RotatePair(Matrix& a, std::size_t j, std::size_t k) noexcept {
    double sum_u = 0;
    double sum_v = 0;
    double c = 0;
    double d = 0;
    for (std::size_t p = 0; p < a.Rows(); ++p) {
        const double u = a(p, j) * a(p, j) - a(p, k) * a(p, k);
        const double v = 2 * a(p, j) * a(p, k);
        sum_u += u;
        sum_v += v;
        c += u * u - v * v;
        d += 2 * u * v;
    }
    const double n = static_cast<double>(a.Rows());
    const double y = d - 2 * sum_u * sum_v / n;
    const double x = c - (sum_u * sum_u - sum_v * sum_v) / n;
    const double angle = std::atan2(y, x) / 4;
    const double sine = std::sin(angle);
    if (!(std::fabs(sine) > kNegligibleSine)) return;
    const double cosine = std::cos(angle);
    for (std::size_t p = 0; p < a.Rows(); ++p) {
        const double left = a(p, j);
        const double right = a(p, k);
        a(p, j) = cosine * left + sine * right;
        a(p, k) = -sine * left + cosine * right;
    }
}

double ColumnSquares(const Matrix& a, std::size_t j) noexcept {
    double sum = 0;
    for (std::size_t i = 0; i < a.Rows(); ++i) sum += a(i, j) * a(i, j);
    return sum;
}

// 列の和が負の因子を反転し、負荷量平方和の大きい順に並べる。
Matrix Arrange(const Matrix& a) {
    std::vector<std::size_t> order(a.Cols());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(), [&a](std::size_t i, std::size_t j) {
        return ColumnSquares(a, i) > ColumnSquares(a, j);
    });
    Matrix result(a.Rows(), a.Cols());
    for (std::size_t j = 0; j < a.Cols(); ++j) {
        double sum = 0;
        for (std::size_t i = 0; i < a.Rows(); ++i) sum += a(i, order[j]);
        const double sign = sum < 0 ? -1 : 1;
        for (std::size_t i = 0; i < a.Rows(); ++i) result(i, j) = sign * a(i, order[j]);
    }
    return result;
}

// 行の長さ (共通性の平方根)。負荷量がすべて 0 の行は 1 にして、割り算を避ける。
std::vector<double> RowLengths(const Matrix& a) {
    std::vector<double> lengths(a.Rows());
    for (std::size_t i = 0; i < a.Rows(); ++i) {
        double sum = 0;
        for (std::size_t j = 0; j < a.Cols(); ++j) sum += a(i, j) * a(i, j);
        lengths[i] = sum > 0 ? std::sqrt(sum) : 1;
    }
    return lengths;
}

// p_ij = |λ_ij / √h_i|^(k+1) √h_i / λ_ij。λ_ij = 0 では 0 になる形に変形して計算する。
Matrix Target(const Matrix& a) {
    const std::vector<double> lengths = RowLengths(a);
    Matrix target(a.Rows(), a.Cols());
    for (std::size_t i = 0; i < a.Rows(); ++i) {
        for (std::size_t j = 0; j < a.Cols(); ++j) {
            const double magnitude = std::pow(std::fabs(a(i, j)) / lengths[i], kPromaxPower);
            target(i, j) = std::copysign(magnitude, a(i, j));
        }
    }
    return target;
}

Matrix InverseOf(const Matrix& a) {
    auto inverse = linalg::InversePositiveDefinite(a);
    if (!inverse) {
        throw std::domain_error("斜交回転の行列が特異になりました");
    }
    return *inverse;
}

}  // namespace

Varimax RotateVarimax(const Matrix& loadings) {
    if (loadings.Cols() < 2) throw std::invalid_argument("回転には 2 つ以上の因子が必要です");
    const std::vector<double> lengths = RowLengths(loadings);
    Matrix a = loadings;
    for (std::size_t i = 0; i < a.Rows(); ++i) {
        for (std::size_t j = 0; j < a.Cols(); ++j) a(i, j) /= lengths[i];
    }

    bool converged = false;
    double previous = Criterion(a);
    for (std::size_t iteration = 0; iteration < kMaxRotationIterations && !converged; ++iteration) {
        for (std::size_t j = 0; j < a.Cols(); ++j) {
            for (std::size_t k = j + 1; k < a.Cols(); ++k) RotatePair(a, j, k);
        }
        const double current = Criterion(a);
        converged = std::fabs(current - previous) <= kRotationCriterion;
        previous = current;
    }

    for (std::size_t i = 0; i < a.Rows(); ++i) {
        for (std::size_t j = 0; j < a.Cols(); ++j) a(i, j) *= lengths[i];
    }
    return {Arrange(a), converged};
}

Promax RotatePromax(const Matrix& loadings) {
    const Varimax varimax = RotateVarimax(loadings);
    const Matrix& a = varimax.loadings;
    const Matrix transposed = linalg::Transpose(a);
    // L = (A'A)⁻¹ A' P
    const Matrix l = linalg::Multiply(InverseOf(linalg::Multiply(transposed, a)),
                                      linalg::Multiply(transposed, Target(a)));

    // Q = L の各列を長さ 1 にしたもの
    Matrix q = l;
    for (std::size_t j = 0; j < q.Cols(); ++j) {
        const double length = std::sqrt(ColumnSquares(l, j));
        if (!(length > 0)) throw std::domain_error("斜交回転の行列が特異になりました");
        for (std::size_t i = 0; i < q.Rows(); ++i) q(i, j) /= length;
    }
    // M = (Q'Q)⁻¹、C = diag(M)^(-1/2)。パターン行列は A Q C⁻¹、因子間相関は C M C。
    const Matrix m = InverseOf(linalg::Multiply(linalg::Transpose(q), q));
    Matrix pattern = linalg::Multiply(a, q);
    Matrix correlations = m;
    for (std::size_t j = 0; j < m.Cols(); ++j) {
        const double scale = std::sqrt(m(j, j));
        for (std::size_t i = 0; i < pattern.Rows(); ++i) pattern(i, j) *= scale;
        for (std::size_t i = 0; i < m.Rows(); ++i) correlations(i, j) /= scale * std::sqrt(m(i, i));
    }
    Matrix structure = linalg::Multiply(pattern, correlations);
    return {std::move(pattern), std::move(structure), std::move(correlations), varimax.converged};
}

}  // namespace sai::factor
