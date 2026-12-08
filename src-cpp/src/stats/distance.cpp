#include "sai/stats/distance.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <numeric>
#include <stdexcept>

#include "sai/stats/correlation.hpp"

namespace sai::distance {
namespace {

// RESCALE で範囲が 0 の系列に与える値
constexpr double kRescaledConstant = 0.5;

// 平均の丸め誤差を、偏差の平均で 1 回補正する。
double Mean(std::span<const double> values) noexcept {
    const double n = static_cast<double>(values.size());
    const double mean = std::accumulate(values.begin(), values.end(), 0.0) / n;
    double residual = 0;
    for (const double value : values) residual += value - mean;
    return mean + residual / n;
}

// 不偏分散の平方根
double StandardDeviation(std::span<const double> values) noexcept {
    // 値がすべて同じでも、平均の丸めで偏差平方和が 0 にならないことがある。
    if (std::adjacent_find(values.begin(), values.end(), std::not_equal_to<>()) == values.end()) {
        return 0;
    }
    const double mean = Mean(values);
    double squares = 0;
    for (const double value : values) squares += (value - mean) * (value - mean);
    return std::sqrt(squares / static_cast<double>(values.size() - 1));
}

template <class Map>
void Apply(std::span<double> values, Map map) noexcept {
    for (double& value : values) value = map(value);
}

// 以下の標準化は、代替式を使ったときに true を返す。

bool ToZScores(std::span<double> values) noexcept {
    const double sd = StandardDeviation(values);
    if (sd == 0) {
        Apply(values, [](double) { return 0.0; });
        return true;
    }
    const double mean = Mean(values);
    Apply(values, [=](double x) { return (x - mean) / sd; });
    return false;
}

bool DivideByRange(std::span<double> values) noexcept {
    const auto [min, max] = std::minmax_element(values.begin(), values.end());
    const double range = *max - *min;
    if (range == 0) return true;
    Apply(values, [=](double x) { return x / range; });
    return false;
}

bool Rescale(std::span<double> values) noexcept {
    const auto [min_found, max_found] = std::minmax_element(values.begin(), values.end());
    const double min = *min_found;
    const double range = *max_found - min;
    if (range == 0) {
        Apply(values, [](double) { return kRescaledConstant; });
        return true;
    }
    Apply(values, [=](double x) { return (x - min) / range; });
    return false;
}

bool DivideByMax(std::span<double> values) noexcept {
    const auto [min_found, max_found] = std::minmax_element(values.begin(), values.end());
    const double min = *min_found;
    const double max = *max_found;
    if (max != 0) {
        Apply(values, [=](double x) { return x / max; });
        return false;
    }
    if (min != 0) Apply(values, [=](double x) { return x / std::fabs(min) + 1; });
    return true;
}

bool DivideByMean(std::span<double> values) noexcept {
    const double mean = Mean(values);
    if (mean == 0) {
        Apply(values, [](double x) { return x + 1; });
        return true;
    }
    Apply(values, [=](double x) { return x / mean; });
    return false;
}

bool DivideByStandardDeviation(std::span<double> values) noexcept {
    const double sd = StandardDeviation(values);
    if (sd == 0) return true;
    Apply(values, [=](double x) { return x / sd; });
    return false;
}

double Cosine(std::span<const double> x, std::span<const double> y) noexcept {
    double xy = 0;
    double xx = 0;
    double yy = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        xy += x[i] * y[i];
        xx += x[i] * x[i];
        yy += y[i] * y[i];
    }
    if (xx == 0 || yy == 0) return std::numeric_limits<double>::quiet_NaN();
    return xy / (std::sqrt(xx) * std::sqrt(yy));
}

// 差の絶対値 |x_i - y_i| を順に畳み込む。
template <class Fold>
double FoldDifferences(std::span<const double> x, std::span<const double> y, Fold fold) noexcept {
    double total = 0;
    for (std::size_t i = 0; i < x.size(); ++i) total = fold(total, std::fabs(x[i] - y[i]));
    return total;
}

double SumOfSquares(std::span<const double> x, std::span<const double> y) noexcept {
    return FoldDifferences(x, y, [](double total, double d) { return total + d * d; });
}

double Minkowski(std::span<const double> x, std::span<const double> y, double order) noexcept {
    const double total = FoldDifferences(
        x, y, [order](double sum, double d) { return sum + std::pow(d, order); });
    return std::pow(total, 1 / order);
}

}  // namespace

bool IsSimilarity(Measure measure) noexcept {
    return measure == Measure::kCorrelation || measure == Measure::kCosine;
}

bool Standardize(std::span<double> values, Standardization method) noexcept {
    switch (method) {
        case Standardization::kNone:
            return false;
        case Standardization::kZ:
            return ToZScores(values);
        case Standardization::kRange:
            return DivideByRange(values);
        case Standardization::kRescale:
            return Rescale(values);
        case Standardization::kMax:
            return DivideByMax(values);
        case Standardization::kMean:
            return DivideByMean(values);
        case Standardization::kSd:
            return DivideByStandardDeviation(values);
    }
    return false;
}

double Proximity(std::span<const double> x, std::span<const double> y, Measure measure,
                 double minkowski_p) {
    if (x.size() != y.size()) throw std::invalid_argument("2 系列の長さが一致しません");

    switch (measure) {
        case Measure::kEuclid:
            return std::sqrt(SumOfSquares(x, y));
        case Measure::kSquaredEuclid:
            return SumOfSquares(x, y);
        case Measure::kChebychev:
            return FoldDifferences(x, y, [](double max, double d) { return std::max(max, d); });
        case Measure::kBlock:
            return FoldDifferences(x, y, [](double total, double d) { return total + d; });
        case Measure::kMinkowski:
            return Minkowski(x, y, minkowski_p);
        case Measure::kCorrelation:
            return correlation::Correlate(x, y, correlation::Method::kPearson).r;
        case Measure::kCosine:
            return Cosine(x, y);
    }
    throw std::invalid_argument("未対応の測度です");
}

}  // namespace sai::distance
