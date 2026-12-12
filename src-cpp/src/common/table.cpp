#include "sai/common/table.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <stdexcept>

namespace sai {
namespace {

constexpr double kMissing = std::numeric_limits<double>::quiet_NaN();

// 数値の前後から除く空白。半角の空白類と全角空白 (U+3000)。
constexpr std::string_view kSpaces[] = {" ", "\t", "\n", "\v", "\f", "\r", "\u3000"};

bool IsDigit(char c) { return c >= '0' && c <= '9'; }

bool IsHexDigit(char c) {
    return IsDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

char Lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

std::string_view Trim(std::string_view text) {
    for (;;) {
        const std::size_t before = text.size();
        for (const std::string_view space : kSpaces) {
            if (text.starts_with(space)) text.remove_prefix(space.size());
            if (text.ends_with(space)) text.remove_suffix(space.size());
        }
        if (text.size() == before) return text;
    }
}

std::size_t SkipWhile(std::string_view text, std::size_t i, bool (*accept)(char)) {
    while (i < text.size() && accept(text[i])) ++i;
    return i;
}

// 指数部がなければ start をそのまま返し、形が崩れていれば npos を返す。
std::size_t SkipExponent(std::string_view text, std::size_t start, char marker) {
    if (start >= text.size() || Lower(text[start]) != marker) return start;
    std::size_t i = start + 1;
    if (i < text.size() && (text[i] == '+' || text[i] == '-')) ++i;
    const std::size_t end = SkipWhile(text, i, IsDigit);
    return end == i ? std::string_view::npos : end;
}

bool EqualsIgnoringCase(std::string_view text, std::string_view lower) {
    return text.size() == lower.size() &&
           std::equal(text.begin(), text.end(), lower.begin(),
                      [](char a, char b) { return Lower(a) == b; });
}

// strtod は "nan" や途中までの一致も受け付けるため、先に全体の形を確かめる。
bool IsNumberSyntax(std::string_view text) {
    if (!text.empty() && (text.front() == '+' || text.front() == '-')) text.remove_prefix(1);
    if (EqualsIgnoringCase(text, "inf") || EqualsIgnoringCase(text, "infinity")) return true;

    const bool hex = text.size() > 2 && text[0] == '0' && Lower(text[1]) == 'x';
    const auto accept = hex ? IsHexDigit : IsDigit;
    const std::size_t start = hex ? 2 : 0;
    std::size_t i = SkipWhile(text, start, accept);
    std::size_t digits = i - start;
    if (i < text.size() && text[i] == '.') {
        const std::size_t end = SkipWhile(text, i + 1, accept);
        digits += end - i - 1;
        i = end;
    }
    if (digits == 0) return false;
    // 小数点で始まる指数表記 (".5" は可、".e3" は不可) は digits の確認で除かれる。
    i = SkipExponent(text, i, hex ? 'p' : 'e');
    return i == text.size();
}

}  // namespace

ParsedNumber ParseNumber(std::string_view cell) {
    const std::string_view trimmed = Trim(cell);
    // 空白だけのセルは空欄とみなす。
    if (trimmed.empty()) return {kMissing, false};
    if (!IsNumberSyntax(trimmed)) return {kMissing, true};
    // プロセスはロケールを変更しないため、小数点は常に "."。
    const std::string text(trimmed);
    return {std::strtod(text.c_str(), nullptr), false};
}

NumericColumn ToNumericColumn(const std::string& name, const Rows& rows, std::size_t j) {
    NumericColumn column{name, {}, 0};
    column.values.reserve(rows.size());
    for (const auto& row : rows) {
        if (j >= row.size() || !row[j]) {
            column.values.push_back(kMissing);
            continue;
        }
        const ParsedNumber parsed = ParseNumber(*row[j]);
        column.values.push_back(parsed.value);
        if (parsed.failed) ++column.failed;
    }
    return column;
}

std::vector<NumericColumn> ToNumericColumns(const std::vector<std::string>& headers,
                                            const Rows& rows) {
    std::vector<NumericColumn> columns;
    columns.reserve(headers.size());
    for (std::size_t j = 0; j < headers.size(); ++j) {
        columns.push_back(ToNumericColumn(headers[j], rows, j));
    }
    return columns;
}

CompleteCases DropIncompleteCases(const std::vector<NumericColumn>& columns, std::size_t rows) {
    CompleteCases complete;
    complete.columns.reserve(columns.size());
    for (const auto& column : columns) {
        complete.columns.push_back({column.name, {}, column.failed});
    }

    for (std::size_t i = 0; i < rows; ++i) {
        const bool missing = std::any_of(columns.begin(), columns.end(), [i](const auto& column) {
            return std::isnan(column.values[i]);
        });
        if (missing) continue;
        for (std::size_t j = 0; j < columns.size(); ++j) {
            complete.columns[j].values.push_back(columns[j].values[i]);
        }
        complete.rows.push_back(i);
    }
    return complete;
}

std::string CoercionNote(const std::vector<NumericColumn>& columns) {
    std::string hits;
    for (const auto& column : columns) {
        if (column.failed == 0) continue;
        if (!hits.empty()) hits += ", ";
        hits += column.name + " (" + std::to_string(column.failed) + "件)";
    }
    return hits.empty() ? "" : "数値に変換できない値は欠測として扱いました: " + hits;
}

std::string MergeNotes(const std::vector<std::string>& notes) {
    std::string merged;
    for (const auto& note : notes) {
        if (note.empty()) continue;
        if (!merged.empty()) merged += "。";
        merged += note;
    }
    return merged;
}

std::string NumberToText(double value) {
    if (std::isnan(value)) return "";
    if (std::isinf(value)) return value < 0 ? "-Inf" : "Inf";
    if (value == 0) return "0";

    // 有効数字 15 桁へ丸めた "d.ddd…e±x" から、有効な桁 (末尾の 0 を除く) と指数を求める。
    constexpr std::size_t kSignificantDigits = 15;
    // 符号、仮数 (小数点を含めて 16 文字)、"e"、指数の符号と 3 桁で、最大 22 文字。
    constexpr std::size_t kScientificChars = 32;
    std::array<char, kScientificChars> buffer{};
    const auto converted = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value,
                                         std::chars_format::scientific, kSignificantDigits - 1);
    if (converted.ec != std::errc{}) throw std::length_error("数値を文字列にできません");
    std::string_view text(buffer.data(), static_cast<std::size_t>(converted.ptr - buffer.data()));
    const bool negative = text.front() == '-';
    if (negative) text.remove_prefix(1);

    const std::size_t e = text.find('e');
    std::string digits(1, text.front());
    digits.append(text.substr(2, e - 2));
    while (digits.size() > 1 && digits.back() == '0') digits.pop_back();
    const auto exponent =
        static_cast<std::ptrdiff_t>(std::strtol(std::string(text.substr(e + 1)).c_str(), nullptr, 10));
    const std::string sign = negative ? "-" : "";

    // 正規化できない微小な値は、固定小数点にすると桁が膨大になるため、指数表記のままにする。
    if (std::fpclassify(value) == FP_SUBNORMAL) {
        std::string mantissa = digits.substr(0, 1);
        if (digits.size() > 1) mantissa += "." + digits.substr(1);
        return sign + mantissa + "e" + (exponent < 0 ? "-" : "+") + std::to_string(std::abs(exponent));
    }

    // 固定小数点。小数部の桁数は有効な桁から決め、整数部は桁数が足りなくても 0 で埋めず、値そのものの桁を出す。
    const auto digit_count = static_cast<std::ptrdiff_t>(digits.size());
    const std::ptrdiff_t decimals = std::max<std::ptrdiff_t>(0, digit_count - exponent - 1);
    // 最長は、正規化できる最小の値 (2.2e-308) の "0." と小数 322 桁で 324 文字。最大の値 (1.8e308) は整数部が 309 桁。
    constexpr std::size_t kFixedChars = 340;
    std::array<char, kFixedChars> fixed{};
    const auto printed = std::to_chars(fixed.data(), fixed.data() + fixed.size(), std::fabs(value),
                                       std::chars_format::fixed, static_cast<std::size_t>(decimals));
    if (printed.ec != std::errc{}) throw std::length_error("数値を文字列にできません");
    return sign + std::string(fixed.data(), printed.ptr);
}

}  // namespace sai
