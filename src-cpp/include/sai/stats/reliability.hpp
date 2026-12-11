#pragma once

#include <cstddef>
#include <vector>

#include "sai/stats/matrix.hpp"

namespace sai::reliability {

// 項目の共分散行列 (分母は観測数 - 1)。items は項目ごとの値で、長さはすべて同じで 2 以上の
// 有限の値であること。そうでなければ std::invalid_argument。
linalg::Matrix Covariance(const std::vector<std::vector<double>>& items);

// item の行と列を除いた共分散行列。item が範囲外なら std::invalid_argument。
linalg::Matrix Without(const linalg::Matrix& v, std::size_t item);

// Cronbach の α。v は項目の共分散行列。
// 項目が 2 つ未満、または合計得点の分散が 0 のときは NaN。
double Alpha(const linalg::Matrix& v);

// McDonald の ω。負荷量を共分散から直接求める (Hancock & An, 2020)。
// 項目が 3 つ未満、合計得点の分散が 0、負荷量の根号の中が負か分母が 0 のときは NaN。
// 負の共分散があると負荷量の符号が失われ、1 を超える値になることがある。
double Omega(const linalg::Matrix& v);

}  // namespace sai::reliability
