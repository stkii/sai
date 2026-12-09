#include "sai/stats/regression.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <stdexcept>

#include "sai/stats/distribution.hpp"

namespace sai::regression {
namespace {

using Matrix = std::vector<std::vector<double>>;

constexpr double kMissing = std::numeric_limits<double>::quiet_NaN();
// tolerance の差がこれ以下なら、丸め誤差による差とみなして同じ値として扱う。
constexpr double kTieTolerance = 1e-12;

bool IsConstant(std::span<const double> values) noexcept {
    return std::adjacent_find(values.begin(), values.end(), std::not_equal_to<>()) == values.end();
}

// 平均と、平均からの偏差の積和
struct Moments {
    std::vector<double> mean;
    Matrix cross;
};

// 暫定平均法。1 ケースずつ平均と積和を更新する。
Moments ProvisionalMeans(const std::vector<std::span<const double>>& variables) {
    const std::size_t size = variables.size();
    Moments moments{std::vector<double>(size), Matrix(size, std::vector<double>(size))};
    std::vector<double> delta(size);
    for (std::size_t k = 0; k < variables.front().size(); ++k) {
        const double weight = static_cast<double>(k + 1);
        for (std::size_t i = 0; i < size; ++i) delta[i] = variables[i][k] - moments.mean[i];
        for (std::size_t i = 0; i < size; ++i) {
            for (std::size_t j = 0; j < size; ++j) {
                moments.cross[i][j] += delta[i] * delta[j] * (1 - 1 / weight);
            }
        }
        for (std::size_t i = 0; i < size; ++i) moments.mean[i] += delta[i] / weight;
    }
    return moments;
}

Matrix CorrelationMatrix(const Matrix& cross) {
    const std::size_t size = cross.size();
    for (std::size_t i = 0; i < size; ++i) {
        if (!std::isfinite(cross[i][i]) || cross[i][i] <= 0) {
            throw std::range_error("値の大きさが極端なため、回帰分析を計算できません");
        }
    }
    Matrix correlation(size, std::vector<double>(size, 1));
    for (std::size_t i = 0; i < size; ++i) {
        for (std::size_t j = 0; j < size; ++j) {
            if (i != j) {
                correlation[i][j] =
                    cross[i][j] / std::sqrt(cross[i][i]) / std::sqrt(cross[j][j]);
            }
        }
    }
    return correlation;
}

// k 行 k 列の sweep 演算 (Dempster, 1969)
void Sweep(Matrix& r, std::size_t k) {
    const Matrix before = r;
    const double pivot = before[k][k];
    for (std::size_t i = 0; i < r.size(); ++i) {
        for (std::size_t j = 0; j < r.size(); ++j) {
            if (i == k && j == k) {
                r[i][j] = 1 / pivot;
            } else if (j == k) {
                r[i][j] = before[i][k] / pivot;
            } else if (i == k) {
                r[i][j] = -before[k][j] / pivot;
            } else {
                r[i][j] = (before[i][j] * pivot - before[i][k] * before[k][j]) / pivot;
            }
        }
    }
}

// k の tolerance が下限以上で、k を入れても投入済みの変数の tolerance が下限を下回らない。
bool IsEligible(const Matrix& r, const std::vector<std::size_t>& entered, std::size_t k) {
    if (!(r[k][k] >= kMinTolerance)) return false;
    return std::all_of(entered.begin(), entered.end(), [&](std::size_t j) {
        const double inflation = r[j][j] - r[j][k] * r[k][j] / r[k][k];
        return inflation * kMinTolerance <= 1;
    });
}

// 次に投入する変数。先頭の candidates 個が独立変数で、末尾は目的変数。
std::optional<std::size_t> NextToEnter(const Matrix& r, const std::vector<std::size_t>& entered,
                                       std::size_t candidates) {
    std::vector<std::size_t> eligible;
    double largest = 0;
    for (std::size_t k = 0; k < candidates; ++k) {
        if (std::find(entered.begin(), entered.end(), k) != entered.end()) continue;
        if (!IsEligible(r, entered, k)) continue;
        eligible.push_back(k);
        largest = std::max(largest, r[k][k]);
    }
    for (const std::size_t k : eligible) {
        if (r[k][k] >= largest - kTieTolerance) return k;
    }
    return std::nullopt;
}

// 掃き出した結果と、そこから係数を求めるための値
struct Solution {
    Moments moments;
    Matrix swept;
    // 投入した順の、moments と swept の添字
    std::vector<std::size_t> entered;
    double residual_df;

    std::size_t Dependent() const noexcept { return swept.size() - 1; }
    bool Exact() const noexcept { return swept.back().back() <= kExactFitResidual; }
    // 残差の割合 1 - R²。当てはまりが完全なら 0。
    double Residual() const noexcept { return Exact() ? 0 : swept.back().back(); }
};

// exact では、丸め誤差だけの分散で検定しない。
Coefficient Test(const Solution& s, double estimate, double variance, double beta) {
    if (s.Exact()) return {estimate, kMissing, kMissing, kMissing, beta};
    const double df = s.residual_df;
    const double standard_error = std::sqrt(variance);
    const double t = estimate / standard_error;
    return {estimate, standard_error, t, distribution::TwoSidedT(t, df), beta};
}

// 標準化係数。掃き出した行列の、目的変数の行の要素そのもの。
double Beta(const Solution& s, std::size_t k) { return s.swept[s.Dependent()][k]; }

double Slope(const Solution& s, std::size_t k) {
    const std::size_t y = s.Dependent();
    return Beta(s, k) * std::sqrt(s.moments.cross[y][y] / s.moments.cross[k][k]);
}

double Covariance(const Solution& s, std::size_t k, std::size_t j) {
    const std::size_t y = s.Dependent();
    return s.swept[k][j] * s.Residual() * s.moments.cross[y][y] /
           (std::sqrt(s.moments.cross[k][k]) * std::sqrt(s.moments.cross[j][j]) * s.residual_df);
}

Coefficient Intercept(const Solution& s, double cases) {
    const std::size_t y = s.Dependent();
    double estimate = s.moments.mean[y];
    double variance = s.Residual() * s.moments.cross[y][y] / (cases * s.residual_df);
    for (const std::size_t k : s.entered) {
        estimate -= Slope(s, k) * s.moments.mean[k];
        for (const std::size_t j : s.entered) {
            variance += s.moments.mean[k] * s.moments.mean[j] * Covariance(s, k, j);
        }
    }
    return Test(s, estimate, variance, kMissing);
}

void DescribeModel(const Solution& s, Fit& fit) {
    const std::size_t y = s.Dependent();
    const double entered = static_cast<double>(s.entered.size());
    fit.r_squared = 1 - s.Residual();
    fit.adjusted_r_squared =
        fit.r_squared - (1 - fit.r_squared) * entered / s.residual_df;
    fit.standard_error = std::sqrt(s.Residual() * s.moments.cross[y][y] / s.residual_df);
    fit.exact = s.Exact();
    if (s.entered.empty() || fit.exact) return;
    fit.f = (fit.r_squared / entered) / (s.Residual() / s.residual_df);
    fit.f_p = distribution::UpperF(fit.f, entered, s.residual_df);
}

// 一定でない独立変数の、引数の中の添字
std::vector<std::size_t> Varying(const Matrix& predictors, std::size_t cases) {
    std::vector<std::size_t> varying;
    for (std::size_t i = 0; i < predictors.size(); ++i) {
        if (predictors[i].size() != cases) {
            throw std::invalid_argument("変数の長さが一致しません");
        }
        if (!IsConstant(predictors[i])) varying.push_back(i);
    }
    return varying;
}

Solution Solve(std::span<const double> y, const Matrix& predictors,
               const std::vector<std::size_t>& varying) {
    std::vector<std::span<const double>> variables;
    for (const std::size_t i : varying) variables.emplace_back(predictors[i]);
    variables.push_back(y);

    Solution s{ProvisionalMeans(variables), {}, {}, 0};
    s.swept = CorrelationMatrix(s.moments.cross);
    while (const auto k = NextToEnter(s.swept, s.entered, varying.size())) {
        Sweep(s.swept, *k);
        s.entered.push_back(*k);
    }
    return s;
}

}  // namespace

Fit Regress(std::span<const double> y, const Matrix& predictors) {
    if (y.size() < 2 || IsConstant(y)) {
        throw std::invalid_argument("目的変数には、異なる値を含む 2 件以上が必要です");
    }
    const std::vector<std::size_t> varying = Varying(predictors, y.size());
    Solution s = Solve(y, predictors, varying);

    const Coefficient missing{kMissing, kMissing, kMissing, kMissing, kMissing};
    Fit fit{missing,  {},       s.entered.size(), 0,        false,
            kMissing, kMissing, kMissing,         kMissing, kMissing};
    fit.predictors.assign(predictors.size(), {Status::kConstant, missing});
    for (const std::size_t i : varying) fit.predictors[i].status = Status::kLowTolerance;
    for (const std::size_t k : s.entered) fit.predictors[varying[k]].status = Status::kEntered;

    if (y.size() <= s.entered.size() + 1) return fit;
    fit.residual_df = y.size() - s.entered.size() - 1;
    s.residual_df = static_cast<double>(fit.residual_df);

    for (const std::size_t k : s.entered) {
        fit.predictors[varying[k]].coefficient =
            Test(s, Slope(s, k), Covariance(s, k, k), Beta(s, k));
    }
    fit.intercept = Intercept(s, static_cast<double>(y.size()));
    DescribeModel(s, fit);
    return fit;
}

}  // namespace sai::regression
