#include "sai/stats/matrix.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace sai::linalg {
namespace {

constexpr std::size_t kMaxSweeps = 100;
// 非対角成分の二乗和が、行列全体の二乗和のこの割合以下になれば対角化できたとみなす
constexpr double kOffDiagonalRatio = 1e-30;
constexpr double kSingularRatio = 1e-12;

double OffDiagonalSquares(const Matrix& a) noexcept {
    double sum = 0;
    for (std::size_t i = 0; i < a.Rows(); ++i) {
        for (std::size_t j = 0; j < a.Cols(); ++j) {
            if (i != j) sum += a(i, j) * a(i, j);
        }
    }
    return sum;
}

double Squares(const Matrix& a) noexcept {
    double sum = OffDiagonalSquares(a);
    for (std::size_t i = 0; i < a.Rows(); ++i) sum += a(i, i) * a(i, i);
    return sum;
}

// 列 p, q に回転 (c, s) を右から掛ける。
void RotateColumns(Matrix& a, std::size_t p, std::size_t q, double c, double s) noexcept {
    for (std::size_t i = 0; i < a.Rows(); ++i) {
        const double left = a(i, p);
        const double right = a(i, q);
        a(i, p) = c * left - s * right;
        a(i, q) = s * left + c * right;
    }
}

void RotateRows(Matrix& a, std::size_t p, std::size_t q, double c, double s) noexcept {
    for (std::size_t j = 0; j < a.Cols(); ++j) {
        const double upper = a(p, j);
        const double lower = a(q, j);
        a(p, j) = c * upper - s * lower;
        a(q, j) = s * upper + c * lower;
    }
}

// a(p, q) を 0 にする回転を a の両側に掛け、固有ベクトルに累積する。
void Annihilate(Matrix& a, Matrix& vectors, std::size_t p, std::size_t q) noexcept {
    if (a(p, q) == 0) return;
    const double theta = (a(q, q) - a(p, p)) / (2 * a(p, q));
    // 絶対値の小さい方の根を取ると、回転角が小さくなり収束が安定する。
    const double t = std::copysign(1.0, theta) / (std::fabs(theta) + std::hypot(theta, 1.0));
    const double c = 1 / std::hypot(t, 1.0);
    const double s = t * c;
    RotateColumns(a, p, q, c, s);
    RotateRows(a, p, q, c, s);
    a(p, q) = 0;
    a(q, p) = 0;
    RotateColumns(vectors, p, q, c, s);
}

// a = L L' の下三角行列。正定値でなければ nullopt。
std::optional<Matrix> Cholesky(const Matrix& a) {
    const std::size_t size = a.Rows();
    Matrix lower(size, size);
    for (std::size_t j = 0; j < size; ++j) {
        double diagonal = a(j, j);
        for (std::size_t k = 0; k < j; ++k) diagonal -= lower(j, k) * lower(j, k);
        if (!(diagonal > 0)) return std::nullopt;
        lower(j, j) = std::sqrt(diagonal);
        for (std::size_t i = j + 1; i < size; ++i) {
            double value = a(i, j);
            for (std::size_t k = 0; k < j; ++k) value -= lower(i, k) * lower(j, k);
            lower(i, j) = value / lower(j, j);
        }
    }
    return lower;
}

}  // namespace

Matrix Transpose(const Matrix& a) {
    Matrix result(a.Cols(), a.Rows());
    for (std::size_t i = 0; i < a.Rows(); ++i) {
        for (std::size_t j = 0; j < a.Cols(); ++j) result(j, i) = a(i, j);
    }
    return result;
}

Matrix Multiply(const Matrix& a, const Matrix& b) {
    if (a.Cols() != b.Rows()) throw std::invalid_argument("行列の大きさが合いません");
    Matrix result(a.Rows(), b.Cols());
    for (std::size_t i = 0; i < a.Rows(); ++i) {
        for (std::size_t j = 0; j < b.Cols(); ++j) {
            double sum = 0;
            for (std::size_t k = 0; k < a.Cols(); ++k) sum += a(i, k) * b(k, j);
            result(i, j) = sum;
        }
    }
    return result;
}

Eigen SymmetricEigen(const Matrix& input) {
    const std::size_t size = input.Rows();
    Matrix a = input;
    Matrix vectors(size, size);
    for (std::size_t i = 0; i < size; ++i) vectors(i, i) = 1;

    const double limit = kOffDiagonalRatio * Squares(a);
    for (std::size_t sweep = 0; sweep < kMaxSweeps && OffDiagonalSquares(a) > limit; ++sweep) {
        for (std::size_t p = 0; p < size; ++p) {
            for (std::size_t q = p + 1; q < size; ++q) Annihilate(a, vectors, p, q);
        }
    }

    std::vector<std::size_t> order(size);
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(),
                     [&a](std::size_t i, std::size_t j) { return a(i, i) > a(j, j); });

    Eigen result{std::vector<double>(size), Matrix(size, size)};
    for (std::size_t j = 0; j < size; ++j) {
        result.values[j] = a(order[j], order[j]);
        for (std::size_t i = 0; i < size; ++i) result.vectors(i, j) = vectors(i, order[j]);
    }
    return result;
}

std::optional<std::vector<double>> SolvePositiveDefinite(const Matrix& a,
                                                         const std::vector<double>& b) {
    const auto lower = Cholesky(a);
    if (!lower) return std::nullopt;
    const std::size_t size = b.size();
    std::vector<double> x = b;
    for (std::size_t i = 0; i < size; ++i) {
        for (std::size_t k = 0; k < i; ++k) x[i] -= (*lower)(i, k) * x[k];
        x[i] /= (*lower)(i, i);
    }
    for (std::size_t i = size; i-- > 0;) {
        for (std::size_t k = i + 1; k < size; ++k) x[i] -= (*lower)(k, i) * x[k];
        x[i] /= (*lower)(i, i);
    }
    return x;
}

std::optional<Matrix> InversePositiveDefinite(const Matrix& a) {
    const Eigen eigen = SymmetricEigen(a);
    const std::size_t size = a.Rows();
    if (size == 0 || !(eigen.values.back() > kSingularRatio * eigen.values.front())) {
        return std::nullopt;
    }
    Matrix inverse(size, size);
    for (std::size_t i = 0; i < size; ++i) {
        for (std::size_t j = i; j < size; ++j) {
            double sum = 0;
            for (std::size_t k = 0; k < size; ++k) {
                sum += eigen.vectors(i, k) * eigen.vectors(j, k) / eigen.values[k];
            }
            inverse(i, j) = sum;
            inverse(j, i) = sum;
        }
    }
    return inverse;
}

}  // namespace sai::linalg
