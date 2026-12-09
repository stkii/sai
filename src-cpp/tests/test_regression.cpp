#include <cmath>
#include <stdexcept>
#include <vector>

#include "check.hpp"
#include "sai/stats/distribution.hpp"
#include "sai/stats/regression.hpp"

using nlohmann::json;
using sai::regression::Coefficient;
using sai::regression::Fit;
using sai::regression::Regress;
using sai::regression::Status;
using Columns = std::vector<std::vector<double>>;

namespace {

// 当てはまりがほぼ完全なモデルは、相関行列から 1 - R² を引き算で求めるため桁が落ちる。
constexpr double kFitTolerance = 1e-8;
// 小さな有意確率は、統計量の誤差が拡大する。
constexpr double kFitPTolerance = 1e-6;
// 自由度が大きいと、ベータ関数の対数の引き算で桁が落ちる。
constexpr double kProbabilityTolerance = 1e-8;

void CheckCoefficient(const Coefficient& actual, const json& expected) {
    // 要素は、推定値、標準誤差、t、p。標準化係数は別に比べる。
    CHECK_CLOSE(actual.estimate, expected.at(0).get<double>(), kFitTolerance);
    CHECK_CLOSE(actual.standard_error, expected.at(1).get<double>(), kFitTolerance);
    CHECK_CLOSE(actual.t, expected.at(2).get<double>(), kFitTolerance);
    CHECK_CLOSE(actual.p, expected.at(3).get<double>(), kFitPTolerance);
}

void MatchesLeastSquares(const json& fixture) {
    CHECK(fixture.at("fits").size() >= 8);
    for (const auto& item : fixture.at("fits")) {
        const auto y = item.at("y").get<std::vector<double>>();
        const auto x = item.at("x").get<Columns>();
        const Fit fit = Regress(y, x);
        CHECK_EQ(fit.entered, x.size());
        const json& coefficients = item.at("coefficients");
        CheckCoefficient(fit.intercept, coefficients.at(0));
        for (std::size_t i = 0; i < x.size(); ++i) {
            CheckCoefficient(fit.predictors[i].coefficient, coefficients.at(i + 1));
            CHECK_CLOSE(fit.predictors[i].coefficient.beta, item.at("betas").at(i).get<double>(),
                        kFitTolerance);
        }
        CHECK(std::isnan(fit.intercept.beta));
        CHECK_CLOSE(fit.r_squared, item.at("r_squared").get<double>(), kFitTolerance);
        CHECK_CLOSE(fit.adjusted_r_squared, item.at("adjusted").get<double>(), kFitTolerance);
        CHECK_CLOSE(fit.standard_error, item.at("sigma").get<double>(), kFitTolerance);
        CHECK_CLOSE(fit.f, item.at("f").get<double>(), kFitTolerance);
        CHECK_CLOSE(fit.f_p, item.at("f_p").get<double>(), kFitPTolerance);
        CHECK_EQ(fit.residual_df, item.at("df").get<std::size_t>());
    }
}

void MatchesDistributions(const json& fixture) {
    for (const auto& item : fixture.at("t")) {
        CHECK_CLOSE(sai::distribution::TwoSidedT(item.at("t"), item.at("df")),
                    item.at("p").get<double>(), kProbabilityTolerance);
    }
    for (const auto& item : fixture.at("f")) {
        CHECK_CLOSE(sai::distribution::UpperF(item.at("f"), item.at("df1"), item.at("df2")),
                    item.at("p").get<double>(), kProbabilityTolerance);
    }
}

std::vector<Status> StatusesOf(const std::vector<double>& y, const Columns& x) {
    std::vector<Status> statuses;
    for (const auto& predictor : Regress(y, x).predictors) statuses.push_back(predictor.status);
    return statuses;
}

const std::vector<double> kY = {2, 4, 3, 7, 6, 9, 8, 12};
const std::vector<double> kA = {1, 2, 3, 4, 5, 6, 7, 8};

// 以下の期待値は、投入の規則から手で求めたもの。
void ExcludesByTolerance() {
    const Status in = Status::kEntered;
    const Status low = Status::kLowTolerance;
    // 定数倍の列は、同じ tolerance で始まる 2 つのうち後のものが外れる。
    std::vector<double> doubled = kA;
    for (double& value : doubled) value *= 2;
    CHECK(StatusesOf(kY, {kA, doubled}) == (std::vector<Status>{in, low}));
    CHECK(StatusesOf(kY, {doubled, kA}) == (std::vector<Status>{in, low}));
    CHECK(StatusesOf(kY, {kA, kA}) == (std::vector<Status>{in, low}));

    // c = a + b。a の次は tolerance (1 - a との相関の 2 乗) が大きい方が入り、残りが外れる。
    // r(a, b) = 0.27、r(a, c) = 0.78 なので b が入る。順を c, b にしても外れるのは c。
    const std::vector<double> b = {3, 1, 4, 1, 5, 9, 2, 3};
    std::vector<double> c = kA;
    for (std::size_t i = 0; i < c.size(); ++i) c[i] += b[i];
    CHECK(StatusesOf(kY, {kA, b, c}) == (std::vector<Status>{in, in, low}));
    CHECK(StatusesOf(kY, {kA, c, b}) == (std::vector<Status>{in, low, in}));
}

// tolerance が下限の前後にある変数。a と直交する e を使い、tolerance は
// s² Σe² / Σ(a + s e - 平均)² になる。
void UsesTheToleranceLimit() {
    const std::vector<double> e = {1, -1, -1, 1, 1, -1, -1, 1};
    const auto nearly = [&](double scale) {
        std::vector<double> x = kA;
        for (std::size_t i = 0; i < x.size(); ++i) x[i] += scale * e[i];
        return x;
    };
    // Σ(a - 平均)² = 42、Σe² = 8。s = 0.0236 で tolerance は約 1.06e-4、0.0222 で約 9.4e-5。
    CHECK(StatusesOf(kY, {kA, nearly(0.0236)})[1] == Status::kEntered);
    CHECK(StatusesOf(kY, {kA, nearly(0.0222)})[1] == Status::kLowTolerance);
}

void ExcludesConstants() {
    const std::vector<double> flat(kA.size(), 0.1);
    const Fit fit = Regress(kY, {flat, kA});
    CHECK(fit.predictors[0].status == Status::kConstant);
    CHECK(fit.predictors[1].status == Status::kEntered);
    CHECK_EQ(fit.entered, std::size_t{1});

    const Fit empty = Regress(kY, {flat});
    CHECK_EQ(empty.entered, std::size_t{0});
    CHECK_CLOSE(empty.intercept.estimate, 6.375, kFitTolerance);
    CHECK_EQ(empty.r_squared, 0.0);
    CHECK(std::isnan(empty.f));
}

// 除外した変数があるモデルは、その変数を除いて推定したモデルと同じになる。
void ExclusionKeepsTheReducedModel() {
    const std::vector<double> b = {3, 1, 4, 1, 5, 9, 2, 3};
    std::vector<double> c = kA;
    for (std::size_t i = 0; i < c.size(); ++i) c[i] += b[i];
    const Fit full = Regress(kY, {kA, b, c});
    const Fit reduced = Regress(kY, {kA, b});
    CHECK_CLOSE(full.intercept.estimate, reduced.intercept.estimate, kFitTolerance);
    CHECK_CLOSE(full.intercept.standard_error, reduced.intercept.standard_error, kFitTolerance);
    CHECK_CLOSE(full.predictors[0].coefficient.p, reduced.predictors[0].coefficient.p,
                kFitTolerance);
    CHECK_CLOSE(full.f, reduced.f, kFitTolerance);
    CHECK_EQ(full.residual_df, reduced.residual_df);
}

// 残差がないモデルは、丸め誤差を有意と表示しないよう検定をしない。
void DoesNotTestAnExactFit() {
    std::vector<double> y = kA;
    for (double& value : y) value = 3 + 0.1 * value;
    const std::vector<double> b = {3, 1, 4, 1, 5, 9, 2, 3};
    const Fit fit = Regress(y, {kA, b});
    CHECK(fit.exact);
    CHECK_CLOSE(fit.predictors[0].coefficient.estimate, 0.1, kFitTolerance);
    // 標準化係数は、残差がなくても求まる。y は a だけで決まるので、a が 1、b が 0。
    CHECK_CLOSE(fit.predictors[0].coefficient.beta, 1, kFitTolerance);
    CHECK(std::fabs(fit.predictors[1].coefficient.beta) < kFitTolerance);
    for (const auto& predictor : fit.predictors) {
        CHECK(std::isnan(predictor.coefficient.standard_error));
        CHECK(std::isnan(predictor.coefficient.p));
    }
    CHECK(std::isnan(fit.intercept.p));
    CHECK(std::isnan(fit.f) && std::isnan(fit.f_p));
    CHECK_EQ(fit.r_squared, 1.0);
    CHECK_EQ(fit.standard_error, 0.0);
    // 残差がわずかでもあれば検定する。
    y[0] += 1e-3;
    CHECK(!Regress(y, {kA, b}).exact);
}

void RejectsUnusableInput() {
    const auto rejected = [](const std::vector<double>& y, const Columns& x) {
        try {
            Regress(y, x);
        } catch (const std::invalid_argument&) {
            return true;
        }
        return false;
    };
    CHECK(rejected({1, 1, 1}, {{1, 2, 3}}));
    CHECK(rejected({1}, {{1}}));
    CHECK(rejected({1, 2, 3}, {{1, 2}}));
}

}  // namespace

int main() {
    auto file = sai::test::OpenFixture("regression.json");
    const json fixture = json::parse(file);
    MatchesLeastSquares(fixture);
    MatchesDistributions(fixture);
    ExcludesByTolerance();
    UsesTheToleranceLimit();
    ExcludesConstants();
    ExclusionKeepsTheReducedModel();
    DoesNotTestAnExactFit();
    RejectsUnusableInput();
    return sai::test::Finish();
}
