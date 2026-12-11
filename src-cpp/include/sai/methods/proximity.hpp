#pragma once

// 距離 (distance) と多次元尺度構成法 (mds) が共有する、データから近接行列を作る処理。

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "sai/common/table.hpp"
#include "sai/stats/distance.hpp"

namespace sai::proximity {

// 距離を測る対象 (変数またはケース) と、その表示名
struct Objects {
    std::vector<std::string> labels;
    std::vector<std::vector<double>> series;
};

// 名前を ", " でつなぐ。
std::string Join(const std::vector<std::string>& names);

// 未対応の名前は std::runtime_error。
distance::Measure ParseMeasure(const std::string& name);

// 無限大を含む列があれば std::runtime_error。
void RejectInfinity(const std::vector<NumericColumn>& columns);

Objects Variables(const CompleteCases& data);

// ケースの表示名は、元データの行番号 (1 始まり)。
Objects Cases(const CompleteCases& data);

// 対称な近接行列。対角は同じ対象どうしなので、類似度は 1、距離は 0。
// minkowski_p は指定されたままの値で、Minkowski を使うときだけ検証する。
// 類似度を計算できない対象があれば std::runtime_error。
std::vector<std::vector<double>> Matrix(const Objects& objects, distance::Measure measure,
                                        const nlohmann::json& minkowski_p);

}  // namespace sai::proximity
