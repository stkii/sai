#include "sai/stats/correlation.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <vector>

namespace sai::correlation {
namespace {

constexpr double kMissing = std::numeric_limits<double>::quiet_NaN();

// 不完全ベータ関数の連分数展開を打ち切る条件
constexpr double kBetaTolerance = 1e-15;
constexpr int kBetaMaxIterations = 10000;

// 不完全ベータ関数の連分数展開 (modified Lentz 法)
double BetaContinuedFraction(double a, double b, double x) {
    // 分母が 0 になると以降の項が壊れるため、極小の値に置き換える。
    constexpr double kTiny = 1e-300;
    const auto away_from_zero = [](double v) { return std::fabs(v) < kTiny ? kTiny : v; };

    double c = 1;
    double d = 1 / away_from_zero(1 - (a + b) * x / (a + 1));
    double result = d;
    for (int i = 1; i <= kBetaMaxIterations; ++i) {
        const double m = i;
        const double even = m * (b - m) * x / ((a + 2 * m - 1) * (a + 2 * m));
        d = 1 / away_from_zero(1 + even * d);
        c = away_from_zero(1 + even / c);
        result *= d * c;

        const double odd = -(a + m) * (a + b + m) * x / ((a + 2 * m) * (a + 2 * m + 1));
        d = 1 / away_from_zero(1 + odd * d);
        c = away_from_zero(1 + odd / c);
        const double step = d * c;
        result *= step;
        if (std::fabs(step - 1) < kBetaTolerance) return result;
    }
    throw std::runtime_error("有意確率の計算が収束しませんでした");
}

// 正則化不完全ベータ関数 I_x(a, b)。y = 1 - x は、x が 1 に近いときの桁落ちを避けるため
// 呼び出し側が別に計算して渡す。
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

bool IsConstant(std::span<const double> values) {
    return std::adjacent_find(values.begin(), values.end(), std::not_equal_to<>()) == values.end();
}

double Mean(std::span<const double> values) {
    return std::accumulate(values.begin(), values.end(), 0.0) / static_cast<double>(values.size());
}

// 積率相関係数。平均を求めてから偏差の積和をとり、平均の丸め誤差を偏差の和で打ち消す
// (corrected two-pass algorithm)。素の和の差で求める式と数学的に同じで、桁落ちが小さい。
double ProductMoment(std::span<const double> x, std::span<const double> y) {
    // 値がすべて同じでも、平均の丸めで偏差平方和が 0 にならないことがある。
    if (x.size() < 2 || IsConstant(x) || IsConstant(y)) return kMissing;

    const double mean_x = Mean(x);
    const double mean_y = Mean(y);
    double sum_x = 0;
    double sum_y = 0;
    double cxx = 0;
    double cyy = 0;
    double cxy = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double dx = x[i] - mean_x;
        const double dy = y[i] - mean_y;
        sum_x += dx;
        sum_y += dy;
        cxx += dx * dx;
        cyy += dy * dy;
        cxy += dx * dy;
    }
    const double n = static_cast<double>(x.size());
    cxx -= sum_x * sum_x / n;
    cyy -= sum_y * sum_y / n;
    cxy -= sum_x * sum_y / n;
    if (!std::isfinite(cxx) || !std::isfinite(cyy) || cxx <= 0 || cyy <= 0) return kMissing;
    // 丸め誤差で ±1 をわずかに超えることがある。
    return std::clamp(cxy / (std::sqrt(cxx) * std::sqrt(cyy)), -1.0, 1.0);
}

// 昇順の順位。同順位には平均順位を与える。
std::vector<double> AverageRanks(std::span<const double> values) {
    std::vector<std::size_t> order(values.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::sort(order.begin(), order.end(),
              [values](std::size_t a, std::size_t b) { return values[a] < values[b]; });

    std::vector<double> ranks(values.size());
    for (std::size_t first = 0; first < order.size();) {
        std::size_t last = first + 1;
        while (last < order.size() && values[order[last]] == values[order[first]]) ++last;
        // 順位 first + 1 から last までの平均
        const double rank = static_cast<double>(first + last + 1) / 2;
        for (; first < last; ++first) ranks[order[first]] = rank;
    }
    return ranks;
}

// 同順位の組の大きさ t から求める 3 つの和
struct Ties {
    // Σ t(t - 1)
    double pairs = 0;
    // Σ t(t - 1)(t - 2)
    double triples = 0;
    // Σ t(t - 1)(2t + 5)
    double variance = 0;
};

Ties CountTies(std::span<const double> values) {
    std::vector<double> sorted(values.begin(), values.end());
    std::sort(sorted.begin(), sorted.end());

    Ties ties;
    for (std::size_t first = 0; first < sorted.size();) {
        std::size_t last = first + 1;
        while (last < sorted.size() && sorted[last] == sorted[first]) ++last;
        const double t = static_cast<double>(last - first);
        ties.pairs += t * (t - 1);
        ties.triples += t * (t - 1) * (t - 2);
        ties.variance += t * (t - 1) * (2 * t + 5);
        first = last;
    }
    return ties;
}

// 差ではなく大小比較で符号を決める。無限大どうしの差は NaN になる。
int Sign(double from, double to) { return (to > from) - (to < from); }

// τ-b と、S の同順位を補正した分散による正規近似の検定 (Kendall, 1955)
Correlation Kendall(std::span<const double> x, std::span<const double> y) {
    Correlation result{x.size(), kMissing, kMissing};
    if (x.size() < 2) return result;

    // 一致する組の数から不一致の組の数を引いた値
    long long s = 0;
    for (std::size_t i = 0; i + 1 < x.size(); ++i) {
        for (std::size_t j = i + 1; j < x.size(); ++j) s += Sign(x[i], x[j]) * Sign(y[i], y[j]);
    }

    const double n = static_cast<double>(x.size());
    const double k = n * n - n;
    const Ties tx = CountTies(x);
    const Ties ty = CountTies(y);
    const double scale = std::sqrt((k - tx.pairs) / 2) * std::sqrt((k - ty.pairs) / 2);
    if (scale <= 0) return result;
    result.r = std::clamp(static_cast<double>(s) / scale, -1.0, 1.0);

    // n = 2 では分散の式の第 2 項が 0 / 0 になる。
    if (x.size() < 3) return result;
    const double variance = (k * (2 * n + 5) - tx.variance - ty.variance) / 18 +
                            tx.triples * ty.triples / (9 * k * (n - 2)) +
                            tx.pairs * ty.pairs / (2 * k);
    const double z = static_cast<double>(s) / std::sqrt(variance);
    result.p = std::erfc(std::fabs(z) / std::sqrt(2.0));
    return result;
}

}  // namespace

double SignificanceOfR(double r, std::size_t n) {
    if (std::isnan(r) || n < 3) return kMissing;
    const double df = static_cast<double>(n - 2);
    // 自由度 df の t 分布の両側確率は I_{df / (df + t²)}(df / 2, 1 / 2) で、
    // t を r で表すと df / (df + t²) = 1 - r² になる。
    return RegularizedBeta(df / 2, 0.5, (1 - r) * (1 + r), r * r);
}

Correlation Correlate(std::span<const double> x, std::span<const double> y, Method method) {
    if (x.size() != y.size()) throw std::invalid_argument("2 変数の長さが一致しません");

    std::vector<double> observed_x;
    std::vector<double> observed_y;
    observed_x.reserve(x.size());
    observed_y.reserve(y.size());
    for (std::size_t i = 0; i < x.size(); ++i) {
        if (std::isnan(x[i]) || std::isnan(y[i])) continue;
        observed_x.push_back(x[i]);
        observed_y.push_back(y[i]);
    }

    if (method == Method::kKendall) return Kendall(observed_x, observed_y);

    if (method == Method::kSpearman) {
        observed_x = AverageRanks(observed_x);
        observed_y = AverageRanks(observed_y);
    }
    const std::size_t n = observed_x.size();
    const double r = ProductMoment(observed_x, observed_y);
    return {n, r, SignificanceOfR(r, n)};
}

}  // namespace sai::correlation
