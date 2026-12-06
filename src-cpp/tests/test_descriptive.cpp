#include <cmath>
#include <limits>
#include <random>
#include <vector>

#include "check.hpp"
#include "sai/stats/descriptive.hpp"

using sai::descriptive::Describe;

namespace {

// 有理数演算で求めた値との一致
void MatchesExactValues() {
    const std::vector<double> x = {2, 4, 4, 5, 7, 11, 13, 20.5};
    const auto m = sai::descriptive::ProvisionalMoments(x);
    CHECK_CLOSE(m.m2, 267.46875, 1e-14);
    CHECK_CLOSE(m.m3, 1482.12890625, 1e-14);
    CHECK_CLOSE(m.m4, 25000.605102539062, 1e-14);

    const auto d = Describe(x);
    CHECK_CLOSE(d.mean, 8.3125, 1e-15);
    CHECK_CLOSE(d.variance, 38.209821428571431, 1e-14);
    CHECK_CLOSE(d.sd, 6.1814093399945156, 1e-14);
    CHECK_CLOSE(d.skewness, 1.1952648883433303, 1e-13);
    CHECK_CLOSE(d.kurtosis, 0.97102197415133817, 1e-13);
    CHECK(d.min == 2);
    CHECK(d.max == 20.5);
    CHECK(d.median == 6);
}

// 逐次計算と定義式の一致
void RecursionMatchesDefinition() {
    std::mt19937 random(20261204);
    std::normal_distribution<double> normal(5, 3);
    for (int size = 1; size <= 200; ++size) {
        std::vector<double> x(static_cast<std::size_t>(size));
        for (double& v : x) v = normal(random);
        double mean = 0;
        for (const double v : x) mean += v / size;
        double direct[3] = {};
        double scale[3] = {};
        for (const double v : x) {
            for (int r = 0; r < 3; ++r) {
                direct[r] += std::pow(v - mean, r + 2);
                scale[r] += std::pow(std::fabs(v - mean), r + 2);
            }
        }
        const auto m = sai::descriptive::ProvisionalMoments(x);
        const double recursive[3] = {m.m2, m.m3, m.m4};
        for (int r = 0; r < 3; ++r) {
            CHECK(std::fabs(recursive[r] - direct[r]) <= 1e-12 * (scale[r] + 1));
        }
    }
}

void SmallSamplesAndThresholds() {
    const auto empty = Describe(std::vector<double>{});
    CHECK(empty.n == 0);
    CHECK(std::isnan(empty.mean) && std::isnan(empty.min) && std::isnan(empty.median));

    const auto one = Describe(std::vector<double>{5});
    CHECK(one.mean == 5 && one.median == 5);
    CHECK(std::isnan(one.sd));

    const auto two = Describe(std::vector<double>{1, 2});
    CHECK(!std::isnan(two.sd) && std::isnan(two.skewness) && std::isnan(two.kurtosis));

    const auto three = Describe(std::vector<double>{1, 2, 4});
    CHECK(!std::isnan(three.skewness) && std::isnan(three.kurtosis));

    const auto constant = Describe(std::vector<double>(7, 0.1));
    CHECK(constant.mean == 0.1 && constant.sd == 0);
    CHECK(std::isnan(constant.skewness) && std::isnan(constant.kurtosis));

    const auto below = Describe(std::vector<double>{0, 1e-11, 2e-11, 5e-11, 9e-11});
    CHECK(below.variance > 0 && below.variance < sai::descriptive::kShapeVarianceFloor);
    CHECK(std::isnan(below.skewness) && std::isnan(below.kurtosis));

    const auto above = Describe(std::vector<double>{0, 1e-9, 2e-9, 5e-9, 9e-9});
    CHECK(!std::isnan(above.skewness) && !std::isnan(above.kurtosis));
}

void InfiniteValues() {
    const double inf = std::numeric_limits<double>::infinity();
    const auto d = Describe(std::vector<double>{1, 2, inf, 4});
    CHECK(d.mean == inf && d.max == inf && d.min == 1 && d.median == 3);
    CHECK(std::isnan(d.sd) && std::isnan(d.skewness) && std::isnan(d.kurtosis));
    CHECK(std::isnan(Describe(std::vector<double>{-inf, inf}).mean));
}

}  // namespace

int main() {
    MatchesExactValues();
    RecursionMatchesDefinition();
    SmallSamplesAndThresholds();
    InfiniteValues();
    return sai::test::Finish();
}
