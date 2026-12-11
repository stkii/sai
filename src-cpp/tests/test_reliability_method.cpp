#include <exception>
#include <string>
#include <vector>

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
    auto file = sai::test::OpenFixture("reliability_cases.json");
    const json cases = json::parse(file);
    CHECK_EQ(cases.size(), std::size_t{17});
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

// 列ごとの値から、行の並びの入力を作る。
json Request(const std::vector<std::string>& headers,
             const std::vector<std::vector<std::string>>& columns, const json& options) {
    json rows = json::array();
    for (std::size_t i = 0; i < columns.at(0).size(); ++i) {
        json row = json::array();
        for (const auto& column : columns) row.push_back(column[i]);
        rows.push_back(std::move(row));
    }
    return {{"method", "reliability"}, {"headers", headers}, {"rows", rows}, {"options", options}};
}

const std::vector<std::string> kA = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "10"};
const std::vector<std::string> kB = {"2", "1", "4", "3", "7", "5", "6", "9", "8", "10"};
const std::vector<std::string> kC = {"3", "1", "2", "6", "4", "5", "9", "7", "10", "8"};
const std::vector<std::string> kD = {"2", "3", "1", "4", "6", "5", "8", "10", "7", "9"};
// kD を逆転し忘れた状態
const std::vector<std::string> kReversed = {"-2", "-3", "-1", "-4",  "-6",
                                            "-5", "-8", "-10", "-7", "-9"};
const json kOmega = {{"coefficient", "omega"}};
const json kAlpha = {{"coefficient", "alpha"}};

std::string Cell(const json& result) {
    return result.at("sections").at(0).at("table").at("rows").at(0).at(1);
}

// 逆転し忘れた項目があっても、定義式の値を表示し、項目名を挙げて通知する。
void ShowsOmegaAndNamesTheReversedItem() {
    const json result =
        sai::Run(Request({"a", "b", "c", "d"}, {kA, kB, kC, kReversed}, kOmega));
    CHECK(std::stod(Cell(result)) > 1);
    const std::string note = result.value("n_note", "");
    CHECK(note.starts_with(
        "他の項目との間に負の相関がある項目があります: d。逆転項目の処理を確認してください"));
    CHECK(note.find("1を超える ω があります") != std::string::npos);
}

void DoesNotWarnWhenItemsAgree() {
    const json result = sai::Run(Request({"a", "b", "c", "d"}, {kA, kB, kC, kD}, kOmega));
    CHECK(std::stod(Cell(result)) <= 1);
    CHECK(!result.contains("n_note"));
}

// 3 項目のうち 2 項目の組だけが負になると、根号の中が負になって計算できない。
void ReportsAnOmegaThatCannotBeComputed() {
    const std::vector<std::string> x = {"1", "2", "3", "4", "5", "6"};
    const std::vector<std::string> y = {"4", "6", "2", "3", "5", "7"};
    const std::vector<std::string> z = {"1", "2", "6", "5", "4", "3"};
    const json result = sai::Run(Request({"x", "y", "z"}, {x, y, z}, kOmega));
    CHECK_EQ(Cell(result), "NA");
    const std::string note = result.value("n_note", "");
    CHECK(note.find("負の相関がある項目があります") != std::string::npos);
    CHECK(note.find("NA にしています") != std::string::npos);
}

// α は負の相関があっても定義どおりに下がるため、注記しない。
void AlphaDoesNotWarnAboutNegativeCorrelations() {
    const json result =
        sai::Run(Request({"a", "b", "c", "d"}, {kA, kB, kC, kReversed}, kAlpha));
    CHECK(!result.contains("n_note"));
}

void ReportsAnAlphaWithoutScaleVariance() {
    const std::vector<std::string> negated = {"-1", "-2", "-3", "-4", "-5",
                                              "-6", "-7", "-8", "-9", "-10"};
    const json result = sai::Run(Request({"a", "n"}, {kA, negated}, kAlpha));
    CHECK_EQ(Cell(result), "NA");
    CHECK_EQ(result.value("n_note", ""),
             "合計得点の分散が0になるため、α が計算できない箇所は NA にしています");
}

void RejectsMissingOptionsAndInfinity() {
    CHECK_EQ(ErrorOf(Request({"a", "b"}, {kA, kB}, json::object())),
             "信頼性係数が指定されていません");
    std::vector<std::string> infinite = kB;
    infinite[0] = "Inf";
    CHECK_EQ(ErrorOf(Request({"a", "b"}, {kA, infinite}, kAlpha)),
             "無限大を含むため信頼性分析を実行できません: b");
}

}  // namespace

int main() {
    MatchesReferenceCases();
    ShowsOmegaAndNamesTheReversedItem();
    DoesNotWarnWhenItemsAgree();
    ReportsAnOmegaThatCannotBeComputed();
    AlphaDoesNotWarnAboutNegativeCorrelations();
    ReportsAnAlphaWithoutScaleVariance();
    RejectsMissingOptionsAndInfinity();
    return sai::test::Finish();
}
