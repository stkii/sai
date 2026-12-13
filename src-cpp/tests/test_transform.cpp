#include <cmath>
#include <cstddef>
#include <string>

#include "check.hpp"
#include "sai/common/table.hpp"
#include "sai/engine.hpp"
#include "sai/transform/reverse.hpp"

namespace {

using nlohmann::json;

json Options(const json& columns, const json& scale_min = 1, const json& scale_max = 5) {
    return {{"columns", columns}, {"scale_min", scale_min}, {"scale_max", scale_max}};
}

std::string ErrorOf(const json& options) {
    try {
        sai::ReverseItems(options);
    } catch (const std::exception& e) {
        return e.what();
    }
    return "";
}

void TestReverses() {
    const json single = sai::ReverseItems(Options({{"Q3", {"1", "3", "5"}}}));
    CHECK_EQ(single.at("columns").at("Q3"), json({"5", "3", "1"}));
    CHECK(!single.contains("note"));

    // 複数の項目を、同じ尺度の範囲でまとめて反転する
    const json several = sai::ReverseItems(Options({{"Q3", {"1", "2"}}, {"Q7", {"6", "7"}}}, 1, 7));
    CHECK_EQ(several.at("columns").at("Q3"), json({"7", "6"}));
    CHECK_EQ(several.at("columns").at("Q7"), json({"2", "1"}));

    // 小数は、指数表記や余計な桁なしで返る (6 - 1.1 は浮動小数点では 4.9000000000000004)
    const json decimals = sai::ReverseItems(Options({{"Q3", {"1.1", "2.5"}}}));
    CHECK_EQ(decimals.at("columns").at("Q3"), json({"4.9", "3.5"}));

    // 1 行だけでも、列は配列のまま返る
    CHECK_EQ(sai::ReverseItems(Options({{"Q3", {"2"}}})).at("columns").at("Q3"), json::array({"4"}));
    // 行がないときは、空の列を返す
    CHECK_EQ(sai::ReverseItems(Options({{"Q3", json::array()}})).at("columns").at("Q3"), json::array());
}

void TestMissingValues() {
    // 空欄は反転せず空文字のまま返し、数値化の失敗には数えない
    const json blank = sai::ReverseItems(Options({{"Q3", {"1", "", nullptr, " "}}}));
    CHECK_EQ(blank.at("columns").at("Q3"), json({"5", "", "", ""}));
    CHECK(!blank.contains("note"));

    const json failed = sai::ReverseItems(Options({{"Q3", {"1", "未回答", "5"}}, {"Q5", {"NA", "NaN"}}}));
    CHECK_EQ(failed.at("columns").at("Q3"), json({"5", "", "1"}));
    CHECK_EQ(failed.at("columns").at("Q5"), json({"", ""}));
    CHECK_EQ(failed.at("note"), "数値に変換できない値は欠測として扱いました: Q3 (1件), Q5 (2件)");
}

void TestOutOfRange() {
    CHECK_EQ(ErrorOf(Options({{"Q3", {"1", "7", "9"}}})),
             "指定した尺度範囲 (1〜5) 外の値があります: Q3 (2件)");
    // 全項目分をまとめて報告し、範囲内だけの項目は出さない
    CHECK_EQ(ErrorOf(Options({{"Q3", {"7"}}, {"Q5", {"3"}}, {"Q7", {"0"}}})),
             "指定した尺度範囲 (1〜5) 外の値があります: Q3 (1件), Q7 (1件)");
    CHECK_EQ(ErrorOf(Options({{"Q3", {"Inf"}}}, 0.5, 4.5)),
             "指定した尺度範囲 (0.5〜4.5) 外の値があります: Q3 (1件)");
}

void TestInvalidOptions() {
    const json column = {{"Q3", {"1"}}};
    CHECK_EQ(ErrorOf(Options(column, 5, 5)), "尺度の最小値は最大値より小さい必要があります");
    CHECK_EQ(ErrorOf(Options(column, 5, 1)), "尺度の最小値は最大値より小さい必要があります");
    CHECK_EQ(ErrorOf(Options(column, nullptr, 5)), "尺度の最小値と最大値を数値で指定してください");
    CHECK_EQ(ErrorOf(Options(column, 1, "5")), "尺度の最小値と最大値を数値で指定してください");
    CHECK_EQ(ErrorOf(Options(json::object())), "逆転する項目が指定されていません");
    CHECK_EQ(ErrorOf({{"scale_min", 1}, {"scale_max", 5}}), "逆転する項目が指定されていません");
    CHECK_EQ(ErrorOf(Options({{"Q3", {1}}})), "セルが文字列ではありません");
}

// 範囲内の値は、min + max − x と 15 桁の範囲で同じ値になる。
void TestValuesMatchFormula() {
    constexpr double kMin = -3.5;
    constexpr double kMax = 7.25;
    constexpr std::size_t kSteps = 1000;
    constexpr double kTolerance = 1e-13;

    json cells = json::array();
    for (std::size_t i = 0; i <= kSteps; ++i) {
        const double x = kMin + (kMax - kMin) * static_cast<double>(i) / static_cast<double>(kSteps);
        cells.push_back(sai::NumberToText(x));
    }
    const json result = sai::ReverseItems(Options({{"q", cells}}, kMin, kMax));
    for (std::size_t i = 0; i <= kSteps; ++i) {
        const double x = sai::ParseNumber(cells[i].get<std::string>()).value;
        const double actual = sai::ParseNumber(result.at("columns").at("q")[i].get<std::string>()).value;
        if (std::fabs(actual - (kMin + kMax - x)) > kTolerance) {
            sai::test::Report(__FILE__, __LINE__, cells[i].get<std::string>() + " の反転が式と違う");
        }
    }
}

void TestEngineEntry() {
    const json request = {{"method", "reverse_items"}, {"options", Options({{"Q3", {"1", "5"}}})}};
    CHECK_EQ(sai::Run(request).at("columns").at("Q3"), json({"5", "1"}));
}

}  // namespace

int main() {
    TestReverses();
    TestMissingValues();
    TestOutOfRange();
    TestInvalidOptions();
    TestValuesMatchFormula();
    TestEngineEntry();
    return sai::test::Finish();
}
