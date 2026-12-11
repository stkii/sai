# REGRESSION Algorithm

切片のある重回帰を扱う。目的変数を $`y`$ 、独立変数 (主効果と交互作用) を $`X_{1}, \dots, X_{p}`$ 、ケース数を $`n`$ とする。重みは使わない。独立変数はすべて強制投入する。

## Terms and Missing Values
いずれかの変数が欠測値であるケースは除く (リストワイズ削除)。残るケースが 2 件未満のときはエラーにする。
交互作用は、中心化しない 2 変数の積である。項は、主効果を指定の順に並べ、続けて交互作用を置く。
無限大を含む項があるとき、$`y`$ の値がすべて同じときはエラーにする。

## Provisional Means
平均と偏差の積和 $`C_{ij}`$ は、ケースを 1 件ずつ加えて更新する。$`k`$ 件目を $`x_{ik}`$ とすると

```math
\begin{align*}
  \delta_{i} &= x_{ik} - \overline{X}_{i(k-1)} \\[8pt]
  C_{ij(k)} &= C_{ij(k-1)} + \delta_{i}\delta_{j}\left(1 - \dfrac{1}{k}\right) \\[8pt]
  \overline{X}_{i(k)} &= \overline{X}_{i(k-1)} + \dfrac{\delta_{i}}{k}
\end{align*}
```
である。分散と共分散は $`S_{ij} = C_{ij} / (n - 1)`$ 、相関は $`r_{ij} = S_{ij} / \sqrt{S_{ii}S_{jj}}`$ である。
値がすべて同じ独立変数は相関が定義できないため、相関行列を作る前に除く。

## Sweep Operation
$`X`$ と $`y`$ の相関行列に、$`k`$ 行 $`k`$ 列の sweep 演算を適用する (Dempster, 1969)。

```math
\begin{align*}
  \tilde{r}_{kk} &= \dfrac{1}{r_{kk}} &
  \tilde{r}_{ik} &= \dfrac{r_{ik}}{r_{kk}} \\[8pt]
  \tilde{r}_{kj} &= -\dfrac{r_{kj}}{r_{kk}} &
  \tilde{r}_{ij} &= \dfrac{r_{ij}r_{kk} - r_{ik}r_{kj}}{r_{kk}}
\end{align*}
```
$`i, j \neq k`$ とする。

## Variable Entry
投入していない $`X_{k}`$ の対角要素 $`r_{kk}`$ は、その tolerance である。次の 2 条件を満たす変数だけを投入できる。$`t = 0.0001`$ とする。

```math
r_{kk} \ge t, \qquad \left(r_{jj} - \dfrac{r_{jk}r_{kj}}{r_{kk}}\right)t \le 1 \quad (\text{投入済みのすべての } X_{j})
```
投入できる変数のうち $`r_{kk}`$ が最大のものを投入し、なくなるまで繰り返す。差が $`10^{-12}`$ 以内の変数は同じ値とみなし、指定の順が先のものを選ぶ。
投入できなかった項は係数表に出さず、注記で伝える。

## Coefficients
以下の $`r`$ は、投入を終えた行列の要素である。投入した変数の数を $`p`$ 、残差の自由度を $`\nu = n - p - 1`$ とする。$`\nu < 1`$ のときはエラーにする。

```math
\begin{align*}
  b_{k} &= r_{yk}\sqrt{\dfrac{S_{yy}}{S_{kk}}} \\[8pt]
  \mathrm{cov}(b_{k}, b_{j}) &= \dfrac{r_{kj}\,r_{yy}\,S_{yy}}{\sqrt{S_{kk}S_{jj}}\,(n - p - 1)} \\[8pt]
  b_{0} &= \overline{y} - \sum_{k}b_{k}\overline{X}_{k} \\[8pt]
  \mathrm{var}(b_{0}) &= \dfrac{(n - 1)\,r_{yy}S_{yy}}{n\,\nu} + \sum_{k}\sum_{j}\overline{X}_{k}\overline{X}_{j}\,\mathrm{cov}(b_{k}, b_{j})
\end{align*}
```
標準誤差は分散の平方根、$`t`$ は推定値を標準誤差で割った値で、自由度 $`\nu`$ の $`t`$ 分布の両側確率を求める。

## Standardized Coefficients
標準化係数 (ベータ) は、掃き出した行列の目的変数の行の要素である。

```math
\mathrm{Beta}_{k} = r_{yk} = b_{k}\sqrt{\dfrac{S_{kk}}{S_{yy}}}
```
係数表には、推定値 $`b_{k}`$ と標準誤差の次に表示する。標準誤差、$`t`$ 、確率は $`b_{k}`$ のもので、$`\mathrm{Beta}_{k}`$ の $`t`$ も同じ値になる。
切片にはない。交互作用は、中心化しない積の列をそのまま標準化した係数である。当てはまりが完全なときも求める。

## Model Statistics

```math
\begin{align*}
  R^{2} &= 1 - r_{yy} \\[8pt]
  R^{2}_{adj} &= R^{2} - \dfrac{(1 - R^{2})\,p}{\nu} \\[8pt]
  s &= \sqrt{\dfrac{r_{yy}(n - 1)S_{yy}}{\nu}} \\[8pt]
  F &= \dfrac{R^{2}/p}{r_{yy}/\nu}
\end{align*}
```
$`F`$ は自由度 $`(p, \nu)`$ の $`F`$ 分布の上側確率で検定する。$`p = 0`$ のときは $`F`$ を表示しない。

## Exact Fit
$`r_{yy} \le 10^{-12}`$ のときは、残りを丸め誤差とみなして $`r_{yy} = 0`$ とする。標準誤差、$`t`$ 、$`F`$ とその確率は計算せず、注記で伝える。この扱いは参照元にはない。

## Probabilities
$`t`$ と $`F`$ の確率は、正則化不完全ベータ関数 $`I_{x}(a, b)`$ で求める (`CORRELATION.md` の "Incomplete Beta Function" を参照)。

```math
\begin{align*}
  P(\lvert T\rvert \ge \lvert t\rvert) &= I_{\nu/(\nu + t^{2})}\left(\dfrac{\nu}{2}, \dfrac{1}{2}\right) \\[8pt]
  P(F' \ge F) &= I_{\nu/(\nu + pF)}\left(\dfrac{\nu}{2}, \dfrac{p}{2}\right)
\end{align*}
```

## Precision
- 相関行列の sweep 演算で解くため、当てはまりがほぼ完全なデータでは、残差に関わる値 (標準誤差、$`t`$ 、$`F`$) の精度が落ちる。
- 正確な値が 0 の係数は、"8.814e-17" のように表示されることがある。

## References
- IBM SPSS Statistics 32 Algorithms, "REGRESSION Algorithms", pp. 1106–1113.
