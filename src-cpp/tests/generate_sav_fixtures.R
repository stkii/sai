# SAV の読込テストが参照するファイルと期待値を作る。
#
# .sav は haven::write_sav で書く。期待値は、R 実装 (src-r/read_sav.R) を実際に動かした出力をそのまま使う。
# SPSS 本体が書いたファイルは含まない。haven (ReadStat) の書き手が出す形式に限られる。
#
# 使い方 (リポジトリのルートで実行する):
#   R_LIBS=$PWD/src-r/renv/library/macos/R-4.6/aarch64-apple-darwin25.6.0 \
#     Rscript --vanilla src-cpp/tests/generate_sav_fixtures.R

suppressMessages({
  library(haven)
  library(hms)
  library(jsonlite)
})

root <- normalizePath(".")
out_dir <- file.path(root, "src-cpp", "tests", "fixtures", "sav")
dir.create(out_dir, showWarnings = FALSE, recursive = TRUE)
for (f in list.files(out_dir, full.names = TRUE)) file.remove(f)

source(file.path(root, "src-r", "R", "common.R"))

# --- 数値の文字列化 (.NumToChr) -----------------------------------------------------------

set.seed(20261212)
edge <- c(0, 1, -1, 0.5, 2.5, 1.005, 0.1 + 0.2, 1 / 3, 2 / 3, 1e15, 1e-5, 1e-10, 123456789012345678,
          123456.789, 3.141592653589, 1234567890, 99999999999999.9, 999999999999999.9,
          0.000123456789012345, 5e-324, 2.2250738585072014e-308, 1.7976931348623157e308,
          -1.7976931348623157e308, 1e300, 1e22, 1e23, 4.35, 0.15, 0.25, 0.35, 8.5, 1e5, 1e-4,
          100000, 123456, 0.1, 0.7, 1 - 1e-16, 1 + 2.220446049250313e-16, 9007199254740993,
          314159265358979, 3141592653589793, 0.30000000000000004, 1e15 + 0.5, 12345678901234.5)
random <- c(runif(300) * 10^sample(-8:12, 300, replace = TRUE),
            rnorm(300) * 10^sample(-3:6, 300, replace = TRUE),
            round(runif(200) * 1000, sample(0:6, 200, replace = TRUE)),
            sample(-100000:100000, 200) / 10^sample(0:4, 200, replace = TRUE))
values <- c(edge, -edge, random)
values <- values[is.finite(values)]
expected <- .NumToChr(values)
write_json(
  lapply(seq_along(values), function(i) list(value = sprintf("%.17g", values[[i]]), text = expected[[i]])),
  file.path(root, "src-cpp", "tests", "fixtures", "number_text.json"),
  auto_unbox = TRUE
)

# --- .sav ---------------------------------------------------------------------------------

epoch_offset_days <- 141428  # SPSS の日付 (1582-10-14 起点の秒) と 1970-01-01 の差 (日)
spss_seconds <- function(unix_seconds) unix_seconds + epoch_offset_days * 86400
with_format <- function(x, format) {
  attr(x, "format.spss") <- format
  x
}

utc <- function(...) as.POSIXct(c(...), tz = "UTC")
long_text <- function(unit, bytes) {
  s <- unit
  while (nchar(s, "bytes") < bytes) s <- paste0(s, unit)
  s
}

cases <- list(
  basic = data.frame(x = c(1, 2.5, NA), s = c("a", "b", "c")),
  numbers = data.frame(v = c(3.141592653589, 1234567890, 1e-10, 1e15, 0.1 + 0.2, -0.5, 123456.789,
                             1e22, 5e-324, NA, 0, 1 / 3)),
  labelled = data.frame(
    sex = labelled(c(1, 2, 1, NA), c("男" = 1, "女" = 2)),
    grp = labelled(c("a", "b", "a", "b"), c("甲" = "a", "乙" = "b"))
  ),
  user_missing = data.frame(
    q = labelled_spss(c(1, 2, 9, -99, 3), c("はい" = 1, "いいえ" = 2, "不明" = 9),
                      na_values = c(9, -99)),
    r = labelled_spss(c(10, 20, 30, 40, 50), na_range = c(30, 40)),
    t = labelled_spss(c("a", "zz", "b", "a", "zz"), na_values = "zz")
  ),
  japanese = data.frame(
    "質問項目1" = c(1, 2, 3),
    "年齢" = c(20, NA, 31),
    "氏名" = c("山田太郎", "鈴木 花子", ""),
    check.names = FALSE
  ),
  long_names = data.frame(
    a_variable_with_a_rather_long_name = c(1, 2),
    another_quite_long_variable_name_here_ = c("x", "y")
  ),
  long_strings = data.frame(
    s300 = c(long_text("abcdefghij", 300), "short"),
    s1000 = c(long_text("あいうえお", 1000), ""),
    s_after = c("tail1", "tail2")
  ),
  text_edge = data.frame(
    s = c(" lead", "trail ", "a,b", "tab\there", "line\nbreak", "quote\"mark", "", NA, "back\\slash"),
    n = c(1, 2, 3, 4, 5, 6, 7, 8, 9)
  ),
  empty_rows = data.frame(x = numeric(0), s = character(0)),
  one_cell = data.frame(x = 42),
  many_rows = data.frame(
    a = round(rnorm(2500), 3),
    b = sample(1:5, 2500, replace = TRUE),
    c = sample(c("x", "y", "z", NA), 2500, replace = TRUE),
    d = c(NA, rep(1, 2499))
  ),
  dates = data.frame(
    date = as.Date(c("2026-12-12", "1999-01-01", NA, "1970-01-01", "1582-10-14", "2400-02-29")),
    adate = with_format(spss_seconds(as.numeric(as.Date(c("2026-12-12", "1999-01-01", NA, "1970-01-01",
                                                          "2001-09-09", "2400-02-29"))) * 86400), "ADATE10"),
    edate = with_format(spss_seconds(as.numeric(as.Date(c("2026-12-12", "1999-01-01", NA, "1970-01-01",
                                                          "2001-09-09", "2400-02-29"))) * 86400), "EDATE10"),
    jdate = with_format(spss_seconds(as.numeric(as.Date(c("2026-12-12", "1999-01-01", NA, "1970-01-01",
                                                          "2001-09-09", "2400-02-29"))) * 86400), "JDATE7"),
    sdate = with_format(spss_seconds(as.numeric(as.Date(c("2026-12-12", "1999-01-01", NA, "1970-01-01",
                                                          "2001-09-09", "2400-02-29"))) * 86400), "SDATE10"),
    qyr = with_format(spss_seconds(as.numeric(as.Date(c("2026-12-12", "1999-01-01", NA, "1970-01-01",
                                                        "2001-09-09", "2400-02-29"))) * 86400), "QYR6"),
    moyr = with_format(spss_seconds(as.numeric(as.Date(c("2026-12-12", "1999-01-01", NA, "1970-01-01",
                                                         "2001-09-09", "2400-02-29"))) * 86400), "MOYR8")
  ),
  datetime_full = data.frame(t = utc("2026-12-12 13:45:59", "1999-01-01 00:00:00", NA, "2001-09-09 01:46:40")),
  datetime_minutes = data.frame(t = utc("2026-12-12 13:45:00", "1999-01-01 00:00:00", NA, "2001-09-09 01:46:00")),
  datetime_midnight = data.frame(t = utc("2026-12-12 00:00:00", "1999-01-01 00:00:00", NA)),
  datetime_fraction = data.frame(t = utc("2026-12-12 13:45:59.7", "1999-01-01 00:00:00", "2001-09-09 01:46:40.25")),
  datetime_all_na = data.frame(t = utc(NA, NA)),
  times = data.frame(
    tm = as_hms(c(0, 59, 3600, 45296, 86399, NA)),
    tm_over = as_hms(c(90000, 360000, 1, 2, 3, 4)),
    tm_fraction = as_hms(c(1.5, 2.25, 3, 4, 5, 6)),
    dtime = with_format(c(0, 90061, 3600, 86400, NA, 59), "DTIME11")
  ),
  time_negative = data.frame(tm = as_hms(c(-1, -3600, 1))),
  mixed_formats = data.frame(
    n = with_format(c(1.5, 2, 3), "F8.2"),
    d = with_format(c(1, 2, 3), "DOLLAR8"),
    p = with_format(c(10, 20, 30), "PCT5.1"),
    e = with_format(c(1e10, 2e-5, 3), "E12.4")
  )
)

compress_modes <- list(byte = "byte", none = "none")

oracle <- function(path, name) {
  input <- tempfile(fileext = ".json")
  output <- tempfile(fileext = ".json")
  write_json(list(path = path), input, auto_unbox = TRUE)
  log <- suppressWarnings(system2("Rscript", c("--vanilla", file.path(root, "src-r", "read_sav.R"), input, output),
                                  stdout = TRUE, stderr = TRUE, env = paste0("R_LIBS=", Sys.getenv("R_LIBS"))))
  status <- attr(log, "status")
  if (!is.null(status) && status != 0) {
    cat("oracle failed:", name, "\n", paste(log, collapse = "\n"), "\n")
    return(FALSE)
  }
  file.copy(output, file.path(out_dir, paste0(name, ".json")), overwrite = TRUE)
  TRUE
}

for (name in names(cases)) {
  path <- file.path(out_dir, paste0(name, ".sav"))
  write_sav(cases[[name]], path, compress = "byte")
  if (!oracle(path, name)) file.remove(path)
}

# 圧縮の方式を変えても、同じ値になる。期待値は byte 圧縮のものを使い回す。
base <- cases[["many_rows"]]
write_sav(base, file.path(out_dir, "many_rows_none.sav"), compress = "none")
file.copy(file.path(out_dir, "many_rows.json"), file.path(out_dir, "many_rows_none.json"))
write_sav(cases[["long_strings"]], file.path(out_dir, "long_strings_none.sav"), compress = "none")
file.copy(file.path(out_dir, "long_strings.json"), file.path(out_dir, "long_strings_none.json"))

# zlib 圧縮 (.zsav)。C++ のエンジンは対応しないため、期待値は置かず、エラーになることだけを見る。
write_sav(cases[["basic"]], file.path(out_dir, "zlib_compressed.sav"), compress = "zsav")

cat("fixtures:", length(list.files(out_dir)), "files\n")
