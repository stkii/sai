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
    auto file = sai::test::OpenFixture("distance_cases.json");
    const json cases = json::parse(file);
    CHECK(cases.size() >= 60);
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

json Request(const json& rows, const json& options) {
    return {{"method", "distance"}, {"headers", {"a", "b"}}, {"rows", rows}, {"options", options}};
}

// 無限大どうしの差は定義できないため、測度や標準化によらず計算しない。
void RejectsInfinity() {
    const json rows = json::parse(R"([["1","2"],["Inf","Inf"],["3","5"]])");
    const std::string expected = "無限大を含むため距離を計算できません: a, b";
    CHECK_EQ(ErrorOf(Request(rows, json::object())), expected);
    CHECK_EQ(ErrorOf(Request(rows, {{"standardize", "range"}})), expected);
    CHECK_EQ(ErrorOf(Request(rows, {{"measure", "cosine"}})), expected);
}

// 欠測で除かれるケースの無限大は、計算に使わないので拒否しない。
void IgnoresInfinityInRemovedCases() {
    const json rows = json::parse(R"([["1","2"],["Inf",""],["3","5"]])");
    CHECK_EQ(ErrorOf(Request(rows, json::object())), std::string("(成功)"));
}

void RejectsNonNumericOrder() {
    const json rows = json::parse(R"([["1","2"],["3","5"]])");
    CHECK_EQ(ErrorOf(Request(rows, {{"measure", "minkowski"}, {"minkowskiP", "3"}})),
             std::string("Minkowski の次数 p は正の数で指定してください"));
    CHECK_EQ(ErrorOf(Request(rows, {{"measure", 1}})), std::string("未対応の測度: 1"));
}

}  // namespace

int main() {
    MatchesReferenceCases();
    RejectsInfinity();
    IgnoresInfinityInRemovedCases();
    RejectsNonNumericOrder();
    return sai::test::Finish();
}
