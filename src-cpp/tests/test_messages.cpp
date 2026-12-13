// 利用者に見えるエラーと通知を、エンジンの入口 (sai::Run) から確かめる。
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "check.hpp"
#include "sai/engine.hpp"

namespace {

using nlohmann::json;

using Columns = std::vector<std::pair<std::string, std::vector<std::string>>>;

json Request(const char* method, const Columns& columns, const json& options) {
    json headers = json::array();
    std::size_t rows = 0;
    for (const auto& [name, cells] : columns) {
        headers.push_back(name);
        rows = cells.size();
    }
    json table = json::array();
    for (std::size_t i = 0; i < rows; ++i) {
        json row = json::array();
        for (const auto& [name, cells] : columns) row.push_back(cells.at(i));
        table.push_back(std::move(row));
    }
    return {{"method", method}, {"headers", headers}, {"rows", table}, {"options", options}};
}

bool Contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

std::string ErrorOf(const json& request) {
    try {
        sai::Run(request);
    } catch (const std::exception& e) {
        return e.what();
    }
    return "";
}

#define EXPECT_ERROR(request, part)                                                          \
    do {                                                                                     \
        const std::string error_ = ErrorOf(request);                                         \
        if (!Contains(error_, part)) {                                                       \
            sai::test::Report(__FILE__, __LINE__, std::string("エラー: \"") + error_ + "\""); \
        }                                                                                    \
    } while (false)

#define EXPECT_NOTE(result, part)                                                         \
    do {                                                                                  \
        const std::string note_ = (result).value("n_note", "");                           \
        if (!Contains(note_, part)) {                                                     \
            sai::test::Report(__FILE__, __LINE__, std::string("注記: \"") + note_ + "\""); \
        }                                                                                 \
    } while (false)

const Columns kThree = {{"a", {"1", "2", "3", "4", "5", "6"}},
                        {"b", {"2", "1", "4", "3", "6", "5"}},
                        {"c", {"5", "6", "3", "4", "1", "2"}}};

void TestCorrelation() {
    const Columns one = {{"a", {"1", "2", "3"}}};
    EXPECT_ERROR(Request("correlation", kThree, {{"method", "bogus"}}), "未対応の相関係数: bogus");
    EXPECT_ERROR(Request("correlation", kThree, {{"na", "all.obs"}}), "未対応の欠測値処理: all.obs");
    EXPECT_ERROR(Request("correlation", one, json::object()), "相関分析には2つ以上の変数が必要です");
    EXPECT_NOTE(sai::Run(Request("correlation", kThree, {{"na", "pairwise.complete.obs"}})),
                "ペアワイズ削除のため、変数ペアごとにサンプルサイズが異なる場合があります");

    const Columns missing = {{"a", {"1", "2", "3", "4", ""}}, {"b", {"2", "1", "4", "3", "5"}}};
    EXPECT_NOTE(sai::Run(Request("correlation", missing, json::object())),
                "リストワイズ削除により、1件の観測が除外されました");

    // 数値化の失敗がエラーの原因になったときは、エラーに件数を添える
    const Columns text = {{"a", {"1", "2", "3", "4"}}, {"g", {"x", "y", "z", "w"}}};
    EXPECT_ERROR(Request("correlation", text, json::object()), "有効な観測が不足しています");
    EXPECT_ERROR(Request("correlation", text, json::object()),
                 "数値に変換できない値は欠測として扱いました: g (4件)");
}

void TestDescribe() {
    EXPECT_ERROR(Request("describe", kThree, {{"sort", "bogus"}}), "未対応の表示順: bogus");
    EXPECT_ERROR(Request("describe", {}, json::object()), "変数が選択されていません");

    const Columns missing = {{"x", {"1", "", "3"}}, {"y", {"4", "5", "6"}}};
    EXPECT_NOTE(sai::Run(Request("describe", missing, json::object())), "x (n = 2)");
    CHECK(!sai::Run(Request("describe", kThree, json::object())).contains("n_note"));
}

void TestDistance() {
    EXPECT_ERROR(Request("distance", kThree, {{"between", "rows"}}), "未対応の計算対象: rows");
    EXPECT_ERROR(Request("distance", kThree, {{"standardize", "all.obs"}}),
                 "未対応の標準化: all.obs");
    EXPECT_ERROR(Request("distance", kThree, {{"standardizeBy", "column"}}),
                 "未対応の標準化の適用単位: column");
    EXPECT_ERROR(Request("distance", kThree, {{"measure", "bogus"}}), "未対応の測度: bogus");
    EXPECT_ERROR(Request("distance", kThree, {{"measure", "minkowski"}, {"minkowskiP", 0}}),
                 "Minkowski の次数 p は正の数で指定してください");
    EXPECT_ERROR(Request("distance", {{"a", {"1", "2"}}}, json::object()),
                 "距離の算出には2つ以上の変数が必要です");

    EXPECT_NOTE(sai::Run(Request("distance", kThree, {{"measure", "cosine"}})),
                "この測度は類似度です");
    EXPECT_NOTE(sai::Run(Request("distance", kThree, {{"between", "cases"}})),
                "ケースの番号は元データの行番号です");

    // 分散が 0 の系列は代替式で標準化し、系列の名前を通知する
    const Columns constant = {{"a", {"1", "2", "3"}}, {"flat", {"4", "4", "4"}}};
    const json result = sai::Run(Request("distance", constant, {{"standardize", "z"}}));
    EXPECT_NOTE(result, "標準化できない");
    EXPECT_NOTE(result, "flat");
}

void TestAnovaOptions() {
    const Columns data = {{"s", {"1", "1", "2", "2", "3", "3"}},
                          {"g", {"p", "q", "p", "q", "p", "q"}},
                          {"y", {"1", "3", "2", "5", "4", "8"}}};
    const auto wide = [](const json& overrides) {
        json options = {{"design", "within"},
                        {"dataLayout", "wide"},
                        {"factorName", "時点"},
                        {"conditions", {"T1", "T2"}}};
        options.update(overrides);
        return options;
    };
    const Columns table = {{"T1", {"1", "2", "4"}}, {"T2", {"3", "5", "8"}}};
    EXPECT_ERROR(Request("anova", table, wide({{"conditions", {"T1"}}})),
                 "条件に対応する列を2つ以上指定してください");
    EXPECT_ERROR(Request("anova", table, wide({{"factorName", ""}})),
                 "被験者内要因の名前が指定されていません");
    EXPECT_ERROR(Request("anova", table, wide({{"conditions", {"T1", "T9"}}})),
                 "条件の列 'T9' がデータにありません");
    EXPECT_ERROR(Request("anova", table, wide({{"design", "between"}})),
                 "ワイド形式は反復測定デザインでのみ指定できます");
    EXPECT_ERROR(Request("anova", table, wide({{"dataLayout", "matrix"}})),
                 "未対応のデータ形式: matrix");

    EXPECT_ERROR(Request("anova", data, {{"factors", {"g"}}}), "従属変数が指定されていません");
    EXPECT_ERROR(Request("anova", data, {{"dependent", "y"}}), "要因が指定されていません");
    EXPECT_ERROR(Request("anova", data, {{"dependent", "zz"}, {"factors", {"g"}}}),
                 "従属変数 'zz' がデータにありません");
    EXPECT_ERROR(Request("anova", data, {{"dependent", "y"}, {"factors", {"zz"}}}),
                 "要因 'zz' がデータにありません");
    const json within = {{"design", "within"}, {"dependent", "y"}, {"factors", {"g"}}};
    EXPECT_ERROR(Request("anova", data, within), "反復測定では被験者ID列の指定が必要です");
    json missing_subject = within;
    missing_subject["subject"] = "subj";
    EXPECT_ERROR(Request("anova", data, missing_subject), "被験者ID列 'subj' がデータにありません");
}

void TestAnovaMissingCells() {
    // 空欄と空白だけの要因のセルは欠測で、新しい群にしない
    const Columns blank = {{"g", {"A", "A", "B", "B", "", "  "}},
                           {"y", {"1", "2", "4", "5", "100", "110"}}};
    const Columns clean = {{"g", {"A", "A", "B", "B"}}, {"y", {"1", "2", "4", "5"}}};
    const json options = {{"dependent", "y"}, {"factors", {"g"}}};
    const json actual = sai::Run(Request("anova", blank, options));
    CHECK_EQ(actual.at("sections"), sai::Run(Request("anova", clean, options)).at("sections"));
    CHECK_EQ(actual.at("n"), json(4));
    EXPECT_NOTE(actual, "2件");

    // 空欄の被験者 ID は、同じ被験者としてまとめない
    const Columns subjects = {{"s", {"", " ", "2", "2", "3", "3", "4", "4"}},
                              {"c", {"p", "q", "p", "q", "p", "q", "p", "q"}},
                              {"y", {"1", "3", "2", "5", "4", "8", "3", "4"}}};
    const Columns complete = {{"s", {"2", "2", "3", "3", "4", "4"}},
                              {"c", {"p", "q", "p", "q", "p", "q"}},
                              {"y", {"2", "5", "4", "8", "3", "4"}}};
    const json within = {{"design", "within"}, {"dependent", "y"}, {"factors", {"c"}}, {"subject", "s"}};
    const json result = sai::Run(Request("anova", subjects, within));
    CHECK_EQ(result.at("sections"), sai::Run(Request("anova", complete, within)).at("sections"));
    CHECK_EQ(result.at("n"), json(6));
    EXPECT_NOTE(result, "2件");
}

// 不均衡な計画でも、主効果の行は要因を選んだ順によらない (Type III)。
void TestAnovaFactorOrder() {
    const Columns data = {{"g", {"A", "A", "A", "A", "B", "B", "B", "B", "B"}},
                          {"h", {"x", "x", "x", "y", "x", "y", "y", "y", "y"}},
                          {"y", {"3", "5", "4", "9", "6", "7", "12", "8", "11"}}};
    const auto main_effects = [&data](const json& factors) {
        const json result =
            sai::Run(Request("anova", data, {{"dependent", "y"}, {"factors", factors}}));
        json rows = json::object();
        for (const auto& row : result.at("sections").at(0).at("table").at("rows")) {
            const std::string term = row.at(0);
            if (term == "g" || term == "h") rows[term] = row;
        }
        return rows;
    };
    const json forward = main_effects({"g", "h"});
    CHECK_EQ(forward.size(), std::size_t{2});
    CHECK_EQ(main_effects({"h", "g"}), forward);
}

void TestRegression() {
    const Columns data = {{"y", {"2", "4", "3", "7", "6"}},
                          {"a", {"1", "2", "3", "4", "5"}},
                          {"b", {"2", "1", "4", "3", "7"}}};
    EXPECT_ERROR(Request("regression", data, json::object()), "目的変数が指定されていません");
    EXPECT_ERROR(Request("regression", data, {{"dependent", "zzz"}}),
                 "目的変数 'zzz' がデータにありません");
    const json interaction = {{"dependent", "y"},
                              {"interactions", json::array({json::array({"a", "q"})})}};
    EXPECT_ERROR(Request("regression", data, interaction), "'q' が独立変数に含まれていません");

    const Columns few = {{"y", {"1", "3", "2"}},
                         {"a", {"1", "2", "3"}},
                         {"b", {"2", "1", "4"}},
                         {"c", {"5", "2", "1"}}};
    EXPECT_ERROR(Request("regression", few, {{"dependent", "y"}}),
                 "観測数に対してモデルの項が多すぎます");
}

void TestReliability() {
    const Columns items = {{"i1", {"1", "2", "3", "4", "5", "3", "2", "4"}},
                           {"i2", {"2", "2", "3", "5", "4", "3", "1", "4"}},
                           {"i3", {"1", "3", "3", "4", "5", "2", "2", "5"}},
                           {"i4", {"1", "2", "4", "4", "5", "3", "2", "3"}}};
    const json alpha = {{"coefficient", "alpha"}};
    const json omega = {{"coefficient", "omega"}};
    EXPECT_ERROR(Request("reliability", items, {{"coefficient", "bogus"}}),
                 "未対応の信頼性係数: bogus");
    EXPECT_ERROR(Request("reliability", {items[0]}, alpha), "2つ以上の項目が必要です");
    EXPECT_ERROR(Request("reliability", {items[0], items[1]}, omega), "3つ以上の項目が必要です");

    const Columns constant = {items[0], {"flat", {"1", "1", "1", "1", "1", "1", "1", "1"}}, items[2]};
    for (const json& options : {alpha, omega}) {
        EXPECT_ERROR(Request("reliability", constant, options), "値が一定の項目は");
        EXPECT_ERROR(Request("reliability", constant, options), "flat");
    }

    // 観測数が項目数以下の ω は、値を返さない
    Columns short_items = items;
    for (auto& [name, cells] : short_items) cells.resize(short_items.size());
    EXPECT_ERROR(Request("reliability", short_items, omega), "有効な観測が不足しています");

    // 3 項目の「削除時の ω」は、残りが 2 項目になるため定義できない
    const json three = sai::Run(Request("reliability", {items[0], items[1], items[2]}, omega));
    for (const auto& row : three.at("sections").at(1).at("table").at("rows")) {
        CHECK_EQ(row.at(1), json("NA"));
    }

    // 逆転し忘れの項目は、自動で逆転せずに名指しする
    Columns reversed = items;
    reversed[2].second = {"5", "3", "3", "2", "1", "4", "4", "1"};
    EXPECT_NOTE(sai::Run(Request("reliability", reversed, omega)),
                "負の相関がある項目があります: i3");
}

json FactorOptions(const json& overrides) {
    json options = {{"method", "PAF"},
                    {"rotation", "none"},
                    {"na", "complete.obs"},
                    {"nfactorsMode", "fixed"},
                    {"nfactors", 1}};
    options.update(overrides);
    return options;
}

void TestFactor() {
    EXPECT_ERROR(Request("factor", kThree, FactorOptions({{"na", "all.obs"}})),
                 "未対応の欠測値処理: all.obs");
    EXPECT_ERROR(Request("factor", kThree, FactorOptions({{"rotation", "oblimin"}})),
                 "未対応の回転: oblimin");
    EXPECT_ERROR(Request("factor", kThree, FactorOptions({{"method", "MINRES"}})),
                 "未対応の抽出法: MINRES");
    EXPECT_ERROR(Request("factor", {kThree[0]}, FactorOptions(json::object())),
                 "因子分析には2つ以上の変数が必要です");

    // 直交する 3 列は、相関行列が単位行列になり、1 を超える固有値がない
    const Columns orthogonal = {{"a", {"1", "1", "-1", "-1"}},
                                {"b", {"1", "-1", "1", "-1"}},
                                {"c", {"1", "-1", "-1", "1"}}};
    EXPECT_ERROR(Request("factor", orthogonal, FactorOptions({{"nfactorsMode", "guttman"}})),
                 "固有値が1を超える因子がありません");

    // 2 組の変数が互いに無相関なら固有値が 1 を超える数は 2 で、4 変数の上限 (1) を超える
    const Columns pairs = {{"a", {"1", "1", "-1", "-1", "1", "1", "-1", "-1"}},
                           {"b", {"2", "1", "-1", "-2", "2", "1", "-1", "-2"}},
                           {"c", {"1", "-1", "1", "-1", "1", "-1", "1", "-1"}},
                           {"d", {"2", "-1", "1", "-2", "2", "-1", "1", "-2"}}};
    EXPECT_ERROR(Request("factor", pairs, FactorOptions({{"nfactorsMode", "guttman"}})),
                 "固有値が1を超える因子は2個ですが、4変数で推定可能な上限は1因子です");

    const Columns correlated = {{"a", {"1", "2", "3", "4", "5", "3", "2", "4"}},
                                {"b", {"2", "2", "3", "5", "4", "3", "1", "4"}},
                                {"c", {"1", "3", "3", "4", "5", "2", "2", "5"}}};
    EXPECT_NOTE(sai::Run(Request("factor", correlated, FactorOptions({{"na", "pairwise.complete.obs"}}))),
                "ペアワイズ削除のため、変数ペアごとにサンプルサイズが異なる場合があります");
}

}  // namespace

int main() {
    TestCorrelation();
    TestDescribe();
    TestDistance();
    TestAnovaOptions();
    TestAnovaMissingCells();
    TestAnovaFactorOrder();
    TestRegression();
    TestReliability();
    TestFactor();
    return sai::test::Finish();
}
