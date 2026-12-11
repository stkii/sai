#include "sai/stats/mds.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>

namespace sai::mds {
namespace {

using linalg::Matrix;
// 対象の組ごとの値。組は (1,0), (2,0), (2,1), (3,0), ... の順に並べる。
using Pairs = std::vector<double>;

// 距離のばらつきが、距離の平方和のこの割合以下なら、すべて等しいとみなす。
constexpr double kEqualDistanceRatio = 1e-12;

template <class Visit>
void ForEachPair(std::size_t objects, Visit&& visit) {
    std::size_t k = 0;
    for (std::size_t i = 1; i < objects; ++i) {
        for (std::size_t j = 0; j < i; ++j) visit(k++, i, j);
    }
}

double Dot(std::span<const double> a, std::span<const double> b) noexcept {
    return std::inner_product(a.begin(), a.end(), b.begin(), 0.0);
}

// 平方和が組の数に等しくなるように拡大縮小する。
void Normalize(Pairs& values) {
    const double squares = Dot(values, values);
    if (!(squares > 0)) throw std::invalid_argument("非類似度がすべて 0 です");
    const double scale = std::sqrt(static_cast<double>(values.size()) / squares);
    for (double& value : values) value *= scale;
}

// 値の小さい順の添字。同じ値は secondary の小さい順。
std::vector<std::size_t> Order(std::span<const double> values,
                               std::span<const double> secondary) {
    std::vector<std::size_t> order(values.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        if (values[a] != values[b]) return values[a] < values[b];
        return secondary[a] < secondary[b];
    });
    return order;
}

// 昇順の順位。同じ値には順位の平均を与える。
Pairs Ranks(const Pairs& values) {
    const auto order = Order(values, values);
    Pairs ranks(values.size());
    for (std::size_t first = 0; first < order.size();) {
        std::size_t last = first + 1;
        while (last < order.size() && values[order[last]] == values[order[first]]) ++last;
        // first + 1 位から last 位までの平均
        const double rank = static_cast<double>(first + 1 + last) / 2;
        for (std::size_t k = first; k < last; ++k) ranks[order[k]] = rank;
        first = last;
    }
    return ranks;
}

// 並び順で隣り合う組をまとめたもの
struct Block {
    double sum;
    std::size_t size;
    double Mean() const noexcept { return sum / static_cast<double>(size); }
};

// 平均が前のブロックより小さくならないように、隣り合うブロックを併合する。
std::vector<Block> PoolViolators(const std::vector<Block>& blocks) {
    std::vector<Block> pooled;
    for (const Block& block : blocks) {
        pooled.push_back(block);
        while (pooled.size() > 1 && pooled[pooled.size() - 2].Mean() > pooled.back().Mean()) {
            const Block last = pooled.back();
            pooled.pop_back();
            pooled.back().sum += last.sum;
            pooled.back().size += last.size;
        }
    }
    return pooled;
}

Pairs Distances(const Matrix& x) {
    Pairs distances(x.Rows() * (x.Rows() - 1) / 2);
    ForEachPair(x.Rows(), [&](std::size_t k, std::size_t i, std::size_t j) {
        double squares = 0;
        for (std::size_t a = 0; a < x.Cols(); ++a) {
            const double difference = x(i, a) - x(j, a);
            squares += difference * difference;
        }
        distances[k] = std::sqrt(squares);
    });
    return distances;
}

// 距離が変換後の非類似度に最も近くなる倍率を布置に掛け、掛けた後の距離を返す。
Pairs Dilate(Matrix& x, const Pairs& transformed) {
    Pairs distances = Distances(x);
    const double scale = Dot(transformed, distances) / Dot(distances, distances);
    for (std::size_t i = 0; i < x.Rows(); ++i) {
        for (std::size_t a = 0; a < x.Cols(); ++a) x(i, a) *= scale;
    }
    for (double& distance : distances) distance *= scale;
    return distances;
}

// Simplex 法の初期布置。全対象が等距離の布置に Guttman 変換を 1 回かけ、指定の次元へ縮約する。
// 変換後の行列は非類似度を重みとするグラフの Laplacian に比例するので、固有値の大きい順に
// 固有ベクトルを取る。全体の定数倍は、後の Dilate で決まるため掛けない。
Matrix SimplexStart(const Pairs& transformed, std::size_t objects, std::size_t dimensions) {
    Matrix laplacian(objects, objects);
    ForEachPair(objects, [&](std::size_t k, std::size_t i, std::size_t j) {
        laplacian(i, j) = -transformed[k];
        laplacian(j, i) = -transformed[k];
        laplacian(i, i) += transformed[k];
        laplacian(j, j) += transformed[k];
    });
    const linalg::Eigen eigen = linalg::SymmetricEigen(laplacian);
    Matrix x(objects, dimensions);
    for (std::size_t i = 0; i < objects; ++i) {
        for (std::size_t a = 0; a < dimensions; ++a) x(i, a) = eigen.vectors(i, a) * eigen.values[a];
    }
    return x;
}

// Guttman 変換 (1/n) B(X) X。距離が 0 の組は寄与しない。
Matrix GuttmanTransform(const Matrix& x, const Pairs& transformed, const Pairs& distances) {
    Matrix updated(x.Rows(), x.Cols());
    const double n = static_cast<double>(x.Rows());
    ForEachPair(x.Rows(), [&](std::size_t k, std::size_t i, std::size_t j) {
        if (distances[k] <= 0) return;
        const double ratio = transformed[k] / distances[k] / n;
        for (std::size_t a = 0; a < x.Cols(); ++a) {
            const double step = ratio * (x(i, a) - x(j, a));
            updated(i, a) += step;
            updated(j, a) -= step;
        }
    });
    return updated;
}

// 緩和更新。Guttman 変換の結果を、現在の布置の反対側へ同じだけ行き過ぎさせる。
Matrix RelaxedUpdate(const Matrix& x, const Pairs& transformed, const Pairs& distances) {
    Matrix updated = GuttmanTransform(x, transformed, distances);
    for (std::size_t i = 0; i < x.Rows(); ++i) {
        for (std::size_t a = 0; a < x.Cols(); ++a) updated(i, a) = 2 * updated(i, a) - x(i, a);
    }
    return updated;
}

Pairs Transform(const Pairs& proximities, const Pairs& distances, Transformation transformation,
                Ties ties) {
    if (transformation == Transformation::kRatio) return proximities;
    Pairs transformed = transformation == Transformation::kInterval
                            ? IntervalRegression(proximities, distances)
                            : MonotoneRegression(proximities, distances, ties);
    Normalize(transformed);
    return transformed;
}

// 各次元で絶対値が最大の座標が正になるように、次元の向きを揃える。
void FixSigns(Matrix& x) noexcept {
    for (std::size_t a = 0; a < x.Cols(); ++a) {
        std::size_t largest = 0;
        for (std::size_t i = 1; i < x.Rows(); ++i) {
            if (std::fabs(x(i, a)) > std::fabs(x(largest, a))) largest = i;
        }
        if (x(largest, a) >= 0) continue;
        for (std::size_t i = 0; i < x.Rows(); ++i) x(i, a) = -x(i, a);
    }
}

Matrix PrincipalAxes(const Matrix& x) {
    const Matrix cross = linalg::Multiply(linalg::Transpose(x), x);
    Matrix rotated = linalg::Multiply(x, linalg::SymmetricEigen(cross).vectors);
    FixSigns(rotated);
    return rotated;
}

// 下三角を組の順に取り出す。
Pairs Proximities(const Matrix& dissimilarities, std::size_t dimensions) {
    const std::size_t n = dissimilarities.Rows();
    if (n != dissimilarities.Cols() || dimensions < 1 || dimensions >= n) {
        throw std::invalid_argument("行列の形または次元数が不正です");
    }
    Pairs proximities(n * (n - 1) / 2);
    ForEachPair(n, [&](std::size_t k, std::size_t i, std::size_t j) {
        const double value = dissimilarities(i, j);
        if (!std::isfinite(value) || value < 0) {
            throw std::invalid_argument("非類似度は有限の 0 以上の値にしてください");
        }
        proximities[k] = value;
    });
    if (*std::max_element(proximities.begin(), proximities.end()) <= 0) {
        throw std::invalid_argument("非類似度がすべて 0 です");
    }
    return proximities;
}

}  // namespace

Fit Measures(std::span<const double> transformed, std::span<const double> distances) {
    const double target = Dot(transformed, transformed);
    const double fitted = Dot(distances, distances);
    const double cross = Dot(transformed, distances);
    const double stress = std::max(0.0, 1 - cross * cross / (target * fitted));

    const double mean = std::accumulate(distances.begin(), distances.end(), 0.0) /
                        static_cast<double>(distances.size());
    double spread = 0;
    double target4 = 0;
    double fitted4 = 0;
    double cross4 = 0;
    for (std::size_t k = 0; k < distances.size(); ++k) {
        const double t = transformed[k] * transformed[k];
        const double d = distances[k] * distances[k];
        spread += (distances[k] - mean) * (distances[k] - mean);
        target4 += t * t;
        fitted4 += d * d;
        cross4 += t * d;
    }
    const double stress2 = spread > kEqualDistanceRatio * fitted
                               ? std::sqrt(stress * fitted / spread)
                               : std::numeric_limits<double>::quiet_NaN();
    const double s_stress = std::max(0.0, 1 - cross4 * cross4 / (target4 * fitted4));
    return {stress, std::sqrt(stress), stress2, s_stress, 1 - stress, std::sqrt(1 - stress)};
}

std::vector<double> MonotoneRegression(std::span<const double> proximities,
                                       std::span<const double> distances, Ties ties) {
    // 同順位をほどくときは、同順位の中を距離の順に並べて 1 組ずつ扱う。
    // 保つときは、同順位の組を最初から 1 つのブロックにする。
    const auto order = Order(proximities, distances);
    std::vector<Block> blocks;
    for (std::size_t k = 0; k < order.size(); ++k) {
        const bool tied = ties == Ties::kKeep && k > 0 &&
                          proximities[order[k]] == proximities[order[k - 1]];
        if (!tied) blocks.push_back({0, 0});
        blocks.back().sum += distances[order[k]];
        ++blocks.back().size;
    }
    std::vector<double> fitted(order.size());
    std::size_t k = 0;
    for (const Block& block : PoolViolators(blocks)) {
        for (std::size_t i = 0; i < block.size; ++i) fitted[order[k++]] = block.Mean();
    }
    return fitted;
}

std::vector<double> IntervalRegression(std::span<const double> proximities,
                                       std::span<const double> distances) {
    const double n = static_cast<double>(proximities.size());
    const double mean_x = std::accumulate(proximities.begin(), proximities.end(), 0.0) / n;
    const double mean_y = std::accumulate(distances.begin(), distances.end(), 0.0) / n;
    double sxx = 0;
    double sxy = 0;
    for (std::size_t k = 0; k < proximities.size(); ++k) {
        sxx += (proximities[k] - mean_x) * (proximities[k] - mean_x);
        sxy += (proximities[k] - mean_x) * (distances[k] - mean_y);
    }
    double slope = sxx > 0 ? std::max(0.0, sxy / sxx) : 0;
    double intercept = mean_y - slope * mean_x;
    if (intercept < 0) {
        intercept = 0;
        slope = Dot(proximities, distances) / Dot(proximities, proximities);
    }
    std::vector<double> fitted(proximities.size());
    for (std::size_t k = 0; k < fitted.size(); ++k) {
        fitted[k] = intercept + slope * proximities[k];
    }
    return fitted;
}

Solution Scale(const Matrix& dissimilarities, std::size_t dimensions,
               Transformation transformation, Ties ties, const Criteria& criteria) {
    Pairs proximities = Proximities(dissimilarities, dimensions);
    if (transformation == Transformation::kOrdinal) proximities = Ranks(proximities);
    Normalize(proximities);

    Pairs transformed = proximities;
    Matrix x = SimplexStart(transformed, dissimilarities.Rows(), dimensions);
    Pairs distances = Dilate(x, transformed);
    Fit fit = Measures(transformed, distances);

    std::size_t iterations = 0;
    bool converged = false;
    while (!converged && iterations < criteria.max_iterations) {
        x = RelaxedUpdate(x, transformed, distances);
        transformed = Transform(proximities, Distances(x), transformation, ties);
        distances = Dilate(x, transformed);
        const Fit next = Measures(transformed, distances);
        ++iterations;
        converged = next.normalized_raw_stress <= criteria.min_stress ||
                    fit.normalized_raw_stress - next.normalized_raw_stress <= criteria.min_decrease;
        fit = next;
    }
    return {PrincipalAxes(x), fit, iterations, converged};
}

}  // namespace sai::mds
