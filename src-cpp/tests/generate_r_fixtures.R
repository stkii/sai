# C++ エンジンのテストが参照する期待値を、R 実装 (src-r/) の実際の出力から作る。
# C++ のテストは生成済みの fixtures/ を読むだけで、R を必要としない。
#
# 使い方 (リポジトリルートから。R_LIBS には jsonlite / psych / EFAtools / smacof が
# 入ったライブラリを指定する):
#   R_LIBS=<library path> Rscript --vanilla src-cpp/tests/generate_r_fixtures.R
# 因子分析の期待値は fixtures/factor_spss.json の相関行列を使う。このファイルは
# generate_spss_factor_fixture.R が作る。

script_path <- sub("--file=", "", grep("--file=", commandArgs(FALSE), value = TRUE)[1])
tests_dir <- dirname(normalizePath(script_path))
r_root <- normalizePath(file.path(tests_dir, "..", "..", "src-r"))
fixtures <- file.path(tests_dir, "fixtures")
source(file.path(r_root, "R", "common.R"))
set.seed(20261204)

to_json <- function(x) {
  as.character(jsonlite::toJSON(x, auto_unbox = TRUE, na = "null", null = "null", digits = NA))
}

write_lines <- function(lines, name) {
  con <- file(file.path(fixtures, name), "wb")
  on.exit(close(con))
  writeLines(enc2utf8(lines), con, useBytes = TRUE)
}

# ---- 表示用の数値整形 (.FmtNum) --------------------------------------------

signs <- function(x) x * sample(c(-1, 1), length(x), replace = TRUE)
values <- c(
  0, -0, 1, -1, 2.5, 100000, 123456.7, 99995, 99994.999, 9999.5, 9999.4999, 10000.5,
  999.95, 99.995, 9.9995, 0.99995, 0.099995, 0.0099995, 0.00099995, 9.9995e-5,
  0.0001, 0.00012345, 0.000099999, 1e-5, 1e-20, 4.774e-16, -2.00004, 1 / 3, 2 / 3,
  1.0005, 2.0005, 1.0625, 2.1875, 0.12345, 12.345, 1000000000000002, 1e15, 1e22,
  -1e22, 1e100, 1e-100, Inf, -Inf, NaN,
  signs(10^runif(1200, -9, 12)),
  # 4 桁目の直後が 5 になる値 (丸めの境界)
  signs((sample(1000:9999, 800, TRUE) + 0.5) * 10^sample(-7:6, 800, TRUE)),
  # 2 進数で正確に表せる中間値
  signs(sample(1:200000, 600, TRUE) / sample(c(8, 16, 32, 64, 128), 600, TRUE)),
  # 桁が繰り上がる付近
  signs(10^sample(-6:12, 400, TRUE) * runif(400, 0.9999, 1.0001))
)
write_lines(
  sprintf("%s\t%s", sprintf("%.17g", values), vapply(values, .FmtNum, character(1))),
  "fmt_num.tsv"
)

# ---- 数値化 (.CoerceNumeric) -----------------------------------------------

# "0x." と "0x.p1" は数字が 1 つもないのに 0 になるため、意図して含めない。
# 非 ASCII の空白と、半角の空白・タブ・改行以外だけのセルは、R と扱いが違うものを含めない。
strings <- c(
  "1", " 1 ", "\t5\n", "\r5\r", "\v5", "\f5", "5\v", "", " ", "  \t ",
  "+5", "-5", "++5", "+-5", "- 5", "5 5", ".5", "5.", "1.e3", ".e3", ".", "+.", "e1",
  "1e", "1e+", "1e3", "1E-3", "1ee5", "1e5.5", "1..2", "1d3", "1L", "00012", "1_000",
  "1,000", "5%", "abc", "TRUE", "NA", "NA_real_", "NaN", "-NaN", "nan(1)", "inf(1)",
  "Inf", "+Inf", "-inf", "iNf", "infinity", "INFINITY", "infinit", "infinityx",
  "1e999", "-1e999", "1e-999", "0.1", "3.14159265358979", "-0",
  "0x1A", "-0x10", "0X1Ap-1", "0x1.8", "0x1.8p1", "0x.8p1", "0x1.", "0x", "0xg",
  "0x1p", "0x1p+", "0b1", "\uff11\uff12",
  "5\u3000", "5\u00a0", "\u00a05", "\u00a0", "5 \u3000 ", "5\u3000x",
  "Inf\u3000", "0x1A\u3000", "5\u2007", "5\u200b",
  "5\u202f", "5\ufeff", "5\u0085"
)
coerce_rows <- vapply(strings, function(s) {
  z <- .CoerceNumeric(s)
  value <- if (is.na(z$values)) "null" else to_json(sprintf("%.17g", z$values))
  sprintf('{"input":%s,"value":%s,"failed":%s}', to_json(s), value, tolower(z$failed > 0))
}, character(1))
write_lines(c("[", paste(coerce_rows, collapse = ",\n"), "]"), "coerce.json")

# ---- 記述統計 (cli.R の実行結果) --------------------------------------------

request <- function(columns, options = NULL, rows = NULL, method = "describe") {
  headers <- names(columns)
  if (is.null(rows)) {
    n <- if (length(columns) == 0) 0 else length(columns[[1]])
    rows <- lapply(seq_len(n), function(i) lapply(unname(columns), function(col) {
      if (is.na(col[[i]])) NULL else col[[i]]
    }))
  }
  if (is.null(options)) options <- setNames(list(), character(0))
  list(method = method, headers = as.list(headers), rows = rows, options = options)
}

chr <- function(x) {
  ifelse(is.na(x), NA_character_, trimws(format(x, digits = 15, scientific = FALSE, trim = TRUE)))
}
shape <- list(extras = list(skewness = TRUE, kurtosis = TRUE))
sorted <- function(mode) list(sort = mode, extras = list(skewness = TRUE, kurtosis = TRUE))
ties <- list(
  a = c("1", "2", "3"), b = c("2", "3", "4"), c = c("3", "2", "1"),
  d = c("", "", ""), e = c("4", "3", "2"), f = c("9", "9", "9")
)
likert <- setNames(lapply(1:6, function(j) {
  x <- as.character(sample(1:5, 200, TRUE))
  x[sample(200, j - 1)] <- ""
  x
}), paste0("q", 1:6))

cases <- list(
  basic = request(list(x = c("1", "2", "3", "4"), y = c("2", "4", "6", "8"))),
  shape_both = request(list(x = c("1", "2", "3", "4", "10"), y = c("2", "4", "6", "8", "10")), shape),
  skewness_only = request(list(x = c("1", "2", "3", "4", "10")), list(extras = list(skewness = TRUE))),
  kurtosis_only = request(list(x = c("1", "2", "3", "4", "10")), list(extras = list(kurtosis = TRUE))),
  missing_and_short_rows = request(
    list(x = NA, y = NA), shape,
    rows = list(list("1", "5"), list("", "6"), list(NULL, "7"), list("4"), list("9", "   "))
  ),
  non_numeric = request(list(x = c("1", "abc", "3", "NaN", "NA"), y = c("1,000", "2", "3", "4", "5"))),
  sort_desc_ties = request(ties, sorted("mean_desc")),
  sort_asc_ties = request(ties, sorted("mean_asc")),
  sort_default = request(ties, sorted("default")),
  all_missing = request(list(x = c("", "")), shape),
  n1 = request(list(x = "5"), shape),
  n2 = request(list(x = c("1", "2")), shape),
  n3 = request(list(x = c("1", "2", "4")), shape),
  n4 = request(list(x = c("1", "2", "4", "8")), shape),
  constant = request(list(x = rep("3", 5), y = rep("0.1", 5)), shape),
  zero_rows = request(list(x = character(0), y = character(0)), shape, rows = list()),
  large_values = request(list(x = c("123456", "234567", "345678", "456789")), shape),
  positive_infinity = request(list(x = c("1", "2", "Inf", "4")), shape),
  negative_infinity = request(list(x = c("-Inf", "2", "3", "4")), shape),
  both_infinities = request(list(x = c("-Inf", "Inf", "3", "4")), shape),
  likert = request(likert, shape),
  continuous = request(list(x = chr(rnorm(100, 50, 10)), y = chr(rexp(100))), shape),
  large_offset = request(list(x = chr(1e9 + rnorm(50))), shape),
  unknown_sort = request(list(x = c("1", "abc")), list(sort = "bogus")),
  no_variables = request(setNames(list(), character(0)), rows = list())
)

run_cli <- function(input) {
  in_path <- tempfile(fileext = ".json")
  out_path <- tempfile(fileext = ".json")
  writeLines(enc2utf8(to_json(input)), in_path, useBytes = TRUE)
  log <- suppressWarnings(system2(
    file.path(R.home("bin"), "Rscript"),
    c("--vanilla", shQuote(file.path(r_root, "cli.R")), shQuote(in_path), shQuote(out_path)),
    stdout = TRUE, stderr = TRUE
  ))
  status <- attr(log, "status")
  if (is.null(status)) {
    return(sprintf('"output":%s', paste(readLines(out_path, encoding = "UTF-8"), collapse = "")))
  }
  prefix <- "R 実行エラー: "
  line <- grep(prefix, log, value = TRUE, fixed = TRUE)
  if (length(line) != 1) stop("cli.R が想定外の失敗をしました: ", paste(log, collapse = "\n"))
  sprintf('"error":%s', to_json(sub(prefix, "", line, fixed = TRUE)))
}

write_cases <- function(cases, name) {
  rows <- vapply(names(cases), function(case) {
    sprintf('{"name":%s,"input":%s,%s}', to_json(case), to_json(cases[[case]]), run_cli(cases[[case]]))
  }, character(1))
  write_lines(c("[", paste(rows, collapse = ",\n"), "]"), name)
}
write_cases(cases, "describe_cases.json")
# ---- 相関 (cor.test) --------------------------------------------------------

# cor.test は標本が小さいと順位相関を正確検定に切り替えるため、exact = FALSE で
# t 近似 (Spearman) と正規近似 (Kendall) に固定する。
set.seed(20261207)

with_missing <- function(x, count) {
  x[sample(length(x), count)] <- NA
  x
}
likert_x <- sample(1:5, 120, TRUE)
likert_y <- pmin(5, pmax(1, likert_x + sample(-2:2, 120, TRUE)))
base_x <- rnorm(60)
pairs <- list(
  small_no_ties = list(x = 1:7, y = c(2, 1, 4, 3, 7, 5, 6)),
  small_ties = list(x = c(1, 1, 1, 2, 2, 3, 4, 4, 4, 5), y = c(1, 2, 2, 2, 3, 3, 3, 4, 5, 5)),
  n3 = list(x = c(1, 2, 4), y = c(3, 1, 7)),
  negative = list(x = 1:12, y = c(12, 11, 9, 10, 8, 6, 7, 4, 5, 3, 1, 2)),
  likert = list(x = likert_x, y = likert_y),
  continuous = list(x = base_x, y = 0.4 * base_x + rnorm(60)),
  strong = list(x = base_x, y = base_x + rnorm(60, sd = 0.05)),
  pairwise_missing = list(x = with_missing(rnorm(40), 7), y = with_missing(rnorm(40), 5)),
  large_offset = list(x = 1e9 + base_x, y = 1e9 + 0.3 * base_x + rnorm(60))
)
correlation_rows <- unlist(lapply(names(pairs), function(name) {
  # JSON への書き出しで有効桁が落ちるため、C++ のテストが読むのと同じ値で検定する。
  x <- jsonlite::fromJSON(to_json(as.numeric(pairs[[name]]$x)))
  y <- jsonlite::fromJSON(to_json(as.numeric(pairs[[name]]$y)))
  vapply(c("pearson", "spearman", "kendall"), function(method) {
    test <- cor.test(x, y, method = method, exact = FALSE)
    to_json(list(
      name = name, method = method, x = x, y = y, n = sum(complete.cases(x, y)),
      r = unname(test$estimate), p = test$p.value
    ))
  }, character(1))
}))

# t 分布の両側確率。小さい p、大きい自由度、星の閾値の付近を含める。
grid <- expand.grid(
  r = c(0, 1e-12, 1e-6, 0.001, 0.05, 0.3, 0.7, 0.95, 0.999999, -0.5),
  n = c(3, 4, 5, 10, 30, 101, 1000, 100000, 10000000)
)
at_threshold <- expand.grid(alpha = c(0.05, 0.01, 0.001), n = c(5, 30, 1000))
critical <- qt(at_threshold$alpha / 2, at_threshold$n - 2, lower.tail = FALSE)
grid <- rbind(
  grid,
  data.frame(r = critical / sqrt(critical^2 + at_threshold$n - 2), n = at_threshold$n)
)
t_value <- grid$r * sqrt((grid$n - 2) / (1 - grid$r^2))
grid$p <- 2 * pt(abs(t_value), grid$n - 2, lower.tail = FALSE)
significance_rows <- vapply(seq_len(nrow(grid)), function(i) to_json(as.list(grid[i, ])), character(1))

write_lines(
  c(
    '{"pairs":[', paste(correlation_rows, collapse = ",\n"),
    '],"significance":[', paste(significance_rows, collapse = ",\n"), "]}"
  ),
  "correlation.json"
)

# ---- 相関 (cli.R の実行結果) ------------------------------------------------

# cli.R の順位相関は、同順位がなく標本が小さいと正確検定を使い、C++ の近似検定と
# 星が一致しない。Spearman と Kendall の例は、同順位のあるデータに限る。
corr <- function(columns, method = NULL, na = NULL, rows = NULL) {
  options <- c(
    if (!is.null(method)) list(method = method),
    if (!is.null(na)) list(na = na)
  )
  request(columns, if (length(options) > 0) options, rows, method = "correlation")
}
items <- setNames(lapply(1:5, function(j) {
  base <- rep(1:5, 24)
  x <- as.character(pmin(5, pmax(1, base + sample(-j:j, 120, TRUE))))
  x
}), paste0("q", 1:5))
gaps <- items
for (j in seq_along(gaps)) gaps[[j]][sample(120, 3 * j)] <- ""
measures <- list(x = chr(rnorm(30, 50, 10)), y = chr(rnorm(30)), z = chr(rexp(30)))
measures$y <- chr(as.numeric(measures$x) / 20 + as.numeric(measures$y))

correlation_cases <- list(
  default_options = corr(measures),
  constant_column = corr(list(x = c("1", "2", "3", "4"), c = rep("0.1", 4), y = c("2", "1", "4", "3"))),
  constant_column_pairwise = corr(
    list(x = c("1", "2", "3", "4"), c = rep("7", 4)), "pearson", "pairwise.complete.obs"
  ),
  perfect = corr(list(x = c("1", "2", "3", "4", "5"), y = c("5", "4", "3", "2", "1"))),
  positive_infinity = corr(list(x = c("1", "2", "Inf", "4"), y = c("2", "1", "4", "3"))),
  short_rows = corr(
    list(x = NA, y = NA), na = "pairwise.complete.obs",
    rows = list(list("1", "5"), list("2"), list("3", "7"), list(NULL, "8"), list("5", "6"))
  ),
  pairwise_too_few = corr(
    list(x = c("1", "2", "", ""), y = c("", "3", "4", "5")), na = "pairwise.complete.obs"
  ),
  listwise_too_few = corr(list(x = c("1", "2", "", "4"), y = c("1", "", "3", "5"))),
  non_numeric = corr(list(x = c("1", "2", "abc", "4", "5"), y = c("2", "1", "4", "3", "5"))),
  non_numeric_error = corr(list(x = c("1", "2", "3", "4"), g = c("a", "b", "a", "b"))),
  one_variable = corr(list(x = c("1", "2", "3"))),
  one_variable_bad_method = corr(list(x = c("1", "2", "3")), "bogus"),
  bad_method = corr(measures, "bogus", "all.obs"),
  bad_missing = corr(measures, "pearson", "all.obs")
)
for (method in c("pearson", "spearman", "kendall")) {
  for (na in c("complete.obs", "pairwise.complete.obs")) {
    mode <- if (na == "complete.obs") "listwise" else "pairwise"
    correlation_cases[[paste("complete", method, mode, sep = "_")]] <- corr(items, method, na)
    correlation_cases[[paste("missing", method, mode, sep = "_")]] <- corr(gaps, method, na)
  }
}
write_cases(correlation_cases, "correlation_cases.json")

# ---- 距離 (cli.R の実行結果) ------------------------------------------------

# 無限大を含むデータは含めない。R は片方の次元を黙って除いて拡大するが、C++ はエラーにする。
# 平均が 0 の系列は、丸め誤差なしで 0 になる値だけを使う。
set.seed(20261208)

dist_case <- function(columns, ..., rows = NULL) {
  options <- list(...)
  request(columns, if (length(options) > 0) options, rows, method = "distance")
}
scores <- setNames(lapply(1:4, function(j) chr(round(rnorm(8, 10 * j, j), 2))), paste0("v", 1:4))
holes <- scores
holes$v1[2] <- NA
holes$v3[5] <- ""
flat <- list(a = rep("0.1", 5), b = c("1", "2", "3", "4", "5"), c = c("2", "4", "5", "4", "9"))
zero_mean <- list(a = c("-1", "0", "1"), b = c("1", "2", "4"), c = c("-2", "-1", "0"), d = c("0", "0", "0"))
flat_case <- list(a = c("3", "1", "2"), b = c("3", "4", "5"), c = c("3", "9", "7"))

distance_cases <- list(
  default_options = dist_case(scores),
  one_variable = dist_case(list(x = c("1", "2", "3"))),
  too_few_cases = dist_case(list(x = c("1", ""), y = c("2", "3"))),
  bad_between = dist_case(scores, between = "rows"),
  bad_measure = dist_case(scores, measure = "bogus"),
  bad_standardize = dist_case(scores, standardize = "all.obs"),
  bad_unit = dist_case(scores, standardizeBy = "column"),
  minkowski_zero = dist_case(scores, measure = "minkowski", minkowskiP = 0),
  minkowski_negative = dist_case(scores, measure = "minkowski", minkowskiP = -1),
  minkowski_default = dist_case(scores, measure = "minkowski"),
  minkowski_three = dist_case(scores, measure = "minkowski", minkowskiP = 3),
  minkowski_fraction = dist_case(scores, measure = "minkowski", minkowskiP = 1.5),
  ignored_order = dist_case(scores, measure = "euclid", minkowskiP = -1),
  listwise_cases = dist_case(holes, between = "cases"),
  listwise_variables = dist_case(holes, measure = "cosine"),
  non_numeric = dist_case(list(x = c("1", "abc", "3", "4"), y = c("2", "3", "5", "9"))),
  constant_correlation = dist_case(flat, measure = "correlation"),
  zero_cosine = dist_case(zero_mean, measure = "cosine"),
  small_similarity = dist_case(
    list(x = c("1", "2", "3", "4", "5", "6"), y = c("2", "6", "1", "5", "4", "2.9")),
    measure = "correlation"
  ),
  orthogonal_cosine = dist_case(list(x = c("1", "0"), y = c("0", "1")), measure = "cosine"),
  large_values = dist_case(list(x = c("100000", "5"), y = c("3", "900000")), measure = "seuclid"),
  tiny_values = dist_case(list(x = c("0.000001", "0.000002"), y = c("0.000004", "0.000009"))),
  identical_series = dist_case(list(x = c("1", "2"), y = c("1", "2"))),
  max_zero = dist_case(zero_mean, standardize = "max"),
  mean_zero = dist_case(zero_mean, standardize = "mean")
)
for (measure in c("euclid", "seuclid", "chebychev", "block", "minkowski", "correlation", "cosine")) {
  for (between in c("variables", "cases")) {
    distance_cases[[paste("measure", measure, between, sep = "_")]] <-
      dist_case(scores, measure = measure, between = between, minkowskiP = 2.5)
  }
}
for (standardize in c("z", "range", "rescale", "max", "mean", "sd")) {
  for (by in c("variable", "case")) {
    for (between in c("variables", "cases")) {
      distance_cases[[paste("standardize", standardize, by, between, sep = "_")]] <-
        dist_case(scores, standardize = standardize, standardizeBy = by, between = between)
    }
  }
  distance_cases[[paste("flat_variable", standardize, sep = "_")]] <-
    dist_case(flat, standardize = standardize)
  distance_cases[[paste("flat_case", standardize, sep = "_")]] <-
    dist_case(flat_case, standardize = standardize, standardizeBy = "case", between = "cases")
}
write_cases(distance_cases, "distance_cases.json")

cat(sprintf("distance cases: %d\n", length(distance_cases)))

# ---- 有意確率の整形 (.FmtP) -------------------------------------------------

# 乱数を使う節が後に続くため、独立した seed を置く。
set.seed(20261210)
p_values <- c(
  0, 1, NaN, 0.5, 0.0005, 0.000999999, 0.001, 0.0010000001, 0.0094999, 0.0095, 0.0099,
  0.0099999999, 0.01, 0.010001, 0.0494999, 0.0495, 0.0497, 0.04999999999, 0.05, 0.0500001,
  0.0625, 0.1875, 0.9995, 10^runif(300, -4, 0), 0.05 - 10^runif(100, -9, -3),
  0.01 - 10^runif(100, -9, -3)
)
write_lines(
  sprintf("%s\t%s", sprintf("%.17g", p_values), vapply(p_values, .FmtP, character(1))),
  "fmt_p.tsv"
)

# ---- 回帰 (lm) ---------------------------------------------------------------

# 共線性が弱く、どの項も除外されないデータだけを使う。除外の規則は R と異なる。
n <- 60
a <- rnorm(n)
b <- 0.4 * a + rnorm(n)
c3 <- rnorm(n)
fits <- list(
  one = list(y = 2 + 0.5 * a + rnorm(n), x = list(a)),
  three = list(y = 1 + a - b + 0.2 * c3 + rnorm(n), x = list(a, b, c3)),
  interaction = list(y = a + b + 0.7 * a * b + rnorm(n), x = list(a, b, a * b)),
  strong = list(y = 3 * a + rnorm(n, sd = 1e-3), x = list(a, c3)),
  weak = list(y = rnorm(n), x = list(a, b, c3)),
  large_offset = list(y = 1e6 + a + rnorm(n), x = list(1e6 + a, 1e3 + b)),
  scales = list(y = a + rnorm(n), x = list(a * 1e5, c3 * 1e-5)),
  small = list(y = c(2, 4, 3, 7, 6), x = list(c(1, 2, 3, 4, 5), c(2, 1, 4, 3, 6)))
)
roundtrip <- function(x) jsonlite::fromJSON(to_json(as.numeric(x)))
fit_rows <- vapply(names(fits), function(name) {
  y <- roundtrip(fits[[name]]$y)
  x <- lapply(fits[[name]]$x, roundtrip)
  frame <- as.data.frame(setNames(x, paste0("x", seq_along(x))))
  frame$y <- y
  s <- summary(lm(y ~ ., data = frame))
  f <- s$fstatistic
  slopes <- unname(coef(lm(y ~ ., data = frame)))[-1]
  to_json(list(
    name = name, y = y, x = x,
    coefficients = lapply(seq_len(nrow(s$coefficients)), function(i) unname(s$coefficients[i, ])),
    betas = as.list(slopes * vapply(x, sd, numeric(1)) / sd(y)),
    r_squared = s$r.squared, adjusted = s$adj.r.squared, sigma = s$sigma,
    f = unname(f[1]), f_p = unname(pf(f[1], f[2], f[3], lower.tail = FALSE)),
    df = unname(f[3])
  ))
}, character(1))

t_grid <- expand.grid(t = c(0, 1e-8, 0.01, 0.5, 1, 2, 5, 40, 1000, -3), df = c(1, 2, 5, 30, 1000, 1e6))
t_grid$p <- 2 * pt(abs(t_grid$t), t_grid$df, lower.tail = FALSE)
f_grid <- expand.grid(f = c(1e-6, 0.1, 1, 3, 10, 100, 1e4), df1 = c(1, 2, 7, 40), df2 = c(1, 4, 30, 1000, 1e6))
f_grid$p <- pf(f_grid$f, f_grid$df1, f_grid$df2, lower.tail = FALSE)
grid_rows <- function(g) vapply(seq_len(nrow(g)), function(i) to_json(as.list(g[i, ])), character(1))
write_lines(
  c(
    '{"fits":[', paste(fit_rows, collapse = ",\n"),
    '],"t":[', paste(grid_rows(t_grid), collapse = ",\n"),
    '],"f":[', paste(grid_rows(f_grid), collapse = ",\n"), "]}"
  ),
  "regression.json"
)

# ---- 回帰 (cli.R の実行結果) -------------------------------------------------

reg <- function(columns, ..., rows = NULL) {
  options <- list(...)
  request(columns, if (length(options) > 0) options, rows, method = "regression")
}
base <- list(
  y = chr(round(10 + a + b + rnorm(n), 3)), a = chr(round(a, 3)),
  b = chr(round(b, 3)), c = chr(round(c3, 3))
)
gappy <- base
gappy$a[c(3, 10)] <- ""
gappy$y[7] <- NA
likert <- list(
  y = as.character(sample(1:7, 80, TRUE)), q1 = as.character(sample(1:5, 80, TRUE)),
  q2 = as.character(sample(1:5, 80, TRUE)), q3 = as.character(sample(1:5, 80, TRUE))
)
tiny <- list(y = c("2", "4", "3", "7", "6"), a = c("1", "2", "3", "4", "5"), b = c("2", "1", "4", "3", "6"))
pair <- function(x, y) list(x, y)

regression_cases <- list(
  one_predictor = reg(base[c("y", "a")], dependent = "y"),
  three_predictors = reg(base, dependent = "y"),
  dependent_last = reg(base[c("a", "b", "y")], dependent = "y"),
  explicit_flags = reg(base, dependent = "y", allInteractions = FALSE, interactions = list()),
  one_interaction = reg(base, dependent = "y", interactions = list(pair("a", "b"))),
  reversed_pair = reg(base, dependent = "y", interactions = list(pair("c", "a"), pair("b", "a"))),
  duplicate_pair = reg(base, dependent = "y", interactions = list(pair("a", "b"), pair("b", "a"))),
  all_interactions = reg(base, dependent = "y", allInteractions = TRUE),
  all_overrides_pairs = reg(base, dependent = "y", allInteractions = TRUE, interactions = list(pair("b", "c"))),
  all_with_one_predictor = reg(base[c("y", "a")], dependent = "y", allInteractions = TRUE),
  listwise = reg(gappy, dependent = "y"),
  likert = reg(likert, dependent = "y"),
  likert_interactions = reg(likert, dependent = "y", allInteractions = TRUE),
  small = reg(tiny, dependent = "y"),
  non_numeric = reg(list(y = c("1", "3", "2", "6", "x"), a = c("1", "2", "3", "4", "5")), dependent = "y"),
  no_dependent = reg(tiny),
  empty_dependent = reg(tiny, dependent = ""),
  unknown_dependent = reg(tiny, dependent = "z"),
  no_predictors = reg(tiny["y"], dependent = "y"),
  short_pair = reg(tiny, dependent = "y", interactions = list(list("a"))),
  pair_with_dependent = reg(tiny, dependent = "y", interactions = list(pair("a", "y"))),
  invalid_pair_with_all = reg(tiny, dependent = "y", allInteractions = TRUE, interactions = list(pair("a", "z"))),
  too_few_cases = reg(list(y = c("1", ""), a = c("2", "3")), dependent = "y"),
  saturated = reg(list(y = c("1", "3"), a = c("1", "2")), dependent = "y"),
  too_many_terms = reg(
    list(y = c("1", "3", "2", "5"), a = c("1", "2", "3", "4"), b = c("2", "1", "4", "9"), c = c("5", "3", "4", "1")),
    dependent = "y", allInteractions = TRUE
  )
)
# 標準化係数は R の出力にない。同じ項で lm を当てはめ直し、b × sd(x) / sd(y) で求めて列を足す。
with_beta <- function(input, result) {
  if (!startsWith(result, '"output":')) return(result)
  out <- jsonlite::fromJSON(sub('^"output":', "", result), simplifyVector = FALSE)
  table <- out$sections[[1]]$table
  data <- .AsNumericDf(.RowsFromTable(input$rows), unlist(input$headers))
  data <- data[complete.cases(data), , drop = FALSE]
  y <- data[[input$options$dependent]]
  terms <- vapply(table$rows, `[[`, "", 1)[-1]
  columns <- lapply(terms, function(term) {
    Reduce(`*`, lapply(strsplit(term, " × ", fixed = TRUE)[[1]], function(v) data[[v]]))
  })
  frame <- as.data.frame(setNames(columns, paste0("t", seq_along(columns))))
  frame$y <- y
  betas <- c("—", vapply(seq_along(columns), function(i) {
    .FmtNum(unname(coef(lm(y ~ ., data = frame))[i + 1]) * sd(columns[[i]]) / sd(y))
  }, character(1)))
  # C++ の見出しは半角の "#"。R は全角の "＃" を返す
  table$headers[[1]] <- "#"
  table$headers <- append(table$headers, list("標準化係数"), after = 3)
  table$rows <- Map(function(row, beta) append(row, list(beta), after = 3), table$rows, betas)
  out$sections[[1]]$table <- table
  sprintf('"output":%s', to_json(out))
}
regression_rows <- vapply(names(regression_cases), function(case) {
  input <- regression_cases[[case]]
  sprintf('{"name":%s,"input":%s,%s}', to_json(case), to_json(input), with_beta(input, run_cli(input)))
}, character(1))
write_lines(c("[", paste(regression_rows, collapse = ",\n"), "]"), "regression_cases.json")
cat(sprintf("fmt_p: %d, regression: %d fits, %d cases\n", length(p_values), length(fits), length(regression_cases)))

# ---- 分散分析 ----------------------------------------------------------------

# 被験者間: 各効果の Type III 平方和。効果符号化 (contr.sum) の下で当該項の列を抜いた残差平方和の増分
# を drop1 で求める。空のセルがない計画だけを作る (空セルは R の lm では推定できない項が出るため、
# 手で導いた値をテストに直接書く)。
between_fit <- function(levels, counts) {
  grid <- do.call(expand.grid, c(lapply(levels, seq_len), list(KEEP.OUT.ATTRS = FALSE)))
  names(grid) <- paste0("f", seq_along(levels))
  rows <- grid[rep(seq_len(nrow(grid)), times = counts), , drop = FALSE]
  y <- rnorm(nrow(rows)) + rowSums(sapply(rows, function(v) 0.4 * v))
  data <- as.data.frame(lapply(rows, factor))
  data$y <- y
  formula <- as.formula(paste("y ~", paste(names(rows), collapse = "*")))
  fit <- lm(formula, data = data, contrasts = setNames(rep(list("contr.sum"), length(levels)), names(rows)))
  dropped <- drop1(fit, scope = ~., test = "F")
  terms <- setdiff(rownames(dropped), "<none>")
  effects <- lapply(terms, function(term) {
    list(factors = as.list(match(strsplit(term, ":", fixed = TRUE)[[1]], names(rows)) - 1),
         df = dropped[term, "Df"], ss = dropped[term, "Sum of Sq"])
  })
  list(
    levels = as.list(levels),
    codes = lapply(rows, function(v) as.list(v - 1)) |> unname(),
    y = as.list(y), effects = effects,
    error_df = fit$df.residual, error_ss = sum(resid(fit)^2)
  )
}
between_designs <- list(
  between_fit(3, rep(c(10, 8, 12), 1)),
  between_fit(c(2, 2), c(3, 4, 5, 3)),
  between_fit(c(2, 2), c(9, 1, 2, 6)),
  between_fit(c(3, 2), c(2, 5, 3, 4, 6, 2)),
  between_fit(c(3, 4), sample(1:4, 12, TRUE) + 1),
  between_fit(c(2, 2, 2), sample(1:4, 8, TRUE) + 1),
  between_fit(c(3, 2, 2), sample(1:3, 12, TRUE) + 1),
  between_fit(c(2, 3, 4), sample(1:2, 24, TRUE) + 1),
  between_fit(c(2, 2, 2, 2), sample(1:3, 16, TRUE) + 1),
  between_fit(c(5), c(2, 2, 3, 3, 4)),
  between_fit(c(4, 4), sample(1:3, 16, TRUE))
)
between_designs <- between_designs[!vapply(between_designs, is.null, logical(1))]

# 反復測定 (被験者内要因だけ): 平方和は aov の Error 層、球面性は SSD と mauchly.test から。
# stats の mauchly.test は p 値の式に条件数 p を使っている (効果の次元 m とするのが式の本来の形)
# ため、W だけ mauchly.test から取り、近似式は m で組み直す。
Proj <- stats:::Proj
Thin.row <- stats:::Thin.row
within_fit <- function(levels, n) {
  r <- prod(levels)
  grid <- do.call(expand.grid, c(lapply(levels, seq_len), list(KEEP.OUT.ATTRS = FALSE)))
  grid <- grid[do.call(order, as.list(grid)), , drop = FALSE]   # 最初の要因が最も遅く変わる順
  names(grid) <- paste0("f", seq_along(levels))
  grid_factors <- as.data.frame(lapply(grid, factor))   # model.matrix に水準として扱わせる
  subject_effect <- rnorm(n)
  Y <- matrix(rnorm(n * r), n, r) * rep(runif(r, 0.5, 2), each = n) + subject_effect +
    rep(rowSums(sapply(grid, function(v) 0.5 * v)), each = n)
  long <- data.frame(subj = factor(rep(sprintf("s%02d", seq_len(n)), times = r)))
  for (f in names(grid)) long[[f]] <- factor(rep(grid[[f]], each = n))
  long$y <- as.vector(Y)
  inner <- paste(names(grid), collapse = "*")
  fit <- aov(as.formula(sprintf("y ~ %s + Error(subj/(%s))", inner, inner)), data = long)
  tables <- summary(fit)
  pick <- function(stratum, term) {
    t <- tables[[stratum]][[1]]
    t[trimws(rownames(t)) == term, , drop = FALSE]
  }
  mlm <- lm(Y ~ 1)
  ssd <- SSD(mlm)
  terms <- unlist(lapply(seq_along(levels), function(k) combn(names(grid), k, simplify = FALSE)), recursive = FALSE)
  effects <- lapply(terms, function(tm) {
    name <- paste(tm, collapse = ":")
    stratum <- sprintf("Error: subj:%s", name)
    effect <- pick(stratum, name)
    error <- pick(stratum, "Residuals")
    M <- as.formula(paste("~", paste(tm, collapse = "*")))
    lower <- unlist(lapply(seq_along(tm), function(k) if (k < length(tm)) combn(tm, k, simplify = FALSE) else list()), recursive = FALSE)
    X <- if (length(lower)) as.formula(paste("~", paste(vapply(lower, paste, "", collapse = ":"), collapse = "+"))) else ~1
    T <- Thin.row(Proj(model.matrix(M, grid_factors)) - Proj(model.matrix(X, grid_factors)))
    m <- nrow(T)
    sp <- stats:::sphericity(ssd, T = T)
    out <- list(
      factors = as.list(match(tm, names(grid)) - 1), df = effect[["Df"]], ss = effect[["Sum Sq"]],
      error_df = error[["Df"]], error_ss = error[["Sum Sq"]], gg = sp$GG.eps, hf = sp$HF.eps
    )
    if (m >= 2) {
      w <- unname(mauchly.test(mlm, M = M, X = X, idata = grid_factors)$statistic)
      df_n <- n - 1
      rho <- 1 - (2 * m^2 + m + 2) / (6 * m * df_n)
      omega <- (m + 2) * (m - 1) * (m - 2) * (2 * m^3 + 6 * m^2 + 3 * m + 2) / (288 * (df_n * m * rho)^2)
      z <- -df_n * rho * log(w)
      f <- m * (m + 1) / 2 - 1
      q1 <- pchisq(z, f, lower.tail = FALSE)
      q2 <- pchisq(z, f + 4, lower.tail = FALSE)
      out <- c(out, list(w = w, chi_square = z, chi_df = f, p = q1 + omega * (q2 - q1)))
    }
    out
  })
  list(
    levels = as.list(levels), scores = lapply(seq_len(n), function(i) as.list(Y[i, ])),
    subject_df = pick("Error: subj", "Residuals")[["Df"]], subject_ss = pick("Error: subj", "Residuals")[["Sum Sq"]],
    effects = effects
  )
}
within_designs <- list(
  within_fit(2, 8), within_fit(3, 10), within_fit(5, 15), within_fit(c(2, 3), 10),
  within_fit(c(3, 3), 9), within_fit(c(2, 2, 2), 7), within_fit(c(3, 2, 4), 12), within_fit(4, 6)
)

chi_grid <- expand.grid(x = c(1e-6, 0.01, 0.5, 1, 3, 8, 20, 60, 200, 1000), df = c(1, 2, 3, 5, 9, 20, 44, 100))
chi_grid$p <- pchisq(chi_grid$x, chi_grid$df, lower.tail = FALSE)
write_lines(
  c(
    '{"between":[', paste(vapply(between_designs, to_json, ""), collapse = ",\n"),
    '],"within":[', paste(vapply(within_designs, to_json, ""), collapse = ",\n"),
    '],"chi_square":[', paste(grid_rows(chi_grid), collapse = ",\n"), "]}"
  ),
  "anova.json"
)

# ---- 分散分析 (cli.R の実行結果) ----------------------------------------------

aov_request <- function(columns, ..., rows = NULL) request(columns, list(...), rows, method = "anova")
g3 <- rep(c("A", "B", "C"), times = c(9, 10, 8))
one_way <- list(g = g3, y = chr(round(rnorm(27) + c(0, 1, 0.5)[match(g3, c("A", "B", "C"))], 3)))
two_way_a <- c(rep("a1", 9), rep("a2", 6))
two_way <- list(
  A = two_way_a, B = c(rep("b1", 5), rep("b2", 4), rep("b1", 2), rep("b2", 4)),
  y = c("5", "6", "7", "5", "6", "9", "10", "8", "9", "3", "4", "7", "8", "9", "7")
)
three_way <- list(
  A = sample(c("a1", "a2", "a3"), 48, TRUE), B = sample(c("b1", "b2"), 48, TRUE),
  C = sample(c("c1", "c2"), 48, TRUE), y = chr(round(rnorm(48, 10, 2), 3))
)
gappy_way <- three_way
gappy_way$y[c(2, 9)] <- c("", "n/a")
gappy_way$A[5] <- "  "
gappy_way$C[11] <- NA
subjects <- sprintf("s%02d", 1:8)
repeated <- list(
  subj = rep(subjects, each = 3), cond = rep(c("pre", "mid", "post"), times = 8),
  y = chr(round(rnorm(24, 10, 2) + rep(c(0, 1, 3), times = 8), 3))
)
repeated_two <- list(
  subj = rep(sprintf("s%02d", 1:6), each = 6),
  A = rep(rep(c("a1", "a2"), each = 3), times = 6), B = rep(c("b1", "b2", "b3"), times = 12),
  y = chr(round(rnorm(36, 10, 2), 3))
)
wide <- list(T1 = chr(round(rnorm(9, 10), 3)), T2 = chr(round(rnorm(9, 13), 3)), T3 = chr(round(rnorm(9, 11), 3)))
wide_gappy <- wide
wide_gappy$T2[4] <- ""
wide_gappy$T3[c(2, 7)] <- c("x", "-")
wide_opts <- list(design = "within", dataLayout = "wide", conditions = list("T1", "T2", "T3"), factorName = "条件")
# modifyList は無名のリストを要素ごとに混ぜてしまうため、名前を指定して丸ごと置き換える
wide_with <- function(...) {
  changes <- list(...)
  for (key in names(changes)) wide_opts[[key]] <- changes[[key]]
  wide_opts
}

anova_cases <- list(
  one_way = aov_request(one_way, dependent = "y", factors = list("g")),
  one_way_string_factors = aov_request(one_way, dependent = "y", factors = "g", design = "between"),
  two_way_unbalanced = aov_request(two_way, dependent = "y", factors = list("A", "B")),
  three_way = aov_request(three_way, dependent = "y", factors = list("A", "B", "C")),
  between_missing = aov_request(gappy_way, dependent = "y", factors = list("A", "B", "C")),
  repeated_one = aov_request(repeated, design = "within", dependent = "y", factors = list("cond"), subject = "subj"),
  repeated_two = aov_request(repeated_two, design = "within", dependent = "y", factors = list("A", "B"), subject = "subj"),
  wide = do.call(aov_request, c(list(wide), wide_opts)),
  wide_missing = do.call(aov_request, c(list(wide_gappy), wide_opts)),
  no_dependent = aov_request(one_way, factors = list("g")),
  no_factors = aov_request(one_way, dependent = "y"),
  unknown_dependent = aov_request(one_way, dependent = "z", factors = list("g")),
  unknown_factor = aov_request(one_way, dependent = "y", factors = list("h")),
  role_conflict = aov_request(one_way, dependent = "y", factors = list("g", "y")),
  subject_conflict = aov_request(repeated, design = "within", dependent = "y", factors = list("cond"), subject = "y"),
  no_subject = aov_request(repeated, design = "within", dependent = "y", factors = list("cond")),
  unknown_subject = aov_request(repeated, design = "within", dependent = "y", factors = list("cond"), subject = "id"),
  unknown_design = aov_request(one_way, design = "mixed", dependent = "y", factors = list("g")),
  unknown_layout = do.call(aov_request, c(list(wide), wide_with(dataLayout = "matrix"))),
  wide_between = do.call(aov_request, c(list(wide), wide_with(design = "between"))),
  wide_one_condition = do.call(aov_request, c(list(wide), wide_with(conditions = list("T1")))),
  wide_no_name = do.call(aov_request, c(list(wide), wide_with(factorName = ""))),
  wide_unknown_condition = do.call(aov_request, c(list(wide), wide_with(conditions = list("T1", "T9")))),
  too_few = aov_request(list(g = c("A", "B"), y = c("1", "2")), dependent = "y", factors = list("g"))
)
anova_rows <- vapply(names(anova_cases), function(case) {
  input <- anova_cases[[case]]
  # C++ の注記は半角の括弧。R は全角の括弧を返す
  output <- gsub("総観測数（被験者数 × 条件数）です", "総観測数 (被験者数 × 条件数) です", run_cli(input), fixed = TRUE)
  sprintf('{"name":%s,"input":%s,%s}', to_json(case), to_json(input), output)
}, character(1))
write_lines(c("[", paste(anova_rows, collapse = ",\n"), "]"), "anova_cases.json")
cat(sprintf("anova: %d between, %d within, %d chi-square, %d cases\n", length(between_designs), length(within_designs), nrow(chi_grid), length(anova_cases)))


# ---- 因子分析 (cli.R の実行結果) ---------------------------------------------

# C++ 版は EFAtools と打ち切りの条件や最適化の方法が違うため、テストは数値を許容誤差つきで比べる。
# 因子が 1 つの分析は R 版がエラーになる (寄与率の表で存在しない行を参照する) ため、含めない。
set.seed(20261211)
fa_n <- 300
g <- rnorm(fa_n)
f1 <- g + rnorm(fa_n)
f2 <- g + rnorm(fa_n)
item <- function(f, loading) chr(round(loading * f + rnorm(fa_n, sd = 0.9), 3))
two_factors <- list(
  v1 = item(f1, 0.8), v2 = item(f2, 0.75), v3 = item(f1, 0.7), v4 = item(f2, 0.8),
  v5 = item(f1, 0.6), v6 = item(f2, 0.65), v7 = item(f1, 0.55)
)
holes <- two_factors
holes$v1[c(3, 8)] <- ""
holes$v6[15] <- ""
fa <- function(columns, ...) {
  options <- modifyList(list(
    method = "PAF", nfactorsMode = "fixed", nfactors = 2, rotation = "none",
    na = "complete.obs", sortByFactor = FALSE
  ), list(...))
  request(columns, options, method = "factor")
}
grid <- expand.grid(
  method = c("PAF", "ML", "ULS"), rotation = c("none", "varimax", "promax"),
  stringsAsFactors = FALSE
)
factor_cases <- c(
  setNames(
    lapply(seq_len(nrow(grid)), function(i) {
      fa(two_factors, method = grid$method[i], rotation = grid$rotation[i])
    }),
    paste(grid$method, grid$rotation, sep = "_")
  ),
  list(
    guttman = fa(two_factors, nfactorsMode = "guttman", rotation = "varimax"),
    sorted = fa(two_factors, rotation = "promax", sortByFactor = TRUE),
    listwise = fa(holes, rotation = "varimax"),
    pairwise = fa(holes, rotation = "varimax", na = "pairwise.complete.obs"),
    unknown_method = fa(two_factors, method = "MINRES"),
    unknown_rotation = fa(two_factors, rotation = "oblimin"),
    unknown_na = fa(two_factors, na = "all.obs"),
    zero_factors = fa(two_factors, nfactors = 0),
    too_few = fa(lapply(two_factors, head, 5)),
    guttman_too_many = fa(list(
      a = c("1", "2", "3", "4", "5", "6", "7", "8"),
      b = c("1", "2", "3", "4", "5", "6", "8", "7"),
      c = c("5", "1", "8", "2", "7", "3", "6", "4"),
      d = c("5", "1", "8", "2", "7", "3", "4", "6")
    ), nfactorsMode = "guttman")
  )
)
write_cases(factor_cases, "factor_cases.json")

# 最尤法と最小二乗法の回転なしの負荷量。相関行列は factor_spss.json (SPSS の照合用) のもの。
newton_inputs <- jsonlite::fromJSON(file.path(fixtures, "factor_spss.json"), simplifyVector = FALSE)
newton_rows <- vapply(newton_inputs, function(case) {
  r <- do.call(rbind, lapply(case$correlation, unlist))
  loadings <- function(method) {
    fit <- suppressMessages(suppressWarnings(EFAtools::EFA(
      r, n_factors = length(case$paf[[1]]), N = 500, method = method, rotation = "none", type = "SPSS"
    )))
    m <- unname(unclass(fit$unrot_loadings))
    lapply(seq_len(nrow(m)), function(i) m[i, ])
  }
  to_json(list(name = case$name, ML = loadings("ML"), ULS = loadings("ULS")))
}, character(1))
write_lines(c("[", paste(newton_rows, collapse = ",\n"), "]"), "factor_newton.json")
cat(sprintf("factor: %d cases, %d ML/ULS fits\n", length(factor_cases), length(newton_rows) * 2))

# ---- 信頼性 ------------------------------------------------------------------

# α は cli.R の実行結果。ω は R 版 (1 因子モデル) と定義が違うため、期待値を定義式から作る。
set.seed(20261212)
scale_items <- function(k, n) {
  f <- rnorm(n)
  setNames(
    lapply(seq_len(k), function(i) chr(round(f * runif(1, 0.5, 1.1) + rnorm(n, sd = runif(1, 0.4, 1)), 3))),
    paste0("i", seq_len(k))
  )
}
two <- scale_items(2, 60)
three <- scale_items(3, 80)
six <- scale_items(6, 250)
gaps <- six
gaps$i1[c(2, 9)] <- ""
gaps$i4[30] <- NA
likert_items <- setNames(lapply(1:5, function(j) {
  as.character(pmin(5, pmax(1, round(3 + rep(c(-1, 0, 1), 40) + rnorm(120, sd = 0.9)))))
}), paste0("q", 1:5))
reversed <- six
reversed$i3 <- chr(-as.numeric(six$i3))
rel <- function(columns, coefficient) {
  request(columns, list(coefficient = coefficient), method = "reliability")
}

alpha_cases <- list(
  alpha_two = rel(two, "alpha"),
  alpha_three = rel(three, "alpha"),
  alpha_six = rel(six, "alpha"),
  alpha_listwise = rel(gaps, "alpha"),
  alpha_likert = rel(likert_items, "alpha"),
  alpha_reversed = rel(reversed, "alpha"),
  alpha_one_item = rel(six["i1"], "alpha"),
  alpha_constant = rel(c(six[1:2], list(k = rep("3", 250))), "alpha"),
  omega_two_items = rel(two, "omega"),
  omega_too_few_cases = rel(lapply(six, head, 6), "omega"),
  omega_constant = rel(c(six[1:3], list(k = rep("3", 250))), "omega"),
  unknown_coefficient = rel(six, "bogus"),
  too_few_cases = rel(lapply(six, head, 1), "alpha")
)

# λ_i = ( Σ_{r<s; r,s≠i} v_ir v_is / Σ_{r<s; r,s≠i} v_rs )^(1/2),  ω = (Σλ)² / 1'V1
omega_by_definition <- function(v) {
  lambda <- vapply(seq_len(ncol(v)), function(i) {
    pairs <- combn(setdiff(seq_len(ncol(v)), i), 2)
    sqrt(sum(v[i, pairs[1, ]] * v[i, pairs[2, ]]) / sum(v[cbind(pairs[1, ], pairs[2, ])]))
  }, numeric(1))
  sum(lambda)^2 / sum(v)
}
omega_case <- function(name, columns) {
  x <- sapply(columns, function(col) suppressWarnings(as.numeric(col)))
  complete <- x[complete.cases(x), , drop = FALSE]
  v <- cov(complete)
  k <- ncol(v)
  deleted <- if (k > 3) {
    vapply(seq_len(k), function(i) omega_by_definition(v[-i, -i]), numeric(1))
  } else {
    rep(NA_real_, k)
  }
  output <- list(
    sections = list(
      list(title = "信頼性統計", table = list(
        headers = list("項目数", "McDonaldのω"),
        rows = list(list(as.character(k), .FmtNum(omega_by_definition(v))))
      )),
      list(title = "項目削除時の信頼性", table = list(
        headers = list("項目", "削除時ω"),
        rows = lapply(seq_len(k), function(i) list(colnames(v)[i], .FmtNum(deleted[i])))
      ))
    ),
    n = nrow(complete)
  )
  removed <- nrow(x) - nrow(complete)
  if (removed > 0) output$n_note <- .ListwiseNote(removed)
  sprintf('{"name":%s,"input":%s,"output":%s}', to_json(name), to_json(rel(columns, "omega")), to_json(output))
}
reliability_rows <- c(
  vapply(names(alpha_cases), function(case) {
    sprintf('{"name":%s,"input":%s,%s}', to_json(case), to_json(alpha_cases[[case]]), run_cli(alpha_cases[[case]]))
  }, character(1)),
  omega_case("omega_three", three),
  omega_case("omega_six", six),
  omega_case("omega_listwise", gaps),
  omega_case("omega_likert", likert_items)
)
write_lines(c("[", paste(reliability_rows, collapse = ",\n"), "]"), "reliability_cases.json")
cat(sprintf("reliability: %d cases\n", length(reliability_rows)))

# ---- 多次元尺度構成法 (smacof) ------------------------------------------------

# 初期布置と打ち切り条件が C++ の既定と違うので、両方を厳しい条件で最小値まで反復して比べる。
# 回転と鏡映に依らないように、布置は点間の距離で持つ。
set.seed(20261213)
as_rows <- function(m) lapply(seq_len(nrow(m)), function(i) as.list(unname(m[i, ])))
noisy_distances <- function(n, dim, noise) {
  d <- as.matrix(dist(matrix(rnorm(n * dim), n, dim)))
  e <- matrix(rnorm(n * n, 0, noise), n, n)
  d <- d * exp((e + t(e)) / 2)
  diag(d) <- 0
  unname(d)
}
mds_reference <- function(name, delta, ndim, type, ties = "secondary") {
  fit <- function(init) {
    smacof::mds(delta, ndim = ndim, type = type, ties = ties, init = init,
                principal = TRUE, eps = 1e-14, itmax = 100000)
  }
  # 順序変換は局所解があるため、乱数の初期布置も試して、最も当てはまりのよい解を使う。
  random <- if (type == "ordinal") {
    replicate(20, matrix(rnorm(nrow(delta) * ndim), nrow(delta)), simplify = FALSE)
  }
  runs <- lapply(c(list("torgerson"), random), fit)
  res <- runs[[which.min(vapply(runs, function(r) r$stress, numeric(1)))]]
  to_json(list(name = name, delta = as_rows(delta), ndim = ndim, type = type, ties = ties,
               stress = res$stress, distances = as_rows(as.matrix(res$confdist))))
}
plane <- noisy_distances(12, 2, 0.1)
solid <- noisy_distances(15, 3, 0.1)
# 間隔変換は、切片が負になるデータだと smacof (切片の符号は自由) と制約が違う。
# 距離の 2 乗は、当てはめる直線の切片が正になる。
curved <- noisy_distances(12, 2, 0.05)^2
rank_data <- noisy_distances(12, 2, 0.15)
# 同順位が多いデータ。当てはまりが完全に近いと布置が定まらないので、誤差を大きくする。
tied <- ceiling(noisy_distances(12, 2, 0.35) * 1.5)
diag(tied) <- 0
mds_rows <- c(
  mds_reference("ratio_2d", plane, 2, "ratio"),
  mds_reference("ratio_3d", solid, 3, "ratio"),
  mds_reference("ratio_eurodist", unname(as.matrix(datasets::eurodist)), 2, "ratio"),
  mds_reference("interval", curved, 2, "interval"),
  mds_reference("ordinal", rank_data, 2, "ordinal"),
  mds_reference("ordinal_ties_secondary", tied, 2, "ordinal", "secondary"),
  mds_reference("ordinal_ties_primary", tied, 2, "ordinal", "primary")
)
write_lines(c("[", paste(mds_rows, collapse = ",\n"), "]"), "mds_reference.json")
cat(sprintf("mds: %d cases\n", length(mds_rows)))

cat(sprintf(
  "fmt_num: %d, coerce: %d, describe: %d, correlation: %d + %d, correlation cases: %d\n",
  length(values), length(strings), length(cases), length(correlation_rows), nrow(grid),
  length(correlation_cases)
))
