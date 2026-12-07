#include <cmath>
#include <cstdlib>
#include <string>

#include "check.hpp"
#include "sai/common/table.hpp"

int main() {
    auto file = sai::test::OpenFixture("coerce.json");
    for (const auto& item : nlohmann::json::parse(file)) {
        const std::string input = item.at("input");
        const sai::ParsedNumber actual = sai::ParseNumber(input);
        const bool missing = item.at("value").is_null();
        const double expected =
            missing ? 0 : std::strtod(item.at("value").get<std::string>().c_str(), nullptr);
        const bool same_value =
            missing ? std::isnan(actual.value)
                    : actual.value == expected || sai::test::Close(actual.value, expected, 1e-15);
        if (!same_value || actual.failed != item.at("failed").get<bool>()) {
            sai::test::Report(__FILE__, __LINE__,
                              item.dump() + " -> " + std::to_string(actual.value) +
                                  (actual.failed ? " failed" : ""));
        }
    }

    // 数字を 1 つも含まない 16 進表記は、0 とせず読み取りの失敗にする
    for (const char* input : {"0x.", "0x.p1"}) {
        CHECK(std::isnan(sai::ParseNumber(input).value));
        CHECK(sai::ParseNumber(input).failed);
    }

    // 非 ASCII の空白は全角空白だけを除き、他は読み取りの失敗にする
    for (const char* space : {"\u00a0", "\u1680", "\u2000", "\u2001", "\u2002", "\u2003", "\u2004",
                              "\u2005", "\u2006", "\u2007", "\u2008", "\u2009", "\u200a", "\u2028",
                              "\u2029", "\u202f", "\u205f"}) {
        const auto parsed = sai::ParseNumber(std::string("5") + space);
        CHECK(std::isnan(parsed.value));
        CHECK(parsed.failed);
    }
    // 全角空白と半角の空白類は、前後のどちらからも除く
    for (const char* input : {"5\u3000\u3000", "\u30005", " \u3000\t5 \u3000 "}) {
        const auto parsed = sai::ParseNumber(input);
        CHECK(parsed.value == 5);
        CHECK(!parsed.failed);
    }
    // 空白だけのセルは空欄で、読み取りの失敗にしない
    for (const char* input : {"\u3000", "\v", "\f", " \u3000 "}) {
        const auto parsed = sai::ParseNumber(input);
        CHECK(std::isnan(parsed.value));
        CHECK(!parsed.failed);
    }
    return sai::test::Finish();
}
