# 因子分析の期待値を、SPSS 27 の FACTOR の実出力から作る。
# 出力値と入力の相関行列は、R パッケージ EFAtools (GPL-3) が同梱するデータ SPSS_27 などを使う。
# SPSS の出力は主因子法と、その varimax・promax 回転だけで、最尤法と最小二乗法はない。
#
# 使い方 (リポジトリルートから。R_LIBS には jsonlite / EFAtools が入ったライブラリを指定する):
#   R_LIBS=<library path> Rscript --vanilla src-cpp/tests/generate_spss_factor_fixture.R

script_path <- sub("--file=", "", grep("--file=", commandArgs(FALSE), value = TRUE)[1])
fixtures <- file.path(dirname(normalizePath(script_path)), "fixtures")

load_data <- function(name) {
  env <- new.env()
  utils::data(list = name, package = "EFAtools", envir = env)
  get(name, envir = env)
}

spss <- load_data("SPSS_27")
models <- load_data("test_models")
inputs <- list(
  IDS_2 = load_data("IDS2_R"),
  WJIV_3_5 = load_data("WJIV_ages_3_5")$cormat,
  WJIV_20_39 = load_data("WJIV_ages_20_39")$cormat,
  DOSPERT = load_data("DOSPERT")$cormat,
  baseline = models$baseline$cormat,
  case_1a = models$case_1a$cormat,
  case_6b = models$case_6b$cormat,
  case_11b = models$case_11b$cormat
)

rows_of <- function(m) {
  m <- unname(as.matrix(m))
  lapply(seq_len(nrow(m)), function(i) m[i, ])
}

cases <- lapply(names(inputs), function(name) {
  expected <- spss[[name]]
  list(
    name = name,
    correlation = rows_of(inputs[[name]]),
    paf = rows_of(expected$paf_load),
    varimax = rows_of(expected$var_load),
    promax = rows_of(expected$pro_load),
    phi = rows_of(expected$pro_phi)
  )
})

con <- file(file.path(fixtures, "factor_spss.json"), "wb")
writeLines(jsonlite::toJSON(cases, auto_unbox = TRUE, digits = NA), con, useBytes = TRUE)
close(con)
cat(sprintf("factor_spss: %d cases\n", length(cases)))
