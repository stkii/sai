#include "sai/stats/descriptive.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <vector>

namespace sai::descriptive {
namespace {

constexpr double kMissing = std::numeric_limits<double>::quiet_NaN();

double SortedMedian(const std::vector<double>& sorted) {
    const std::size_t half = sorted.size() / 2;
    return sorted.size() % 2 == 1 ? sorted[half] : std::midpoint(sorted[half - 1], sorted[half]);
}

}  // namespace

Moments ProvisionalMoments(std::span<const double> values) {
    Moments m;
    for (const double x : values) {
        ++m.n;
        const double j = static_cast<double>(m.n);
        const double v = (x - m.mean) / j;
        const double v2 = v * v;

        m.m4 += -4 * v * m.m3 + 6 * v2 * m.m2 + j * (j - 1) * (j * j - 3 * j + 3) * v2 * v2;
        m.m3 += -3 * v * m.m2 + j * (j - 1) * (j - 2) * v2 * v;
        m.m2 += j * (j - 1) * v2;
        m.mean += v;

    }

    return m;
}

Descriptives Describe(std::span<const double> values) {
    Descriptives result{values.size(), kMissing, kMissing, kMissing, kMissing,
                        kMissing,      kMissing, kMissing, kMissing};
    if (values.empty()) return result;

    std::vector<double> sorted(values.begin(), values.end());
    std::sort(sorted.begin(), sorted.end());
    result.min = sorted.front();
    result.max = sorted.back();
    result.median = SortedMedian(sorted);

    if (!std::isfinite(result.min) || !std::isfinite(result.max)) {
        result.mean = std::accumulate(values.begin(), values.end(), 0.0) /
                      static_cast<double>(values.size());
        return result;
    }

    const Moments m = ProvisionalMoments(values);
    const double n = static_cast<double>(m.n);
    result.mean = m.mean;
    if (m.n < 2) return result;
    result.variance = m.m2 / (n - 1);
    result.sd = std::sqrt(result.variance);
    if (result.variance < kShapeVarianceFloor) return result;

    const double s = result.sd;
    if (m.n > 2) result.skewness = n * m.m3 / ((n - 1) * (n - 2) * s * s * s);
    if (m.n > 3) {
        result.kurtosis = (n * (n + 1) * m.m4 - 3 * m.m2 * m.m2 * (n - 1)) /
                          ((n - 1) * (n - 2) * (n - 3) * result.variance * result.variance);
    }
    return result;
}

}  // namespace sai::descriptive
