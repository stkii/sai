# 変数ごとに欠測を除いた n 個の値 x で計算する。m_k = Σ(xᵢ − x̄)ᵏ / n とおくと、
#   平均   x̄ = Σxᵢ / n
#   標準偏差 s = √( Σ(xᵢ − x̄)² / (n − 1) )          (不偏分散の平方根)
#   歪度   G1 = g1 · √(n(n − 1)) / (n − 2),    g1 = m3 / m2^(3/2)
#   尖度   G2 = (n − 1) / ((n − 2)(n − 3)) · ((n + 1) · g2 + 6),    g2 = m4 / m2² − 3
# type = 2 は上の G1・G2 (標本サイズで補正した不偏推定量)。psych の既定は type = 3 で値が変わる。
# 0行/全欠測では psych が列名を改名するため、名前は colnames(df) から取り位置で引く。
.Describe <- function(df, include_skewness = FALSE, include_kurtosis = FALSE) {
  d <- suppressWarnings(suppressMessages(psych::describe(df, type = 2)))
  vars <- colnames(df)
  stats <- list()
  for (i in seq_along(vars)) {
    n <- as.integer(d$n[i])
    stats[[vars[i]]] <- if (n == 0) {
      # 全欠測列で psych は min = Inf / max = -Inf を返すため NA に揃える
      list(
        n = 0L, mean = NA_real_, sd = NA_real_,
        min = NA_real_, max = NA_real_, median = NA_real_,
        skewness = NA_real_, kurtosis = NA_real_
      )
    } else {
      list(
        n = n,
        mean = d$mean[i],
        sd = d$sd[i],
        min = d$min[i],
        max = d$max[i],
        median = d$median[i],
        skewness = if (include_skewness) d$skew[i] else NA_real_,
        kurtosis = if (include_kurtosis) d$kurtosis[i] else NA_real_
      )
    }
  }
  stats
}

.SortColumns <- function(stats, mode) {
  if (mode == "default" || length(stats) <= 1) return(stats)
  means <- vapply(stats, function(s) {
    v <- s$mean
    if (is.null(v) || is.na(v)) NA_real_ else v
  }, numeric(1))
  decreasing <- mode == "mean_desc"
  ord <- order(means, decreasing = decreasing, na.last = TRUE)
  stats[ord]
}

.DescribeParsed <- function(stats, include_skewness = FALSE, include_kurtosis = FALSE) {
  base_headers <- c("変数", "n", "平均", "標準偏差", "最小値", "中央値", "最大値")
  extra_headers <- character(0)
  if (include_skewness) extra_headers <- c(extra_headers, "歪度")
  if (include_kurtosis) extra_headers <- c(extra_headers, "尖度")
  headers <- c(base_headers, extra_headers)
  rows <- list()
  for (name in names(stats)) {
    s <- stats[[name]]
    row <- list(
      name,
      format(s$n, scientific = FALSE),
      .FmtNum(s$mean),
      .FmtNum(s$sd),
      .FmtNum(s$min),
      .FmtNum(s$median),
      .FmtNum(s$max)
    )
    if (include_skewness) row[[length(row) + 1]] <- .FmtNum(s$skewness)
    if (include_kurtosis) row[[length(row) + 1]] <- .FmtNum(s$kurtosis)
    rows[[length(rows) + 1]] <- row
  }
  list(headers = headers, rows = rows)
}

# 欠測は変数ごとに除かれるため、表示される n (総行数) はどの変数の有効数とも
# 一致しないことがある。ずれた変数と実際の n を添える。
.DescribeNote <- function(stats, total) {
  n_by_var <- vapply(stats, function(s) as.integer(s$n), integer(1))
  hit <- n_by_var[n_by_var < total]
  if (length(hit) == 0) return(NULL)
  sprintf(
    "欠測は変数ごとに除外しました。有効数が総行数 (%d) を下回る変数があります: %s",
    total, paste(sprintf("%s (n = %d)", names(hit), unname(hit)), collapse = ", ")
  )
}

RunDescribe <- function(df, options) {
  if (ncol(df) == 0) stop("変数が選択されていません")

  sort_mode <- if (is.null(options$sort)) "default" else options$sort
  if (!sort_mode %in% c("default", "mean_desc", "mean_asc")) {
    stop(sprintf("未対応の表示順: %s", sort_mode))
  }
  extras <- if (is.null(options$extras)) list() else options$extras
  include_skewness <- isTRUE(extras$skewness)
  include_kurtosis <- isTRUE(extras$kurtosis)

  stats <- .Describe(df, include_skewness, include_kurtosis)
  stats <- .SortColumns(stats, sort_mode)
  parsed <- .DescribeParsed(stats, include_skewness, include_kurtosis)

  list(
    sections = list(list(
      title = "記述統計",
      table = parsed
    )),
    n = nrow(df),
    n_note = .DescribeNote(stats, nrow(df))
  )
}
