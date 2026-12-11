#include <algorithm>
#include <cmath>
#include <exception>
#include <string>
#include <vector>

#include "check.hpp"
#include "sai/stats/anova_between.hpp"
#include "sai/stats/anova_within.hpp"
#include "sai/stats/distribution.hpp"

using nlohmann::json;
using sai::anova::BetweenFit;
using sai::anova::Factor;
using sai::anova::WithinFit;

namespace {

// 平方和の許容誤差 (絶対値 1 を下限にした相対誤差)。符号化と掃き出しの順の違いによる誤差の大きさ。
constexpr double kSumOfSquaresTolerance = 1e-9;
// W と ε は条件数の悪い行列を介さないため厳しく、p 値はカイ 2 乗分布の裾を経由する。
constexpr double kStatisticTolerance = 1e-8;
constexpr double kProbabilityTolerance = 1e-7;
constexpr double kTailTolerance = 1e-9;

bool Near(double actual, double expected, double tolerance) {
    return std::fabs(actual - expected) <= tolerance * std::max(1.0, std::fabs(expected));
}

std::vector<std::size_t> Indices(const json& list) {
    std::vector<std::size_t> out;
    for (const auto& item : list) out.push_back(item.get<std::size_t>());
    return out;
}

std::vector<Factor> FactorsOf(const json& design) {
    std::vector<Factor> factors;
    const json& levels = design.at("levels");
    for (std::size_t f = 0; f < levels.size(); ++f) {
        factors.push_back({Indices(design.at("codes").at(f)), levels.at(f).get<std::size_t>()});
    }
    return factors;
}

std::vector<double> Numbers(const json& list) {
    std::vector<double> out;
    for (const auto& item : list) out.push_back(item.get<double>());
    return out;
}

std::string Describe(const json& design) {
    return "水準 " + design.at("levels").dump();
}

// 空のセルがない計画では、効果符号化の下で当該項の列を抜いた残差平方和の増分 (R の drop1) と一致する。
void MatchesDropOneOfEffectCoding() {
    auto file = sai::test::OpenFixture("anova.json");
    const json fixture = json::parse(file);
    CHECK(fixture.at("between").size() >= 10);
    for (const auto& design : fixture.at("between")) {
        const BetweenFit fit = sai::anova::FitBetween(FactorsOf(design), Numbers(design.at("y")));
        const json& expected = design.at("effects");
        CHECK_EQ(fit.effects.size(), expected.size());
        CHECK_EQ(fit.empty_cells, std::size_t{0});
        CHECK_EQ(fit.error_df, design.at("error_df").get<std::size_t>());
        CHECK(Near(fit.error_sum_of_squares, design.at("error_ss").get<double>(),
                   kSumOfSquaresTolerance));
        // R の項の並びは、4 要因以上で 2 次以上の交互作用の順が違う (a:b, a:c, b:c, a:d, ...)。
        // ここでは要因の組で対応づける。
        for (const auto& item : expected) {
            const auto found = std::find_if(fit.effects.begin(), fit.effects.end(), [&](const auto& e) {
                return e.factors == Indices(item.at("factors"));
            });
            CHECK(found != fit.effects.end());
            if (found == fit.effects.end()) continue;
            CHECK_EQ(found->df, item.at("df").get<std::size_t>());
            if (!Near(found->sum_of_squares, item.at("ss").get<double>(), kSumOfSquaresTolerance)) {
                sai::test::Report(__FILE__, __LINE__,
                                  Describe(design) + " の効果 " + item.at("factors").dump() + ": " +
                                      std::to_string(found->sum_of_squares) + ", 期待値 " +
                                      item.at("ss").dump());
            }
        }
    }
}

// 2 × 2 でセル (a2, b2) が空。観測は (a1,b1)={1,3} (a1,b2)={2,6} (a2,b1)={4,5,7}。
// 推定できるのは 3 つのセル平均だけで、Type III の仮説は次になる。
//   A: 切片と B の係数を 0 にできる関数は μ11 - μ21 だけ (df 1)
//   B: 同じく μ11 - μ12 だけ (df 1)
//   A×B: 推定できる関数が残らない (df 0)
// 2 つの平均の差の平方和は (m1 - m2)^2 / (1/n1 + 1/n2)。
void TestsOnlyWhatEmptyCellLeavesEstimable() {
    const std::vector<Factor> factors = {{{0, 0, 0, 0, 1, 1, 1}, 2}, {{0, 0, 1, 1, 0, 0, 0}, 2}};
    const std::vector<double> y = {1, 3, 2, 6, 4, 5, 7};
    const BetweenFit fit = sai::anova::FitBetween(factors, y);
    CHECK_EQ(fit.empty_cells, std::size_t{1});
    CHECK_EQ(fit.effects.size(), std::size_t{3});
    CHECK_EQ(fit.effects[0].df, std::size_t{1});
    CHECK_CLOSE(fit.effects[0].sum_of_squares, 13.0 + 1.0 / 3, 1e-12);  // (2 - 16/3)^2 / (1/2 + 1/3)
    CHECK_EQ(fit.effects[1].df, std::size_t{1});
    CHECK_CLOSE(fit.effects[1].sum_of_squares, 4, 1e-12);  // (2 - 4)^2 / (1/2 + 1/2)
    CHECK_EQ(fit.effects[2].df, std::size_t{0});
    CHECK_EQ(fit.effects[2].sum_of_squares, 0.0);
    // 誤差は 3 つのセル内の平方和で、自由度は 7 - 3
    CHECK_EQ(fit.error_df, std::size_t{4});
    CHECK_CLOSE(fit.error_sum_of_squares, 2 + 8 + (16.0 / 9 + 1.0 / 9 + 25.0 / 9), 1e-12);
}

// 3 × 2 でセル (a3, b2) が空。セル平均 m11=1.5 m12=6 m21=3.5 m22=8 m31=17/3、度数 2 2 2 2 3。
//   B: 空のセルがない a1, a2 だけで比べる。(m11 + m21) - (m12 + m22) = -9、分散係数 4 / 2 で、
//      平方和 81 / 2 = 40.5 (df 1)
//   A: 切片と B の係数を 0 にし、さらに交互作用だけで表せる関数と直交する 2 次元の仮説
//      f1 = m11 + m21 - 2 m31, f2 = m12 - 2 m21 - m22 + 2 m31 (df 2)。
//      f の分散共分散 (単位分散) は [[7/3, -7/3], [-7/3, 13/3]] で、平方和 f' V^-1 f = 25.1904...
//   A×B: a1, a2 の 2 × 2 の交互作用 (m12 - m11) - (m22 - m21) = 0 のため、平方和は 0 (df 1)
void TestsHandDerivedThreeByTwoWithEmptyCell() {
    const std::vector<Factor> factors = {{{0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2}, 3},
                                         {{0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0}, 2}};
    const std::vector<double> y = {1, 2, 5, 7, 3, 4, 6, 10, 2, 6, 9};
    const BetweenFit fit = sai::anova::FitBetween(factors, y);
    CHECK_EQ(fit.empty_cells, std::size_t{1});
    CHECK_EQ(fit.effects[0].df, std::size_t{2});
    CHECK_CLOSE(fit.effects[0].sum_of_squares, 25.190476190476190, 1e-10);
    CHECK_EQ(fit.effects[1].df, std::size_t{1});
    CHECK_CLOSE(fit.effects[1].sum_of_squares, 40.5, 1e-12);
    CHECK_EQ(fit.effects[2].df, std::size_t{1});
    CHECK(fit.effects[2].sum_of_squares < 1e-12);
    CHECK_EQ(fit.error_df, std::size_t{6});
}

std::vector<Factor> Permuted(const std::vector<Factor>& factors, const std::vector<std::size_t>& order,
                             const std::vector<std::size_t>& relabel) {
    std::vector<Factor> out;
    for (const std::size_t f : order) {
        Factor factor = factors[f];
        for (auto& code : factor.codes) code = (code + relabel[f]) % factor.levels;
        out.push_back(factor);
    }
    return out;
}

// 平方和は、要因を並べる順にも、水準の番号の付け方にも依存しない。空のセルがあっても同じ。
void DoesNotDependOnFactorOrderOrLevelNumbering() {
    const std::vector<Factor> factors = {{{0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2}, 3},
                                         {{0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0}, 2}};
    const std::vector<double> y = {1, 2, 5, 7, 3, 4, 6, 10, 2, 6, 9};
    const BetweenFit base = sai::anova::FitBetween(factors, y);
    const BetweenFit swapped = sai::anova::FitBetween(Permuted(factors, {1, 0}, {0, 0}), y);
    // 効果の順は a, b, a:b → b, a, b:a
    CHECK_CLOSE(swapped.effects[0].sum_of_squares, base.effects[1].sum_of_squares, 1e-10);
    CHECK_CLOSE(swapped.effects[1].sum_of_squares, base.effects[0].sum_of_squares, 1e-10);
    CHECK_CLOSE(swapped.effects[2].sum_of_squares + 1, base.effects[2].sum_of_squares + 1, 1e-10);
    CHECK_EQ(swapped.effects[1].df, base.effects[0].df);

    const BetweenFit relabeled = sai::anova::FitBetween(Permuted(factors, {0, 1}, {1, 1}), y);
    for (std::size_t i = 0; i < base.effects.size(); ++i) {
        CHECK_EQ(relabeled.effects[i].df, base.effects[i].df);
        CHECK(Near(relabeled.effects[i].sum_of_squares, base.effects[i].sum_of_squares, 1e-10));
    }
}

// すべてのセルが 1 件ずつ (飽和) だと誤差の自由度が 0 になる。
void ReportsZeroErrorDfForSaturatedDesign() {
    const std::vector<Factor> factors = {{{0, 0, 1, 1}, 2}, {{0, 1, 0, 1}, 2}};
    const BetweenFit fit = sai::anova::FitBetween(factors, {1, 2, 4, 8});
    CHECK_EQ(fit.error_df, std::size_t{0});
    CHECK(fit.error_sum_of_squares < 1e-12);
    CHECK_EQ(fit.effects[2].df, std::size_t{1});
}

// 平均が大きくても、平方和は桁落ちしない。
void KeepsPrecisionWithLargeOffset() {
    const std::vector<Factor> factors = {{{0, 0, 0, 1, 1, 1}, 2}};
    const BetweenFit fit = sai::anova::FitBetween(factors, {1e9 + 1, 1e9 + 2, 1e9 + 3, 1e9 + 2, 1e9 + 3, 1e9 + 4});
    CHECK_CLOSE(fit.effects[0].sum_of_squares, 1.5, 1e-9);
    CHECK_CLOSE(fit.error_sum_of_squares, 4, 1e-9);
}

std::string ErrorOf(const std::vector<Factor>& factors, const std::vector<double>& y) {
    try {
        sai::anova::FitBetween(factors, y);
    } catch (const std::exception& e) {
        return e.what();
    }
    return "(成功)";
}

void RejectsDesignsItCannotHandle() {
    // 水準が 32 × 32 だと交互作用の列だけで上限 (1000) を超える
    std::vector<std::size_t> codes_a;
    std::vector<std::size_t> codes_b;
    std::vector<double> y;
    for (std::size_t i = 0; i < 1024; ++i) {
        codes_a.push_back(i / 32);
        codes_b.push_back(i % 32);
        y.push_back(static_cast<double>(i % 7));
    }
    CHECK(ErrorOf({{codes_a, 32}, {codes_b, 32}}, y).find("パラメータが多すぎます") != std::string::npos);
    CHECK(ErrorOf({}, y).find("要因は") != std::string::npos);
    CHECK(ErrorOf({{{0, 1}, 2}}, {1, 2, 3}).find("合いません") != std::string::npos);
    CHECK(ErrorOf({{{}, 2}}, {}).find("不足") != std::string::npos);
}

// ---- 反復測定 ----

std::vector<std::vector<double>> Matrix(const json& rows) {
    std::vector<std::vector<double>> out;
    for (const auto& row : rows) out.push_back(Numbers(row));
    return out;
}

void CheckWithinEffect(const sai::anova::WithinEffect& effect, const json& expected,
                       const std::string& label) {
    CHECK_EQ(effect.factors, Indices(expected.at("factors")));
    CHECK_EQ(effect.df, expected.at("df").get<std::size_t>());
    CHECK_EQ(effect.error_df, expected.at("error_df").get<std::size_t>());
    if (!Near(effect.sum_of_squares, expected.at("ss").get<double>(), kSumOfSquaresTolerance) ||
        !Near(effect.error_sum_of_squares, expected.at("error_ss").get<double>(),
              kSumOfSquaresTolerance)) {
        sai::test::Report(__FILE__, __LINE__, label + ": 平方和 " +
                                                  std::to_string(effect.sum_of_squares) + " / " +
                                                  std::to_string(effect.error_sum_of_squares));
    }
    CHECK(Near(effect.epsilon_greenhouse_geisser, expected.at("gg").get<double>(), kStatisticTolerance));
    // Huynh–Feldt の ε は 1 を上限にする。R はそのまま返す。
    CHECK(Near(effect.epsilon_huynh_feldt, std::min(expected.at("hf").get<double>(), 1.0),
               kStatisticTolerance));
    CHECK(Near(effect.epsilon_lower_bound, 1.0 / static_cast<double>(effect.df), kStatisticTolerance));
    if (!expected.contains("w")) {
        // 自由度 1 の効果は球面性の検定が定義されない (W = 1、自由度 0)
        CHECK_EQ(effect.mauchly_w, 1.0);
        CHECK_EQ(effect.chi_square_df, std::size_t{0});
        CHECK(std::isnan(effect.mauchly_p));
        return;
    }
    CHECK(Near(effect.mauchly_w, expected.at("w").get<double>(), kStatisticTolerance));
    CHECK(Near(effect.chi_square, expected.at("chi_square").get<double>(), kStatisticTolerance));
    CHECK_EQ(effect.chi_square_df, expected.at("chi_df").get<std::size_t>());
    if (!Near(effect.mauchly_p, expected.at("p").get<double>(), kProbabilityTolerance)) {
        sai::test::Report(__FILE__, __LINE__, label + ": p " + std::to_string(effect.mauchly_p) +
                                                  ", 期待値 " + expected.at("p").dump());
    }
}

void MatchesAovAndSphericityOfR() {
    auto file = sai::test::OpenFixture("anova.json");
    const json fixture = json::parse(file);
    CHECK(fixture.at("within").size() >= 8);
    for (const auto& design : fixture.at("within")) {
        std::vector<std::size_t> levels;
        for (const auto& level : design.at("levels")) levels.push_back(level.get<std::size_t>());
        const WithinFit fit = sai::anova::FitWithin(Matrix(design.at("scores")), levels);
        CHECK_EQ(fit.subject_df, design.at("subject_df").get<std::size_t>());
        CHECK(Near(fit.subject_sum_of_squares, design.at("subject_ss").get<double>(),
                   kSumOfSquaresTolerance));
        const json& expected = design.at("effects");
        CHECK_EQ(fit.effects.size(), expected.size());
        for (std::size_t i = 0; i < std::min(fit.effects.size(), expected.size()); ++i) {
            CheckWithinEffect(fit.effects[i], expected[i], Describe(design) + " の効果 " + std::to_string(i));
        }
    }
}

// 被験者数 - 1 が効果の自由度より小さいと、誤差の SSCP が特異になり W を計算できない。
void CannotTestSphericityWithFewSubjects() {
    const WithinFit fit = sai::anova::FitWithin({{1, 3, 2, 5}, {2, 2, 4, 3}, {4, 1, 3, 6}}, {4});
    CHECK_EQ(fit.effects.size(), std::size_t{1});
    CHECK_EQ(fit.effects[0].df, std::size_t{3});
    CHECK(std::isnan(fit.effects[0].mauchly_w));
    CHECK(std::isnan(fit.effects[0].mauchly_p));
    CHECK(fit.effects[0].epsilon_greenhouse_geisser > 0);
    // 被験者 3 人 (n - 1 = 2)、d = 3: (n d ε - 2) / (d (n - 1) - d² ε) の分母が d(n-1-dε) で ε >= 2/3 なら 0 以下
    CHECK(std::isnan(fit.effects[0].epsilon_huynh_feldt) ||
          fit.effects[0].epsilon_huynh_feldt <= 1.0);
}

// 2 人の被験者の 2 条件 (d = 1, n = 2): HF の式は 0 / 0 になる。
void LeavesHuynhFeldtUndefinedWhenItsFormulaIsZeroOverZero() {
    const WithinFit fit = sai::anova::FitWithin({{1, 3}, {2, 5}}, {2});
    CHECK(std::isnan(fit.effects[0].epsilon_huynh_feldt));
    CHECK_EQ(fit.effects[0].epsilon_greenhouse_geisser, 1.0);
    CHECK_EQ(fit.effects[0].epsilon_lower_bound, 1.0);
}

std::string WithinErrorOf(const std::vector<std::vector<double>>& scores,
                          const std::vector<std::size_t>& levels) {
    try {
        sai::anova::FitWithin(scores, levels);
    } catch (const std::exception& e) {
        return e.what();
    }
    return "(成功)";
}

void RejectsMalformedRepeatedInput() {
    CHECK_EQ(WithinErrorOf({{1, 2}}, {2}), std::string("被験者が2人以上必要です"));
    CHECK_EQ(WithinErrorOf({{1, 2}, {2, 3}}, {1}), std::string("被験者内要因の水準は2つ以上必要です"));
    CHECK_EQ(WithinErrorOf({{1, 2}, {2, 3}}, {}), std::string("被験者内要因が指定されていません"));
    CHECK_EQ(WithinErrorOf({{1, 2, 3}, {2, 3, 4}}, {2}), std::string("条件の数が水準の数と合いません"));
}

// 完全に相関する条件 (誤差の SSCP が特異) では、W と ε を計算しない。
void HandlesPerfectlyCorrelatedConditions() {
    // どの被験者でも条件間の差が一定。条件間の対比の残差がすべて 0 になる。
    std::vector<std::vector<double>> scores;
    for (std::size_t i = 0; i < 6; ++i) {
        const double base = static_cast<double>((i * 7) % 5);
        scores.push_back({base, base + 1, base + 2});
    }
    const WithinFit fit = sai::anova::FitWithin(scores, {3});
    CHECK(fit.effects[0].error_sum_of_squares < 1e-9);
    CHECK(std::isnan(fit.effects[0].mauchly_w));
}

void ComputesChiSquareTail() {
    auto file = sai::test::OpenFixture("anova.json");
    const json fixture = json::parse(file);
    CHECK(fixture.at("chi_square").size() >= 50);
    for (const auto& row : fixture.at("chi_square")) {
        const double actual =
            sai::distribution::UpperChiSquare(row.at("x").get<double>(), row.at("df").get<double>());
        const double expected = row.at("p").get<double>();
        if (std::fabs(actual - expected) > kTailTolerance * std::max(expected, 1e-300) &&
            std::fabs(actual - expected) > 1e-300) {
            sai::test::Report(__FILE__, __LINE__, "x=" + row.at("x").dump() + " df=" + row.at("df").dump() +
                                                      ": " + std::to_string(actual) + ", 期待値 " +
                                                      row.at("p").dump());
        }
    }
    CHECK(std::isnan(sai::distribution::UpperChiSquare(std::nan(""), 3)));
    CHECK_EQ(sai::distribution::UpperChiSquare(0, 3), 1.0);
    CHECK_EQ(sai::distribution::UpperChiSquare(-1, 3), 1.0);
}

}  // namespace

int main() {
    MatchesDropOneOfEffectCoding();
    TestsOnlyWhatEmptyCellLeavesEstimable();
    TestsHandDerivedThreeByTwoWithEmptyCell();
    DoesNotDependOnFactorOrderOrLevelNumbering();
    ReportsZeroErrorDfForSaturatedDesign();
    KeepsPrecisionWithLargeOffset();
    RejectsDesignsItCannotHandle();
    MatchesAovAndSphericityOfR();
    CannotTestSphericityWithFewSubjects();
    LeavesHuynhFeldtUndefinedWhenItsFormulaIsZeroOverZero();
    RejectsMalformedRepeatedInput();
    HandlesPerfectlyCorrelatedConditions();
    ComputesChiSquareTail();
    return sai::test::Finish();
}
