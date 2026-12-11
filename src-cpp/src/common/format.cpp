#include "sai/common/format.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace sai {
namespace {

constexpr int kDigits = 4;
constexpr double kScientificBelow = 1e-4;
// 先頭の桁がこの値以上なら、有効4桁への丸めで次の位へ繰り上がる。
constexpr double kCarryThreshold = 9.9995;

constexpr double kStar1 = 0.05;
constexpr double kStar2 = 0.01;
constexpr double kStar3 = 0.001;
constexpr std::int32_t kPDecimals = 3;
constexpr std::int32_t kPMaxDecimals = 6;

std::string Print(const char* format, double value) {
    const int length = std::snprintf(nullptr, 0, format, value);
    std::string text(static_cast<std::size_t>(length) + 1, '\0');
    std::snprintf(text.data(), text.size(), format, value);
    text.resize(static_cast<std::size_t>(length));
    return text;
}

std::string PrintFixed(double value, std::int32_t decimals) {
    const auto length = std::snprintf(nullptr, 0, "%.*f", decimals, value);
    std::string text(static_cast<std::size_t>(length) + 1, '\0');
    std::snprintf(text.data(), text.size(), "%.*f", decimals, value);
    text.pop_back();
    return text;
}

// p は有意水準を下回るのに、表示した値は下回らない。
bool HidesSignificance(double p, const std::string& text) {
    const double shown = std::strtod(text.c_str(), nullptr);
    return (p < kStar1 && shown >= kStar1) || (p < kStar2 && shown >= kStar2);
}

}  // namespace

std::string FormatP(double p) {
    if (std::isnan(p)) return "NA";
    if (p < kStar3) return "< 0.001";
    std::int32_t decimals = kPDecimals;
    std::string text = PrintFixed(p, decimals);
    while (decimals < kPMaxDecimals && HidesSignificance(p, text)) {
        text = PrintFixed(p, ++decimals);
    }
    return text;
}

const char* Stars(double p) noexcept {
    // NaN はどの比較も偽になり、印を付けない。
    if (p < kStar3) return "***";
    if (p < kStar2) return "**";
    if (p < kStar1) return "*";
    return "";
}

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
