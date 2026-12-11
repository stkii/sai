# RELIABILITY Algorithm

尺度の信頼性係数 (Cronbach の α と McDonald の ω) を扱う。項目の数を $`k`$ 、項目の共分散行列を $`V = (v_{rs})`$ 、合計得点の分散を $`S_{p}^{2} = \sum_{r}\sum_{s} v_{rs}`$ とする。重みは使わない。

## Missing Values and Errors
いずれかの項目が欠測値であるケースは除く (リストワイズ削除)。次の場合はエラーにする。

- 残るケースが 2 件未満
- 項目が 2 つ未満 (α)、3 つ未満 (ω)
- 残るケースが $`k + 1`$ 件未満 (ω)
- 値がすべて同じ項目、または無限大を含む項目がある

## Cronbach's Alpha

```math
\alpha = \dfrac{k}{k - 1}\left(1 - \dfrac{\sum_{i} v_{ii}}{S_{p}^{2}}\right)
```
項目を除いたときの α は、その項目の行と列を除いた $`V`$ に同じ式を適用する。項目が 2 つのときは "NA" にする。

## McDonald's Omega
単一因子モデルの負荷量を、反復せずに共分散から直接求める (Hancock & An, 2020)。項目は標準化しないので、項目の分散が違うと、相関行列から求めた ω とは値が違う。

```math
\begin{align*}
  \hat{\lambda}_{i} &= \left(\dfrac{\sum_{r<s;\; r,s \ne i} v_{ir}v_{is}}{\sum_{r<s;\; r,s \ne i} v_{rs}}\right)^{1/2} \\[8pt]
  \hat{\omega} &= \dfrac{\left(\sum_{i}\hat{\lambda}_{i}\right)^{2}}{S_{p}^{2}}
\end{align*}
```
項目を除いたときの ω は、その項目の行と列を除いた $`V`$ に同じ式を適用する。項目が 3 つのときは "NA" にする。

## Negative Covariances
$`\hat{\lambda}_{i}`$ は平方根なので、負荷量の符号が失われる。逆転項目の処理を忘れた項目があると、分子は小さくならず、分母の $`S_{p}^{2}`$ だけが小さくなって、$`\hat{\omega}`$ が 1 を超えることがある。根号の中が負になって計算できないこともある。値は式のとおりに表示し、次の場合は注記で伝える。

- 負の共分散がある。半数を超える相手と負になる項目があればその項目を、なければ負の組がある項目をすべて挙げる
- 根号の中が負、または分母が 0 で、計算できない ("NA" にする)
- $`\hat{\omega}`$ が 1 を超える

α は負の共分散があっても定義どおりに値が下がるため、この注記は出さない。合計得点の分散が 0 のときは "NA" にして通知する。

分散と比べて $`10^{-12}`$ 以下の和 ( $`S_{p}^{2}`$ と $`\hat{\lambda}_{i}`$ の分母) は 0 とみなす。

## Differences from the Reference

| 項目 | 内容 |
|---|---|
| 値がすべて同じ項目 | 参照元は、除いて計算を続ける場合がある。黙って尺度の中身が変わるのを避けるため、エラーにする |
| ω の観測数の条件 | 参照元にはない。$`k + 1`$ 件以上を求める |
| 式 (0.0.6) の添字 | $`\sum\hat{\lambda}`$ の範囲が "$`i \ne r, s`$" と書かれているが、全項目の和にする |
| 負の共分散などの注記 | 参照元にはない |

参照元の他の統計量 (標準化した α、項目と合計の相関など) は出さない。

## Verification
- α は R (`psych::alpha`) の出力と一致する。
- ω は、上の定義式を R で別に実装した値と一致する。
- どちらも SPSS の出力とは照合していない。負の共分散がある場合に SPSS が何を表示するかは未確認。

## References
- IBM SPSS Statistics 32 Algorithms, "RELIABILITY Algorithms", pp. 1120–1127, 1143–1144.
- Hancock, G. R., & An, J. (2020). A closed-form alternative for estimating ω reliability under unidimensionality. *Measurement: Interdisciplinary Research and Perspectives*, 18(1), 1–14.
