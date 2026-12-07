#include "sai/common/format.hpp"

#include <cmath>
#include <cstddef>
#include <cstdio>

namespace sai {
namespace {

constexpr int kDigits = 4;
constexpr double kScientificBelow = 1e-4;
// 先頭の桁がこの値以上なら、有効4桁への丸めで次の位へ繰り上がる。
constexpr double kCarryThreshold = 9.9995;

std::string Print(const char* format, double value) {
    const int length = std::snprintf(nullptr, 0, format, value);
    std::string text(static_cast<std::size_t>(length) + 1, '\0');
    std::snprintf(text.data(), text.size(), format, value);
    text.resize(static_cast<std::size_t>(length));
    return text;
}

}  // namespace

std::string FormatNumber(double value) {
    if (std::isnan(value)) return "NA";
    if (std::isinf(value)) return value > 0 ? "Inf" : "-Inf";
    if (value == 0) return "0";

    const double magnitude = std::fabs(value);
    if (magnitude < kScientificBelow) return Print("%.4g", value);

    int exponent = static_cast<int>(std::floor(std::log10(magnitude) + 1e-12));
    if (exponent > 0 && magnitude / std::pow(10.0, exponent) + 1e-12 >= kCarryThreshold) {
        ++exponent;
        value = std::copysign(std::pow(10.0, exponent), value);
    }
    return Print(exponent >= kDigits ? "%.0f" : "%.4g", value);
}

}  // namespace sai
