# FACTOR Algorithm

探索的因子分析を扱う。相関行列を $`R`$ 、変数の数を $`p`$ 、因子数を $`m`$ とする。重みは使わない。

## Correlation Matrix and Missing Values
- リストワイズ削除 (いずれかの変数が欠測値であるケースを除く) では、残るケースが $`p + 1`$ 件未満のときはエラーにする。
- ペアワイズ削除では、変数の組ごとに相関を求める。両方が観測されているケースが $`p + 1`$ 件未満の組があるときはエラーにする。

値がすべて同じ変数と、無限大を含む変数があるときはエラーにする。

## Number of Factors
固有値に基づく場合は、$`R`$ の固有値が 1 を超える数を $`m`$ にする。推定可能な上限

```math
m_{max} = \left\lfloor \dfrac{2p + 1 - \sqrt{8p + 1}}{2} \right\rfloor
```
を超えるときはエラーにする。指定する場合は $`1 \le m < p`$ とし、$`m_{max}`$ を超える指定は実行して注記で伝える。

固有値分解は巡回 Jacobi 法で行う。

## Principal Axis Factoring
対角を共通性に置き換えた相関行列の固有値を $`\gamma_{1} \ge \gamma_{2} \ge \dots`$ 、固有ベクトルを $`\omega_{k}`$ とする。

```math
\Lambda = \Omega_{m}\lvert\Gamma_{m}\rvert^{1/2}, \qquad h_{j} = \sum_{k=1}^{m}\lvert\gamma_{k}\rvert\,\omega_{jk}^{2}
```
初期の共通性は $`h_{j} = 1 - 1/r^{jj}`$ ( $`r^{jj}`$ は $`R^{-1}`$ の対角) とする。共通性の最大変化が 0.001 未満になるまで、最大 25 回繰り返す。

## Maximum Likelihood and Unweighted Least Squares
独自分散の対角行列を $`\psi^{2}`$ とする。ML は $`x_{i} = \log\psi_{i}^{2}`$ 、ULS は $`x_{i} = \psi_{i}`$ を変数にして、次の $`f`$ を Newton 法で最小化する。

| | ML | ULS |
|---|---|---|
| 固有値分解する行列 | $`\psi R^{-1}\psi`$ | $`R - \psi^{2}`$ |
| 固有値の並び | 小さい順 | 大きい順 |
| $`f`$ | $`\sum_{k>m}\left(\log\gamma_{k} + \gamma_{k}^{-1} - 1\right)`$ | $`\sum_{k>m}\gamma_{k}^{2}/2`$ |
| 出発点 | $`\log\left[(1 - m/2p)/r^{ii}\right]`$ | $`\left[(1 - m/2p)/r^{ii}\right]^{1/2}`$ |
| 負荷量 | $`\psi\,\Omega_{m}(\Gamma_{m}^{-1} - I)^{1/2}`$ | $`\Omega_{m}\Gamma_{m}^{1/2}`$ |

ML の微分は次のとおり。

```math
\begin{align*}
  \dfrac{\partial f}{\partial x_{i}} &= \sum_{k>m}\left(1 - \gamma_{k}^{-1}\right)\omega_{ik}^{2} \\[8pt]
  \dfrac{\partial^{2} f}{\partial x_{i}\partial x_{j}} &= -\delta_{ij}\dfrac{\partial f}{\partial x_{i}} + \sum_{k>m}\omega_{ik}\omega_{jk}\left(\sum_{n \le m}\dfrac{\gamma_{k} + \gamma_{n} - 2}{\gamma_{k} - \gamma_{n}}\omega_{in}\omega_{jn} + \delta_{ij}\right)
\end{align*}
```
ULS の微分は次のとおり。

```math
\begin{align*}
  \dfrac{\partial f}{\partial x_{i}} &= -2x_{i}\sum_{k>m}\gamma_{k}\omega_{ik}^{2} \\[8pt]
  \dfrac{\partial^{2} f}{\partial x_{i}\partial x_{j}} &= 4\left[x_{i}x_{j}\sum_{k>m}\omega_{ik}\omega_{jk}\sum_{n \le m}\dfrac{\gamma_{k} + \gamma_{n}}{\gamma_{k} - \gamma_{n}}\omega_{in}\omega_{jn} + \delta_{ij}\sum_{k>m}\left(x_{i}^{2} - \dfrac{\gamma_{k}}{2}\right)\omega_{ik}^{2}\right]
\end{align*}
```
最初の反復、更新量の要素がすべて 0.1 より大きかった次の反復、2 次微分が正定値でない反復では、次の近似を使う。

```math
\left(\sum_{k>m}\omega_{ik}\omega_{jk}\right)^{2} \quad (\text{ULS はこれに } 4x_{i}x_{j} \text{ を掛ける})
```
$`f`$ が減らないときは更新量を半分にする。25 回半分にしても減らなければ打ち切る。更新量の最大の絶対値が 0.001 未満になれば収束で、最大 25 回繰り返す。

抽出した因子は、負荷量の和が負なら符号を反転する。

## Varimax Rotation
各行を共通性の平方根で割り (Kaiser の正規化)、因子の組 $`(j, k)`$ を順に角度 $`P = \mathrm{atan2}(Y, X)/4`$ だけ回転する。

```math
\begin{align*}
  u_{p} &= \lambda_{pj}^{2} - \lambda_{pk}^{2}, \qquad v_{p} = 2\lambda_{pj}\lambda_{pk} \\[8pt]
  A &= \sum u_{p}, \quad B = \sum v_{p}, \quad C = \sum (u_{p}^{2} - v_{p}^{2}), \quad D = \sum 2u_{p}v_{p} \\[8pt]
  X &= C - (A^{2} - B^{2})/p, \qquad Y = D - 2AB/p
\end{align*}
```
全部の組を回転するごとに基準値

```math
SV = \sum_{j}\left(p\sum_{i}\lambda_{ij}^{4} - \left(\sum_{i}\lambda_{ij}^{2}\right)^{2}\right)
```
を求め、変化が $`10^{-4}`$ 以下になれば収束とする。最大 25 回。回転後は正規化を戻し、負荷量の和が負の因子を反転して、負荷量平方和の大きい順に並べる。

## Promax Rotation
varimax 解 $`A`$ から目標行列を作る。$`h_{i}`$ は共通性、$`\kappa = 4`$ とする。

```math
\begin{align*}
  p_{ij} &= \left\lvert\dfrac{a_{ij}}{\sqrt{h_{i}}}\right\rvert^{\kappa + 1}\dfrac{\sqrt{h_{i}}}{a_{ij}} \\[8pt]
  L &= (A'A)^{-1}A'P, \qquad Q = L\,\mathrm{diag}(L'L)^{-1/2} \\[8pt]
  C &= \mathrm{diag}\left((Q'Q)^{-1}\right)^{-1/2} \\[8pt]
  \Lambda_{pattern} &= AQC^{-1}, \qquad \Phi = C(Q'Q)^{-1}C, \qquad \Lambda_{structure} = \Lambda_{pattern}\Phi
\end{align*}
```
因子は varimax 解の順のままで、並べ直さない。

## Variance Explained
直交解 (回転なし、varimax) の負荷量平方和は列の二乗和で、$`p`$ で割った値が寄与率である。斜交解は $`\mathrm{diag}(\Phi\Lambda'\Lambda)`$ を出し、寄与率は出さない。

## Notices
次の場合は結果を表示し、注記で伝える。

- 抽出が 25 回で収束しない、または打ち切った
- 共通性が 0.999 以上の変数がある (Heywood ケース)
- 回転が 25 回で収束しない
- 因子数が $`m_{max}`$ を超える
- 因子が 1 つで、指定した回転を行わない
- 負荷量がすべて 0 の因子がある

相関行列が特異か正定値でないときは、どの抽出法もエラーにする。

## Differences from the Reference
参照元の記述と違う点、参照元にない点を挙げる。

| 項目 | 内容 |
|---|---|
| varimax の収束条件 | 参照元は $`10^{-5}`$ 。SPSS 27 の出力 8 件は、基準値の変化が初めて $`10^{-4}`$ 以下になった回で一致する。8 件から言えるのは、しきい値が $`[9.45 \times 10^{-5}, 1.91 \times 10^{-4})`$ にあることまでで、$`10^{-4}`$ はその中の値として選んだ。$`10^{-5}`$ では最大で約 0.001 ずれる |
| ULS の 1 次微分の符号 | 参照元は $`+2x_{i}`$ 。参照元の $`f`$ を微分すると $`-2x_{i}`$ で、数値微分とも一致する |
| ML・ULS の Heywood 変数の扱い | 参照元は、2 次微分の対角が 0.05 未満の変数の行と列を単位行列に置き換える。この処理は入れていない。独自分散が 0 から離れた変数も該当して更新が進まなくなり、$`f`$ が最小でないまま収束と判定するため (参照データ `WJIV_3_5` の ML は独自分散の最小が 0.12 だが、この処理を入れると負荷量が R の解から 0.04 ずれる)。SPSS がどう計算するかは、出力がなく未確認 |
| 主因子法の初期の共通性 | 主因子法の節に記述がない。重相関係数の平方を使う (参照出力と一致する)。Alpha 法の節にある代わりの値 ( $`\max_{j}\lvert r_{ij}\rvert`$ ) は使わず、特異な行列はエラーにする |
| 回転の反復の上限、$`\kappa`$ | 章に値の記述がない。25 回と 4 を使う |
| 斜交解の負荷量平方和 | 章に式がない。移行前の R 版の式を引き継いだもので、SPSS の出力とは未照合 |
| 注記のしきい値 | 共通性 0.999 は SAI で決めた値 |

## Verification
- 主因子法と、その varimax・promax (パターン行列と因子間相関) は、SPSS 27 の出力 8 件と差 $`10^{-6}`$ 以内で一致する。このうち 3 件は、反復を 25 回より多くしないと一致しない (アプリでは、収束していないと通知する)。出力と相関行列は、R パッケージ EFAtools (GPL-3) が同梱するデータを使う。
- ML と ULS は SPSS の出力と照合していない。参照データ 8 件のうち、自由度が 0 の 1 件を除く 7 件で、負荷量を R (EFAtools) の解と差 0.01 以内で比べる。比べるのは回転なしの負荷量だが、独自分散が 0 に向かう 2 件の ML だけは varimax 回転後で比べる (回転なしでは最大 0.46 違う)。微分は数値微分と比べている。
- 固有値の表、構造行列、因子寄与の表は、SPSS の出力と照合していない。

## Precision
- 独自分散が 0 に向かうデータでは、ML は 25 回で収束しないか打ち切りになる。R は独自分散を 0.005 で止めるため、共通性が 0.005 違う。回転前の負荷量はこの違いで大きく変わることがあるが、varimax 回転後の差は 0.004 以内だった。
- 自由度が 0 のモデル (例: 6 変数で 3 因子) は解が一意に定まらない。ULS は、残差が 0 にならない解で収束することがある。
- 200 変数、5 因子の抽出と promax 回転は、0.5 秒程度で終わる。

## References
- IBM SPSS Statistics 32 Algorithms, "FACTOR Algorithms", pp. 433–450.
- Grieder, S., & Steiner, M. D. EFAtools: `SPSS_27`, `test_models`, `IDS2_R`, `WJIV_ages_3_5`, `WJIV_ages_20_39`, `DOSPERT` (version 0.7.1).
