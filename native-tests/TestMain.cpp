#include <chrono>
#include <cstdio>
#include <cstring>

#include "TestFramework.h"

namespace testing {

namespace {
int gFailures = 0;
}

std::vector<TestCase>& registry() {
    static std::vector<TestCase> tests;
    return tests;
}

void reportFailure(const char* file, int line, const std::string& message) {
    ++gFailures;
    std::printf("    FAIL %s:%d: %s\n", file, line, message.c_str());
}

}  // namespace testing

int main(int argc, char** argv) {
    const char* filter = argc > 1 ? argv[1] : nullptr;
    int run = 0;
    int failedTests = 0;
    for (const auto& test : testing::registry()) {
        if (filter && !std::strstr(test.name, filter)) continue;
        const int before = testing::gFailures;
        const auto start = std::chrono::steady_clock::now();
        std::printf("[ RUN  ] %s\n", test.name);
        test.body();
        const double ms = std::chrono::duration<double, std::milli>(
                              std::chrono::steady_clock::now() - start)
                              .count();
        const bool ok = testing::gFailures == before;
        std::printf("[ %s ] %s (%.1f ms)\n", ok ? " OK " : "FAIL", test.name, ms);
        ++run;
        if (!ok) ++failedTests;
    }
    std::printf("\n%d tests, %d failed\n", run, failedTests);
    return failedTests == 0 ? 0 : 1;
}
