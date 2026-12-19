// Test runner. Usage: nectar_tests [name-substring]

#include "test.h"

#include <cstring>

namespace nectar::test {
namespace {

struct Entry {
    const char* name;
    TestFn fn;
};

constexpr int kMaxTests = 4096;
Entry g_tests[kMaxTests];
int g_test_count = 0;
int g_failures_in_test = 0;

} // namespace

Registration::Registration(const char* name, TestFn fn) {
    if (g_test_count < kMaxTests) g_tests[g_test_count++] = {name, fn};
}

void fail(const char* file, int line, const char* message) {
    ++g_failures_in_test;
    std::printf("    %s:%d: %s\n", file, line, message);
}

int run_all(const char* filter) {
    int ran = 0, failed = 0;
    for (int i = 0; i < g_test_count; ++i) {
        const Entry& t = g_tests[i];
        if (filter && !std::strstr(t.name, filter)) continue;
        g_failures_in_test = 0;
        t.fn();
        ++ran;
        if (g_failures_in_test) {
            ++failed;
            std::printf("FAIL %s\n", t.name);
        } else {
            std::printf("ok   %s\n", t.name);
        }
    }
    std::printf("%d tests, %d failed\n", ran, failed);
    if (ran == 0) {
        std::printf("no tests matched\n");
        return 1;
    }
    return failed ? 1 : 0;
}

} // namespace nectar::test

int main(int argc, char** argv) {
    return nectar::test::run_all(argc > 1 ? argv[1] : nullptr);
}
