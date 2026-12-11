#pragma once

#include <cstddef>
#include <vector>

namespace sai::anova {

struct Factor {
    // 観測ごとの水準の番号 (0 始まり)
    std::vector<std::size_t> codes;
    std::size_t levels = 0;
};

struct BetweenEffect {
    // 効果を作る因子の添字。主効果は 1 つ、交互作用は 2 つ以上 (昇順)
    std::vector<std::size_t> factors;
    // 検定できる範囲の自由度。空のセルがあると、デザインから期待される値より小さくなる
    std::size_t df = 0;
    double sum_of_squares = 0;
};

struct BetweenFit {
    // 主効果、2 次の交互作用、… の順。次数が同じものは因子の順
    std::vector<BetweenEffect> effects;
    std::size_t error_df = 0;
    double error_sum_of_squares = 0;
    // 全因子の水準の組み合わせのうち、観測が 1 つもないセルの数
    std::size_t empty_cells = 0;
};

// 因子の添字の部分集合を、主効果、2 次の交互作用、… の順に並べる。次数が同じものは辞書順。
std::vector<std::vector<std::size_t>> EffectTerms(std::size_t factor_count);

// 全因子の完全な交互作用モデルを当てはめ、各効果の Type III 平方和を求める。
// factors と y の観測数は揃っていること。パラメータの数が上限を超えるときは std::runtime_error。
BetweenFit FitBetween(const std::vector<Factor>& factors, const std::vector<double>& y);

}  // namespace sai::anova
