#include <cstddef>
#include <cstdlib>
#include <string>

#include "check.hpp"
#include "sai/common/format.hpp"

namespace {

void MatchesProbabilityFixture() {
    auto file = sai::test::OpenFixture("fmt_p.tsv");
    std::string line;
    std::size_t count = 0;
    while (std::getline(file, line)) {
        const auto tab = line.find('\t');
        CHECK(tab != std::string::npos);
        if (tab == std::string::npos) continue;
        const std::string input = line.substr(0, tab);
        const std::string expected = line.substr(tab + 1);
        const std::string actual = sai::FormatP(std::strtod(input.c_str(), nullptr));
        if (actual != expected) {
            sai::test::Report(__FILE__, __LINE__, input + " -> " + actual + ", 期待値 " + expected);
        }
        ++count;
    }
    CHECK(count > 500);
}

}  // namespace

int main() {
    MatchesProbabilityFixture();
    auto file = sai::test::OpenFixture("fmt_num.tsv");
    std::string line;
    int count = 0;
    while (std::getline(file, line)) {
        const auto tab = line.find('\t');
        CHECK(tab != std::string::npos);
        if (tab == std::string::npos) continue;
        const std::string input = line.substr(0, tab);
        const std::string expected = line.substr(tab + 1);
        const std::string actual = sai::FormatNumber(std::strtod(input.c_str(), nullptr));
        if (actual != expected) {
            sai::test::Report(__FILE__, __LINE__, input + " -> " + actual + ", 期待値 " + expected);
        }
        ++count;
    }
    CHECK(count > 3000);
    CHECK_EQ(sai::FormatNumber(-99.996), "-100");
    CHECK_EQ(sai::FormatNumber(-99997.0), "-100000");
    CHECK_EQ(sai::FormatNumber(-9.9996), "-10");
    return sai::test::Finish();
}
