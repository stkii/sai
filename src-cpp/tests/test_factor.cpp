#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "check.hpp"
#include "sai/stats/factor_extraction.hpp"
#include "sai/stats/factor_rotation.hpp"
#include "sai/stats/matrix.hpp"

using nlohmann::json;
using sai::factor::Convergence;
using sai::factor::Extraction;
using sai::linalg::Matrix;

namespace {

// 一致の基準は表示の 3 桁 (差 0.001) だが、同じ計算なら丸め誤差の範囲で一致するため、
// 打ち切りの条件などが変わったことを検知できる幅にする。
constexpr double kSpssTolerance = 1e-6;
// SPSS の出力の中には、反復を 25 回より多く指定したものがある。
constexpr std::size_t kReferenceIterations = 1000;

Matrix ToMatrix(const json& rows) {
    Matrix m(rows.size(), rows.at(0).size());
    for (std::size_t i = 0; i < m.Rows(); ++i) {
        for (std::size_t j = 0; j < m.Cols(); ++j) m(i, j) = rows.at(i).at(j).get<double>();
    }
    return m;
}

double LargestDifference(const Matrix& actual, const Matrix& expected) {
    double largest = 0;
    for (std::size_t i = 0; i < expected.Rows(); ++i) {
        for (std::size_t j = 0; j < expected.Cols(); ++j) {
            largest = std::max(largest, std::fabs(actual(i, j) - expected(i, j)));
        }
    }
    return largest;
}

void ExpectNear(const std::string& label, const Matrix& actual, const Matrix& expected,
                double tolerance) {
    if (actual.Rows() != expected.Rows() || actual.Cols() != expected.Cols()) {
        sai::test::Report(__FILE__, __LINE__, label + ": 大きさが違います");
        return;
    }
    const double difference = LargestDifference(actual, expected);
    if (!(difference <= tolerance)) {
        sai::test::Report(__FILE__, __LINE__,
                          label + ": 最大の差 " + std::to_string(difference));
    }
}

void MatchesSpssOutput() {
    auto file = sai::test::OpenFixture("factor_spss.json");
    const json cases = json::parse(file);
    CHECK_EQ(cases.size(), std::size_t{8});
    for (const auto& item : cases) {
        const std::string name = item.at("name");
        const Matrix r = ToMatrix(item.at("correlation"));
        const Matrix paf = ToMatrix(item.at("paf"));
        const auto extracted =
            sai::factor::Extract(r, paf.Cols(), Extraction::kPrincipalAxis, kReferenceIterations);
        CHECK(extracted.convergence == Convergence::kConverged);
        ExpectNear(name + " paf", extracted.loadings, paf, kSpssTolerance);

        const auto varimax = sai::factor::RotateVarimax(extracted.loadings);
        CHECK(varimax.converged);
        ExpectNear(name + " varimax", varimax.loadings, ToMatrix(item.at("varimax")),
                   kSpssTolerance);

        const auto promax = sai::factor::RotatePromax(extracted.loadings);
        ExpectNear(name + " promax", promax.pattern, ToMatrix(item.at("promax")), kSpssTolerance);
        ExpectNear(name + " phi", promax.correlations, ToMatrix(item.at("phi")), kSpssTolerance);
    }
}

void DecomposesSymmetricMatrices() {
    Matrix a(3, 3);
    const double values[3][3] = {{4, 1, -2}, {1, 2, 0}, {-2, 0, 3}};
    for (std::size_t i = 0; i < 3; ++i) {
        for (std::size_t j = 0; j < 3; ++j) a(i, j) = values[i][j];
    }
    const auto eigen = sai::linalg::SymmetricEigen(a);
    CHECK(eigen.values[0] >= eigen.values[1] && eigen.values[1] >= eigen.values[2]);
    for (std::size_t i = 0; i < 3; ++i) {
        for (std::size_t j = 0; j < 3; ++j) {
            double rebuilt = 0;
            for (std::size_t k = 0; k < 3; ++k) {
                rebuilt += eigen.vectors(i, k) * eigen.values[k] * eigen.vectors(j, k);
            }
            CHECK(std::fabs(rebuilt - a(i, j)) < 1e-12);
        }
    }
}

// 1 因子の母相関に小さなずれを足した行列。当てはめの残差が 0 にならない。
Matrix NearlyOneFactor() {
    const double loadings[] = {0.8, 0.7, 0.6, 0.5, 0.4};
    Matrix r(5, 5);
    for (std::size_t i = 0; i < 5; ++i) {
        for (std::size_t j = 0; j < 5; ++j) r(i, j) = i == j ? 1 : loadings[i] * loadings[j];
    }
    r(0, 1) = r(1, 0) = r(0, 1) + 0.05;
    r(2, 3) = r(3, 2) = r(2, 3) - 0.04;
    r(1, 4) = r(4, 1) = r(1, 4) + 0.03;
    return r;
}

// 解析的な微分を、目的関数の数値微分と比べる。
void DerivativesMatchFiniteDifferences(Extraction method, const std::vector<double>& x) {
    constexpr double kStep = 1e-5;
    constexpr double kTolerance = 1e-6;
    const Matrix r = NearlyOneFactor();
    const Matrix inverse = *sai::linalg::InversePositiveDefinite(r);
    const auto at = [&](const std::vector<double>& point) {
        return sai::factor::EvaluateObjective(r, inverse, point, 2, method);
    };
    const auto center = at(x);
    for (std::size_t i = 0; i < x.size(); ++i) {
        std::vector<double> up = x;
        std::vector<double> down = x;
        up[i] += kStep;
        down[i] -= kStep;
        const auto above = at(up);
        const auto below = at(down);
        const double slope = (above.value - below.value) / (2 * kStep);
        CHECK(std::fabs(center.gradient[i] - slope) < kTolerance);
        for (std::size_t j = 0; j < x.size(); ++j) {
            const double curvature = (above.gradient[j] - below.gradient[j]) / (2 * kStep);
            CHECK(std::fabs(center.hessian(i, j) - curvature) < kTolerance);
        }
    }
}

// 列の符号は定まらないため、内積が負の列は反転して比べる。
Matrix AlignSigns(Matrix actual, const Matrix& expected) {
    for (std::size_t j = 0; j < actual.Cols(); ++j) {
        double dot = 0;
        for (std::size_t i = 0; i < actual.Rows(); ++i) dot += actual(i, j) * expected(i, j);
        if (dot >= 0) continue;
        for (std::size_t i = 0; i < actual.Rows(); ++i) actual(i, j) = -actual(i, j);
    }
    return actual;
}

// 最尤法と最小二乗法は、SPSS の出力がないため R の解と比べる。
// case_1a は自由度が 0 (6 変数 3 因子) で解が一意に定まらないため、除く。
// IDS_2 と case_11b の最尤法は独自分散が 0 に向かう (R は 0.005 で止める)。この近くでは
// 回転前の因子の向きがわずかな違いで大きく変わるため、varimax 回転後で比べる。
void NewtonMethodsMatchReference() {
    constexpr double kTolerance = 1e-2;
    auto inputs_file = sai::test::OpenFixture("factor_spss.json");
    auto reference_file = sai::test::OpenFixture("factor_newton.json");
    const json inputs = json::parse(inputs_file);
    const json reference = json::parse(reference_file);
    CHECK_EQ(reference.size(), inputs.size());
    std::size_t compared = 0;
    for (std::size_t c = 0; c < inputs.size(); ++c) {
        const std::string name = inputs.at(c).at("name");
        if (name == "case_1a") continue;
        const Matrix r = ToMatrix(inputs.at(c).at("correlation"));
        for (const char* label : {"ML", "ULS"}) {
            const auto method = std::string(label) == "ML" ? Extraction::kMaximumLikelihood
                                                           : Extraction::kUnweightedLeastSquares;
            const Matrix expected = ToMatrix(reference.at(c).at(label));
            const auto result = sai::factor::Extract(r, expected.Cols(), method);
            const bool boundary = method == Extraction::kMaximumLikelihood &&
                                  (name == "IDS_2" || name == "case_11b");
            Matrix actual = result.loadings;
            Matrix target = expected;
            if (boundary) {
                actual = sai::factor::RotateVarimax(actual).loadings;
                target = sai::factor::RotateVarimax(target).loadings;
                CHECK(result.convergence == Convergence::kIterationLimit);
                CHECK(*std::max_element(result.communalities.begin(),
                                        result.communalities.end()) > 0.999);
            } else {
                CHECK(result.convergence == Convergence::kConverged);
            }
            ExpectNear(name + " " + label, AlignSigns(actual, target), target, kTolerance);
            ++compared;
        }
    }
    CHECK_EQ(compared, std::size_t{14});
}

void RejectsImpossibleRequests() {
    Matrix singular(3, 3);
    for (std::size_t i = 0; i < 3; ++i) {
        for (std::size_t j = 0; j < 3; ++j) singular(i, j) = 1;
    }
    bool rejected = false;
    try {
        sai::factor::Extract(singular, 1, Extraction::kPrincipalAxis);
    } catch (const std::domain_error&) {
        rejected = true;
    }
    CHECK(rejected);
}

}  // namespace

int main() {
    DecomposesSymmetricMatrices();
    MatchesSpssOutput();
    DerivativesMatchFiniteDifferences(Extraction::kMaximumLikelihood,
                                      {-1.0, -0.7, -0.5, -0.35, -0.2});
    DerivativesMatchFiniteDifferences(Extraction::kUnweightedLeastSquares,
                                      {0.6, 0.7, 0.75, 0.85, 0.9});
    NewtonMethodsMatchReference();
    RejectsImpossibleRequests();
    return sai::test::Finish();
}
