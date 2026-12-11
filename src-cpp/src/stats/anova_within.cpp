#include "sai/stats/anova_within.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "sai/stats/anova_between.hpp"
#include "sai/stats/distribution.hpp"

namespace sai::anova {
namespace {

// コレスキー分解で、対角がこの割合 (対角の平均に対する) 以下になる行列は特異とみなす
constexpr double kSingularTolerance = 1e-12;
// Mauchly の検定の自由度の式 f = m(m + 1)/2 - 1 と、近似式の係数
constexpr double kMauchlyShift = 4;

using Vector = std::vector<double>;
using Matrix = std::vector<Vector>;

// 平均 (すべて 1) の方向と直交する、正規直交な対比。levels × (levels - 1)。
// 効果の列空間は基底の取り方によらないため、W と ε の値も変わらない。
Matrix OrthonormalContrasts(std::size_t levels) {
    Matrix contrasts(levels, Vector(levels - 1, 0.0));
    for (std::size_t k = 1; k < levels; ++k) {
        const double kk = static_cast<double>(k);
        const double scale = 1 / std::sqrt(kk * (kk + 1));
        for (std::size_t i = 0; i < k; ++i) contrasts[i][k - 1] = scale;
        contrasts[k][k - 1] = -kk * scale;
    }
    return contrasts;
}

Matrix MeanColumn(std::size_t levels) {
    return Matrix(levels, Vector(1, 1 / std::sqrt(static_cast<double>(levels))));
}

// クロネッカー積。行は左の行が遅く、右の行が速く変わる。
Matrix Kronecker(const Matrix& left, const Matrix& right) {
    const std::size_t columns = left[0].size() * right[0].size();
    Matrix product(left.size() * right.size(), Vector(columns, 0.0));
    for (std::size_t i = 0; i < left.size(); ++i) {
        for (std::size_t k = 0; k < right.size(); ++k) {
            for (std::size_t j = 0; j < left[i].size(); ++j) {
                for (std::size_t l = 0; l < right[k].size(); ++l) {
                    product[i * right.size() + k][j * right[k].size() + l] = left[i][j] * right[k][l];
                }
            }
        }
    }
    return product;
}

// 効果に含まれる要因は対比、含まれない要因は平均の列にして掛け合わせた、条件 × d の行列
Matrix EffectContrasts(const std::vector<std::size_t>& levels, const std::vector<std::size_t>& effect) {
    Matrix m(1, Vector(1, 1.0));
    for (std::size_t f = 0; f < levels.size(); ++f) {
        const bool included = std::find(effect.begin(), effect.end(), f) != effect.end();
        m = Kronecker(m, included ? OrthonormalContrasts(levels[f]) : MeanColumn(levels[f]));
    }
    return m;
}

Matrix Product(const Matrix& a, const Matrix& b) {
    Matrix out(a.size(), Vector(b[0].size(), 0.0));
    for (std::size_t i = 0; i < a.size(); ++i) {
        for (std::size_t k = 0; k < b.size(); ++k) {
            const double value = a[i][k];
            if (value == 0) continue;
            for (std::size_t j = 0; j < b[k].size(); ++j) out[i][j] += value * b[k][j];
        }
    }
    return out;
}

Matrix Transpose(const Matrix& a) {
    Matrix out(a[0].size(), Vector(a.size(), 0.0));
    for (std::size_t i = 0; i < a.size(); ++i) {
        for (std::size_t j = 0; j < a[i].size(); ++j) out[j][i] = a[i][j];
    }
    return out;
}

double Trace(const Matrix& a) noexcept {
    double sum = 0;
    for (std::size_t i = 0; i < a.size(); ++i) sum += a[i][i];
    return sum;
}

double SumOfSquaresOfElements(const Matrix& a) noexcept {
    double sum = 0;
    for (const Vector& row : a) {
        for (const double value : row) sum += value * value;
    }
    return sum;
}

// 正定値の行列の対数行列式。特異とみなす場合は NaN。
double LogDeterminant(Matrix a) {
    const std::size_t size = a.size();
    const double floor = kSingularTolerance * Trace(a) / static_cast<double>(size);
    double log_det = 0;
    for (std::size_t k = 0; k < size; ++k) {
        for (std::size_t j = 0; j < k; ++j) a[k][k] -= a[k][j] * a[k][j];
        if (!(a[k][k] > floor)) return kMissing;
        const double diagonal = std::sqrt(a[k][k]);
        a[k][k] = diagonal;
        log_det += 2 * std::log(diagonal);
        for (std::size_t i = k + 1; i < size; ++i) {
            for (std::size_t j = 0; j < k; ++j) a[i][k] -= a[i][j] * a[k][j];
            a[i][k] /= diagonal;
        }
    }
    return log_det;
}

// 被験者数 n、効果の自由度 m = d、効果の誤差 SSCP Ξ から Mauchly の検定を求める。
void MauchlyTest(const Matrix& xi, std::size_t subjects, WithinEffect& effect) {
    const std::size_t m = xi.size();
    if (m < 2) {
        effect.mauchly_w = 1;
        effect.chi_square = 0;
        effect.chi_square_df = 0;
        return;
    }
    const double md = static_cast<double>(m);
    effect.chi_square_df = m * (m + 1) / 2 - 1;
    if (subjects - 1 < m) return;
    const double log_det = LogDeterminant(xi);
    if (std::isnan(log_det)) return;

    const double df_error = static_cast<double>(subjects - 1);
    const double log_w = log_det - md * std::log(Trace(xi) / md);
    const double rho = 1 - (2 * md * md + md + 2) / (6 * md * df_error);
    const double omega =
        (md + 2) * (md - 1) * (md - 2) * (2 * md * md * md + 6 * md * md + 3 * md + 2) /
        (288 * md * md * df_error * df_error * rho * rho);
    effect.mauchly_w = std::exp(log_w);
    effect.chi_square = -rho * df_error * log_w;
    const double f = static_cast<double>(effect.chi_square_df);
    const double upper = distribution::UpperChiSquare(effect.chi_square, f);
    const double shifted = distribution::UpperChiSquare(effect.chi_square, f + kMauchlyShift);
    effect.mauchly_p = std::max(0.0, upper - omega * (upper - shifted));
}

// Greenhouse–Geisser、Huynh–Feldt、下限の ε
void Epsilons(const Matrix& xi, std::size_t subjects, WithinEffect& effect) {
    const double d = static_cast<double>(xi.size());
    const double n = static_cast<double>(subjects);
    const double trace = Trace(xi);
    const double squares = SumOfSquaresOfElements(xi);
    effect.epsilon_lower_bound = 1 / d;
    if (!(squares > 0)) return;
    const double gg = trace * trace / (d * squares);
    effect.epsilon_greenhouse_geisser = gg;
    const double denominator = d * (n - 1) - d * d * gg;
    if (denominator > 0) {
        effect.epsilon_huynh_feldt = std::min((n * d * gg - 2) / denominator, 1.0);
    }
}

}  // namespace

WithinFit FitWithin(const std::vector<std::vector<double>>& scores,
                    const std::vector<std::size_t>& levels) {
    const std::size_t n = scores.size();
    if (n < 2) throw std::runtime_error("被験者が2人以上必要です");
    if (levels.empty()) throw std::runtime_error("被験者内要因が指定されていません");
    std::size_t conditions = 1;
    for (const std::size_t count : levels) {
        if (count < 2) throw std::runtime_error("被験者内要因の水準は2つ以上必要です");
        conditions *= count;
    }
    for (const Vector& row : scores) {
        if (row.size() != conditions) throw std::runtime_error("条件の数が水準の数と合いません");
    }

    Vector mean(conditions, 0.0);
    for (const Vector& row : scores) {
        for (std::size_t j = 0; j < conditions; ++j) mean[j] += row[j];
    }
    for (double& value : mean) value /= static_cast<double>(n);
    // 平均からの偏差の積和 (被験者の誤差の SSCP)
    Matrix sscp(conditions, Vector(conditions, 0.0));
    for (const Vector& row : scores) {
        for (std::size_t i = 0; i < conditions; ++i) {
            for (std::size_t j = i; j < conditions; ++j) {
                sscp[i][j] += (row[i] - mean[i]) * (row[j] - mean[j]);
            }
        }
    }
    for (std::size_t i = 0; i < conditions; ++i) {
        for (std::size_t j = 0; j < i; ++j) sscp[i][j] = sscp[j][i];
    }

    WithinFit fit;
    const Matrix subject_contrast = EffectContrasts(levels, {});
    fit.subject_df = n - 1;
    fit.subject_sum_of_squares =
        Trace(Product(Transpose(subject_contrast), Product(sscp, subject_contrast)));

    for (const auto& term : EffectTerms(levels.size())) {
        const Matrix m = EffectContrasts(levels, term);
        const Matrix mt = Transpose(m);
        const Matrix xi = Product(mt, Product(sscp, m));

        WithinEffect effect;
        effect.factors = term;
        effect.df = xi.size();
        effect.error_df = effect.df * (n - 1);
        effect.error_sum_of_squares = Trace(xi);
        // 効果の平方和 n |M'ȳ|^2
        Matrix mean_column(mean.size(), Vector(1, 0.0));
        for (std::size_t j = 0; j < mean.size(); ++j) mean_column[j][0] = mean[j];
        const Matrix projected = Product(mt, mean_column);
        effect.sum_of_squares = static_cast<double>(n) * SumOfSquaresOfElements(projected);
        MauchlyTest(xi, n, effect);
        Epsilons(xi, n, effect);
        fit.effects.push_back(std::move(effect));
    }
    return fit;
}

}  // namespace sai::anova
