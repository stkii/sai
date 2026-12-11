#include "sai/methods/proximity.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace sai::proximity {
namespace {

using nlohmann::json;
using distance::Measure;

constexpr std::pair<const char*, Measure> kMeasures[] = {
    {"euclid", Measure::kEuclid},         {"seuclid", Measure::kSquaredEuclid},
    {"chebychev", Measure::kChebychev},   {"block", Measure::kBlock},
    {"minkowski", Measure::kMinkowski},   {"correlation", Measure::kCorrelation},
    {"cosine", Measure::kCosine},
};

double MinkowskiOrder(const json& value) {
    if (value.is_null()) return distance::kDefaultMinkowskiOrder;
    const double order = value.is_number() ? value.get<double>() : 0;
    if (!std::isfinite(order) || order <= 0) {
        throw std::runtime_error("Minkowski の次数 p は正の数で指定してください");
    }
    return order;
}

}  // namespace

std::string Join(const std::vector<std::string>& names) {
    std::string joined;
    for (const auto& name : names) {
        if (!joined.empty()) joined += ", ";
        joined += name;
    }
    return joined;
}

Measure ParseMeasure(const std::string& name) {
    for (const auto& [key, measure] : kMeasures) {
        if (name == key) return measure;
    }
    throw std::runtime_error("未対応の測度: " + name);
}

// 無限大があると、差が定義できない組や標準化できない系列ができるため、計算しない。
void RejectInfinity(const std::vector<NumericColumn>& columns) {
    std::vector<std::string> names;
    for (const auto& column : columns) {
        const bool infinite = std::any_of(column.values.begin(), column.values.end(),
                                          [](double value) { return std::isinf(value); });
        if (infinite) names.push_back(column.name);
    }
    if (!names.empty()) {
        throw std::runtime_error("無限大を含むため距離を計算できません: " + Join(names));
    }
}

Objects Variables(const CompleteCases& data) {
    Objects variables;
    for (const auto& column : data.columns) {
        variables.labels.push_back(column.name);
        variables.series.push_back(column.values);
    }
    return variables;
}

Objects Cases(const CompleteCases& data) {
    Objects cases;
    for (std::size_t i = 0; i < data.rows.size(); ++i) {
        cases.labels.push_back(std::to_string(data.rows[i] + 1));
        auto& series = cases.series.emplace_back();
        for (const auto& column : data.columns) series.push_back(column.values[i]);
    }
    return cases;
}

std::vector<std::vector<double>> Matrix(const Objects& objects, Measure measure,
                                        const json& minkowski_p) {
    const bool similarity = distance::IsSimilarity(measure);
    const double order = measure == Measure::kMinkowski ? MinkowskiOrder(minkowski_p)
                                                        : distance::kDefaultMinkowskiOrder;
    const std::size_t size = objects.series.size();
    std::vector<std::vector<double>> matrix(size,
                                            std::vector<double>(size, similarity ? 1 : 0));
    for (std::size_t i = 0; i < size; ++i) {
        for (std::size_t j = i + 1; j < size; ++j) {
            const double value =
                distance::Proximity(objects.series[i], objects.series[j], measure, order);
            if (similarity && std::isnan(value)) {
                throw std::runtime_error(
                    measure == Measure::kCosine
                        ? "コサインを計算できない対象があります (値がすべて0の系列)"
                        : "相関を計算できない対象があります (値がすべて同一の系列)");
            }
            matrix[i][j] = value;
            matrix[j][i] = value;
        }
    }
    return matrix;
}

}  // namespace sai::proximity
