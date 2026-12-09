#include "sai/common/table.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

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

}  // namespace sai
