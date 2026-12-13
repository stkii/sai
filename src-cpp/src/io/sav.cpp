#include "sai/io/sav.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "readstat.h"
#include "sai/common/table.hpp"

namespace sai {
namespace {

using nlohmann::json;

// ReadStat のコールバックは、戻り値と引数に int を使う C の API である。型を合わせるためだけに使う。
using HandlerResult = int;
using ObservationIndex = int;

constexpr double kMissing = std::numeric_limits<double>::quiet_NaN();

constexpr std::int64_t kSecondsPerMinute = 60;
constexpr std::int64_t kSecondsPerHour = 3600;
constexpr std::int64_t kSecondsPerDay = 86400;
// SPSS の日付と日時は、1582-10-14 0:00 からの秒数。1970-01-01 との差は 141428 日。
constexpr std::int64_t kSpssEpochOffsetDays = 141428;
// 時刻の秒の小数部は、最大でこの桁まで表示する。
constexpr std::size_t kMaxFractionDigits = 6;
constexpr double kFractionTolerance = 1e-9;
constexpr std::size_t kYearDigits = 4;
constexpr std::size_t kTwoDigits = 2;
constexpr std::size_t kDecimalBase = 10;

enum class Kind { kNumber, kDate, kDateTime, kTime, kText };

struct Column {
    std::string name;
    Kind kind = Kind::kNumber;
    std::vector<double> numbers;
    std::vector<std::string> texts;
};

struct Reading {
    std::vector<Column> columns;
    std::size_t rows = 0;
    // ReadStat が通知した詳細。失敗の原因として使う。
    std::string detail;
    // コールバック内で起きた例外のメッセージ。C のコードへ例外を通さないために、ここへ控える。
    std::string failure;
};

bool StartsWith(std::string_view text, std::string_view prefix) { return text.starts_with(prefix); }

// SPSS の書式の名前から、列の扱いを決める。
Kind KindOfFormat(const char* format) {
    if (format == nullptr) return Kind::kNumber;
    const std::string_view name(format);
    if (StartsWith(name, "DATETIME")) return Kind::kDateTime;
    for (const std::string_view date : {"DATE", "ADATE", "EDATE", "JDATE", "SDATE"}) {
        if (StartsWith(name, date)) return Kind::kDate;
    }
    for (const std::string_view time : {"TIME", "DTIME"}) {
        if (StartsWith(name, time)) return Kind::kTime;
    }
    return Kind::kNumber;
}

std::string Pad(std::int64_t value, std::size_t width) {
    std::string digits = std::to_string(value < 0 ? -value : value);
    if (digits.size() < width) digits.insert(0, width - digits.size(), '0');
    return value < 0 ? "-" + digits : digits;
}

// 1970-01-01 からの日数を "YYYY-MM-DD" にする。暦の範囲を超える値は欠測にする。
std::string FormatDate(std::int64_t days) {
    namespace chrono = std::chrono;
    constexpr std::int64_t kFirst = chrono::sys_days{chrono::year::min() / chrono::January / 1}.time_since_epoch().count();
    constexpr std::int64_t kLast = chrono::sys_days{chrono::year::max() / chrono::December / 31}.time_since_epoch().count();
    if (days < kFirst || days > kLast) return "";
    const chrono::year_month_day date{chrono::sys_days{chrono::days{days}}};
    return Pad(static_cast<std::int32_t>(date.year()), kYearDigits) + "-" +
           Pad(static_cast<std::int64_t>(static_cast<unsigned>(date.month())), kTwoDigits) + "-" +
           Pad(static_cast<std::int64_t>(static_cast<unsigned>(date.day())), kTwoDigits);
}

std::string FormatClock(std::int64_t seconds) {
    return Pad(seconds / kSecondsPerHour, kTwoDigits) + ":" +
           Pad(seconds % kSecondsPerHour / kSecondsPerMinute, kTwoDigits) + ":" +
           Pad(seconds % kSecondsPerMinute, kTwoDigits);
}

std::vector<std::string> FormatDates(const std::vector<double>& numbers) {
    std::vector<std::string> out(numbers.size());
    for (std::size_t i = 0; i < numbers.size(); ++i) {
        if (!std::isfinite(numbers[i])) continue;
        const double days = std::floor(numbers[i] / static_cast<double>(kSecondsPerDay)) -
                            static_cast<double>(kSpssEpochOffsetDays);
        out[i] = FormatDate(static_cast<std::int64_t>(days));
    }
    return out;
}

// 日時は列全体で書式を決める。時刻がすべて 0 時 0 分 0 秒なら日付だけ、そうでなければ秒まで出す。
// 秒の小数部は切り捨てる。
std::vector<std::string> FormatDateTimes(const std::vector<double>& numbers) {
    const double offset = static_cast<double>(kSpssEpochOffsetDays * kSecondsPerDay);
    const double day = static_cast<double>(kSecondsPerDay);
    bool has_time = false;
    for (const double value : numbers) {
        if (!std::isfinite(value)) continue;
        const double unix_seconds = value - offset;
        if (unix_seconds - std::floor(unix_seconds / day) * day > 0) has_time = true;
    }

    std::vector<std::string> out(numbers.size());
    for (std::size_t i = 0; i < numbers.size(); ++i) {
        if (!std::isfinite(numbers[i])) continue;
        const double unix_seconds = numbers[i] - offset;
        const double days = std::floor(unix_seconds / day);
        std::string text = FormatDate(static_cast<std::int64_t>(days));
        if (text.empty()) continue;
        if (has_time) {
            const auto seconds_of_day = static_cast<std::int64_t>(std::floor(unix_seconds - days * day));
            text += " " + FormatClock(seconds_of_day);
        }
        out[i] = std::move(text);
    }
    return out;
}

double PowerOfTen(std::size_t exponent) {
    return std::pow(static_cast<double>(kDecimalBase), static_cast<double>(exponent));
}

// 値を過不足なく表せる、秒の小数部の桁数。
std::size_t FractionDigits(double seconds) {
    const double magnitude = std::fabs(seconds);
    for (std::size_t digits = 0; digits < kMaxFractionDigits; ++digits) {
        const double scaled = magnitude * PowerOfTen(digits);
        if (std::fabs(scaled - std::round(scaled)) <= kFractionTolerance * std::max(1.0, scaled)) return digits;
    }
    return kMaxFractionDigits;
}

// 時刻は "HH:MM:SS" とし、秒の小数部は列の中で最も長い桁数にそろえる。24 時間を超える値はそのまま時間に数える。
std::vector<std::string> FormatTimes(const std::vector<double>& numbers) {
    std::size_t digits = 0;
    for (const double value : numbers) {
        if (std::isfinite(value)) digits = std::max(digits, FractionDigits(value));
    }
    const double scale = PowerOfTen(digits);

    std::vector<std::string> out(numbers.size());
    for (std::size_t i = 0; i < numbers.size(); ++i) {
        if (!std::isfinite(numbers[i])) continue;
        const auto units = static_cast<std::int64_t>(std::llround(std::fabs(numbers[i]) * scale));
        const auto per_second = static_cast<std::int64_t>(scale);
        std::string text = FormatClock(units / per_second);
        if (digits > 0) text += "." + Pad(units % per_second, digits);
        out[i] = (numbers[i] < 0 && units > 0 ? "-" : "") + text;
    }
    return out;
}

std::vector<std::string> FormatNumbers(const std::vector<double>& numbers) {
    std::vector<std::string> out(numbers.size());
    for (std::size_t i = 0; i < numbers.size(); ++i) out[i] = NumberToText(numbers[i]);
    return out;
}

// 1 列を、行数 rows の文字列の列にする。
std::vector<std::string> Format(Column& column, std::size_t rows) {
    if (column.kind == Kind::kText) {
        column.texts.resize(rows);
        return std::move(column.texts);
    }
    column.numbers.resize(rows, kMissing);
    switch (column.kind) {
        case Kind::kDate: return FormatDates(column.numbers);
        case Kind::kDateTime: return FormatDateTimes(column.numbers);
        case Kind::kTime: return FormatTimes(column.numbers);
        default: return FormatNumbers(column.numbers);
    }
}

std::size_t ColumnIndex(const readstat_variable_t* variable) {
    return static_cast<std::size_t>(readstat_variable_get_index_after_skipping(variable));
}

HandlerResult OnVariable(ObservationIndex, readstat_variable_t* variable, const char*, void* context) noexcept {
    auto& reading = *static_cast<Reading*>(context);
    try {
        const std::size_t index = ColumnIndex(variable);
        if (reading.columns.size() <= index) reading.columns.resize(index + 1);
        Column& column = reading.columns[index];
        // 壊れたファイルでは名前が読めないことがある。
        const char* name = readstat_variable_get_name(variable);
        if (name == nullptr) {
            reading.failure = "変数の名前を読めません。ファイルが壊れている可能性があります";
            return READSTAT_HANDLER_ABORT;
        }
        column.name = name;
        column.kind = readstat_variable_get_type_class(variable) == READSTAT_TYPE_CLASS_STRING
                          ? Kind::kText
                          : KindOfFormat(readstat_variable_get_format(variable));
        return READSTAT_HANDLER_OK;
    } catch (const std::exception& e) {
        reading.failure = e.what();
        return READSTAT_HANDLER_ABORT;
    }
}

HandlerResult OnValue(ObservationIndex observation, readstat_variable_t* variable, readstat_value_t value,
                      void* context) noexcept {
    auto& reading = *static_cast<Reading*>(context);
    try {
        const auto row = static_cast<std::size_t>(observation);
        Column& column = reading.columns.at(ColumnIndex(variable));
        reading.rows = std::max(reading.rows, row + 1);
        // システム欠測と、ユーザーが欠測と定義した値の両方を欠測にする。
        const bool missing = readstat_value_is_missing(value, variable) != 0;
        if (column.kind == Kind::kText) {
            if (column.texts.size() <= row) column.texts.resize(row + 1);
            const char* text = missing ? nullptr : readstat_string_value(value);
            if (text != nullptr) column.texts[row] = text;
        } else {
            if (column.numbers.size() <= row) column.numbers.resize(row + 1, kMissing);
            if (!missing) column.numbers[row] = readstat_double_value(value);
        }
        return READSTAT_HANDLER_OK;
    } catch (const std::exception& e) {
        reading.failure = e.what();
        return READSTAT_HANDLER_ABORT;
    }
}

void OnError(const char* message, void* context) noexcept {
    auto& reading = *static_cast<Reading*>(context);
    try {
        if (message != nullptr) reading.detail = message;
    } catch (const std::exception&) {
        // 詳細は補足なので、控えられなくても読込の結果には影響しない。
    }
}

struct ParserDeleter {
    void operator()(readstat_parser_t* parser) const noexcept { readstat_parser_free(parser); }
};
using Parser = std::unique_ptr<readstat_parser_t, ParserDeleter>;

std::string Describe(readstat_error_t code, const Reading& reading) {
    if (!reading.failure.empty()) return reading.failure;
    if (code == READSTAT_ERROR_UNSUPPORTED_COMPRESSION) {
        return "zlib 圧縮 (.zsav) の SPSS ファイルには対応していません";
    }
    std::string message = readstat_error_message(code);
    if (!reading.detail.empty() && reading.detail != message) message += " (" + reading.detail + ")";
    return message;
}

}  // namespace

json ReadSav(const std::string& path) {
    if (path.empty()) throw std::runtime_error("読み込む .sav ファイルのパスが指定されていません");

    Reading reading;
    const Parser parser(readstat_parser_init());
    if (!parser) throw std::runtime_error("SPSS ファイルの読込エラー: パーサーを初期化できません");
    readstat_set_variable_handler(parser.get(), OnVariable);
    readstat_set_value_handler(parser.get(), OnValue);
    readstat_set_error_handler(parser.get(), OnError);

    const readstat_error_t code = readstat_parse_sav(parser.get(), path.c_str(), &reading);
    if (code != READSTAT_OK) throw std::runtime_error("SPSS ファイルの読込エラー: " + Describe(code, reading));

    json headers = json::array();
    std::vector<std::vector<std::string>> cells;
    cells.reserve(reading.columns.size());
    for (Column& column : reading.columns) {
        headers.push_back(column.name);
        cells.push_back(Format(column, reading.rows));
    }

    json rows = json::array();
    for (std::size_t i = 0; i < reading.rows; ++i) {
        json row = json::array();
        for (auto& column : cells) row.push_back(std::move(column[i]));
        rows.push_back(std::move(row));
    }
    return {{"headers", std::move(headers)}, {"rows", std::move(rows)}};
}

}  // namespace sai
