#pragma once

#include <cstddef>
#include <optional>
#include <vector>

namespace sai::linalg {

// 行優先で値を持つ密行列。
class Matrix {
public:
    Matrix() = default;
    Matrix(std::size_t rows, std::size_t cols) : rows_(rows), cols_(cols), data_(rows * cols, 0.0) {}

    double& operator()(std::size_t i, std::size_t j) noexcept { return data_[i * cols_ + j]; }
    double operator()(std::size_t i, std::size_t j) const noexcept { return data_[i * cols_ + j]; }
    std::size_t Rows() const noexcept { return rows_; }
    std::size_t Cols() const noexcept { return cols_; }

private:
    std::size_t rows_ = 0;
    std::size_t cols_ = 0;
    std::vector<double> data_;
};

Matrix Transpose(const Matrix& a);

// a の列数と b の行数が違うときは std::invalid_argument。
Matrix Multiply(const Matrix& a, const Matrix& b);

struct Eigen {
    // 大きい順
    std::vector<double> values;
    // j 列が values[j] の固有ベクトル (長さ 1)。符号は定まらない。
    Matrix vectors;
};

// 対称行列の固有値分解 (巡回 Jacobi 法)。a は正方で対称な有限の値であること。
Eigen SymmetricEigen(const Matrix& a);

// 対称な正定値行列 a について a x = b を Cholesky 分解で解く。正定値でなければ nullopt。
std::optional<std::vector<double>> SolvePositiveDefinite(const Matrix& a,
                                                         const std::vector<double>& b);

// 対称な正定値行列の逆行列。固有値の最小が最大の 1e-12 倍以下のときは、特異とみなして nullopt。
std::optional<Matrix> InversePositiveDefinite(const Matrix& a);

}  // namespace sai::linalg
