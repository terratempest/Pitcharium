// Minimal self-registering test framework (no external dependencies).
#pragma once

#include <cmath>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace testing {

struct TestCase {
    const char* name;
    std::function<void()> body;
};

std::vector<TestCase>& registry();
void reportFailure(const char* file, int line, const std::string& message);

struct Registrar {
    Registrar(const char* name, std::function<void()> body) {
        registry().push_back({name, std::move(body)});
    }
};

}  // namespace testing

#define TEST_CONCAT_INNER(a, b) a##b
#define TEST_CONCAT(a, b) TEST_CONCAT_INNER(a, b)

#define TEST(name)                                                              \
    static void name();                                                         \
    static ::testing::Registrar TEST_CONCAT(registrar_, name)(#name, &name);    \
    static void name()

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) ::testing::reportFailure(__FILE__, __LINE__, #condition); \
    } while (0)

#define CHECK_NEAR(actual, expected, tolerance)                                 \
    do {                                                                        \
        const double a_ = static_cast<double>(actual);                         \
        const double e_ = static_cast<double>(expected);                       \
        if (!(std::fabs(a_ - e_) <= (tolerance))) {                             \
            std::ostringstream s_;                                              \
            s_ << #actual << " = " << a_ << ", expected " << e_ << " +/- " << (tolerance); \
            ::testing::reportFailure(__FILE__, __LINE__, s_.str());             \
        }                                                                       \
    } while (0)

#define CHECK_EQ(actual, expected)                                              \
    do {                                                                        \
        const auto a_ = (actual);                                               \
        const auto e_ = (expected);                                             \
        if (!(a_ == e_)) {                                                      \
            std::ostringstream s_;                                              \
            s_ << #actual << " = " << a_ << ", expected " << e_;                \
            ::testing::reportFailure(__FILE__, __LINE__, s_.str());             \
        }                                                                       \
    } while (0)
