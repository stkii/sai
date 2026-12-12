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

// 数値を、値を損なわない文字列にする。有効数字 15 桁で、指数表記にしない。
// 欠測 (NaN) は空文字、無限大は "Inf" / "-Inf"。ParseNumber で読み戻せる。表示用の FormatNumber とは目的が異なる。
std::string NumberToText(double value);

// 10 進数 (指数表記を含む)・16 進数・Inf / Infinity を受け付ける。
// NaN と NA は数値として扱わず、読み取りの失敗にする。
ParsedNumber ParseNumber(std::string_view cell);

struct NumericColumn {
    std::string name;
    // 行と同じ長さ。欠測は NaN。
    std::vector<double> values;
    std::size_t failed = 0;
};

// 読み込んだ行。セルの値がない (欠けている) ときは nullopt。
using Rows = std::vector<std::vector<std::optional<std::string>>>;

// 1 列を数値へ変換する。列 j が足りない行のセルは欠測。
NumericColumn ToNumericColumn(const std::string& name, const Rows& rows, std::size_t j);

// 行×列のセルを列ごとの数値へ変換する。値がない (nullopt) セルと足りないセルは欠測。
std::vector<NumericColumn> ToNumericColumns(const std::vector<std::string>& headers,
                                            const Rows& rows);

// リストワイズ削除の結果
struct CompleteCases {
    std::vector<NumericColumn> columns;
    // 残したケースの、元の行番号 (0 始まり)
    std::vector<std::size_t> rows;
};

// どの変数にも欠測がないケースだけを残す。rows は元の行数。
CompleteCases DropIncompleteCases(const std::vector<NumericColumn>& columns, std::size_t rows);

// 数値化に失敗した値をユーザーへ通知する注記。失敗がなければ空文字。
std::string CoercionNote(const std::vector<NumericColumn>& columns);

// 複数の注記を 1 本にまとめる。空文字は捨てる。
std::string MergeNotes(const std::vector<std::string>& notes);

}  // namespace sai
