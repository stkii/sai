#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>

#include "check.hpp"
#include "sai/stats/mds.hpp"

using nlohmann::json;
using sai::linalg::Matrix;
namespace mds = sai::mds;

namespace {

// 最小値まで反復する条件
constexpr mds::Criteria kTight{0, 1e-14, 100000};
constexpr double kRounding = 1e-12;

void CheckValues(const std::vector<double>& actual, const std::vector<double>& expected) {
    CHECK_EQ(actual.size(), expected.size());
    for (std::size_t i = 0; i < std::min(actual.size(), expected.size()); ++i) {
        if (std::fabs(actual[i] - expected[i]) > kRounding) {
            sai::test::Report(__FILE__, __LINE__,
                              std::to_string(i) + " 番目: " + std::to_string(actual[i]) +
                                  ", 期待値 " + std::to_string(expected[i]));
        }
    }
}

Matrix ToMatrix(const json& rows) {
    Matrix m(rows.size(), rows.size());
    for (std::size_t i = 0; i < m.Rows(); ++i) {
        for (std::size_t j = 0; j < m.Cols(); ++j) m(i, j) = rows[i][j];
    }
    return m;
}

double Distance(const Matrix& x, std::size_t i, std::size_t j) {
    double squares = 0;
    for (std::size_t a = 0; a < x.Cols(); ++a) {
        squares += (x(i, a) - x(j, a)) * (x(i, a) - x(j, a));
    }
    return std::sqrt(squares);
}

// 点の座標から作る非類似度行列
Matrix DistancesOf(const std::vector<std::vector<double>>& points) {
    Matrix x(points.size(), points.front().size());
    for (std::size_t i = 0; i < x.Rows(); ++i) {
        for (std::size_t a = 0; a < x.Cols(); ++a) x(i, a) = points[i][a];
    }
    Matrix d(x.Rows(), x.Rows());
    for (std::size_t i = 0; i < d.Rows(); ++i) {
        for (std::size_t j = 0; j < d.Cols(); ++j) d(i, j) = Distance(x, i, j);
    }
    return d;
}

const std::vector<std::vector<double>> kPoints = {{0, 0}, {4, 0}, {1, 3},  {5, 2},
                                                  {2, 1}, {0, 4}, {3, 5}};

// 平面に描けない非類似度 (距離を指数で歪めたもの)
Matrix Distorted() {
    Matrix d = DistancesOf(kPoints);
    for (std::size_t i = 0; i < d.Rows(); ++i) {
        for (std::size_t j = 0; j < i; ++j) {
            d(i, j) = std::pow(d(i, j), 1.5) + static_cast<double>((i + 2 * j) % 3);
        }
    }
    return d;
}

mds::Transformation TransformationOf(const std::string& name) {
    if (name == "ratio") return mds::Transformation::kRatio;
    if (name == "interval") return mds::Transformation::kInterval;
    return mds::Transformation::kOrdinal;
}

// 最小値まで反復した結果が R の smacof と一致する。
void MatchesSmacofAtTheMinimum() {
    constexpr double kStressTolerance = 1e-5;
    constexpr double kDistanceTolerance = 1e-3;
    auto file = sai::test::OpenFixture("mds_reference.json");
    const json cases = json::parse(file);
    CHECK_EQ(cases.size(), std::size_t{7});
    for (const auto& item : cases) {
        const std::string name = item.at("name");
        const auto ties = item.at("ties") == "primary" ? mds::Ties::kUntie : mds::Ties::kKeep;
        const auto solution = mds::Scale(ToMatrix(item.at("delta")), item.at("ndim"),
                                         TransformationOf(item.at("type")), ties, kTight);
        const double stress = item.at("stress");
        if (std::fabs(solution.fit.stress1 - stress) > kStressTolerance) {
            sai::test::Report(__FILE__, __LINE__,
                              name + " の Stress-I: " + std::to_string(solution.fit.stress1) +
                                  ", smacof " + std::to_string(stress));
        }
        const Matrix expected = ToMatrix(item.at("distances"));
        double largest = 0;
        for (std::size_t i = 0; i < expected.Rows(); ++i) {
            for (std::size_t j = 0; j < i; ++j) {
                largest = std::max(largest, std::fabs(Distance(solution.configuration, i, j) -
                                                      expected(i, j)));
            }
        }
        if (largest > kDistanceTolerance) {
            sai::test::Report(__FILE__, __LINE__,
                              name + " の布置上の距離の差: " + std::to_string(largest));
        }
    }
}

// 列を正規直交化する (行列の極分解の直交因子)。
Matrix Orthonormalize(const Matrix& m) {
    const auto eigen =
        sai::linalg::SymmetricEigen(sai::linalg::Multiply(sai::linalg::Transpose(m), m));
    Matrix inverse_root(m.Cols(), m.Cols());
    for (std::size_t i = 0; i < m.Cols(); ++i) {
        for (std::size_t j = 0; j < m.Cols(); ++j) {
            for (std::size_t k = 0; k < m.Cols(); ++k) {
                inverse_root(i, j) +=
                    eigen.vectors(i, k) * eigen.vectors(j, k) / std::sqrt(eigen.values[k]);
            }
        }
    }
    return sai::linalg::Multiply(m, inverse_root);
}

// IBM のアルゴリズム説明にある反復 (H と Z を交互に更新する) で作った Simplex の初期布置と、
// 固有値分解で直接求めた初期布置は、点間の距離の比が一致する。
void SimplexStartMatchesTheIterativeDefinition() {
    constexpr std::size_t kDimensions = 2;
    constexpr std::size_t kRepeats = 2000;
    const Matrix delta = Distorted();
    const std::size_t n = delta.Rows();
    Matrix b(n, n);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < i; ++j) {
            b(i, j) = b(j, i) = -delta(i, j);
            b(i, i) += delta(i, j);
            b(j, j) += delta(i, j);
        }
    }
    // 最初の Z は、対角が大きい 2 列
    std::vector<std::size_t> order(n);
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::sort(order.begin(), order.end(),
              [&](std::size_t i, std::size_t j) { return b(i, i) > b(j, j); });
    Matrix z(n, kDimensions);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t a = 0; a < kDimensions; ++a) z(i, a) = b(i, order[a]);
    }
    for (std::size_t repeat = 0; repeat < kRepeats; ++repeat) {
        z = sai::linalg::Multiply(b, Orthonormalize(sai::linalg::Multiply(b, z)));
        double largest = 0;
        for (std::size_t i = 0; i < n; ++i) largest = std::max(largest, std::fabs(z(i, 0)));
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t a = 0; a < kDimensions; ++a) z(i, a) /= largest;
        }
    }

    const auto start = mds::Scale(delta, kDimensions, mds::Transformation::kRatio,
                                  mds::Ties::kKeep, {0, 0, 0});
    CHECK_EQ(start.iterations, std::size_t{0});
    const double scale = Distance(start.configuration, 1, 0) / Distance(z, 1, 0);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < i; ++j) {
            CHECK_CLOSE(Distance(start.configuration, i, j), scale * Distance(z, i, j), 1e-8);
        }
    }
}

void FitsMonotoneRegression() {
    const std::vector<double> x = {1, 2, 3, 4};
    CheckValues(mds::MonotoneRegression(x, std::vector<double>{1, 3, 2, 4}, mds::Ties::kKeep),
                {1, 2.5, 2.5, 4});
    // 同順位の 2 組は、ほどけば距離の順になり、保てば同じ値になる。
    const std::vector<double> tied = {1, 1, 2};
    const std::vector<double> d = {3, 1, 2};
    CheckValues(mds::MonotoneRegression(tied, d, mds::Ties::kUntie), {2.5, 1, 2.5});
    CheckValues(mds::MonotoneRegression(tied, d, mds::Ties::kKeep), {2, 2, 2});
}

void FitsIntervalRegressionWithNonNegativeParameters() {
    const std::vector<double> x = {1, 2, 3};
    CheckValues(mds::IntervalRegression(x, std::vector<double>{3, 5, 7}), {3, 5, 7});
    // 傾きが負になるときは、傾き 0
    CheckValues(mds::IntervalRegression(x, std::vector<double>{3, 2, 1}), {2, 2, 2});
    // 切片が負になるときは、原点を通る直線 (傾き 15.8 / 14)
    const double slope = 15.8 / 14;
    CheckValues(mds::IntervalRegression(x, std::vector<double>{0.1, 2, 3.9}),
                {slope, 2 * slope, 3 * slope});
}

// 非類似度が距離に定数を足した形だと、直線の切片は負になる。切片は 0 で止まるので、
// 間隔変換は比変換と同じ結果になる。
void KeepsTheIntervalInterceptNonNegative() {
    Matrix delta = DistancesOf(kPoints);
    for (std::size_t i = 0; i < delta.Rows(); ++i) {
        for (std::size_t j = 0; j < i; ++j) delta(i, j) += 10;
    }
    const auto interval =
        mds::Scale(delta, 2, mds::Transformation::kInterval, mds::Ties::kKeep);
    const auto ratio = mds::Scale(delta, 2, mds::Transformation::kRatio, mds::Ties::kKeep);
    CHECK_CLOSE(interval.fit.normalized_raw_stress, ratio.fit.normalized_raw_stress, 1e-10);
    CHECK_EQ(interval.iterations, ratio.iterations);
}

// 指標の定義式 (非類似度 t、距離 d、倍率 alpha) と一致する。
void ComputesFitMeasuresByDefinition() {
    const std::vector<double> t = {1, 2, 3, 4, 5, 6};
    const std::vector<double> d = {1.5, 1.8, 3.4, 3.9, 4.6, 6.3};
    double tt = 0, dd = 0, td = 0, t4 = 0, d4 = 0, t2d2 = 0, mean = 0;
    for (std::size_t i = 0; i < t.size(); ++i) {
        tt += t[i] * t[i];
        dd += d[i] * d[i];
        td += t[i] * d[i];
        t4 += std::pow(t[i], 4);
        d4 += std::pow(d[i], 4);
        t2d2 += t[i] * t[i] * d[i] * d[i];
        mean += d[i] / static_cast<double>(d.size());
    }
    double spread = 0;
    for (const double value : d) spread += (value - mean) * (value - mean);
    const auto error = [&](double alpha) { return tt + alpha * alpha * dd - 2 * alpha * td; };
    const double raw_alpha = td / dd;
    const double alpha = tt / td;
    const double alpha2 = t2d2 / d4;

    const mds::Fit fit = mds::Measures(t, d);
    CHECK_CLOSE(fit.normalized_raw_stress, error(raw_alpha) / tt, 1e-10);
    CHECK_CLOSE(fit.stress1, std::sqrt(error(alpha) / (alpha * alpha * dd)), 1e-10);
    CHECK_CLOSE(fit.stress2, std::sqrt(error(alpha) / (alpha * alpha * spread)), 1e-10);
    CHECK_CLOSE(fit.s_stress, (t4 + alpha2 * alpha2 * d4 - 2 * alpha2 * t2d2) / t4, 1e-10);
    CHECK_CLOSE(fit.daf, 1 - fit.normalized_raw_stress, 1e-12);
    CHECK_CLOSE(fit.tucker, std::sqrt(fit.daf), 1e-12);
}

void RecoversExactDistances() {
    const Matrix delta = DistancesOf(kPoints);
    const auto solution =
        mds::Scale(delta, 2, mds::Transformation::kRatio, mds::Ties::kKeep, kTight);
    CHECK(solution.fit.stress1 < 1e-6);
    const double scale = Distance(solution.configuration, 1, 0) / delta(1, 0);
    for (std::size_t i = 0; i < delta.Rows(); ++i) {
        for (std::size_t j = 0; j < i; ++j) {
            CHECK_CLOSE(Distance(solution.configuration, i, j), scale * delta(i, j), 1e-5);
        }
    }
}

void StopsByTheDefaultCriteria() {
    const mds::Criteria criteria;
    CHECK_EQ(criteria.min_stress, 1e-4);
    CHECK_EQ(criteria.min_decrease, 1e-4);
    CHECK_EQ(criteria.max_iterations, std::size_t{100});

    const auto defaults =
        mds::Scale(Distorted(), 2, mds::Transformation::kRatio, mds::Ties::kKeep);
    const auto tight =
        mds::Scale(Distorted(), 2, mds::Transformation::kRatio, mds::Ties::kKeep, kTight);
    CHECK(defaults.converged);
    CHECK(defaults.iterations < tight.iterations);

    const auto limited =
        mds::Scale(Distorted(), 2, mds::Transformation::kRatio, mds::Ties::kKeep, {0, 0, 1});
    CHECK(!limited.converged);
    CHECK_EQ(limited.iterations, std::size_t{1});
}

void NeverIncreasesStress() {
    constexpr std::size_t kSteps = 30;
    const std::pair<mds::Transformation, mds::Ties> settings[] = {
        {mds::Transformation::kRatio, mds::Ties::kKeep},
        {mds::Transformation::kInterval, mds::Ties::kKeep},
        {mds::Transformation::kOrdinal, mds::Ties::kKeep},
        {mds::Transformation::kOrdinal, mds::Ties::kUntie},
    };
    for (const auto& [transformation, ties] : settings) {
        double previous = 1;
        for (std::size_t steps = 0; steps <= kSteps; ++steps) {
            // 打ち切り条件を満たさないようにして、指定した回数だけ反復する。
            const auto solution =
                mds::Scale(Distorted(), 2, transformation, ties, {-1, -1, steps});
            CHECK(solution.fit.normalized_raw_stress <= previous + kRounding);
            previous = solution.fit.normalized_raw_stress;
        }
    }
}

void RotatesToPrincipalAxes() {
    const auto solution =
        mds::Scale(Distorted(), 3, mds::Transformation::kRatio, mds::Ties::kKeep);
    const Matrix& x = solution.configuration;
    const Matrix cross = sai::linalg::Multiply(sai::linalg::Transpose(x), x);
    for (std::size_t a = 0; a < x.Cols(); ++a) {
        for (std::size_t b = 0; b < a; ++b) CHECK(std::fabs(cross(a, b)) < 1e-8);
        if (a > 0) CHECK(cross(a - 1, a - 1) >= cross(a, a));
        double largest = 0;
        for (std::size_t i = 0; i < x.Rows(); ++i) {
            if (std::fabs(x(i, a)) > std::fabs(largest)) largest = x(i, a);
        }
        CHECK(largest > 0);
    }
}

bool Rejects(const Matrix& delta, std::size_t dimensions) {
    try {
        mds::Scale(delta, dimensions, mds::Transformation::kRatio, mds::Ties::kKeep);
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

void RejectsInvalidInput() {
    const Matrix delta = DistancesOf(kPoints);
    CHECK(Rejects(delta, 0));
    CHECK(Rejects(delta, delta.Rows()));
    CHECK(Rejects(Matrix(4, 4), 2));
    Matrix negative = delta;
    negative(1, 0) = -1;
    CHECK(Rejects(negative, 2));
}

}  // namespace

int main() {
    MatchesSmacofAtTheMinimum();
    SimplexStartMatchesTheIterativeDefinition();
    FitsMonotoneRegression();
    FitsIntervalRegressionWithNonNegativeParameters();
    KeepsTheIntervalInterceptNonNegative();
    ComputesFitMeasuresByDefinition();
    RecoversExactDistances();
    StopsByTheDefaultCriteria();
    NeverIncreasesStress();
    RotatesToPrincipalAxes();
    RejectsInvalidInput();
    return sai::test::Finish();
}
