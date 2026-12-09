# C++ エンジンのテストが参照する期待値を、R 実装 (src-r/) の実際の出力から作る。
# C++ のテストは生成済みの fixtures/ を読むだけで、R を必要としない。
#
# 使い方 (リポジトリルートから。R_LIBS には jsonlite / psych / EFAtools / smacof が
# 入ったライブラリを指定する):
#   R_LIBS=<library path> Rscript --vanilla src-cpp/tests/generate_r_fixtures.R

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


cat(sprintf(
  "fmt_num: %d, coerce: %d, describe: %d, correlation: %d + %d, correlation cases: %d\n",
  length(values), length(strings), length(cases), length(correlation_rows), nrow(grid),
  length(correlation_cases)
))
