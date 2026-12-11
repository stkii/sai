#include <cmath>
#include <cstdlib>
#include <exception>
#include <string>

#include "check.hpp"
#include "sai/engine.hpp"

using nlohmann::json;

namespace {

// 主因子法の回転なしは R と同じ計算。表の値は有効 4 桁なので、丸めの差だけを認める。
constexpr double kSameAlgorithm = 1e-3;
// 回転の打ち切り条件と、最尤法・最小二乗法の最適化の方法は R と違う。
constexpr double kDifferentAlgorithm = 1e-2;

std::string ErrorOf(const json& request) {
    try {
        sai::Run(request);
    } catch (const std::exception& e) {
        return e.what();
    }
    return "(成功)";
}

// 強調の印を除いたセルが、全体として数値なら true。
bool ParseCell(std::string text, double& value) {
    if (text.starts_with("**")) text = text.substr(2, text.size() - 4);
    if (text.empty()) return false;
    char* end = nullptr;
    value = std::strtod(text.c_str(), &end);
    return end == text.c_str() + text.size();
}

bool CellsAgree(const std::string& actual, const std::string& expected, double tolerance) {
    double a = 0;
    double e = 0;
    if (ParseCell(actual, a) && ParseCell(expected, e)) return std::fabs(a - e) <= tolerance;
    return actual == expected;
}

void CompareSections(const std::string& name, const json& actual, const json& expected,
                     double tolerance) {
    const auto fail = [&](const std::string& what) {
        sai::test::Report(__FILE__, __LINE__, name + ": " + what);
    };
    if (actual.size() != expected.size()) return fail("節の数が違います");
    for (std::size_t s = 0; s < expected.size(); ++s) {
        const json& a = actual.at(s);
        const json& e = expected.at(s);
        if (a.at("title") != e.at("title")) return fail("節の見出し: " + a.at("title").dump());
        const json& at = a.at("table");
        const json& et = e.at("table");
        if (at.at("headers") != et.at("headers")) return fail("列の見出し: " + at.dump());
        if (at.value("note", "") != et.value("note", "")) return fail("表の注記: " + at.dump());
        if (at.at("rows").size() != et.at("rows").size()) return fail("行の数: " + at.dump());
        for (std::size_t i = 0; i < et.at("rows").size(); ++i) {
            const json& row = at.at("rows").at(i);
            const json& reference = et.at("rows").at(i);
            if (row.size() != reference.size()) return fail("列の数: " + row.dump());
            for (std::size_t j = 0; j < reference.size(); ++j) {
                if (CellsAgree(row.at(j), reference.at(j), tolerance)) continue;
                fail(e.at("title").get<std::string>() + " 実際 " + row.dump() + " 期待 " +
                     reference.dump());
                break;
            }
        }
    }
}

void MatchesReferenceCases() {
    auto file = sai::test::OpenFixture("factor_cases.json");
    const json cases = json::parse(file);
    CHECK_EQ(cases.size(), std::size_t{19});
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
            const json& expected = item.at("output");
            const json& options = item.at("input").at("options");
            const bool same = options.at("method") == "PAF" && options.at("rotation") == "none";
            CompareSections(name, actual.at("sections"), expected.at("sections"),
                            same ? kSameAlgorithm : kDifferentAlgorithm);
            CHECK_EQ(actual.at("n"), expected.at("n"));
            CHECK_EQ(actual.value("n_note", ""), expected.value("n_note", ""));
        } catch (const std::exception& e) {
            sai::test::Report(__FILE__, __LINE__, name + ": " + e.what());
        }
    }
}

// 列ごとの値から、行の並びの入力を作る。
json Request(const std::vector<std::string>& headers,
             const std::vector<std::vector<double>>& columns, const json& options) {
    json rows = json::array();
    for (std::size_t i = 0; i < columns.at(0).size(); ++i) {
        json row = json::array();
        for (const auto& column : columns) row.push_back(std::to_string(column[i]));
        rows.push_back(std::move(row));
    }
    return {{"method", "factor"}, {"headers", headers}, {"rows", rows}, {"options", options}};
}

json Options(const char* method, std::size_t factors, const char* rotation) {
    return {{"method", method},     {"nfactorsMode", "fixed"}, {"nfactors", factors},
            {"rotation", rotation}, {"na", "complete.obs"},    {"sortByFactor", false}};
}

const std::vector<double> kA = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
const std::vector<double> kB = {2, 1, 4, 3, 7, 5, 6, 9, 8, 12, 10, 11};
const std::vector<double> kC = {3, 1, 2, 6, 4, 5, 9, 7, 11, 8, 12, 10};
const std::vector<double> kD = {5, 3, 1, 2, 4, 8, 6, 10, 7, 9, 12, 11};

void ReportsThatOneFactorIsNotRotated() {
    const json result =
        sai::Run(Request({"a", "b", "c", "d"}, {kA, kB, kC, kD}, Options("PAF", 1, "promax")));
    CHECK_EQ(result.at("sections").size(), std::size_t{3});
    CHECK_EQ(result.at("sections").at(1).at("title"), "因子行列");
    CHECK(result.value("n_note", "").find("因子が1つのため、回転していません") != std::string::npos);
}

// 因子が 1 つなら、寄与率は負荷量の二乗和を変数の数で割った値で、累積寄与率も同じになる。
void ReportsTheVarianceOfASingleFactor() {
    const json result =
        sai::Run(Request({"a", "b", "c", "d"}, {kA, kB, kC, kD}, Options("PAF", 1, "none")));
    double squares = 0;
    for (const auto& row : result.at("sections").at(1).at("table").at("rows")) {
        double loading = 0;
        CHECK(ParseCell(row.at(1), loading));
        squares += loading * loading;
    }
    const json& rows = result.at("sections").at(2).at("table").at("rows");
    double sum = 0;
    double proportion = 0;
    CHECK(ParseCell(rows.at(0).at(1), sum));
    CHECK(ParseCell(rows.at(1).at(1), proportion));
    CHECK(std::fabs(sum - squares) < 5e-3);
    CHECK(std::fabs(proportion - squares / 4) < 1e-3);
    CHECK_EQ(rows.at(2).at(1), rows.at(1).at(1));
}

void ReportsMoreFactorsThanCanBeIdentified() {
    const json result =
        sai::Run(Request({"a", "b", "c", "d"}, {kA, kB, kC, kD}, Options("PAF", 2, "none")));
    CHECK(result.value("n_note", "").find("推定可能な上限 (1) を超えています") !=
          std::string::npos);
}

// 1 つの変数がほぼ因子そのもので、共通性が 1 に達する相関の形。結果は出して、通知する。
// 最尤法は独自分散が 0 に向かい、当てはまりを改善できなくなって打ち切る。
void ReportsHeywoodCasesAlongWithTheResult() {
    const std::vector<double> x = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    const std::vector<double> y = {1, 3, 2, 4, 6, 5, 7, 9, 8, 10, 12, 11};
    const std::vector<double> z = {2, 1, 3, 5, 4, 6, 8, 7, 9, 11, 10, 12};
    const std::vector<double> w = {4, 1, 6, 2, 3, 9, 5, 12, 7, 8, 11, 10};
    const std::string heywood =
        "共通性が1に達したか超えた変数があります (Heywood ケース): x。"
        "結果は解釈できない可能性があります";
    const std::string stopped =
        "当てはまりをそれ以上改善できないため、因子の抽出を打ち切りました。"
        "結果は解釈できない可能性があります。";
    const auto run = [&](const char* method) {
        return sai::Run(
            Request({"x", "y", "z", "w"}, {x, y, z, w}, Options(method, 1, "none")));
    };
    for (const char* method : {"PAF", "ML", "ULS"}) {
        CHECK_EQ(run(method).at("sections").size(), std::size_t{3});
    }
    CHECK_EQ(run("PAF").value("n_note", ""), heywood);
    CHECK_EQ(run("ULS").value("n_note", ""), heywood);
    CHECK_EQ(run("ML").value("n_note", ""), stopped + heywood);
}

void RejectsUnusableData() {
    const std::vector<double> constant(12, 3.0);
    CHECK_EQ(ErrorOf(Request({"a", "b", "k"}, {kA, kB, constant}, Options("PAF", 1, "none"))),
             "値がすべて同じ変数は因子分析に使えません: k");
    std::vector<double> sum = kA;
    for (std::size_t i = 0; i < sum.size(); ++i) sum[i] += kB[i];
    for (const char* method : {"PAF", "ML", "ULS"}) {
        const std::string error =
            ErrorOf(Request({"a", "b", "c", "s"}, {kA, kB, kC, sum}, Options(method, 1, "none")));
        CHECK(error.starts_with("相関行列が特異か正定値ではないため"));
    }
}

// 指定がないオプションを、既定値で補わない。
void RejectsMissingOrInvalidOptions() {
    const auto error = [](const char* key, const json& value) {
        json options = Options("PAF", 1, "none");
        if (value.is_null()) {
            options.erase(key);
        } else {
            options[key] = value;
        }
        return ErrorOf(Request({"a", "b", "c"}, {kA, kB, kC}, options));
    };
    CHECK_EQ(error("method", nullptr), "抽出法が指定されていません");
    CHECK_EQ(error("rotation", nullptr), "回転が指定されていません");
    CHECK_EQ(error("na", nullptr), "欠測値の扱いが指定されていません");
    CHECK_EQ(error("nfactorsMode", nullptr), "因子数の決め方が指定されていません");
    CHECK_EQ(error("nfactorsMode", "auto"), "未対応の因子数の決め方: auto");
    CHECK_EQ(error("nfactors", nullptr), "因子数が指定されていません");
    CHECK_EQ(error("nfactors", 1.5), "因子数は整数で指定してください");
    CHECK_EQ(error("nfactors", 3), "因子数は変数の数 (3) より少なく指定してください");
    CHECK_EQ(error("nfactors", 1e300), "因子数が大きすぎます");
    CHECK_EQ(error("sortByFactor", "yes"), "真偽値ではないオプション: sortByFactor");
}

}  // namespace

int main() {
    MatchesReferenceCases();
    ReportsThatOneFactorIsNotRotated();
    ReportsTheVarianceOfASingleFactor();
    ReportsMoreFactorsThanCanBeIdentified();
    ReportsHeywoodCasesAlongWithTheResult();
    RejectsUnusableData();
    RejectsMissingOrInvalidOptions();
    return sai::test::Finish();
}
