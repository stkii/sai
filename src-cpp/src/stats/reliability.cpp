#include "sai/stats/reliability.hpp"

#include <cmath>
#include <limits>
#include <stdexcept>

namespace sai::reliability {
namespace {

using linalg::Matrix;

constexpr double kUndefined = std::numeric_limits<double>::quiet_NaN();
// 項目の分散から見てこの割合以下の和は、打ち消し合った結果の丸め誤差で、0 とみなす。
constexpr double kZeroRatio = 1e-12;
constexpr std::size_t kMinAlphaItems = 2;
constexpr std::size_t kMinOmegaItems = 3;

double Trace(const Matrix& v) noexcept {
    double sum = 0;
    for (std::size_t i = 0; i < v.Rows(); ++i) sum += v(i, i);
    return sum;
}

// 合計得点の分散。共分散行列の全要素の和。
double ScaleVariance(const Matrix& v) noexcept {
    double sum = 0;
    for (std::size_t i = 0; i < v.Rows(); ++i) {
        for (std::size_t j = 0; j < v.Cols(); ++j) sum += v(i, j);
    }
    return sum;
}

// λ_i = ( Σ_{r<s; r,s≠i} v_ir v_is / Σ_{r<s; r,s≠i} v_rs )^(1/2) の和。
// 項目ごとに全部の組を足し直さないよう、分子は ((Σv_ir)² - Σv_ir²) / 2、
// 分母は全部の組の和から i を含む組を引いて求める。
double SumOfLoadings(const Matrix& v) noexcept {
    const std::size_t size = v.Rows();
    double pairs = 0;
    for (std::size_t r = 0; r < size; ++r) {
        for (std::size_t s = r + 1; s < size; ++s) pairs += v(r, s);
    }
    const double negligible = kZeroRatio * Trace(v);

    double total = 0;
    for (std::size_t i = 0; i < size; ++i) {
        double sum = 0;
        double squares = 0;
        for (std::size_t r = 0; r < size; ++r) {
            if (r == i) continue;
            sum += v(i, r);
            squares += v(i, r) * v(i, r);
        }
        const double denominator = pairs - sum;
        if (!(std::fabs(denominator) > negligible)) return kUndefined;
        const double radicand = (sum * sum - squares) / 2 / denominator;
        if (!(radicand >= 0)) return kUndefined;
        total += std::sqrt(radicand);
    }
    return total;
}

}  // namespace

Matrix Covariance(const std::vector<std::vector<double>>& items) {
    const std::size_t cases = items.empty() ? 0 : items.front().size();
    if (cases < 2) throw std::invalid_argument("共分散には 2 件以上の観測が必要です");
    std::vector<std::vector<double>> deviations = items;
    for (auto& values : deviations) {
        if (values.size() != cases) throw std::invalid_argument("項目の長さが揃っていません");
        double mean = 0;
        for (std::size_t k = 0; k < cases; ++k) {
            mean += (values[k] - mean) / static_cast<double>(k + 1);
        }
        for (double& value : values) value -= mean;
    }

    Matrix v(items.size(), items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        for (std::size_t j = i; j < items.size(); ++j) {
            double sum = 0;
            for (std::size_t k = 0; k < cases; ++k) sum += deviations[i][k] * deviations[j][k];
            v(i, j) = sum / static_cast<double>(cases - 1);
            v(j, i) = v(i, j);
        }
    }
    return v;
}

Matrix Without(const Matrix& v, std::size_t item) {
    if (item >= v.Rows()) throw std::invalid_argument("項目の番号が範囲外です");
    Matrix result(v.Rows() - 1, v.Cols() - 1);
    for (std::size_t i = 0; i < result.Rows(); ++i) {
        for (std::size_t j = 0; j < result.Cols(); ++j) {
            result(i, j) = v(i < item ? i : i + 1, j < item ? j : j + 1);
        }
    }
    return result;
}

double Alpha(const Matrix& v) {
    if (v.Rows() < kMinAlphaItems) return kUndefined;
    const double total = ScaleVariance(v);
    if (!(total > kZeroRatio * Trace(v))) return kUndefined;
    const double k = static_cast<double>(v.Rows());
    return k / (k - 1) * (1 - Trace(v) / total);
}

double Omega(const Matrix& v) {
    if (v.Rows() < kMinOmegaItems) return kUndefined;
    const double total = ScaleVariance(v);
    if (!(total > kZeroRatio * Trace(v))) return kUndefined;
    const double loadings = SumOfLoadings(v);
    return loadings * loadings / total;
}

}  // namespace sai::reliability
