# DISTANCE Algorithm

長さ $`m`$ の 2 つの系列を $`x`$ と $`y`$ とする。変数間の距離では系列が変数、ケース間の距離では系列がケースである。

## Missing Values
いずれかの変数が欠測値であるケースは、すべての計算から除く (リストワイズ削除)。残るケースが 2 件未満のとき、また変数が 2 つ未満のときはエラーにする。
残ったケースに無限大があるときもエラーにする。無限大どうしの差は定義できないためである。

## Standardization
標準化は、距離の対象とは独立に、変数ごとかケースごとに適用する。系列の値を $`x_{i}`$ 、平均を $`\overline{x}`$ 、不偏分散の平方根を $`s`$ 、範囲を $`R = \max x - \min x`$ とする。

| 指定 | 変換後の値 | 適用できない条件 | 代替の値 |
|---|---|---|---|
| `z` | $`(x_{i} - \overline{x}) / s`$ | $`s = 0`$ | $`0`$ |
| `range` | $`x_{i} / R`$ | $`R = 0`$ | $`x_{i}`$ |
| `rescale` | $`(x_{i} - \min x) / R`$ | $`R = 0`$ | $`0.5`$ |
| `max` | $`x_{i} / \max x`$ | $`\max x = 0`$ | $`x_{i} / \lvert\min x\rvert + 1`$ ( $`\min x = 0`$ なら $`x_{i}`$ ) |
| `mean` | $`x_{i} / \overline{x}`$ | $`\overline{x} = 0`$ | $`x_{i} + 1`$ |
| `sd` | $`x_{i} / s`$ | $`s = 0`$ | $`x_{i}`$ |

代替の値を使った系列は、注記で伝える。
平均は、和を件数で割った値に偏差の平均を加えて丸め誤差を補正する。$`s = 0`$ は、平均の丸めに影響されないよう、値がすべて同じかどうかで判定する。

## Distances

```math
\begin{align*}
  \mathrm{EUCLID}(x, y) &= \sqrt{\sum_{i=1}^{m}(x_{i} - y_{i})^{2}} \\[8pt]
  \mathrm{SEUCLID}(x, y) &= \sum_{i=1}^{m}(x_{i} - y_{i})^{2} \\[8pt]
  \mathrm{CHEBYCHEV}(x, y) &= \max_{i}\lvert x_{i} - y_{i}\rvert \\[8pt]
  \mathrm{BLOCK}(x, y) &= \sum_{i=1}^{m}\lvert x_{i} - y_{i}\rvert \\[8pt]
  \mathrm{MINKOWSKI}(x, y) &= \left(\sum_{i=1}^{m}\lvert x_{i} - y_{i}\rvert^{p}\right)^{1/p}
\end{align*}
```
$`p`$ は正の有限の値で、指定がなければ $`2`$ とする。

## Similarities

```math
\mathrm{COSINE}(x, y) = \dfrac{\sum_{i=1}^{m}x_{i}y_{i}}{\sqrt{\sum_{i=1}^{m}x_{i}^{2}}\sqrt{\sum_{i=1}^{m}y_{i}^{2}}}
```
`correlation` は Pearson の積率相関係数である (`CORRELATION.md` を参照)。参照元は z 得点の積和を件数で割る形で定義している。z 得点の標準偏差も同じ件数で割れば、積率相関係数に一致する。

値がすべて $`0`$ の系列があるときの `cosine`、値がすべて同じ系列があるときの `correlation` はエラーにする。

## Display
対角は、類似度が $`1`$ 、距離が $`0`$ である。表には上三角だけを表示する。
小数桁は、対角を含む有限の値の絶対値の最大を $`v`$ として

```math
d = \min\left(6, \max\left(0, 4 - (\lfloor\log_{10}v\rfloor + 1)\right)\right)
```
とし、全セルに同じ桁数を使う。$`v = 0`$ のときは $`d = 3`$ とする。

## Precision
- 正確な値が丸めの境界にあると、最後の桁が R と 1 違うことがある。
- 正確な値が 0 の類似度は、"-0.000" と表示されることがある。
- `mean` の標準化 (画面の「平均 1」) は、平均が丸め誤差で 0 にならない系列 (0.1、0.2、-0.3 など) を 0 と判定できず、極端に大きな値になり、通知もしない (R も同じ)。

## References
- IBM SPSS Statistics 32 Algorithms, "PROXIMITIES Algorithms", pp. 1032–1034.
