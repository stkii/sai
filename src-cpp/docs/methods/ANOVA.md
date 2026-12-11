# ANOVA Algorithm

分散分析を扱う。被験者間デザイン (長い形式) と、被験者内要因だけの反復測定デザイン (長い形式とワイド形式) がある。重みは使わない。
アルゴリズムは IBM SPSS Statistics 32 Algorithms の "GLM Algorithms" (pp. 588–607) と、Appendix H "Sums of Squares" (pp. 1397–1399) に従う。

## Variables and Missing Values
要因と被験者 ID は文字列の列で、水準名は読み込んだ文字列そのままである (数値に変換しない)。値がない・空白だけのセルは欠測とする。
従属変数 (ワイド形式では条件の列) は数値に変換し、変換できなかった値は欠測として扱って、件数を注記で伝える。
いずれかの変数が欠測のケースは除く (リストワイズ削除)。

被験者間デザインでは、残るケースが (要因の数 + 2) 件未満のときはエラーにする。

## Between-Subjects Design
モデルは、すべての要因の完全な交互作用を含む。効果は、主効果、2 次の交互作用、… の順に並べ、次数が同じものは要因の指定の順とする。
要因は 8 個まで、パラメータの数は 1000 個までとする (掃き出しの計算量が $`p^{3}`$ のため)。

### Design Matrix
列は、切片、続けて効果ごとに「その効果の要因の水準の組み合わせ」ぶんを置く。要因ごとに全水準の列を作るため、列は冗長 (他の列の 1 次結合) になる。
ケース数を $`N`$ 、パラメータ数を $`p`$ 、列 $`i`$ を $`\mathbf{x}_{i}`$ とする。

### Sweep Operation
$`y`$ から平均を引いた $`\tilde{y}`$ について、$`\mathbf{Z}'\mathbf{Z}`$ の最初の $`p`$ 行 $`p`$ 列を順に掃き出す。

```math
\mathbf{Z}'\mathbf{Z} = \begin{pmatrix} \mathbf{X}'\mathbf{X} & \mathbf{X}'\tilde{\mathbf{y}} \\ \tilde{\mathbf{y}}'\mathbf{X} & \tilde{\mathbf{y}}'\tilde{\mathbf{y}} \end{pmatrix}
```
$`k`$ 行 $`k`$ 列のピボット $`d = a_{kk}`$ について、$`a_{kk} \leftarrow -1/d`$ 、$`a_{kj} \leftarrow a_{kj}/d`$ 、$`a_{ik} \leftarrow a_{ik}/d`$ 、$`a_{ij} \leftarrow a_{ij} - a_{ik}a_{kj}/d`$ とする ($`i, j \neq k`$)。
$`d \le 10^{-9}\,(\mathbf{X}'\mathbf{X})_{kk}`$ の列は冗長とみなし、その行と列を 0 にする。
$`p`$ 列を掃き出した行列は

```math
\begin{pmatrix} -\mathbf{G} & \hat{\mathbf{b}} \\ \hat{\mathbf{b}}' & S \end{pmatrix}
```
で、$`\mathbf{G}`$ は $`\mathbf{X}'\mathbf{X}`$ の一般化逆行列、$`\hat{\mathbf{b}}`$ は推定値、$`S`$ は残差平方和である。冗長でなかった列の数を $`r_{X}`$ とすると、誤差の自由度は $`N - r_{X}`$ 、誤差の平方和は $`S`$ である。
$`y`$ から平均を引くのは、平均が大きいときの桁落ちを避けるためで、切片の推定値以外の結果は変わらない。

### Type III Sum of Squares
Type III を使うのは、逐次分解の Type I だと、セル度数が不均衡なときに要因を指定する順で F 値と p 値が変わるためである。
効果 $`F`$ の仮説行列 $`\mathbf{L}`$ を、次のようにして作る。

1. $`\mathbf{H} = \mathbf{G}\mathbf{X}'\mathbf{X}`$ の行を正規直交化する。これが、推定できる関数の空間を張る。
2. $`F`$ を含まない効果 (切片を含む) の列がすべて 0 になるよう、ガウスの消去法でピボットにした行を除きながら全行を掃き出す。残った行が空間 $`W`$ を張る。
3. $`W`$ から、さらに $`F`$ の列を同じように掃き出す。除かれずに残った行が $`G_{0}`$ (交互作用など、$`F`$ を含む効果だけで表せる関数)、ピボットにした行が $`G_{1}`$ である。
4. $`G_{1}`$ の各行から、$`G_{0}`$ の張る空間への射影を引き、正規直交化する。これが $`\mathbf{L}`$ の行である。

$`\mathbf{L}`$ の行数が自由度 $`l`$ に、平方和は次になる。

```math
SS_{F} = (\mathbf{L}\hat{\mathbf{b}})'\left(\mathbf{L}\mathbf{G}\mathbf{L}'\right)^{-}(\mathbf{L}\hat{\mathbf{b}})
```
$`(\mathbf{L}\mathbf{G}\mathbf{L}')^{-}`$ は、同じ掃き出しで求める。行が 1 次従属で自由度が行数より小さくなるときは、その階数を自由度とする。
行空間は 1.–4. の手順で一意に決まるため、要因の順にも水準の番号の付け方にも結果は依存しない。

$`F`$ の平均平方は $`MS_{F} = SS_{F}/l`$ 、F 値は $`MS_{F}/MS_{E}`$ で、自由度 $`(l, N - r_{X})`$ の F 分布の上側確率を求める。
$`MS_{E} = S/(N - r_{X})`$ である。

### Empty Cells
要因の水準の組み合わせに観測が 1 つもないセルがあると、推定できる関数が減る。上の手順は、そのまま検定できる範囲に自由度を減らす。
検定できる関数が残らない効果は、自由度 0、平方和 0 とし、平均平方、F 値、p 値は計算しない。空のセルがあること、検定できない効果の名前を注記で伝える。

誤差の自由度が 0 のとき、誤差の平方和が丸め誤差の範囲 (効果と誤差の平方和の合計の $`10^{-12}`$ 倍以下) のときは、F 値と p 値を計算しない。注記で伝える。反復測定の誤差にも同じ規則を使う。

## Repeated Measures Design
被験者内要因 (水準数 $`r_{k} \ge 2`$) だけを扱う。被験者を $`n`$ 人、条件の数を $`r = \prod_{k} r_{k}`$ とし、被験者 $`i`$ の測定値を $`\mathbf{y}_{i}`$ ($`r`$ 次元) とする。条件は、最初の要因が最も遅く変わる順に並べる。

すべての条件に観測がある被験者だけを分析する。長い形式で、条件が欠けた被験者は被験者ごと除き、人数と件数を注記で伝える。
同じ被験者の同じ条件に 2 件以上の観測があるときはエラーにする。ワイド形式は、1 行を 1 人の被験者とし、条件の列が 1 つでも欠測の行を除く。
被験者が 2 人未満のときはエラーにする。

### Sums of Squares
平均 $`\overline{\mathbf{y}}`$ 、残差の積和行列 $`\mathbf{S} = \sum_{i}(\mathbf{y}_{i} - \overline{\mathbf{y}})(\mathbf{y}_{i} - \overline{\mathbf{y}})'`$ とする。
効果 $`E`$ (要因の部分集合) について、$`r \times d`$ の行列 $`\mathbf{M}_{E} = \mathbf{A}_{1} \otimes \cdots \otimes \mathbf{A}_{t}`$ を作る。
$`\mathbf{A}_{k}`$ は、$`E`$ に含まれる要因なら平均と直交する正規直交な対比 ($`r_{k} \times (r_{k} - 1)`$)、含まれない要因なら $`1/\sqrt{r_{k}}`$ の列である。$`d = \prod_{k \in E}(r_{k} - 1)`$ 。

```math
\begin{align*}
  SS_{E} &= n\,\lVert \mathbf{M}_{E}'\overline{\mathbf{y}} \rVert^{2}, & df_{E} &= d \\[8pt]
  \boldsymbol{\Xi}_{E} &= \mathbf{M}_{E}'\mathbf{S}\mathbf{M}_{E}, & SS_{\text{誤差}} &= \mathrm{tr}(\boldsymbol{\Xi}_{E}), \quad df_{\text{誤差}} = d(n - 1)
\end{align*}
```
F 値は $`(SS_{E}/d) / (SS_{\text{誤差}}/df_{\text{誤差}})`$ 。被験者間の誤差は $`\mathbf{M}_{0} = \otimes\, 1/\sqrt{r_{k}}`$ について $`\mathrm{tr}(\mathbf{M}_{0}'\mathbf{S}\mathbf{M}_{0})`$ 、自由度 $`n - 1`$ である。
対比の取り方によらず、効果の列空間が同じなら $`SS_{E}`$ 、$`\mathrm{tr}(\boldsymbol{\Xi}_{E})`$ 、$`\mathrm{tr}(\boldsymbol{\Xi}_{E}^{2})`$ 、$`\lvert\boldsymbol{\Xi}_{E}\rvert`$ は変わらないため、直交多項式ではなく Helmert 型の対比を使う。

### Epsilon
$`\epsilon_{GG} = \dfrac{(\mathrm{tr}\,\boldsymbol{\Xi}_{E})^{2}}{d\,\mathrm{tr}(\boldsymbol{\Xi}_{E}^{2})}`$ 、$`\epsilon_{HF} = \min\!\left(\dfrac{n\,d\,\epsilon_{GG} - 2}{d(n - 1) - d^{2}\epsilon_{GG}},\ 1\right)`$ 、$`\epsilon_{LB} = 1/d`$ 。
補正した p 値は、自由度を $`\epsilon`$ 倍した $`(\epsilon d,\ \epsilon d(n - 1))`$ の F 分布の上側確率である。
$`\mathrm{tr}(\boldsymbol{\Xi}_{E}^{2}) = 0`$ のとき ε は定義しない。$`\epsilon_{HF}`$ の分母が 0 以下のときも定義しない。

### Mauchly's Test of Sphericity
$`m = d \ge 2`$ のとき、$`W = \lvert\boldsymbol{\Xi}_{E}\rvert / (\mathrm{tr}(\boldsymbol{\Xi}_{E})/m)^{m}`$ 。$`\nu = n - 1`$ として

```math
\begin{align*}
  \rho &= 1 - \dfrac{2m^{2} + m + 2}{6m\nu}, &
  \omega_{2} &= \dfrac{(m + 2)(m - 1)(m - 2)(2m^{3} + 6m^{2} + 3m + 2)}{288\,m^{2}\nu^{2}\rho^{2}} \\[8pt]
  c &= -\rho\,\nu\log W, &
  f &= \dfrac{m(m + 1)}{2} - 1
\end{align*}
```
p 値は $`Q(c, f) - \omega_{2}\left(Q(c, f) - Q(c, f + 4)\right)`$ ($`Q`$ はカイ 2 乗分布の上側確率)。0 未満になったときは 0 とする。
$`m = 1`$ のときは検定が定義されず、$`W = 1`$ 、$`c = 0`$ 、$`f = 0`$ 、p 値なしとする。
$`\nu < m`$ のとき、$`\boldsymbol{\Xi}_{E}`$ が特異のときは $`W`$ を計算できず、注記で伝える。
$`\omega_{2}`$ の係数は、PDF の 100 dpi 表示では読み違えやすい。pp. 606–607 を 220 dpi で読んで、$`f = m(m + 1)/2 - 1`$ と、p 値に $`f + 4`$ を使うことを確認した。

## Differences
反復測定の平方和は、全条件が揃う計画では R の `aov` の `Error()` 分解と同じ値になる。
R の `stats::mauchly.test` は、$`\omega_{2}`$ の $`3m`$ の項に、効果の次元 $`m`$ ではなく条件の数を使う。このため、条件の数と効果の次元が違うと p 値が少し異なる。ここでは SPSS Algorithms の式 (上記) に従う。
`stats:::sphericity` の Huynh–Feldt の ε は 1 を超えうる。ここでは SPSS Algorithms に従って 1 を上限にする。

## Not Implemented
被験者間要因を含む反復測定 (混合計画)、多変量検定 (Wilks' lambda など)、共分散分析、事後検定、効果量は扱わない。
掃き出しの冗長性の判定 ($`10^{-9}`$) は SPSS の値が不明なため仮の値で、実際の SPSS の出力との照合は未実施である。
