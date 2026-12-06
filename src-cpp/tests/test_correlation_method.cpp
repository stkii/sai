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
    auto file = sai::test::OpenFixture("correlation_cases.json");
    const json cases = json::parse(file);
    CHECK(cases.size() >= 26);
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

// 同順位のない小さな標本でも、順位相関の検定は正確検定ではなく近似を使う。
// 7 件のこのデータは、両者で星の数が変わる。両側確率は、Spearman が t 近似で 0.00045
// (正確検定では 0.0028)、Kendall が正規近似で 0.0016 (正確検定では 0.0004)。
void RankTestsUseApproximations() {
    const auto cell = [](const char* method, std::initializer_list<const char*> y) {
        json rows = json::array();
        for (const char* value : y) rows.push_back({std::to_string(rows.size() + 1), value});
        const json result = sai::Run({{"method", "correlation"},
                                      {"headers", {"x", "y"}},
                                      {"rows", rows},
                                      {"options", {{"method", method}}}});
        return result.at("sections").at(0).at("table").at("rows").at(0).at(2).get<std::string>();
    };
    CHECK_EQ(cell("spearman", {"1", "2", "3", "4", "5", "7", "6"}), std::string("0.9643***"));
    CHECK_EQ(cell("kendall", {"1", "2", "3", "4", "5", "6", "7"}), std::string("1**"));
}

void NonStringOptionIsRejected() {
    const json request = {{"method", "correlation"},
                          {"headers", {"x", "y"}},
                          {"rows", json::array()},
                          {"options", {{"method", 1}}}};
    CHECK_EQ(ErrorOf(request), std::string("未対応の相関係数: 1"));
}

}  // namespace

int main() {
    MatchesReferenceCases();
    RankTestsUseApproximations();
    NonStringOptionIsRejected();
    return sai::test::Finish();
}
