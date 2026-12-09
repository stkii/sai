#pragma once

#include <cstddef>
#include <limits>
#include <vector>

namespace sai::anova {

constexpr double kMissing = std::numeric_limits<double>::quiet_NaN();

struct WithinEffect {
    // 効果を作る被験者内要因の添字 (昇順)
    std::vector<std::size_t> factors;
    // 効果の自由度 d。各要因の (水準数 - 1) の積
    std::size_t df = 0;
    double sum_of_squares = 0;
    // 誤差項 (効果 × 被験者) の自由度 d (被験者数 - 1) と平方和
    std::size_t error_df = 0;
    double error_sum_of_squares = 0;

    // 球面性の検定。計算できない値は NaN。
    // 検定は d >= 2 のときだけ定義され、d = 1 では W = 1、カイ 2 乗 = 0、自由度 0 で p は NaN。
    double mauchly_w = kMissing;
    double chi_square = kMissing;
    std::size_t chi_square_df = 0;
    double mauchly_p = kMissing;

    // 自由度の補正係数
    double epsilon_greenhouse_geisser = kMissing;
    double epsilon_huynh_feldt = kMissing;
    double epsilon_lower_bound = kMissing;
};

struct WithinFit {
    // 被験者間の誤差項 (被験者の平方和) の自由度と平方和
    std::size_t subject_df = 0;
    double subject_sum_of_squares = 0;
    // 主効果、2 次の交互作用、… の順
    std::vector<WithinEffect> effects;
};

// 被験者ごとの測定値の行列 (被験者 × 条件) から、被験者内要因だけの反復測定の分散分析を行う。
// 条件の並びは、最初の要因が最も遅く変わる順。つまり levels = {2, 3} なら列は
// (a1,b1) (a1,b2) (a1,b3) (a2,b1) (a2,b2) (a2,b3)。
// 被験者が 2 人未満、水準が 2 未満の要因があるとき、列の数が水準の積と合わないときは
// std::runtime_error。
WithinFit FitWithin(const std::vector<std::vector<double>>& scores,
                    const std::vector<std::size_t>& levels);

}  // namespace sai::anova
