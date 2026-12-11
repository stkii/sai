# CORRELATION Algorithm

2 変数の観測値を $`X_{i}`$ と $`Y_{i}`$ 、両方が観測されているケースの数を $`N`$ とする。
ここではすべて $`w_{i} = 1`$ とする。このとき、重みの和は $`N`$ に等しい。
有意確率はすべて両側確率とする。信頼区間は計算しない。

## Missing Values
$`X_{i}`$ と $`Y_{i}`$ のどちらかが欠測値であるケースは、その変数の組の計算から除く (ペアワイズ削除)。順位と同順位の数は、残ったケースから求める。
リストワイズ削除では、いずれかの変数が欠測値であるケースを、呼び出し側が先に除く。

## Pearson Correlation

### Cross-product Deviations
偏差の積和 $`C_{XY}`$ は、平均 $`\overline{X}`$ 、$`\overline{Y}`$ を先に求めてから計算する。偏差を

```math
\begin{align*}
  u_{i} &= X_{i} - \overline{X} \\[8pt]
  v_{i} &= Y_{i} - \overline{Y}
\end{align*}
```
とすると

```math
C_{XY} = \sum_{i=1}^{N}u_{i}v_{i} - \dfrac{1}{N}\left(\sum_{i=1}^{N}u_{i}\right)\left(\sum_{i=1}^{N}v_{i}\right)
```
である。$`C_{XX}`$ と $`C_{YY}`$ も同じ式で求める。第 2 項は理論上 $`0`$ であり、平均の丸め誤差を打ち消すために引く (corrected two-pass algorithm)。
素の和の差 $`\sum X_{i}Y_{i} - (\sum X_{i})(\sum Y_{i})/N`$ と数学的に同じであるが、値の大きさに比べてばらつきが小さいときの桁落ちが小さい。

### Correlation Coefficient

```math
r = \dfrac{C_{XY}}{\sqrt{C_{XX}}\sqrt{C_{YY}}}
```
丸め誤差で $`[-1, 1]`$ をわずかに超えた値は、端の値にする。

次のいずれかのとき、$`r`$ は計算しない。

- $`N < 2`$
- $`X`$ か $`Y`$ の値がすべて同じ。平均の丸めで $`C_{XX}`$ が $`0`$ にならないことがあるため、値そのものを比べて判定する。
- $`X`$ か $`Y`$ が無限大を含む

### Significance Level
母相関が $`0`$ のとき、次の $`t`$ は自由度 $`N-2`$ の $`t`$ 分布に従う。

```math
t = r\sqrt{\dfrac{N-2}{1-r^{2}}}
```
自由度 $`\nu`$ の $`t`$ 分布の両側確率は、正則化不完全ベータ関数 $`I_{x}(a, b)`$ により $`I_{\nu/(\nu+t^{2})}(\nu/2, 1/2)`$ である。$`\nu = N-2`$ のとき $`\nu/(\nu+t^{2}) = 1-r^{2}`$ となるので、$`t`$ を経由せずに

```math
p = I_{1-r^{2}}\left(\dfrac{N-2}{2}, \dfrac{1}{2}\right)
```
を計算する。$`1-r^{2}`$ は $`(1-r)(1+r)`$ として求める。
$`r`$ が計算できないか $`N < 3`$ のとき、$`p`$ は計算しない。$`|r| = 1`$ のとき $`p = 0`$ とする。
ただし、完全な直線関係のデータでも、丸め誤差で $`|r|`$ が $`1`$ よりわずかに小さくなり、$`p`$ が $`0`$ ではなく小さな正の値になることがある。

## Spearman Correlation

### Ranks
$`X`$ と $`Y`$ のそれぞれで観測値を昇順に並べ、順位 $`R(X_{i})`$ 、$`R(Y_{i})`$ に置き換える。同順位には平均順位を与える。

### Correlation Coefficient
大きさ $`t`$ の同順位の組についての和を $`ST_{X} = \sum (t^{3} - t)`$ とし、順位の差を $`d_{i} = R(X_{i}) - R(Y_{i})`$ とする。

```math
\begin{align*}
  T_{X} &= \dfrac{N^{3} - N - ST_{X}}{12} \\[8pt]
  \rho_{s} &= \dfrac{T_{X} + T_{Y} - \sum_{i=1}^{N}d_{i}^{2}}{2\sqrt{T_{X}T_{Y}}}
\end{align*}
```
$`T_{Y}`$ も同様に定義する。$`T_{X}`$ は順位の偏差平方和に等しく、$`\sum d_{i}^{2} = T_{X} + T_{Y} - 2C_{R(X)R(Y)}`$ が成り立つ。したがって $`\rho_{s}`$ は順位の積率相関係数に等しいので、順位に [Pearson Correlation](#pearson-correlation) の計算を適用する。

$`N < 2`$ か、$`T_{X}`$ または $`T_{Y}`$ が $`0`$ (値がすべて同じ) のとき、$`\rho_{s}`$ は計算しない。
無限大は、順位が定まるため、そのまま扱う。

### Significance Level
[Pearson Correlation の有意確率](#significance-level) の式で、$`r`$ を $`\rho_{s}`$ に置き換える。標本が小さくても正確検定は使わず、$`t`$ 分布による近似とする。

## Kendall's Tau-b

### Concordant and Discordant Pairs
すべてのケースの組 $`i < j`$ について符号を調べ、一致する組の数から不一致の組の数を引いた値

```math
S = \sum_{i=1}^{N-1}\sum_{j=i+1}^{N}\mathrm{sign}(X_{j} - X_{i})\,\mathrm{sign}(Y_{j} - Y_{i})
```
を求める。どちらかの変数が同順位である組は $`0`$ になる。順位に置き換えても大小関係は変わらないので、観測値を直接比べる。
符号は差ではなく大小の比較で決める (無限大どうしの差は定義できない)。
計算量は $`N`$ の 2 乗に比例する。

### Ties
大きさ $`t`$ の同順位の組について、変数ごとに次の和を求める。

```math
\begin{align*}
  \tau_{X} &= \sum (t^{2} - t) \\[8pt]
  \tau'_{X} &= \sum (t^{2} - t)(t - 2) \\[8pt]
  \tau''_{X} &= \sum (t^{2} - t)(2t + 5)
\end{align*}
```
$`Y`$ についても同様に定義する。

### Correlation Coefficient
$`K = N^{2} - N`$ とすると

```math
\tau = \dfrac{S}{\sqrt{\dfrac{K - \tau_{X}}{2}}\sqrt{\dfrac{K - \tau_{Y}}{2}}}
```
である。$`N < 2`$ か分母が $`0`$ のとき、$`\tau`$ は計算しない。丸め誤差で $`[-1, 1]`$ を超えた値は、端の値にする。

### Significance Level
$`S`$ の分散 $`V`$ は、同順位を補正して (Kendall, 1955)

```math
V = \dfrac{K(2N + 5) - \tau''_{X} - \tau''_{Y}}{18} + \dfrac{\tau'_{X}\tau'_{Y}}{9K(N - 2)} + \dfrac{\tau_{X}\tau_{Y}}{2K}
```
と推定する。次の $`Z`$ が標準正規分布に近似的に従うとして、両側確率を求める。

```math
\begin{align*}
  Z &= \dfrac{S}{\sqrt{V}} \\[8pt]
  p &= \mathrm{erfc}\left(\dfrac{|Z|}{\sqrt{2}}\right)
\end{align*}
```
連続性の補正と正確検定は使わない。
$`\tau`$ が計算できないか $`N < 3`$ のとき、$`p`$ は計算しない ($`N = 2`$ では $`V`$ の第 2 項が $`0/0`$ になる)。

## Incomplete Beta Function
$`I_{x}(a, b)`$ は、連分数展開

```math
I_{x}(a, b) = \dfrac{x^{a}(1-x)^{b}}{a\,B(a, b)} \cfrac{1}{1 + \cfrac{d_{1}}{1 + \cfrac{d_{2}}{1 + \cdots}}}
```

```math
\begin{align*}
  d_{2m} &= \dfrac{m(b - m)x}{(a + 2m - 1)(a + 2m)} \\[8pt]
  d_{2m+1} &= -\dfrac{(a + m)(a + b + m)x}{(a + 2m)(a + 2m + 1)}
\end{align*}
```
を modified Lentz 法で評価する。ここで $`B(a, b)`$ はベータ関数である。
$`x \ge (a+1)/(a+b+2)`$ のときは収束が遅いので、$`I_{x}(a, b) = 1 - I_{1-x}(b, a)`$ により変換してから評価する。$`1-x`$ は、$`x`$ が $`1`$ に近いときの桁落ちを避けるため、$`x`$ から引かずに $`r^{2}`$ として直接与える。
奇数番の項 $`d_{2m+1}`$ を反映したときに掛ける修正係数と $`1`$ との差が $`10^{-15}`$ 未満になれば打ち切る。$`10000`$ 回の反復で収束しないときはエラーにする。

## Precision
- 正確な値が 0 の Pearson の相関係数が、"-3.453e-17" のように表示されることがある。
- Kendall の相関は、大きいデータでは時間制限を超えて失敗する (目安は 30 変数で 4 万 5 千件。実測からの推定)。

## References
- IBM SPSS Statistics 32 Algorithms, "CORRELATIONS Algorithms", pp. 190–191. (Pearson)
- IBM SPSS Statistics 32 Algorithms, "NONPAR CORR Algorithms", pp. 837–839. (Spearman, Kendall)
