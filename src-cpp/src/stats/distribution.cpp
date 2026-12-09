#include "sai/stats/distribution.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace sai::distribution {
namespace {

constexpr double kMissing = std::numeric_limits<double>::quiet_NaN();

// 不完全ベータ関数の連分数展開を打ち切る条件
constexpr double kBetaTolerance = 1e-15;
constexpr std::int32_t kBetaMaxIterations = 10000;
// 分母が 0 になると以降の項が壊れるため、置き換える極小の値
constexpr double kTiny = 1e-300;

double AwayFromZero(double value) noexcept { return std::fabs(value) < kTiny ? kTiny : value; }

// 不完全ベータ関数の連分数展開 (modified Lentz 法)
double BetaContinuedFraction(double a, double b, double x) {
    double c = 1;
    double d = 1 / AwayFromZero(1 - (a + b) * x / (a + 1));
    double result = d;
    for (std::int32_t i = 1; i <= kBetaMaxIterations; ++i) {
        const double m = i;
        const double even = m * (b - m) * x / ((a + 2 * m - 1) * (a + 2 * m));
        d = 1 / AwayFromZero(1 + even * d);
        c = AwayFromZero(1 + even / c);
        result *= d * c;

        const double odd = -(a + m) * (a + b + m) * x / ((a + 2 * m) * (a + 2 * m + 1));
        d = 1 / AwayFromZero(1 + odd * d);
        c = AwayFromZero(1 + odd / c);
        const double step = d * c;
        result *= step;
        if (std::fabs(step - 1) < kBetaTolerance) return result;
    }
    throw std::runtime_error("有意確率の計算が収束しませんでした");
}

// 正則化不完全ガンマ関数 P(a, z) の級数展開。z < a + 1 のときに速く収束する。
double GammaSeries(double a, double z) {
    double term = 1 / a;
    double sum = term;
    double denominator = a;
    for (std::int32_t i = 0; i < kBetaMaxIterations; ++i) {
        denominator += 1;
        term *= z / denominator;
        sum += term;
        if (std::fabs(term) < std::fabs(sum) * kBetaTolerance) return sum;
    }
    throw std::runtime_error("有意確率の計算が収束しませんでした");
}

// 上側の正則化不完全ガンマ関数 Q(a, z) の連分数展開 (modified Lentz 法)。z >= a + 1 用。
double GammaContinuedFraction(double a, double z) {
    double b = z + 1 - a;
    double c = 1 / kTiny;
    double d = 1 / AwayFromZero(b);
    double result = d;
    for (std::int32_t i = 1; i <= kBetaMaxIterations; ++i) {
        const double m = i;
        const double numerator = -m * (m - a);
        b += 2;
        d = 1 / AwayFromZero(numerator * d + b);
        c = AwayFromZero(b + numerator / c);
        const double step = d * c;
        result *= step;
        if (std::fabs(step - 1) < kBetaTolerance) return result;
    }
    throw std::runtime_error("有意確率の計算が収束しませんでした");
}

}  // namespace

double RegularizedBeta(double a, double b, double x, double y) {
    if (x <= 0) return 0;
    if (y <= 0) return 1;
    const double log_x = x < 0.5 ? std::log(x) : std::log1p(-y);
    const double log_y = y < 0.5 ? std::log(y) : std::log1p(-x);
    const double front = std::exp(std::lgamma(a + b) - std::lgamma(a) - std::lgamma(b) +
                                  a * log_x + b * log_y);
    // 連分数が速く収束する側を使う。
    if (x < (a + 1) / (a + b + 2)) return front * BetaContinuedFraction(a, b, x) / a;
    return 1 - front * BetaContinuedFraction(b, a, y) / b;
}

double TwoSidedT(double t, double df) {
    if (std::isnan(t)) return kMissing;
    const double square = t * t;
    if (std::isinf(square)) return 0;
    const double total = df + square;
    return RegularizedBeta(df / 2, 0.5, df / total, square / total);
}

double UpperF(double f, double df1, double df2) {
    if (std::isnan(f)) return kMissing;
    if (f <= 0) return 1;
    const double scaled = df1 * f;
    if (std::isinf(scaled)) return 0;
    const double total = df2 + scaled;
    return RegularizedBeta(df2 / 2, df1 / 2, df2 / total, scaled / total);
}

double UpperChiSquare(double x, double df) {
    if (std::isnan(x)) return kMissing;
    if (x <= 0) return 1;
    const double a = df / 2;
    const double z = x / 2;
    if (std::isinf(z)) return 0;
    const double front = std::exp(a * std::log(z) - z - std::lgamma(a));
    if (z < a + 1) return 1 - front * GammaSeries(a, z);
    return front * GammaContinuedFraction(a, z);
}

}  // namespace sai::distribution
