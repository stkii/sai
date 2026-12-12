#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "check.hpp"
#include "sai/common/table.hpp"
#include "sai/engine.hpp"
#include "sai/io/sav.hpp"

namespace {

namespace fs = std::filesystem;
using nlohmann::json;

// Windows では、char の文字列からパスを作ると OS の既定の文字コードで解釈される。
// パスは UTF-8 の文字列で受け渡すため、変換は次の 2 つの関数を通す。
fs::path FromUtf8(const std::string& text) {
    return fs::path(std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
}

std::string Utf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

const fs::path kSavDirectory = FromUtf8(SAI_FIXTURES) / "sav";

std::string ErrorOf(const std::string& path) {
    try {
        sai::ReadSav(path);
    } catch (const std::exception& e) {
        return e.what();
    }
    return "";
}

std::string Contents(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void Write(const fs::path& path, const std::string& bytes) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << bytes;
}

// 数値の文字列化は、R の format(digits = 15, scientific = FALSE) と同じ結果になる。
// R は 15 桁目の丸めが環境の浮動小数点の誤差で 1 ずれることがある (0.70955408248119056 を
// 0.70955408248119 とする、など)。その場合も、値は 15 桁の範囲で同じになる。
void TestNumberText() {
    constexpr double kSameValue = 1e-14;
    constexpr double kNoiseShare = 0.02;

    auto file = sai::test::OpenFixture("number_text.json");
    const json items = json::parse(file);
    std::size_t noise = 0;
    for (const auto& item : items) {
        const double value = std::strtod(item.at("value").get<std::string>().c_str(), nullptr);
        const std::string expected = item.at("text");
        const std::string actual = sai::NumberToText(value);
        // 文字列は数値として読み戻せる
        CHECK(!sai::ParseNumber(actual).failed);
        if (actual == expected) continue;

        const double actual_value = sai::ParseNumber(actual).value;
        const double expected_value = sai::ParseNumber(expected).value;
        if (sai::test::Close(actual_value, expected_value, kSameValue)) {
            ++noise;
        } else {
            sai::test::Report(__FILE__, __LINE__,
                              item.at("value").get<std::string>() + " -> " + actual + ", 期待値 " + expected);
        }
    }
    CHECK(static_cast<double>(noise) < kNoiseShare * static_cast<double>(items.size()));

    CHECK_EQ(sai::NumberToText(std::nan("")), "");
    CHECK_EQ(sai::NumberToText(-0.0), "0");
    CHECK_EQ(sai::NumberToText(HUGE_VAL), "Inf");
    CHECK_EQ(sai::NumberToText(-HUGE_VAL), "-Inf");
}

// R の hms は、桁をそろえるために時間の前へ空白を付ける (" 25:00:00")。値には不要なため、
// 期待値の先頭の空白は除いて比べる。
json WithoutPaddingSpaces(json rows) {
    for (auto& row : rows) {
        for (auto& cell : row) {
            const std::string text = cell.get<std::string>();
            const std::size_t first = text.find_first_not_of(' ');
            cell = first == std::string::npos ? "" : text.substr(first);
        }
    }
    return rows;
}

// 期待値は、R 実装 (read_sav.R) の出力。.sav と同じ名前の .json と比べる。
void TestAgainstR() {
    std::size_t checked = 0;
    for (const auto& entry : fs::directory_iterator(kSavDirectory)) {
        if (entry.path().extension() != ".sav") continue;
        fs::path expected_path = entry.path();
        expected_path.replace_extension(".json");
        if (!fs::exists(expected_path)) continue;

        std::ifstream expected_file(expected_path, std::ios::binary);
        json expected = json::parse(expected_file);
        const std::string name = entry.path().stem().string();
        if (name == "times" || name == "time_negative") expected["rows"] = WithoutPaddingSpaces(expected.at("rows"));
        json actual;
        try {
            actual = sai::ReadSav(Utf8(entry.path()));
        } catch (const std::exception& e) {
            sai::test::Report(__FILE__, __LINE__, entry.path().filename().string() + ": " + e.what());
            continue;
        }
        if (actual.at("headers") != expected.at("headers")) {
            sai::test::Report(__FILE__, __LINE__,
                              entry.path().filename().string() + " の列名: " + actual.at("headers").dump() +
                                  ", 期待値 " + expected.at("headers").dump());
        }
        if (actual.at("rows") != expected.at("rows")) {
            sai::test::Report(__FILE__, __LINE__,
                              entry.path().filename().string() + " の値: " + actual.at("rows").dump().substr(0, 600) +
                                  ", 期待値 " + expected.at("rows").dump().substr(0, 600));
        }
        ++checked;
    }
    CHECK(checked >= 20);
}

void TestErrors() {
    const std::string valid = Utf8(kSavDirectory / "basic.sav");

    CHECK(ErrorOf("").find("パスが指定されていません") != std::string::npos);
    CHECK(ErrorOf(Utf8(kSavDirectory / "no-such-file.sav")).starts_with("SPSS ファイルの読込エラー: "));

    // zlib 圧縮は対応外であることを、理由つきで伝える
    CHECK(ErrorOf(Utf8(kSavDirectory / "zlib_compressed.sav")).find("zsav") != std::string::npos);

    const fs::path scratch = fs::temp_directory_path() / "sai_test_sav";
    fs::create_directories(scratch);

    // .sav ではないファイル
    Write(scratch / "not_sav.sav", "id,x\n1,2\n3,4\n");
    CHECK(ErrorOf(Utf8(scratch / "not_sav.sav")).starts_with("SPSS ファイルの読込エラー: "));

    // 途中で切れたファイル。どこで切れても落ちずにエラーにするか、読めた分だけを返す。
    const std::string bytes = Contents(valid);
    CHECK(bytes.size() > 200);
    for (const std::size_t length : {std::size_t{0}, std::size_t{1}, std::size_t{4}, std::size_t{100}, bytes.size() / 2,
                                     bytes.size() - 1}) {
        Write(scratch / "truncated.sav", bytes.substr(0, length));
        const std::string error = ErrorOf(Utf8(scratch / "truncated.sav"));
        CHECK(error.empty() || error.starts_with("SPSS ファイルの読込エラー: "));
    }
    fs::remove_all(scratch);
}

// 壊れたファイルは、落ちずに読込のエラーにするか、読めた分を返す。
// 乱数は固定した種から作り、失敗を再現できるようにする。
void TestCorruptedFiles() {
    constexpr std::uint32_t kSeed = 20261212;
    constexpr std::uint32_t kMultiplier = 1664525;
    constexpr std::uint32_t kIncrement = 1013904223;
    constexpr std::size_t kRounds = 300;
    constexpr std::size_t kFlipsPerRound = 4;

    const fs::path scratch = fs::temp_directory_path() / "sai_test_sav_corrupted";
    fs::create_directories(scratch);
    std::uint32_t state = kSeed;
    const auto next = [&state]() {
        state = state * kMultiplier + kIncrement;
        return state >> 8;
    };

    for (const char* name : {"basic.sav", "japanese.sav", "long_strings.sav"}) {
        const std::string original = Contents(kSavDirectory / name);
        for (std::size_t round = 0; round < kRounds; ++round) {
            std::string bytes = original;
            for (std::size_t flip = 0; flip < kFlipsPerRound; ++flip) {
                bytes[next() % bytes.size()] = static_cast<char>(next());
            }
            Write(scratch / "corrupted.sav", bytes);
            const std::string error = ErrorOf(Utf8(scratch / "corrupted.sav"));
            CHECK(error.empty() || error.starts_with("SPSS ファイルの読込エラー: "));
        }
    }
    fs::remove_all(scratch);
}

// 日本語の名前のフォルダとファイルでも開ける
void TestUnicodePath() {
    const fs::path scratch = fs::temp_directory_path() / FromUtf8("sai_test_sav_日本語");
    fs::create_directories(scratch);
    const fs::path target = scratch / FromUtf8("調査データ.sav");
    Write(target, Contents(kSavDirectory / "basic.sav"));
    const json result = sai::ReadSav(Utf8(target));
    CHECK_EQ(result.at("headers"), json::array({"x", "s"}));
    fs::remove_all(scratch);
}

void TestEngineEntry() {
    const json request = {{"method", "read_sav"},
                          {"options", {{"path", Utf8(kSavDirectory / "basic.sav")}}}};
    const json result = sai::Run(request);
    CHECK_EQ(result.at("headers"), json::array({"x", "s"}));
    CHECK_EQ(result.at("rows").size(), std::size_t{3});
    CHECK_EQ(result.at("rows").at(2), json::array({"", "c"}));
}

}  // namespace

int main() {
    TestNumberText();
    TestAgainstR();
    TestErrors();
    TestCorruptedFiles();
    TestUnicodePath();
    TestEngineEntry();
    return sai::test::Finish();
}
