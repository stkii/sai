#include <cmath>
#include <exception>
#include <string>
#include <vector>

#include "check.hpp"
#include "sai/engine.hpp"

using nlohmann::json;

namespace {

using Cells = std::vector<std::vector<std::string>>;

json Request(const std::vector<std::string>& headers, const Cells& rows, const json& options) {
    return {{"method", "mds"}, {"headers", headers}, {"rows", rows}, {"options", options}};
}

const std::vector<std::vector<double>> kPoints = {{0, 0}, {4, 0}, {1, 3}, {5, 2}, {2, 1},
                                                  {0, 4}, {3, 5}, {6, 6}, {7, 1}};

// 平面上の点の距離行列 (先頭の objects 点)
Cells DistanceCells(std::size_t objects) {
    Cells cells(objects);
    for (std::size_t i = 0; i < objects; ++i) {
        for (std::size_t j = 0; j < objects; ++j) {
            const double d = std::hypot(kPoints[i][0] - kPoints[j][0],
                                        kPoints[i][1] - kPoints[j][1]);
            cells[i].push_back(std::to_string(d));
        }
    }
    return cells;
}

std::vector<std::string> Names(std::size_t count) {
    std::vector<std::string> names;
    for (std::size_t i = 0; i < count; ++i) names.push_back("s" + std::to_string(i + 1));
    return names;
}

json MatrixRequest(const Cells& cells, json options = json::object()) {
    options["source"] = "matrix";
    return Request(Names(cells.front().size()), cells, options);
}

std::string ErrorOf(const json& request) {
    try {
        sai::Run(request);
    } catch (const std::exception& e) {
        return e.what();
    }
    return "(成功)";
}

std::string Note(const json& result) { return result.value("n_note", ""); }

bool Contains(const std::string& text, const char* part) {
    return text.find(part) != std::string::npos;
}

const json& Rows(const json& result, std::size_t section) {
    return result.at("sections").at(section).at("table").at("rows");
}

void ReturnsConfigurationAndFit() {
    const json result = sai::Run(MatrixRequest(DistanceCells(9), {{"ndim", 3}}));
    const json& configuration = result.at("sections").at(0);
    // 布置図は表示名ではなく id で節を探す。
    CHECK_EQ(configuration.at("id"), "configuration");
    CHECK_EQ(configuration.at("title"), "布置座標");
    CHECK_EQ(configuration.at("table").at("headers"),
             json({"対象", "次元1", "次元2", "次元3"}));
    CHECK_EQ(Rows(result, 0).size(), std::size_t{9});
    CHECK_EQ(Rows(result, 0).at(0).at(0), "s1");

    CHECK_EQ(result.at("sections").at(1).at("title"), "適合度");
    std::vector<std::string> labels;
    for (const auto& row : Rows(result, 1)) labels.push_back(row.at(0));
    CHECK_EQ(labels, (std::vector<std::string>{"正規化された生ストレス", "Stress-I", "Stress-II",
                                                "S-Stress", "分散説明率 (D.A.F.)",
                                                "Tucker の一致係数", "反復回数"}));
    CHECK_EQ(result.at("n"), 9);
    CHECK(Contains(Note(result), "n は対象の数です (9個)"));
}

void UsesOnlyTheLowerTriangle() {
    const json symmetric = sai::Run(MatrixRequest(DistanceCells(9)));
    CHECK(!Contains(Note(symmetric), "下三角"));

    for (const char* upper : {"100", "", "-5", "abc"}) {
        Cells cells = DistanceCells(9);
        cells[0][1] = upper;
        const json result = sai::Run(MatrixRequest(cells));
        CHECK(result.at("sections") == symmetric.at("sections"));
        CHECK(Contains(Note(result), "下三角の値だけを使いました"));
    }

    // 対角は読まないので、空欄でも結果は変わらず、通知もしない。
    Cells cells = DistanceCells(9);
    cells[2][2] = "";
    const json result = sai::Run(MatrixRequest(cells));
    CHECK(result.at("sections") == symmetric.at("sections"));
    CHECK(!Contains(Note(result), "下三角"));
}

void SwitchesRatioToIntervalWhenADissimilarityIsZero() {
    constexpr const char* kSwitched = "間隔変換で計算しました";
    Cells cells = DistanceCells(9);
    CHECK(!Contains(Note(sai::Run(MatrixRequest(cells))), kSwitched));

    cells[1][0] = cells[0][1] = "0";
    const json ratio = sai::Run(MatrixRequest(cells, {{"type", "ratio"}}));
    const json interval = sai::Run(MatrixRequest(cells, {{"type", "interval"}}));
    CHECK(Contains(Note(ratio), kSwitched));
    CHECK(!Contains(Note(interval), kSwitched));
    CHECK(ratio.at("sections") == interval.at("sections"));

    // 順序変換は 0 があってもそのまま使う。
    CHECK(!Contains(Note(sai::Run(MatrixRequest(cells, {{"type", "ordinal"}}))), kSwitched));
}

const std::vector<std::string> kVariables = {"a", "b", "c", "d"};
const Cells kData = {{"1", "2", "9", "4"}, {"2", "3", "7", "4"}, {"3", "5", "8", "1"},
                     {"4", "4", "4", "5"}, {"5", "7", "5", "2"}, {"6", "6", "1", "7"},
                     {"7", "9", "3", "3"}, {"8", "8", "2", "6"}};

void ComputesDistancesBetweenVariables() {
    const json result = sai::Run(Request(kVariables, kData, {{"source", "raw"}}));
    CHECK_EQ(Rows(result, 0).size(), std::size_t{4});
    CHECK_EQ(Rows(result, 0).at(3).at(0), "d");
    CHECK_EQ(result.at("n"), 8);
}

void ConvertsSimilaritiesToDissimilarities() {
    const json result = sai::Run(Request(kVariables, kData, {{"measure", "correlation"}}));
    CHECK(Contains(Note(result), "類似度を符号反転して非類似度に変換しました"));
    // 最も似ている組の非類似度が 0 になるため、比変換は間隔変換になる。
    CHECK(Contains(Note(result), "間隔変換で計算しました"));
}

void LabelsCasesWithTheirRowNumbers() {
    Cells data = kData;
    data[1][2] = "";
    const json result = sai::Run(Request(kVariables, data, {{"between", "cases"}}));
    CHECK_EQ(Rows(result, 0).size(), std::size_t{7});
    CHECK_EQ(Rows(result, 0).at(0).at(0), "1");
    CHECK_EQ(Rows(result, 0).at(1).at(0), "3");
    CHECK_EQ(result.at("n"), 7);
    CHECK(Contains(Note(result), "ケースの番号は元データの行番号です"));
    CHECK(Contains(Note(result), "リストワイズ削除により、1件"));
}

void WarnsAboutFewObjectsAndLocalMinima() {
    CHECK(Contains(Note(sai::Run(MatrixRequest(DistanceCells(8)))), "4倍"));
    CHECK(!Contains(Note(sai::Run(MatrixRequest(DistanceCells(9)))), "4倍"));
    CHECK(Contains(Note(sai::Run(MatrixRequest(DistanceCells(9), {{"type", "ordinal"}}))),
                   "局所解"));
    CHECK(!Contains(Note(sai::Run(MatrixRequest(DistanceCells(9)))), "局所解"));
}

void RejectsInvalidOptions() {
    const Cells cells = DistanceCells(5);
    const auto error = [&](const json& options) { return ErrorOf(MatrixRequest(cells, options)); };
    CHECK_EQ(ErrorOf(Request(Names(5), cells, {{"source", "wide"}})),
             "未対応のデータ形式: wide");
    CHECK_EQ(error({{"type", "mspline"}}), "未対応の変換: mspline");
    CHECK_EQ(error({{"ties", "tertiary"}}), "未対応の同順位の扱い: tertiary");
    CHECK_EQ(error({{"ndim", 0}}), "次元数は1以上で指定してください");
    CHECK_EQ(error({{"ndim", 1.5}}), "次元数は整数で指定してください");
    CHECK_EQ(error({{"ndim", 5}}), "次元数は対象の数 (5) より小さくしてください");
    CHECK_EQ(error({{"ndim", 1e30}}), "次元数は対象の数 (5) より小さくしてください");
    CHECK_EQ(ErrorOf(Request(kVariables, kData, {{"between", "rows"}})),
             "未対応の計算対象: rows");
    CHECK_EQ(ErrorOf(Request(kVariables, kData, {{"measure", "jaccard"}})),
             "未対応の測度: jaccard");
}

void RejectsUnusableMatrices() {
    Cells cells = DistanceCells(5);
    CHECK_EQ(ErrorOf(MatrixRequest({cells[0], cells[1], cells[2]})),
             "非類似度行列は行数と列数が一致している必要があります (行 3、列 5)");
    CHECK_EQ(ErrorOf(MatrixRequest(DistanceCells(2))),
             "多次元尺度構成法には3つ以上の対象が必要です");

    const auto with = [&](const char* value) {
        Cells changed = cells;
        changed[3][1] = value;
        return ErrorOf(MatrixRequest(changed));
    };
    CHECK_EQ(with(""), "非類似度行列の下三角に欠測があります");
    CHECK_EQ(with("-1"), "非類似度に負の値が含まれています");
    CHECK_EQ(with("Inf"), "非類似度に無限大が含まれています");
    // 数値として読めない値は、原因が分かるように注記を添える。
    CHECK(Contains(with("abc"), "非類似度行列の下三角に欠測があります"));
    CHECK(Contains(with("abc"), "s2"));

    const Cells zeros(4, std::vector<std::string>(4, "0"));
    CHECK_EQ(ErrorOf(MatrixRequest(zeros)), "非類似度がすべて0のため、布置を求められません");
}

void RejectsUnusableData() {
    CHECK_EQ(ErrorOf(Request({"a"}, {{"1"}, {"2"}, {"3"}}, json::object())),
             "距離の算出には2つ以上の変数が必要です");
    CHECK_EQ(ErrorOf(Request(kVariables, {kData[0]}, json::object())),
             "有効な観測が不足しています (リストワイズ削除後)");
    CHECK_EQ(ErrorOf(Request({"a", "b"}, {{"1", "2"}, {"3", "5"}, {"4", "4"}}, json::object())),
             "多次元尺度構成法には3つ以上の対象が必要です");
    Cells infinite = kData;
    infinite[0][0] = "Inf";
    CHECK_EQ(ErrorOf(Request(kVariables, infinite, json::object())),
             "無限大を含むため距離を計算できません: a");
}

}  // namespace

int main() {
    ReturnsConfigurationAndFit();
    UsesOnlyTheLowerTriangle();
    SwitchesRatioToIntervalWhenADissimilarityIsZero();
    ComputesDistancesBetweenVariables();
    ConvertsSimilaritiesToDissimilarities();
    LabelsCasesWithTheirRowNumbers();
    WarnsAboutFewObjectsAndLocalMinima();
    RejectsInvalidOptions();
    RejectsUnusableMatrices();
    RejectsUnusableData();
    return sai::test::Finish();
}
