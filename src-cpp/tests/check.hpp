#pragma once

#include <cmath>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>

#include <nlohmann/json.hpp>

namespace sai::test {

inline int failures = 0;

inline void Report(const char* file, int line, const std::string& message) {
    ++failures;
    std::fprintf(stderr, "%s:%d: %s\n", file, line, message.c_str());
}

inline bool Close(double actual, double expected, double relative) {
    return std::fabs(actual - expected) <= relative * std::fabs(expected);
}

inline std::ifstream OpenFixture(const char* name) {
    std::ifstream file(std::string(SAI_FIXTURES) + "/" + name, std::ios::binary);
    if (!file) throw std::runtime_error(std::string("fixture を開けません: ") + name);
    return file;
}

inline int Finish() {
    if (failures > 0) std::fprintf(stderr, "%d 件の失敗\n", failures);
    return failures == 0 ? 0 : 1;
}

}  // namespace sai::test

#define CHECK(condition)                                                              \
    do {                                                                              \
        if (!(condition)) sai::test::Report(__FILE__, __LINE__, "失敗: " #condition); \
    } while (false)

// 参照で受けると解放済みの一時オブジェクトの要素を比較してしまうため、コピーする。
#define CHECK_EQ(actual, expected)                                                     \
    do {                                                                               \
        const auto a_ = (actual);                                                      \
        const auto e_ = (expected);                                                    \
        if (!(a_ == e_)) {                                                             \
            sai::test::Report(__FILE__, __LINE__,                                      \
                              std::string(#actual " = ") + nlohmann::json(a_).dump() + \
                                  ", 期待値 " + nlohmann::json(e_).dump());            \
        }                                                                              \
    } while (false)

#define CHECK_CLOSE(actual, expected, relative)                                 \
    do {                                                                        \
        const double a_ = (actual);                                             \
        if (!sai::test::Close(a_, (expected), (relative))) {                    \
            sai::test::Report(__FILE__, __LINE__,                               \
                              std::string(#actual " = ") + std::to_string(a_)); \
        }                                                                       \
    } while (false)
