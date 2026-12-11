#include <cmath>
#include <initializer_list>
#include <stdexcept>
#include <vector>

#include "check.hpp"
#include "sai/stats/distance.hpp"

using sai::distance::Measure;
using sai::distance::Proximity;
using sai::distance::Standardization;
using sai::distance::Standardize;

namespace {

constexpr double kTolerance = 1e-14;

void MatchesDefinitions() {
    const std::vector<double> x = {1, 2, 3};
    const std::vector<double> y = {4, 0, 3};
    CHECK_CLOSE(Proximity(x, y, Measure::kEuclid), std::sqrt(13.0), kTolerance);
    CHECK_CLOSE(Proximity(x, y, Measure::kSquaredEuclid), 13, kTolerance);
    CHECK_CLOSE(Proximity(x, y, Measure::kChebychev), 3, kTolerance);
    CHECK_CLOSE(Proximity(x, y, Measure::kBlock), 5, kTolerance);
    CHECK_CLOSE(Proximity(x, y, Measure::kMinkowski, 3), std::cbrt(35.0), kTolerance);
    CHECK_CLOSE(Proximity(x, y, Measure::kCosine), 13 / (std::sqrt(14.0) * 5), kTolerance);
    CHECK_CLOSE(Proximity(x, y, Measure::kCorrelation), -1 / std::sqrt(2.0 * 26 / 3), kTolerance);
}

void UndefinedSimilaritiesAreMissing() {
    const std::vector<double> zero = {0, 0};
    const std::vector<double> flat = {0.1, 0.1};
    const std::vector<double> other = {1, 2};
    CHECK(std::isnan(Proximity(zero, other, Measure::kCosine)));
    CHECK(std::isnan(Proximity(flat, other, Measure::kCorrelation)));
}

void RejectsDifferentLengths() {
    bool thrown = false;
    try {
        Proximity(std::vector<double>{1}, std::vector<double>{1, 2}, Measure::kEuclid);
    } catch (const std::invalid_argument&) {
        thrown = true;
    }
    CHECK(thrown);
}

void CheckStandardized(std::vector<double> values, Standardization method, bool alternative,
                       std::initializer_list<double> expected) {
    CHECK_EQ(Standardize(values, method), alternative);
    CHECK_EQ(values, std::vector<double>(expected));
}

void StandardizesSeries() {
    CheckStandardized({1, 2, 3}, Standardization::kNone, false, {1, 2, 3});
    CheckStandardized({1, 2, 3}, Standardization::kZ, false, {-1, 0, 1});
    CheckStandardized({2, 4, 6}, Standardization::kRange, false, {0.5, 1, 1.5});
    CheckStandardized({2, 4, 6}, Standardization::kRescale, false, {0, 0.5, 1});
    CheckStandardized({2, 4, 8}, Standardization::kMax, false, {0.25, 0.5, 1});
    CheckStandardized({1, 2, 3}, Standardization::kMean, false, {0.5, 1, 1.5});
    CheckStandardized({2, 4, 6}, Standardization::kSd, false, {1, 2, 3});
}

// 通常の式が定義できない系列の代替式
void UsesAlternativesForDegenerateSeries() {
    // 0.1 の和は丸めが残るが、値がすべて同じ系列として扱う。
    const std::initializer_list<double> flat = {0.1, 0.1, 0.1, 0.1, 0.1, 0.1, 0.1};
    CheckStandardized(flat, Standardization::kZ, true, {0, 0, 0, 0, 0, 0, 0});
    CheckStandardized(flat, Standardization::kSd, true, flat);
    CheckStandardized(flat, Standardization::kRange, true, flat);
    CheckStandardized(flat, Standardization::kRescale, true,
                      {0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5});
    CheckStandardized({-4, -2, 0}, Standardization::kMax, true, {0, 0.5, 1});
    CheckStandardized({0, 0}, Standardization::kMax, true, {0, 0});
    CheckStandardized({-1, 0, 1}, Standardization::kMean, true, {0, 1, 2});
}

}  // namespace

int main() {
    MatchesDefinitions();
    UndefinedSimilaritiesAreMissing();
    RejectsDifferentLengths();
    StandardizesSeries();
    UsesAlternativesForDegenerateSeries();
    return sai::test::Finish();
}
