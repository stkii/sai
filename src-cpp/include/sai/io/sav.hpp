#pragma once

#include <string>

#include <nlohmann/json.hpp>

namespace sai {

// SPSS (.sav) を読み、{ headers, rows } を返す。全セルは文字列で、欠測は空文字。
// 値ラベルは使わず、基底のコード値を返す。ユーザー定義の欠測値も欠測にする。
// 日付・日時・時刻の書式の列は文字列に直し、それ以外の数値は NumberToText で文字列にする。
// zlib 圧縮 (.zsav) には対応しない。失敗は std::exception で通知し、メッセージはそのままユーザーに表示される。
nlohmann::json ReadSav(const std::string& path);

}  // namespace sai
