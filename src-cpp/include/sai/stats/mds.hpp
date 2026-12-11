#pragma once

#include <cstddef>
#include <span>
#include <vector>

#include "sai/stats/matrix.hpp"

// 多次元尺度構成法。正規化された生ストレスを majorization (SMACOF) で最小化する。
// 式は docs/methods/MDS.md。
namespace sai::mds {

// 非類似度の変換
enum class Transformation { kRatio, kInterval, kOrdinal };

// 順序変換の同順位の扱い。kKeep は同じ値のまま、kUntie は違う値になることを許す。
enum class Ties { kKeep, kUntie };

inline constexpr double kDefaultMinStress = 1e-4;
inline constexpr double kDefaultMinDecrease = 1e-4;
inline constexpr std::size_t kDefaultMaxIterations = 100;

// 反復を打ち切る条件。stress は正規化された生ストレス。
struct Criteria {
    // この値以下になれば打ち切る
    double min_stress = kDefaultMinStress;
    // 1 回の反復で減った量がこの値以下なら打ち切る
    double min_decrease = kDefaultMinDecrease;
    std::size_t max_iterations = kDefaultMaxIterations;
};

struct Fit {
    double normalized_raw_stress;
    double stress1;
    // 距離がすべて等しいときは定義できず NaN
    double stress2;
    double s_stress;
    // 分散説明率
    double daf;
    // Tucker の一致係数
    double tucker;
};

// 適合度。transformed は変換後の非類似度、distances は布置上の距離で、同じ組の順に並べる。
// どの指標も、両者それぞれの拡大縮小には依らない。
Fit Measures(std::span<const double> transformed, std::span<const double> distances);

// 単調回帰。proximities の順序を保つ (小さくならない) 値のうち、distances に最も近いもの。
std::vector<double> MonotoneRegression(std::span<const double> proximities,
                                       std::span<const double> distances, Ties ties);

// distances を a + b * proximities で近似した値。a と b は 0 以上に制限した最小二乗解。
std::vector<double> IntervalRegression(std::span<const double> proximities,
                                       std::span<const double> distances);

struct Solution {
    // 対象 × 次元。主軸に回転し、各次元は絶対値が最大の座標を正にする。
    linalg::Matrix configuration;
    Fit fit;
    std::size_t iterations;
    // 反復の上限に達する前に打ち切り条件を満たした
    bool converged;
};

// dissimilarities は正方行列で、下三角だけを読む。値は有限で 0 以上、少なくとも 1 つは正。
// dimensions は 1 以上で対象の数より小さいこと。満たさないときは std::invalid_argument。
// ties は順序変換でだけ使う。
Solution Scale(const linalg::Matrix& dissimilarities, std::size_t dimensions,
               Transformation transformation, Ties ties, const Criteria& criteria = {});

}  // namespace sai::mds
