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

json Request(const json& headers, const json& rows, const json& options = json::object()) {
    return {{"method", "describe"}, {"headers", headers}, {"rows", rows}, {"options", options}};
}

json Column(std::initializer_list<const char*> cells) {
    json rows = json::array();
    for (const char* cell : cells) rows.push_back(json::array({cell}));
    return rows;
}

void MatchesReferenceCases() {
    auto file = sai::test::OpenFixture("describe_cases.json");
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

void VarianceBelowFloorIsReported() {
    const json options = {{"extras", {{"skewness", true}, {"kurtosis", true}}}};
    const json result =
        sai::Run(Request({"x"}, Column({"0", "1e-11", "2e-11", "5e-11", "9e-11"}), options));
    const json row = result.at("sections").at(0).at("table").at("rows").at(0);
    CHECK_EQ(row.at(7), "NA");
    CHECK_EQ(row.at(8), "NA");
    CHECK_EQ(result.value("n_note", ""), "分散が 1e-20 未満の変数は歪度・尖度を計算していません: x");

    // 歪度・尖度を求めていなければ通知することがない
    CHECK(!sai::Run(Request({"x"}, Column({"0", "1e-11", "2e-11"}))).contains("n_note"));
}

// 逐次計算の丸め誤差で表示が誤る既知の例。正しい表示は平均 "3.688"、歪度 "0"。
// 暫定平均法を使う限り残るため、現状の出力を固定して、変わったことを検知する。
void KnownRoundingErrorsOfProvisionalMeans() {
    const json options = {{"extras", {{"skewness", true}}}};
    const auto row = [&](std::initializer_list<const char*> cells) {
        return sai::Run(Request({"x"}, Column(cells), options))
            .at("sections").at(0).at("table").at("rows").at(0);
    };
    // 合計 59、N = 16 で、正確な平均は 3.6875
    CHECK_EQ(
        row({"5", "5", "1", "2", "5", "4", "5", "5", "4", "2", "5", "4", "4", "3", "4", "1"}).at(2),
        "3.687");
    // 平均 3 について左右対称で、正確な歪度は 0
    CHECK_EQ(row({"1", "1", "3", "5", "5"}).at(7), "1.85e-16");
}

void RejectsAmbiguousInput() {
    const json rows = Column({"1", "2"});
    CHECK_EQ(ErrorOf(Request({"x"}, rows, {{"extras", {{"skewness", "yes"}}}})),
             "真偽値ではないオプション: extras.skewness");
    CHECK_EQ(ErrorOf(Request({"x", "x"}, json::array())), "列名が重複しています: x");
    CHECK_EQ(ErrorOf(Request({"x"}, json::array({json::array({1})}))), "セルが文字列ではありません");
    json unsupported = Request({"x"}, rows);
    unsupported["method"] = "reliability";
    CHECK_EQ(ErrorOf(unsupported), "未対応の分析メソッド: reliability");
}

}  // namespace

int main() {
    MatchesReferenceCases();
    VarianceBelowFloorIsReported();
    KnownRoundingErrorsOfProvisionalMeans();
    RejectsAmbiguousInput();
    return sai::test::Finish();
}
