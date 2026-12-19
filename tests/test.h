#pragma once
// Minimal test framework: TEST(name) registers a function, CHECK/CHECK_EQ
// record failures without stopping the test. No exceptions, no dependencies.

#include <cstdio>

namespace nectar::test {

using TestFn = void (*)();

struct Registration {
    Registration(const char* name, TestFn fn);
};

// Records a failure for the current test.
void fail(const char* file, int line, const char* message);

int run_all(const char* filter);

} // namespace nectar::test

#define NECTAR_TEST_CAT2(a, b) a##b
#define NECTAR_TEST_CAT(a, b) NECTAR_TEST_CAT2(a, b)

#define TEST(name)                                                              \
    static void NECTAR_TEST_CAT(test_fn_, name)();                              \
    static ::nectar::test::Registration NECTAR_TEST_CAT(test_reg_, name)(       \
        #name, &NECTAR_TEST_CAT(test_fn_, name));                               \
    static void NECTAR_TEST_CAT(test_fn_, name)()

#define CHECK(cond)                                                             \
    do {                                                                        \
        if (!(cond)) ::nectar::test::fail(__FILE__, __LINE__, "CHECK(" #cond ")"); \
    } while (0)

#define CHECK_EQ(a, b)                                                          \
    do {                                                                        \
        if (!((a) == (b)))                                                      \
            ::nectar::test::fail(__FILE__, __LINE__, "CHECK_EQ(" #a ", " #b ")"); \
    } while (0)
