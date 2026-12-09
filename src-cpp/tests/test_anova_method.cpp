#include <exception>
#include <set>
#include <string>
#include <vector>

#include "check.hpp"
#include "sai/engine.hpp"

using nlohmann::json;

namespace {

using Row = std::vector<std::string>;

json Request(const std::vector<std::string>& headers, const std::vector<Row>& rows,
             const json& options) {
    json cells = json::array();
    for (const auto& row : rows) {
        json cell_row = json::array();
        for (const auto& value : row) {
            // 空文字は「値がない」セルにする (読込元の空欄と同じ)
            cell_row.push_back(value == "NULL" ? json(nullptr) : json(value));
        }
        cells.push_back(std::move(cell_row));
    }
    return {{"method", "anova"}, {"headers", headers}, {"rows", std::move(cells)}, {"options", options}};
}

std::string ErrorOf(const json& request) {
    try {
        sai::Run(request);
    } catch (const std::exception& e) {
        return e.what();
    }
    return "(成功)";
}

const json& TableOf(const json& result, std::size_t section) {
    return result.at("sections").at(section).at("table");
}

std::vector<std::string> Column(const json& table, std::size_t index) {
    std::vector<std::string> out;
    for (const auto& row : table.at("rows")) out.push_back(row.at(index).get<std::string>());
    return out;
}

bool Contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

std::string NoteOf(const json& result) { return result.value("n_note", ""); }

// 3 水準の被験者間データ (各 3 件)
std::vector<Row> OneWayRows() {
    return {{"A", "4"}, {"A", "5"}, {"A", "7"}, {"B", "6"}, {"B", "8"}, {"B", "9"},
            {"C", "1"}, {"C", "3"}, {"C", "2"}};
}

const json kOneWay = {{"dependent", "y"}, {"factors", json::array({"g"})}};

// 被験者 s1..s5 × 条件 pre / mid / post
std::vector<Row> RepeatedRows() {
    const std::vector<std::vector<double>> scores = {
        {5, 6, 9}, {4, 7, 8}, {6, 6, 11}, {5, 8, 9}, {7, 7, 12}};
    std::vector<Row> rows;
    for (std::size_t i = 0; i < scores.size(); ++i) {
        const std::vector<std::string> conditions = {"pre", "mid", "post"};
        for (std::size_t c = 0; c < conditions.size(); ++c) {
            rows.push_back({"s" + std::to_string(i + 1), conditions[c], std::to_string(scores[i][c])});
        }
    }
    return rows;
}

const std::vector<std::string> kRepeatedHeaders = {"subj", "cond", "y"};
const json kRepeated = {{"design", "within"}, {"dependent", "y"}, {"factors", json::array({"cond"})},
                        {"subject", "subj"}};

// R の実行結果と、表と n が一致する。注記が付く場合は注記も一致する。
void MatchesReferenceCases() {
    auto file = sai::test::OpenFixture("anova_cases.json");
    const json cases = json::parse(file);
    CHECK(cases.size() >= 20);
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
            if (actual.at("sections").at(0) != expected.at("sections").at(0) ||
                actual.at("n") != expected.at("n") || NoteOf(actual) != NoteOf(expected)) {
                sai::test::Report(__FILE__, __LINE__,
                                  name + "\n  実際: " + actual.at("sections").at(0).dump() + " n=" +
                                      actual.at("n").dump() + " " + NoteOf(actual) +
                                      "\n  期待: " + expected.at("sections").at(0).dump() + " n=" +
                                      expected.at("n").dump() + " " + NoteOf(expected));
            }
        } catch (const std::exception& e) {
            sai::test::Report(__FILE__, __LINE__, name + ": " + e.what());
        }
    }
}

// 要因・被験者 ID の空セルと空白は欠測で、群にも被験者にもしない。
void TreatsBlankLabelsAsMissing() {
    const json options = {{"dependent", "y"}, {"factors", json::array({"g"})}};
    const json with_blank = sai::Run(Request(
        {"g", "y"}, {{"A", "1"}, {"A", "2"}, {"B", "4"}, {"B", "5"}, {"", "100"}, {"  ", "110"}, {"NULL", "7"}},
        options));
    const json clean = sai::Run(Request({"g", "y"}, {{"A", "1"}, {"A", "2"}, {"B", "4"}, {"B", "5"}}, options));
    CHECK_EQ(with_blank.at("sections").at(0), clean.at("sections").at(0));
    CHECK_EQ(with_blank.at("n"), 4);
    CHECK(Contains(NoteOf(with_blank), "3件"));

    // 被験者 ID が空の行を、同じ 1 人の被験者にまとめない
    std::vector<Row> rows = RepeatedRows();
    rows[0][0] = "";
    rows[1][0] = " ";
    std::vector<Row> rest(rows.begin() + 2, rows.end());
    const json actual = sai::Run(Request(kRepeatedHeaders, rows, kRepeated));
    const json reference = sai::Run(Request(kRepeatedHeaders, rest, kRepeated));
    CHECK_EQ(actual.at("sections"), reference.at("sections"));
    // s1 は 1 条件だけになるので、被験者ごと除外される (空 ID の 2 件は別の理由)
    CHECK_EQ(actual.at("n"), 12);
    CHECK(Contains(NoteOf(actual), "2件"));
    CHECK(Contains(NoteOf(actual), "被験者1人"));
}

// 要因の列は数値化しないため、文字の水準名が「数値に変換できない値」と通知されない。
void DoesNotReportFactorLabelsAsCoercionFailures() {
    const json result = sai::Run(Request({"g", "y"}, OneWayRows(), kOneWay));
    CHECK_EQ(NoteOf(result), std::string(""));

    std::vector<Row> rows = OneWayRows();
    rows[0][1] = "欠測";
    rows[3][1] = "n/a";
    const json noted = sai::Run(Request({"g", "y"}, rows, kOneWay));
    CHECK_EQ(NoteOf(noted),
             std::string("リストワイズ削除により、2件の観測が除外されました。"
                         "数値に変換できない値は欠測として扱いました: y (2件)"));
    CHECK_EQ(noted.at("n"), 7);
    // 失敗してエラーになるときも、原因になりうる数値化の失敗を添える。
    const std::string error = ErrorOf(Request({"g", "y"}, {{"A", "x"}, {"B", "y"}}, kOneWay));
    CHECK(Contains(error, "有効な観測が不足しています"));
    CHECK(Contains(error, "y (2件)"));
}

void BetweenTableHasTermRowsAndErrorRow() {
    const json result = sai::Run(Request({"g", "y"}, OneWayRows(), kOneWay));
    CHECK_EQ(result.at("sections").size(), std::size_t{1});
    CHECK_EQ(result.at("sections").at(0).at("title"), "分散分析表");
    const json& table = TableOf(result, 0);
    CHECK_EQ(table.at("headers"), json::array({"項", "Df", "平方和", "平均平方", "F値", "p値"}));
    CHECK_EQ(Column(table, 0), (std::vector<std::string>{"g", "誤差"}));
    // 群の平均 5.333, 7.667, 2、全体の平均 5: SS = 3 (0.111 + 7.111 + 9) = 48.67
    CHECK_EQ(table.at("rows").at(0).at(2), "48.67");
    CHECK_EQ(table.at("rows").at(1).at(1), "6");
    CHECK_EQ(table.at("rows").at(1).at(4), "—");
    CHECK_EQ(table.at("rows").at(1).at(5), "—");
}

// 空のセルがあると、検定できる範囲に自由度が減ることを、行と注記で伝える。
void ExplainsEmptyCells() {
    const std::vector<Row> rows = {{"a1", "b1", "1"}, {"a1", "b1", "3"}, {"a1", "b2", "2"}, {"a1", "b2", "6"},
                                   {"a2", "b1", "4"}, {"a2", "b1", "5"}, {"a2", "b1", "7"}};
    const json result = sai::Run(Request({"a", "b", "y"}, rows,
                                         {{"dependent", "y"}, {"factors", json::array({"a", "b"})}}));
    const json& table = TableOf(result, 0);
    CHECK_EQ(Column(table, 0), (std::vector<std::string>{"a", "b", "a:b", "誤差"}));
    CHECK_EQ(table.at("rows").at(0).at(1), "1");
    CHECK_EQ(table.at("rows").at(0).at(2), "13.33");
    // 検定できない効果の行は、自由度 0、平方和 0 で、平均平方・F値・p値は計算しない
    CHECK_EQ(table.at("rows").at(2), json::array({"a:b", "0", "0", "—", "—", "—"}));
    CHECK(Contains(NoteOf(result), "観測のないセルが1個"));
    CHECK(Contains(NoteOf(result), "検定できない効果 (自由度 0): a:b"));
}

void ExplainsMissingErrorVariance() {
    // 各セルが 1 件で、誤差の自由度が 0
    const std::vector<Row> rows = {{"a1", "b1", "1"}, {"a1", "b2", "2"}, {"a2", "b1", "4"}, {"a2", "b2", "8"}};
    const json result = sai::Run(Request({"a", "b", "y"}, rows,
                                         {{"dependent", "y"}, {"factors", json::array({"a", "b"})}}));
    const json& table = TableOf(result, 0);
    CHECK_EQ(table.at("rows").at(3).at(1), "0");
    CHECK_EQ(table.at("rows").at(0).at(4), "—");
    CHECK(Contains(NoteOf(result), "誤差の自由度が0"));
    // 誤差の分散が 0 (どのセルも内部で同じ値) のときも F値を作らない
    const std::vector<Row> flat = {{"a1", "3"}, {"a1", "3"}, {"a2", "5"}, {"a2", "5"}};
    const json zero = sai::Run(Request({"a", "y"}, flat, {{"dependent", "y"}, {"factors", "a"}}));
    CHECK_EQ(TableOf(zero, 0).at("rows").at(0).at(4), "—");
    CHECK(Contains(NoteOf(zero), "誤差の平均平方が0"));
}

void RepeatedMeasuresReturnsThreeSections() {
    const json result = sai::Run(Request(kRepeatedHeaders, RepeatedRows(), kRepeated));
    CHECK_EQ(result.at("sections").size(), std::size_t{3});
    CHECK_EQ(result.at("sections").at(0).at("title"), "分散分析表 (反復測定)");
    CHECK_EQ(result.at("sections").at(1).at("title"), "球面性の検定 (反復測定)");
    CHECK_EQ(result.at("sections").at(2).at("title"), "自由度の補正 (反復測定)");
    CHECK_EQ(result.at("n"), 15);
    CHECK(Contains(NoteOf(result), "反復測定デザインのため"));
    CHECK(!Contains(NoteOf(result), "リストワイズ"));

    const json& main = TableOf(result, 0);
    CHECK_EQ(main.at("headers"), json::array({"層", "項", "Df", "平方和", "平均平方", "F値", "p値"}));
    const std::vector<std::string> strata = Column(main, 0);
    CHECK_EQ(std::set<std::string>(strata.begin(), strata.end()),
             (std::set<std::string>{"被験者間", "被験者内 (cond)"}));
    // 誤差の行は F値と p値を持たない。項名は桁揃えの空白を含まない。
    for (const auto& row : main.at("rows")) {
        CHECK(!Contains(row.at(0), "Error"));
        CHECK(row.at(1).get<std::string>().front() != ' ');
        if (row.at(1) == "誤差") {
            CHECK_EQ(row.at(5), "—");
            CHECK_EQ(row.at(6), "—");
        }
    }
    CHECK_EQ(Column(main, 1), (std::vector<std::string>{"誤差", "cond", "誤差"}));
}

void SphericityAndCorrectionTables() {
    const json result = sai::Run(Request(kRepeatedHeaders, RepeatedRows(), kRepeated));
    const json& sphericity = TableOf(result, 1);
    CHECK_EQ(sphericity.at("headers").size(), std::size_t{8});
    CHECK_EQ(sphericity.at("rows").size(), std::size_t{1});
    const json& row = sphericity.at("rows").at(0);
    CHECK_EQ(row.at(0), "cond");
    CHECK_EQ(row.at(3), "2");  // 3 条件の対比は 2 つ。f = 2 * 3 / 2 - 1
    const double gg = std::stod(row.at(5).get<std::string>());
    const double hf = std::stod(row.at(6).get<std::string>());
    CHECK(gg > 0.5 && gg <= 1);
    CHECK(hf >= gg && hf <= 1);
    CHECK_EQ(row.at(7), "0.5");  // 下限は 1 / d

    const json& correction = TableOf(result, 2);
    CHECK_EQ(correction.at("headers").size(), std::size_t{8});
    // 効果の 3 行と、誤差の 3 行
    CHECK_EQ(Column(correction, 2), (std::vector<std::string>{"Greenhouse–Geisser", "Huynh–Feldt", "下限",
                                                              "Greenhouse–Geisser", "Huynh–Feldt", "下限"}));
    CHECK_EQ(Column(correction, 1), (std::vector<std::string>{"cond", "cond", "cond", "誤差", "誤差", "誤差"}));
    // 下限の自由度は d / d = 1 と 8 × 0.5 = 4。
    CHECK_EQ(correction.at("rows").at(2).at(3), "1");
    CHECK_EQ(correction.at("rows").at(5).at(3), "4");
    // 平方和と F値は補正しても変わらない。
    CHECK_EQ(correction.at("rows").at(0).at(4), TableOf(result, 0).at("rows").at(1).at(3));
    CHECK_EQ(correction.at("rows").at(0).at(6), TableOf(result, 0).at("rows").at(1).at(5));
    // 自由度を減らすほど p 値は大きくなる。
    const auto p = [&](std::size_t i) {
        const std::string cell = correction.at("rows").at(i).at(7);
        return cell.rfind("<", 0) == 0 ? 0.0 : std::stod(cell);
    };
    CHECK(p(2) >= p(0));
}

// 水準が 2 つの要因は、球面性の検定が定義されない (W = 1、自由度 0)。補正しても自由度は変わらない。
void TwoLevelFactorHasNoSphericityTest() {
    std::vector<Row> rows;
    const std::vector<std::vector<std::string>> scores = {{"1", "4"}, {"2", "4"}, {"3", "7"}, {"2", "6"}};
    for (std::size_t i = 0; i < scores.size(); ++i) {
        rows.push_back({"s" + std::to_string(i), "pre", scores[i][0]});
        rows.push_back({"s" + std::to_string(i), "post", scores[i][1]});
    }
    const json result = sai::Run(Request(kRepeatedHeaders, rows, kRepeated));
    CHECK_EQ(TableOf(result, 1).at("rows").at(0), json::array({"cond", "1", "0", "0", "—", "1", "1", "1"}));
    const json& correction = TableOf(result, 2);
    CHECK_EQ(correction.at("rows").at(0).at(3), "1");
    CHECK_EQ(correction.at("rows").at(0).at(7), correction.at("rows").at(2).at(7));
}

// 被験者が少ない (n - 1 < d) と、誤差の SSCP が特異で W を計算できない。自由度は定義どおり出し、注記で伝える。
void ExplainsWhenSphericityCannotBeTested() {
    const std::vector<Row> rows = {{"s1", "a", "1"}, {"s1", "b", "3"}, {"s1", "c", "2"}, {"s1", "d", "5"},
                                   {"s2", "a", "2"}, {"s2", "b", "2"}, {"s2", "c", "4"}, {"s2", "d", "3"},
                                   {"s3", "a", "4"}, {"s3", "b", "1"}, {"s3", "c", "3"}, {"s3", "d", "6"}};
    const json result = sai::Run(Request(kRepeatedHeaders, rows, kRepeated));
    const json& row = TableOf(result, 1).at("rows").at(0);
    CHECK_EQ(row.at(1), "—");
    CHECK_EQ(row.at(2), "—");
    CHECK_EQ(row.at(3), "5");  // m = 3 の f = 3 * 4 / 2 - 1
    CHECK_EQ(row.at(4), "—");
    CHECK(Contains(NoteOf(result), "球面性の検定を計算できない効果があります"));

    // どの被験者でも条件間の差が一定 (誤差が 0) のときも、同じく伝える。
    std::vector<Row> flat;
    for (std::size_t i = 0; i < 6; ++i) {
        const double base = static_cast<double>((i * 7) % 5);
        for (std::size_t c = 0; c < 3; ++c) {
            flat.push_back({"s" + std::to_string(i), std::string(1, static_cast<char>('a' + c)),
                            std::to_string(base + static_cast<double>(c))});
        }
    }
    const json constant = sai::Run(Request(kRepeatedHeaders, flat, kRepeated));
    const json& constant_row = TableOf(constant, 1).at("rows").at(0);
    CHECK_EQ(constant_row.at(1), "—");
    CHECK_EQ(constant_row.at(3), "2");
    CHECK(Contains(NoteOf(constant), "球面性の検定を計算できない効果があります"));
    CHECK(Contains(NoteOf(constant), "誤差の平方和が0"));
}

// SPSS と同じく、条件の観測が揃っていない被験者は、被験者ごと外す。除外は注記で伝える。
void ExcludesSubjectsWithIncompleteConditions() {
    std::vector<Row> rows = RepeatedRows();
    rows.erase(rows.begin() + 4);  // s2 の mid
    std::vector<Row> without_s2;
    for (const auto& row : rows) {
        if (row[0] != "s2") without_s2.push_back(row);
    }
    const json actual = sai::Run(Request(kRepeatedHeaders, rows, kRepeated));
    const json reference = sai::Run(Request(kRepeatedHeaders, without_s2, kRepeated));
    CHECK_EQ(actual.at("sections"), reference.at("sections"));
    CHECK_EQ(actual.at("n"), 12);
    CHECK(Contains(NoteOf(actual), "条件の観測が揃っていない被験者1人 (2件の観測)"));
    CHECK(!Contains(NoteOf(reference), "揃っていない"));
}

// 1 つの条件に 2 件以上あっても、平均などをとらずに止める。
void RejectsDuplicateObservations() {
    std::vector<Row> rows = RepeatedRows();
    rows.push_back({"s3", "mid", "10"});
    const std::string error = ErrorOf(Request(kRepeatedHeaders, rows, kRepeated));
    CHECK(Contains(error, "被験者 's3' の条件 (cond=mid) に観測が2件以上あります"));
}

void RejectsFactorWithOneLevelAndTooFewSubjects() {
    std::vector<Row> one_level;
    for (std::size_t i = 0; i < 4; ++i) one_level.push_back({"s" + std::to_string(i), "pre", "1"});
    CHECK(Contains(ErrorOf(Request(kRepeatedHeaders, one_level, kRepeated)),
                   "被験者内要因 'cond' の水準が2つ未満です"));

    const std::vector<Row> single = {{"s1", "pre", "1"}, {"s1", "post", "2"}};
    CHECK(Contains(ErrorOf(Request(kRepeatedHeaders, single, kRepeated)), "有効な観測が不足しています"));

    // 条件がそろった被験者がいない
    const std::vector<Row> scattered = {{"s1", "pre", "1"}, {"s2", "post", "2"}, {"s3", "pre", "3"}};
    CHECK(Contains(ErrorOf(Request(kRepeatedHeaders, scattered, kRepeated)), "有効な観測が不足しています"));
}

// ワイド形式は、同じ内容の長い形式と同じ表になる。
void WideMatchesLong() {
    const std::vector<std::string> headers = {"T1", "T2", "T3"};
    const std::vector<Row> wide = {{"5", "6", "9"}, {"4", "7", "8"}, {"6", "6", "11"}, {"5", "8", "9"}, {"7", "7", "12"}};
    const json options = {{"design", "within"}, {"dataLayout", "wide"},
                          {"conditions", json::array({"T1", "T2", "T3"})}, {"factorName", "cond"}};
    const json from_wide = sai::Run(Request(headers, wide, options));
    const json from_long = sai::Run(Request(kRepeatedHeaders, RepeatedRows(), kRepeated));
    // 被験者名が違うため層の名前は同じで、数値の列だけを比べる
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK_EQ(TableOf(from_wide, i).at("rows"), TableOf(from_long, i).at("rows"));
    }
    CHECK_EQ(from_wide.at("n"), 15);
    CHECK(Contains(NoteOf(from_wide), "各行を1人の被験者として扱いました (5人 × 3条件)"));
}

void WideExcludesWholeSubjectsAndReportsCoercion() {
    const std::vector<std::string> headers = {"T1", "T2", "T3"};
    const std::vector<Row> wide = {{"5", "6", "9"}, {"4", "", "8"}, {"6", "6", "x"}, {"5", "8", "9"}, {"7", "7", "12"}};
    const json options = {{"design", "within"}, {"dataLayout", "wide"},
                          {"conditions", json::array({"T1", "T2", "T3"})}, {"factorName", "cond"}};
    const json result = sai::Run(Request(headers, wide, options));
    CHECK_EQ(result.at("n"), 9);
    CHECK(Contains(NoteOf(result), "3人 × 3条件"));
    CHECK(Contains(NoteOf(result), "リストワイズ削除により、6件"));
    CHECK(Contains(NoteOf(result), "数値に変換できない値は欠測として扱いました: T3 (1件)"));
}

void RejectsMalformedOptions() {
    const std::vector<std::string> headers = {"g", "y"};
    CHECK(Contains(ErrorOf(Request(headers, OneWayRows(), {{"dependent", "y"}, {"factors", json::array({"g", "g"})}})),
                   "異なる列"));
    CHECK(Contains(ErrorOf(Request(headers, OneWayRows(), {{"dependent", "y"}, {"factors", 3}})),
                   "列名の指定が不正です: factors"));
    CHECK(Contains(ErrorOf(Request(headers, OneWayRows(), {{"dependent", 3}, {"factors", "g"}})),
                   "文字列ではないオプション: dependent"));
    CHECK(Contains(ErrorOf(Request(headers, OneWayRows(), {{"design", 3}, {"dependent", "y"}, {"factors", "g"}})),
                   "未対応のデザイン: 3"));
    const json wide = {{"design", "within"}, {"dataLayout", "wide"},
                       {"conditions", json::array({"g", "g"})}, {"factorName", "f"}};
    CHECK(Contains(ErrorOf(Request(headers, OneWayRows(), wide)), "条件に同じ列が重複しています: g"));
    // 要因が多すぎる / モデルが大きすぎる
    std::vector<std::string> many_headers = {"y"};
    std::vector<Row> many_rows;
    for (std::size_t i = 0; i < 12; ++i) many_rows.push_back({std::to_string(i % 5)});
    json factors = json::array();
    for (std::size_t f = 0; f < 9; ++f) {
        many_headers.push_back("f" + std::to_string(f));
        factors.push_back("f" + std::to_string(f));
        for (std::size_t i = 0; i < many_rows.size(); ++i) many_rows[i].push_back(i % 2 == 0 ? "a" : "b");
    }
    CHECK(Contains(ErrorOf(Request(many_headers, many_rows, {{"dependent", "y"}, {"factors", factors}})),
                   "要因は 1 個以上 8 個以下"));
}

}  // namespace

int main() {
    MatchesReferenceCases();
    TreatsBlankLabelsAsMissing();
    DoesNotReportFactorLabelsAsCoercionFailures();
    BetweenTableHasTermRowsAndErrorRow();
    ExplainsEmptyCells();
    ExplainsMissingErrorVariance();
    RepeatedMeasuresReturnsThreeSections();
    SphericityAndCorrectionTables();
    TwoLevelFactorHasNoSphericityTest();
    ExplainsWhenSphericityCannotBeTested();
    ExcludesSubjectsWithIncompleteConditions();
    RejectsDuplicateObservations();
    RejectsFactorWithOneLevelAndTooFewSubjects();
    WideMatchesLong();
    WideExcludesWholeSubjectsAndReportsCoercion();
    RejectsMalformedOptions();
    return sai::test::Finish();
}
