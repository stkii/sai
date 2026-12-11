#include <cmath>
#include <vector>

#include "check.hpp"
#include "sai/stats/matrix.hpp"
#include "sai/stats/reliability.hpp"

using sai::linalg::Matrix;

namespace {

constexpr double kTolerance = 1e-12;

// 1 因子モデルがちょうど成り立つ共分散行列。非対角は λ_i λ_j、対角は λ_i² + ψ_i。
Matrix OneFactor(const std::vector<double>& loadings, const std::vector<double>& uniquenesses) {
    Matrix v(loadings.size(), loadings.size());
    for (std::size_t i = 0; i < loadings.size(); ++i) {
        for (std::size_t j = 0; j < loadings.size(); ++j) v(i, j) = loadings[i] * loadings[j];
        v(i, i) += uniquenesses[i];
    }
    return v;
}

const std::vector<double> kUniquenesses = {0.3, 0.5, 0.6, 0.4};

// 負荷量がそのまま復元され、ω = (Σλ)² / ((Σλ)² + Σψ) になる。
void OmegaRecoversAOneFactorModel() {
    const Matrix v = OneFactor({0.9, 0.7, 0.5, 0.8}, kUniquenesses);
    const double loadings = 0.9 + 0.7 + 0.5 + 0.8;
    const double expected = loadings * loadings / (loadings * loadings + 1.8);
    CHECK_CLOSE(sai::reliability::Omega(v), expected, kTolerance);
}

// 符号が逆の項目があると、分子の負荷量は正になり、分母の合計得点の分散だけが小さくなる。
void OmegaLosesTheSignOfAReversedItem() {
    const Matrix v = OneFactor({0.9, 0.7, 0.5, -0.8}, kUniquenesses);
    const double absolute = 0.9 + 0.7 + 0.5 + 0.8;
    const double observed = 0.9 + 0.7 + 0.5 - 0.8;
    const double expected = absolute * absolute / (observed * observed + 1.8);
    CHECK(expected > 1);
    CHECK_CLOSE(sai::reliability::Omega(v), expected, kTolerance);
}

// λ_1² = v_12 v_13 / v_23 が負になる組み合わせ
void OmegaIsUndefinedForANegativeRadicand() {
    Matrix v(3, 3);
    for (std::size_t i = 0; i < 3; ++i) v(i, i) = 1;
    v(0, 1) = v(1, 0) = 0.5;
    v(0, 2) = v(2, 0) = 0.5;
    v(1, 2) = v(2, 1) = -0.2;
    CHECK(std::isnan(sai::reliability::Omega(v)));
}

void AlphaFollowsItsDefinition() {
    const Matrix v = OneFactor({0.9, 0.7, 0.5, 0.8}, kUniquenesses);
    double trace = 0;
    double total = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        trace += v(i, i);
        for (std::size_t j = 0; j < 4; ++j) total += v(i, j);
    }
    CHECK_CLOSE(sai::reliability::Alpha(v), 4.0 / 3 * (1 - trace / total), kTolerance);
}

// x と -x の合計は一定で、分散が 0 になる。
void CoefficientsAreUndefinedWithoutScaleVariance() {
    const Matrix v = sai::reliability::Covariance({{1, 2, 4}, {-1, -2, -4}});
    CHECK(std::isnan(sai::reliability::Alpha(v)));
}

void ComputesCovarianceAndDropsAnItem() {
    const Matrix v = sai::reliability::Covariance({{1, 2, 3}, {2, 4, 9}, {3, 2, 1}});
    CHECK_CLOSE(v(0, 0), 1.0, kTolerance);
    CHECK_CLOSE(v(0, 1), 3.5, kTolerance);
    CHECK_CLOSE(v(1, 1), 13.0, kTolerance);
    const Matrix without = sai::reliability::Without(v, 1);
    CHECK_EQ(without.Rows(), std::size_t{2});
    CHECK_CLOSE(without(0, 1), v(0, 2), kTolerance);
    CHECK_CLOSE(without(1, 1), v(2, 2), kTolerance);
}

}  // namespace

int main() {
    OmegaRecoversAOneFactorModel();
    OmegaLosesTheSignOfAReversedItem();
    OmegaIsUndefinedForANegativeRadicand();
    AlphaFollowsItsDefinition();
    CoefficientsAreUndefinedWithoutScaleVariance();
    ComputesCovarianceAndDropsAnItem();
    return sai::test::Finish();
}
