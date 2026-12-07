#pragma once

#include <cstddef>
#include <span>

namespace sai::descriptive {

// 分散がこの値を下回るときは、歪度と尖度を計算しない。
inline constexpr double kShapeVarianceFloor = 1e-20;

struct Moments {
    // 観測値の個数 n
    std::size_t n = 0;
    // 算術平均 x̄ = (1/n) Σ xᵢ
    double mean = 0;
    // 偏差平方和 m2 = Σ (xᵢ - x̄)²　分散は m2 / (n - 1)
    double m2 = 0;
    // 偏差の 3 乗和 m3 = Σ (xᵢ - x̄)³　歪度の分子に使う
    double m3 = 0;
    // 偏差の 4 乗和 m4 = Σ (xᵢ - x̄)⁴　尖度の分子に使う
    double m4 = 0;
};

// 暫定平均法 (Spicer, 1972) による逐次計算。入力は有限の値に限る。
// 逐次の丸め誤差が残るため、正確な平均が表示の丸めの境界にあると最後の桁を誤ることがあり、
// 左右対称なデータの m3 が 0 にならず 1e-16 程度の値になることがある。
Moments ProvisionalMoments(std::span<const double> values);

// 計算できない統計量は NaN。
struct Descriptives {
    std::size_t n;
    double mean;
    double variance;
    double sd;
    double min;
    double max;
    double median;
    double skewness;
    double kurtosis;
};

// values は欠測 (NaN) を除いた観測値。無限大を含むときは、平均・最小値・中央値・
// 最大値を IEEE 754 の演算に従って求め、ばらつきと分布の形は NaN にする。
Descriptives Describe(std::span<const double> values);

}  // namespace sai::descriptive
