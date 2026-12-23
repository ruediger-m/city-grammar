#include <gtest/gtest.h>

// cmake/CompilerSettings.cmake keeps floating-point maths the same on every system (ADR 0001).

TEST(FloatingPoint, AMultiplicationAndAnAdditionRoundTwice) {
    // The exact product is 1 - 2^-54, which rounds to 1. A compiler that merges the two steps keeps
    // the exact product and gives -2^-54. Volatile, so the compiler can't work it out itself.
    const volatile double a = 1.0 + 0x1p-27;
    const volatile double b = 1.0 - 0x1p-27;
    const volatile double c = -1.0;
    const double x = a;
    const double y = b;
    const double z = c;
    EXPECT_EQ(x * y + z, 0.0);
}

TEST(FloatingPoint, AdditionsKeepTheirOrder) {
    // Fast maths may add the small numbers first.
    const volatile double big = 0x1p53;
    const volatile double one = 1.0;
    const double x = big;
    const double y = one;
    EXPECT_EQ((x + y) + y, 0x1p53);
}
