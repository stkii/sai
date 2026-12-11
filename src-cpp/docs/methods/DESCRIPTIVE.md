# DESCRIPTIVE Algorithm

観測値を $`X_{i}`$ 、有効な観測値の数を $`N`$ 、中心モーメントの和を $`M^{r}_{N} = \sum_{i=1}^{N}(X_{i} - \overline{X}_{N})^{r}`$ とする。ここで $`\overline{X}_{j}`$ は先頭 $`j`$ 個の観測値の平均であり、$`\overline{X}_{N}`$ は全体の平均である。
ここではすべて $`w_{i} = 1`$ とする。このとき、重みの和 $`W_{N}`$ は $`N`$ に等しい。
欠測値は変数ごとに除き、$`N`$ は残った観測値の数とする。

## Moments
平均まわりのモーメントは、暫定平均法 (Spicer, 1972) により逐次計算する。初期値を

```math
\overline{X}_{0} = M^{2}_{0} = M^{3}_{0} = M^{4}_{0} = 0
```
とし、$`j = 1, \dots, N`$ について

```math
\begin{align*}
  v_{j} &= \dfrac{X_{j} - \overline{X}_{j-1}}{j} \\[8pt]
  M^{4}_{j} &= M^{4}_{j-1} - 4v_{j}M^{3}_{j-1} + 6v_{j}^{2}M^{2}_{j-1} + j(j-1)(j^{2}-3j+3)v_{j}^{4} \\[8pt]
  M^{3}_{j} &= M^{3}_{j-1} - 3v_{j}M^{2}_{j-1} + j(j-1)(j-2)v_{j}^{3} \\[8pt]
  M^{2}_{j} &= M^{2}_{j-1} + j(j-1)v_{j}^{2} \\[8pt]
  \overline{X}_{j} &= \overline{X}_{j-1} + v_{j}
\end{align*}
```
を計算する。右辺はすべて更新前 ($`j-1`$) の値を使う。値を上書きしながら実装する場合は、$`M^{4}`$ 、$`M^{3}`$ 、$`M^{2}`$ 、$`\overline{X}`$ の順に更新する。

## Basic Statistics

### Mean, Variance, Standard Deviation
平均は $`\overline{X}_{N}`$ 、分散 $`S^{2}`$ と標準偏差 $`S`$ は

```math
\begin{align*}
  S^{2} &= \dfrac{M^{2}_{N}}{N-1} \\[8pt]
  S &= \sqrt{S^{2}}
\end{align*}
```
である。

### Standard Error of the Mean

```math
S_{\overline{X}} = \dfrac{S}{\sqrt{N}}
```

### Minimum, Maximum, Sum

```math
\begin{align*}
  \mathrm{Minimum} &= \min_{j}X_{j} \\[8pt]
  \mathrm{Maximum} &= \max_{j}X_{j} \\[8pt]
  \mathrm{Sum} &= N\overline{X}_{N}
\end{align*}
```

### Median
中央値は $`p`$ パーセンタイルを順位 $`(N+1)p/100`$ に基づいて定義し、$`p = 50`$ を中央値としている。観測値を昇順に並べたものを $`X_{(1)} \le \dots \le X_{(N)}`$ とすると、重みがすべて $`1`$ のとき、次の式になる。

```math
\mathrm{Median} =
\begin{cases}
  X_{((N+1)/2)} & (N \text{ が奇数}) \\[8pt]
  \dfrac{X_{(N/2)} + X_{(N/2+1)}}{2} & (N \text{ が偶数})
\end{cases}
```
$`N = 1`$ のとき、中央値は $`X_{(1)}`$ とする。区間の探索 (順位を超える累積度数をもつ値を探す) は $`N = 1`$ を扱えないため、この値は上の閉じた式による。

## Skewness
歪度 $`g_{1}`$ とその標準誤差 $`se(g_{1})`$ は

```math
\begin{align*}
  g_{1} &= \dfrac{NM^{3}_{N}}{(N-1)(N-2)S^{3}} \\[8pt]
  se(g_{1}) &= \sqrt{\dfrac{6N(N-1)}{(N-2)(N+1)(N+3)}}
\end{align*}
```
である。$`N \le 2`$ あるいは $`S^{2} < 10^{-20}`$ のとき、$`g_{1}`$ と $`se(g_{1})`$ は計算しない。

## Kurtosis
尖度 $`g_{2}`$ (Bliss, 1967, p. 144) とその標準誤差 $`se(g_{2})`$ は

```math
\begin{align*}
  g_{2} &= \dfrac{N(N+1)M^{4}_{N} - 3M^{2}_{N}M^{2}_{N}(N-1)}{(N-1)(N-2)(N-3)S^{4}} \\[8pt]
  se(g_{2}) &= \sqrt{\dfrac{4(N^{2}-1)\,se(g_{1})^{2}}{(N-3)(N+5)}}
\end{align*}
```
である。$`N \le 3`$ あるいは $`S^{2} < 10^{-20}`$ のとき、$`g_{2}`$ と $`se(g_{2})`$ は計算しない。

## Z-Scores

```math
Z_{i} = \dfrac{X_{i} - \overline{X}_{N}}{S}
```
$`X_{i}`$ が欠測値であるか $`S \le 0`$ のとき、$`Z_{i}`$ はシステム欠損値とする。

## Precision
- 暫定平均法は丸め誤差が残る。正確な平均が丸めの境界にあると最後の桁を誤り (3.6875 が "3.688" ではなく "3.687" になる)、左右対称なデータの歪度が 0 ではなく "1.85e-16" のように表示されることがある。

## References
- IBM SPSS Statistics 32 Algorithms, "DESCRIPTIVES Algorithms", pp. 364–366.
- IBM SPSS Statistics 32 Algorithms, "FREQUENCIES Algorithms", pp. 455–458. (Median)
