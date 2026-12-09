#include <exception>
#include <string>

#include "check.hpp"
#include "sai/engine.hpp"

using nlohmann::json;

namespace {

std::string ErrorOf(const json& request) {
    try {
        sai::Run(request);
    } catch (const std::exception& e) {
        return e.what();
    }
    return "(成功)";
}

void MatchesReferenceCases() {
    auto file = sai::test::OpenFixture("regression_cases.json");
    const json cases = json::parse(file);
    CHECK(cases.size() >= 25);
    for (const auto& item : cases) {
        const std::string name = item.at("name");
        if (item.contains("error")) {
            const std::string actual = ErrorOf(item.at("input"));
            if (actual != item.at("error").get<std::string>()) {
                sai::test::Report(__FILE__, __LINE__, name + ": " + actual);
            }
            continue;
        }
        try {
            const json actual = sai::Run(item.at("input"));
            if (actual != item.at("output")) {
                sai::test::Report(__FILE__, __LINE__,
                                  name + "\n  実際: " + actual.dump() +
                                      "\n  期待: " + item.at("output").dump());
            }
        } catch (const std::exception& e) {
            sai::test::Report(__FILE__, __LINE__, name + ": " + e.what());
        }
    }
}

json Request(const char* headers, const char* rows, const char* options) {
    return {{"method", "regression"},
            {"headers", json::parse(headers)},
            {"rows", json::parse(rows)},
            {"options", json::parse(options)}};
}

constexpr const char* kHeaders = R"(["y","a","k","d"])";
constexpr const char* kRows =
    R"([["2","1","5","2"],["4","2","5","4"],["3","3","5","6"],["7","4","5","8"],["6","5","5","10"]])";

// 除外した項は係数表に出さず、理由ごとに注記する。
void ReportsExcludedTerms() {
    const json result = sai::Run(Request(kHeaders, kRows, R"({"dependent":"y"})"));
    const json& rows = result.at("sections").at(0).at("table").at("rows");
    CHECK_EQ(rows.size(), std::size_t{2});
    CHECK_EQ(rows.at(1).at(0).get<std::string>(), std::string("a"));
    CHECK_EQ(result.at("n_note").get<std::string>(),
             std::string("値が一定のため、次の項はモデルから除外されました: k。"
                         "tolerance が基準 (0.0001) を満たさないため、"
                         "次の項はモデルから除外されました: d"));
}

void ReportsAnExactFit() {
    const json result = sai::Run(Request(R"(["y","a"])", R"([["3","1"],["5","2"],["9","4"]])",
                                         R"({"dependent":"y"})"));
    const json& slope = result.at("sections").at(0).at("table").at("rows").at(1);
    CHECK_EQ(slope.dump(), json({"a", "2", "NA", "1", "NA", "NA"}).dump());
    CHECK_EQ(result.at("n_note").get<std::string>(),
             std::string("目的変数が独立変数で完全に説明され残差がないため、"
                         "標準誤差、t値、F値、p値は計算できません"));
}

void RejectsConstantDependent() {
    CHECK_EQ(ErrorOf(Request(R"(["y","a"])", R"([["3","1"],["3","2"],["3","4"]])",
                             R"({"dependent":"y"})")),
             std::string("目的変数 'y' の値がすべて同じため、回帰分析を実行できません"));
}

void RejectsInfinity() {
    CHECK_EQ(ErrorOf(Request(R"(["y","a"])", R"([["1","1"],["Inf","2"],["3","Inf"]])",
                             R"({"dependent":"y"})")),
             std::string("無限大を含むため回帰分析を実行できません: y, a"));
    // 積があふれる交互作用も同じ。
    CHECK_EQ(ErrorOf(Request(R"(["y","a","b"])",
                             R"([["1","1e200","1e200"],["2","2e200","1e200"],["4","1","1"]])",
                             R"({"dependent":"y","interactions":[["a","b"]]})")),
             std::string("無限大を含むため回帰分析を実行できません: a × b"));
}

void RejectsInvalidOptions() {
    CHECK_EQ(ErrorOf(Request(kHeaders, kRows, R"({"dependent":"y","interactions":[["a","a"]]})")),
             std::string("交互作用の指定が不正です (異なる2変数が必要です)"));
    CHECK_EQ(ErrorOf(Request(kHeaders, kRows, R"({"dependent":"y","allInteractions":"yes"})")),
             std::string("真偽値ではないオプション: allInteractions"));
    CHECK_EQ(ErrorOf(Request(kHeaders, kRows, R"({"dependent":"y","interactions":"a"})")),
             std::string("交互作用の指定が不正です (2変数のペアが必要です)"));
}

}  // namespace

int main() {
    MatchesReferenceCases();
    ReportsExcludedTerms();
    ReportsAnExactFit();
    RejectsConstantDependent();
    RejectsInfinity();
    RejectsInvalidOptions();
    return sai::test::Finish();
}
