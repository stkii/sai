#include "sai/stats/anova_between.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <string>

namespace sai::anova {
namespace {

constexpr std::size_t kMaxParameters = 1000;
constexpr std::size_t kMaxFactors = 8;
// 掃き出しで、ピボットが元の対角成分のこの割合以下の列は冗長 (他の列の 1 次結合) とみなす
constexpr double kPivotTolerance = 1e-9;
// 行の基底を作るとき、この大きさ (元の行の大きさに対する割合) 以下の成分は 0 とみなす
constexpr double kRowTolerance = 1e-8;

using Vector = std::vector<double>;
using Basis = std::vector<Vector>;
using Term = std::vector<std::size_t>;

class Matrix {
public:
    explicit Matrix(std::size_t size) : size_(size), data_(size * size, 0.0) {}

    double& operator()(std::size_t i, std::size_t j) noexcept { return data_[i * size_ + j]; }
    double operator()(std::size_t i, std::size_t j) const noexcept { return data_[i * size_ + j]; }
    std::size_t Size() const noexcept { return size_; }

private:
    std::size_t size_;
    std::vector<double> data_;
};

// 対称行列の k 行・k 列を掃き出す。ピボット d の列と行は d で割り、対角は -1/d にする。
// ピボットが元の対角成分に比べて小さいと冗長とみなし、k 行・k 列を 0 にして false を返す。
bool Sweep(Matrix& a, std::size_t k, double original) noexcept {
    const std::size_t size = a.Size();
    const double pivot = a(k, k);
    if (!(original > 0) || !(pivot > kPivotTolerance * original)) {
        for (std::size_t i = 0; i < size; ++i) {
            a(k, i) = 0;
            a(i, k) = 0;
        }
        return false;
    }
    for (std::size_t i = 0; i < size; ++i) {
        if (i == k) continue;
        const double factor = a(i, k) / pivot;
        if (factor == 0) continue;
        for (std::size_t j = i; j < size; ++j) {
            if (j == k) continue;
            a(i, j) -= factor * a(k, j);
            a(j, i) = a(i, j);
        }
    }
    for (std::size_t i = 0; i < size; ++i) {
        if (i == k) continue;
        a(k, i) /= pivot;
        a(i, k) = a(k, i);
    }
    a(k, k) = -1 / pivot;
    return true;
}

// 項の並べ方。degree 個の因子の組を辞書順に作る。
void Combinations(std::size_t count, std::size_t degree, std::size_t first, Term& current,
                  std::vector<Term>& out) {
    if (current.size() == degree) {
        out.push_back(current);
        return;
    }
    for (std::size_t f = first; f < count; ++f) {
        current.push_back(f);
        Combinations(count, degree, f + 1, current, out);
        current.pop_back();
    }
}

// 切片の列を 0 番とし、続けて項ごとに「その項の因子の水準の組み合わせ」ぶんの列を置く。
struct Design {
    std::vector<Term> terms;
    // 項ごとの先頭の列
    std::vector<std::size_t> offsets;
    // 列ごとの、属する項の添字。切片は terms.size()
    std::vector<std::size_t> owner;
    std::size_t parameters = 1;
};

std::size_t TermSize(const Term& term, const std::vector<Factor>& factors) {
    std::size_t size = 1;
    for (const std::size_t f : term) {
        if (size > kMaxParameters / factors[f].levels) size = kMaxParameters + 1;
        else size *= factors[f].levels;
    }
    return size;
}

Design BuildDesign(const std::vector<Factor>& factors) {
    Design design;
    design.terms = EffectTerms(factors.size());
    design.owner.push_back(design.terms.size());
    for (std::size_t t = 0; t < design.terms.size(); ++t) {
        const std::size_t size = TermSize(design.terms[t], factors);
        if (size > kMaxParameters || design.parameters + size > kMaxParameters) {
            throw std::runtime_error("モデルのパラメータが多すぎます (上限 " +
                                     std::to_string(kMaxParameters) +
                                     " 個)。要因の数か水準の数を減らしてください");
        }
        design.offsets.push_back(design.parameters);
        design.parameters += size;
        design.owner.insert(design.owner.end(), size, t);
    }
    return design;
}

// 観測 i の、項 term の列の番号 (項の先頭からの位置)
std::size_t TermColumn(const Term& term, const std::vector<Factor>& factors, std::size_t i) {
    std::size_t column = 0;
    for (const std::size_t f : term) column = column * factors[f].levels + factors[f].codes[i];
    return column;
}

double Dot(const Vector& a, const Vector& b) noexcept {
    double sum = 0;
    for (std::size_t i = 0; i < a.size(); ++i) sum += a[i] * b[i];
    return sum;
}

void AddScaled(Vector& target, const Vector& source, double factor) noexcept {
    for (std::size_t i = 0; i < target.size(); ++i) target[i] += factor * source[i];
}

// rows を正規直交化する。against の張る空間に含まれる成分は除き、残らない行は捨てる。
Basis Orthonormalize(const Basis& rows, const Basis& against) {
    Basis result;
    for (Vector row : rows) {
        const double before = std::sqrt(Dot(row, row));
        // 1 回の射影では、基底どうしの直交性が崩れた分が残るため 2 回行う
        for (std::size_t pass = 0; pass < 2; ++pass) {
            for (const Vector& q : against) AddScaled(row, q, -Dot(row, q));
            for (const Vector& q : result) AddScaled(row, q, -Dot(row, q));
        }
        const double after = std::sqrt(Dot(row, row));
        if (!(after > kRowTolerance * before)) continue;
        for (double& value : row) value /= after;
        result.push_back(std::move(row));
    }
    return result;
}

// columns の各列を、ピボットにした行を除きながら全行で 0 にする。除いた行は pivots へ入れる。
// 戻り値は、それらの列がすべて 0 の部分空間を張る行。
Basis EliminateColumns(Basis rows, const std::vector<std::size_t>& columns, Basis& pivots) {
    for (const std::size_t j : columns) {
        std::size_t best = rows.size();
        double largest = kRowTolerance;
        for (std::size_t r = 0; r < rows.size(); ++r) {
            if (std::fabs(rows[r][j]) > largest) {
                largest = std::fabs(rows[r][j]);
                best = r;
            }
        }
        if (best == rows.size()) {
            for (Vector& row : rows) row[j] = 0;
            continue;
        }
        Vector pivot = std::move(rows[best]);
        rows[best] = std::move(rows.back());
        rows.pop_back();
        for (Vector& row : rows) {
            const double factor = row[j] / pivot[j];
            if (factor != 0) AddScaled(row, pivot, -factor);
            row[j] = 0;
        }
        pivots.push_back(std::move(pivot));
    }
    return rows;
}

struct Swept {
    Matrix matrix;
    std::size_t parameters;
    std::size_t rank;
};

double G(const Swept& s, std::size_t i, std::size_t j) noexcept { return -s.matrix(i, j); }
double Estimate(const Swept& s, std::size_t i) noexcept { return s.matrix(i, s.parameters); }

// 切片と項の積和行列 [X'X X'y; y'X y'y] の、パラメータの部分を順に掃き出す。
// 返す行列は [-G B; B' S] で、G は X'X の一般化逆行列、B は推定値、S は残差平方和。
Swept SweepModel(const Design& design, const std::vector<Factor>& factors, const Vector& y,
                 Matrix& cross_products) {
    const std::size_t p = design.parameters;
    const std::size_t n = y.size();
    double mean = 0;
    for (const double v : y) mean += v;
    mean /= static_cast<double>(n);

    Matrix z(p + 1);
    std::vector<std::size_t> active(design.terms.size() + 1, 0);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t t = 0; t < design.terms.size(); ++t) {
            active[t + 1] = design.offsets[t] + TermColumn(design.terms[t], factors, i);
        }
        // 平均を引いても、切片以外の推定値と、すべての平方和は変わらない。桁落ちを避ける。
        const double centered = y[i] - mean;
        for (const std::size_t a : active) {
            for (const std::size_t b : active) z(a, b) += 1;
            z(a, p) += centered;
            z(p, a) += centered;
        }
        z(p, p) += centered * centered;
    }
    cross_products = Matrix(p);
    std::vector<double> original(p);
    for (std::size_t i = 0; i < p; ++i) {
        original[i] = z(i, i);
        for (std::size_t j = 0; j < p; ++j) cross_products(i, j) = z(i, j);
    }
    std::size_t rank = 0;
    for (std::size_t k = 0; k < p; ++k) {
        if (Sweep(z, k, original[k])) ++rank;
    }
    return {std::move(z), p, rank};
}

// 一般化逆行列 G を使った H = G X'X の行を、正規直交な基底にしたもの。
// X の行空間 (推定できる関数の空間) を張る。
Basis EstimableSpace(const Swept& swept, const Matrix& cross_products) {
    const std::size_t p = swept.parameters;
    Basis rows(p, Vector(p, 0.0));
    for (std::size_t i = 0; i < p; ++i) {
        for (std::size_t k = 0; k < p; ++k) {
            const double g = G(swept, i, k);
            if (g == 0) continue;
            for (std::size_t j = 0; j < p; ++j) rows[i][j] += g * cross_products(k, j);
        }
    }
    return Orthonormalize(rows, {});
}

bool Contains(const Term& outer, const Term& inner) {
    return std::includes(outer.begin(), outer.end(), inner.begin(), inner.end());
}

// 効果 target の Type III の仮説行列 L の行。target を含まない項の列を 0 にした推定可能な関数のうち、
// target を含む項だけで表せる関数 (target の列が 0 のもの) と直交するもの。
Basis TypeIIIHypothesis(const Basis& estimable, const Design& design, std::size_t target) {
    std::vector<std::size_t> others;
    std::vector<std::size_t> own;
    for (std::size_t column = 0; column < design.parameters; ++column) {
        const std::size_t t = design.owner[column];
        if (t == target) {
            own.push_back(column);
        } else if (t == design.terms.size() || !Contains(design.terms[t], design.terms[target])) {
            others.push_back(column);
        }
    }
    Basis unused;
    const Basis space = EliminateColumns(estimable, others, unused);
    Basis pivots;
    const Basis contained = EliminateColumns(space, own, pivots);
    const Basis against = Orthonormalize(contained, {});
    return Orthonormalize(pivots, against);
}

struct Test {
    std::size_t df = 0;
    double sum_of_squares = 0;
};

// 仮説 L b = 0 の平方和 (L b)'(L G L')^- (L b) と、その自由度 (L G L' の階数)
Test TestHypothesis(const Basis& hypothesis, const Swept& swept) {
    const std::size_t k = hypothesis.size();
    if (k == 0) return {};
    const std::size_t p = swept.parameters;

    Basis projected(k, Vector(p, 0.0));
    for (std::size_t r = 0; r < k; ++r) {
        for (std::size_t i = 0; i < p; ++i) {
            double sum = 0;
            for (std::size_t j = 0; j < p; ++j) sum += G(swept, i, j) * hypothesis[r][j];
            projected[r][i] = sum;
        }
    }
    Matrix z(k + 1);
    for (std::size_t r = 0; r < k; ++r) {
        for (std::size_t s = 0; s < k; ++s) z(r, s) = Dot(hypothesis[s], projected[r]);
        double estimate = 0;
        for (std::size_t j = 0; j < p; ++j) estimate += hypothesis[r][j] * Estimate(swept, j);
        z(r, k) = estimate;
        z(k, r) = estimate;
    }
    std::vector<double> original(k);
    for (std::size_t r = 0; r < k; ++r) original[r] = z(r, r);
    Test test;
    for (std::size_t r = 0; r < k; ++r) {
        if (Sweep(z, r, original[r])) ++test.df;
    }
    // 掃き出し後の右下の要素は 0 - (L b)'(L G L')^- (L b)
    test.sum_of_squares = std::max(0.0, -z(k, k));
    return test;
}

// 全因子の水準の組み合わせのうち、観測のあるセルの数
std::size_t CountOccupiedCells(const std::vector<Factor>& factors, std::size_t n) {
    std::set<std::size_t> cells;
    for (std::size_t i = 0; i < n; ++i) {
        std::size_t cell = 0;
        for (const Factor& factor : factors) cell = cell * factor.levels + factor.codes[i];
        cells.insert(cell);
    }
    return cells.size();
}

}  // namespace

std::vector<Term> EffectTerms(std::size_t factor_count) {
    std::vector<Term> terms;
    for (std::size_t degree = 1; degree <= factor_count; ++degree) {
        Term current;
        Combinations(factor_count, degree, 0, current, terms);
    }
    return terms;
}

BetweenFit FitBetween(const std::vector<Factor>& factors, const std::vector<double>& y) {
    if (factors.empty() || factors.size() > kMaxFactors) {
        throw std::runtime_error("要因は 1 個以上 " + std::to_string(kMaxFactors) +
                                 " 個以下で指定してください");
    }
    const std::size_t n = y.size();
    for (const Factor& factor : factors) {
        if (factor.codes.size() != n || factor.levels == 0) {
            throw std::runtime_error("要因の水準の数が観測の数と合いません");
        }
    }
    if (n == 0) throw std::runtime_error("有効な観測が不足しています");

    const Design design = BuildDesign(factors);
    Matrix cross_products(0);
    const Swept swept = SweepModel(design, factors, y, cross_products);
    const Basis estimable = EstimableSpace(swept, cross_products);

    BetweenFit fit;
    fit.error_df = n - swept.rank;
    fit.error_sum_of_squares = std::max(0.0, swept.matrix(swept.parameters, swept.parameters));
    std::size_t total_cells = 1;
    for (const Factor& factor : factors) total_cells *= factor.levels;
    fit.empty_cells = total_cells - CountOccupiedCells(factors, n);

    for (std::size_t t = 0; t < design.terms.size(); ++t) {
        const Test test = TestHypothesis(TypeIIIHypothesis(estimable, design, t), swept);
        fit.effects.push_back({design.terms[t], test.df, test.sum_of_squares});
    }
    return fit;
}

}  // namespace sai::anova
