#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sai {

struct ParsedNumber {
    // 欠測は NaN。
    double value;
    // 空欄ではないのに数値として読めなかった。
    bool failed;
};

// 10 進数 (指数表記を含む)・16 進数・Inf / Infinity を受け付ける。
// NaN と NA は数値として扱わず、読み取りの失敗にする。
ParsedNumber ParseNumber(std::string_view cell);

struct NumericColumn {
    std::string name;
    // 行と同じ長さ。欠測は NaN。
    std::vector<double> values;
    std::size_t failed = 0;
};

// 行×列のセルを列ごとの数値へ変換する。値がない (nullopt) セルと足りないセルは欠測。
std::vector<NumericColumn> ToNumericColumns(
    const std::vector<std::string>& headers,
    const std::vector<std::vector<std::optional<std::string>>>& rows);

// 数値化に失敗した値をユーザーへ通知する注記。失敗がなければ空文字。
std::string CoercionNote(const std::vector<NumericColumn>& columns);

// 複数の注記を 1 本にまとめる。空文字は捨てる。
std::string MergeNotes(const std::vector<std::string>& notes);

}  // namespace sai
