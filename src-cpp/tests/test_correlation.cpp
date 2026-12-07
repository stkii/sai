#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "check.hpp"
#include "sai/stats/correlation.hpp"

using nlohmann::json;
using sai::correlation::Correlate;
using sai::correlation::Method;
using sai::correlation::SignificanceOfR;

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr Method kMethods[] = {Method::kPearson, Method::kSpearman, Method::kKendall};

Method ParseMethod(const std::string& name) {
    if (name == "pearson") return Method::kPearson;
    if (name == "spearman") return Method::kSpearman;
    if (name == "kendall") return Method::kKendall;
    throw std::runtime_error("fixture の method が不正です: " + name);
}

std::vector<double> Values(const json& input) {
    std::vector<double> values;
    for (const auto& v : input) values.push_back(v.is_null() ? kNaN : v.get<double>());
    return values;
}

void MatchesReferenceValues() {
    auto file = sai::test::OpenFixture("correlation.json");
    const json fixture = json::parse(file);

    CHECK(fixture.at("pairs").size() >= 27);
    for (const auto& item : fixture.at("pairs")) {
        const std::string label = item.at("name").get<std::string>() + "/" +
                                  item.at("method").get<std::string>();
        const auto actual = Correlate(Values(item.at("x")), Values(item.at("y")),
                                      ParseMethod(item.at("method")));
        const double r = item.at("r");
        const double p = item.at("p");
        if (actual.n != item.at("n").get<std::size_t>() ||
            !sai::test::Close(actual.r, r, 1e-9) || !sai::test::Close(actual.p, p, 1e-8)) {
            sai::test::Report(__FILE__, __LINE__,
                              label + ": n = " + std::to_string(actual.n) +
                                  ", r = " + json(actual.r).dump() + " (期待 " + json(r).dump() +
                                  "), p = " + json(actual.p).dump() + " (期待 " + json(p).dump() +
                                  ")");
        }
    }

    CHECK(fixture.at("significance").size() >= 90);
    for (const auto& item : fixture.at("significance")) {
        const double actual = SignificanceOfR(item.at("r"), item.at("n"));
        if (!sai::test::Close(actual, item.at("p"), 1e-7)) {
            sai::test::Report(__FILE__, __LINE__,
                              item.dump() + ": p = " + json(actual).dump());
        }
    }
}

// 有理数演算で求めた値との一致。値の大きさに比べてばらつきが小さいと桁落ちしやすい。
void LargeOffsetKeepsPrecision() {
    const std::vector<double> x = {1e9 + 0.1, 1e9 + 0.7, 1e9 + 1.3, 1e9 + 2.9, 1e9 + 3.1, 1e9 + 4.6, 1e9 + 5.2};
    const std::vector<double> y = {1e9 + 1.9, 1e9 + 0.2, 1e9 + 2.4, 1e9 + 2.1, 1e9 + 5.8, 1e9 + 3.3, 1e9 + 6.5};
    CHECK_CLOSE(Correlate(x, y, Method::kPearson).r, 0.7547191079195066, 1e-14);
}

void PerfectCorrelation() {
    const std::vector<double> x = {1, 2, 3, 4, 5};
    const std::vector<double> y = {2, 4, 6, 8, 10};
    const std::vector<double> reversed = {5, 4, 3, 2, 1};
    for (const Method method : kMethods) {
        CHECK_CLOSE(Correlate(x, y, method).r, 1.0, 1e-15);
        CHECK_CLOSE(Correlate(x, reversed, method).r, -1.0, 1e-15);
    }
    CHECK(SignificanceOfR(1, 5) == 0);
    CHECK(SignificanceOfR(-1, 5) == 0);
}

void UndefinedValuesAreNaN() {
    const std::vector<double> x = {1, 2, 3, 4, 5, 6, 7};
    const std::vector<double> constant(7, 0.1);
    for (const Method method : kMethods) {
        const auto flat = Correlate(x, constant, method);
        CHECK(flat.n == 7 && std::isnan(flat.r) && std::isnan(flat.p));

        const auto empty = Correlate(std::vector<double>{}, std::vector<double>{}, method);
        CHECK(empty.n == 0 && std::isnan(empty.r) && std::isnan(empty.p));

        const auto one = Correlate(std::vector<double>{1}, std::vector<double>{2}, method);
        CHECK(one.n == 1 && std::isnan(one.r) && std::isnan(one.p));

        const auto two = Correlate(std::vector<double>{1, 2}, std::vector<double>{3, 5}, method);
        CHECK(two.n == 2 && std::isnan(two.p));
        CHECK_CLOSE(two.r, 1.0, 1e-15);
    }
    CHECK(std::isnan(SignificanceOfR(kNaN, 10)));
    CHECK(std::isnan(SignificanceOfR(0.5, 2)));
}

// 順位相関は無限大も順位として扱い、積率相関は計算しない。
void InfiniteValues() {
    const std::vector<double> x = {-kInf, 1, 2, kInf, kInf};
    const std::vector<double> finite = {-9, 1, 2, 9, 9};
    const std::vector<double> y = {1, 3, 2, 5, 4};
    CHECK(std::isnan(Correlate(x, y, Method::kPearson).r));
    CHECK(std::isnan(Correlate(x, y, Method::kPearson).p));
    for (const Method method : {Method::kSpearman, Method::kKendall}) {
        const auto actual = Correlate(x, y, method);
        const auto expected = Correlate(finite, y, method);
        CHECK(actual.r == expected.r && actual.p == expected.p);
    }
}

void LengthMismatchThrows() {
    bool thrown = false;
    try {
        Correlate(std::vector<double>{1, 2}, std::vector<double>{1}, Method::kPearson);
    } catch (const std::invalid_argument&) {
        thrown = true;
    }
    CHECK(thrown);
}

}  // namespace

int main() {
    MatchesReferenceValues();
    LargeOffsetKeepsPrecision();
    PerfectCorrelation();
    UndefinedValuesAreNaN();
    InfiniteValues();
    LengthMismatchThrows();
    return sai::test::Finish();
}
