#include "Geometry/Int128.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>

using CityGrammar::Detail::Divide;
using CityGrammar::Detail::Division;
using CityGrammar::Detail::Int128;
using CityGrammar::Detail::Multiply;
using CityGrammar::Detail::RoundedQuotient;
using CityGrammar::Detail::ToDouble;

namespace {

constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
constexpr std::uint64_t kAllOnes = std::numeric_limits<std::uint64_t>::max();
constexpr std::int64_t k2To53 = std::int64_t{1} << 53;
constexpr std::int64_t k2To62 = std::int64_t{1} << 62;

// floor((2n + d) / 2d) in 64 bits, for small values: the nearest integer, halfway up.
std::int64_t NearestHalfUp(std::int64_t numerator, std::int64_t denominator) {
    const std::int64_t top = 2 * numerator + denominator;
    const std::int64_t bottom = 2 * denominator;
    const std::int64_t quotient = top / bottom;
    return (top % bottom != 0 && top < 0) ? quotient - 1 : quotient;
}

} // namespace

TEST(Int128, ToDoubleIsExactUpTo2To53InMagnitude) {
    for (const std::int64_t value : {std::int64_t{0}, std::int64_t{1}, std::int64_t{5},
                                     std::int64_t{2049}, k2To53 - 1, k2To53}) {
        EXPECT_EQ(ToDouble(Int128(value)), static_cast<double>(value));
        EXPECT_EQ(ToDouble(Int128(-value)), static_cast<double>(-value)) << value;
    }
}

TEST(Int128, ToDoubleRoundsLargerValuesToNearest) {
    // 2^53 + 1 lies halfway between two doubles, and the even one is taken.
    EXPECT_EQ(ToDouble(Int128(k2To53 + 1)), 0x1p53);
    EXPECT_EQ(ToDouble(Int128(-k2To53 - 1)), -0x1p53);
    EXPECT_EQ(ToDouble(Int128(k2To53 + 3)), 0x1p53 + 4.0);
    EXPECT_EQ(ToDouble(Int128(-k2To53 - 3)), -0x1p53 - 4.0);
    EXPECT_EQ(ToDouble(Int128(kMin)), -0x1p63);
    // Across the two words, up to the lowest value there is.
    EXPECT_EQ(ToDouble(Int128::FromWords(0, kAllOnes)), 0x1p64);
    EXPECT_EQ(ToDouble(-Int128::FromWords(0, kAllOnes)), -0x1p64);
    EXPECT_EQ(ToDouble(Int128::FromWords(3, 1U << 20U)), 0x3p64 + 0x1p20);
    EXPECT_EQ(ToDouble(-Int128::FromWords(3, 1U << 20U)), -0x3p64 - 0x1p20);
    EXPECT_EQ(ToDouble(Int128::FromWords(kMin, 0)), -0x1p127);
}

TEST(Int128, MultipliesAtTheLimitsOf64Bits) {
    // (-2^63)^2 = 2^126.
    EXPECT_EQ(Multiply(kMin, kMin), Int128::FromWords(k2To62, 0));
    // (2^63 - 1)^2 = 2^126 - 2^64 + 1.
    EXPECT_EQ(Multiply(kMax, kMax), Int128::FromWords(k2To62 - 1, 1));
    // -2^63 * (2^63 - 1) = -(2^126 - 2^63).
    EXPECT_EQ(-Multiply(kMin, kMax), Int128::FromWords(k2To62 - 1, std::uint64_t{1} << 63));
    EXPECT_EQ(Multiply(-1, kMin), Int128::FromWords(0, std::uint64_t{1} << 63));
    EXPECT_EQ(Multiply(3, -5), Int128(-15));
    EXPECT_EQ(Multiply(kMin, 0), Int128(0));
    EXPECT_EQ(Multiply(kMin, kMin).Sign(), 1);
    EXPECT_EQ(Multiply(kMin, kMax).Sign(), -1);
}

TEST(Int128, ComparesProductsThatDifferByOne) {
    // (2^62 + 1)(2^62 - 1) = 2^124 - 1, one below 2^62 * 2^62.
    const Int128 below = Multiply(k2To62 + 1, k2To62 - 1);
    const Int128 square = Multiply(k2To62, k2To62);
    EXPECT_LT(below, square);
    EXPECT_EQ(below + Int128(1), square);
    EXPECT_GT(-below, -square);
    EXPECT_EQ(Multiply(kMax, kMin) - Multiply(kMin, kMax), Int128(0));
    // Two products that differ only in their low word, and two only in their high word.
    EXPECT_LT(Multiply(kMax, 2), Multiply(kMax, 2) + Int128(1));
    EXPECT_LT(Multiply(-k2To62, k2To62), Multiply(-k2To62 + 1, k2To62));
    EXPECT_LT(Multiply(kMin, kMin) - Int128(1), Multiply(kMin, kMin));
}

TEST(Int128, AddsAndNegatesAcrossTheWords) {
    EXPECT_EQ(Int128::FromWords(0, kAllOnes) + Int128(1), Int128::FromWords(1, 0));
    EXPECT_EQ(Int128::FromWords(1, 0) - Int128(1), Int128::FromWords(0, kAllOnes));
    EXPECT_EQ(Int128(0) - Int128(1), Int128(-1));
    EXPECT_EQ(Int128(-1), Int128::FromWords(-1, kAllOnes));
    EXPECT_EQ(-Int128(0), Int128(0));
    EXPECT_EQ(-Int128::FromWords(1, 0), Int128::FromWords(-1, 0));
    EXPECT_EQ(Int128(0).Sign(), 0);
    EXPECT_EQ(Int128::FromWords(0, 1).Sign(), 1);
    EXPECT_EQ(Int128::FromWords(-1, kAllOnes).Sign(), -1);
}

TEST(Int128, MultipliesWideValuesExactly) {
    const Int128 wide = Int128::FromWords(1, 3); // 2^64 + 3
    EXPECT_EQ(wide * Int128(5), Int128::FromWords(5, 15));
    EXPECT_EQ(-wide * Int128(7), -Int128::FromWords(7, 21));
    EXPECT_EQ(wide * Int128(-1), -wide);
    // 2^63 * 2^63 from two values that don't fit in 64 bits as positives.
    const Int128 twoTo63 = Int128::FromWords(0, std::uint64_t{1} << 63);
    EXPECT_EQ(twoTo63 * twoTo63, Int128::FromWords(k2To62, 0));
    EXPECT_EQ(twoTo63 * -twoTo63, -Int128::FromWords(k2To62, 0));
}

TEST(Int128, SaysWhetherItFitsIn64Bits) {
    EXPECT_TRUE(Int128(kMax).FitsInt64());
    EXPECT_TRUE(Int128(kMin).FitsInt64());
    EXPECT_FALSE((Int128(kMax) + Int128(1)).FitsInt64());
    EXPECT_FALSE((Int128(kMin) - Int128(1)).FitsInt64());
    EXPECT_FALSE(Int128::FromWords(0, std::uint64_t{1} << 63).FitsInt64());
}

TEST(Int128, DividesIntoAQuotientAndARemainder) {
    for (std::int64_t denominator = 1; denominator <= 9; ++denominator) {
        for (std::int64_t numerator = 0; numerator <= 60; ++numerator) {
            const Division division = Divide(numerator, denominator);
            ASSERT_EQ(division.mQuotient, Int128(numerator / denominator));
            ASSERT_EQ(division.mRemainder, Int128(numerator % denominator));
        }
    }
    // 2^126 + 5 by 2^63 is 2^63 and 5 over, both beyond 64 signed bits.
    const Int128 twoTo63 = Int128::FromWords(0, std::uint64_t{1} << 63);
    const Division wide = Divide((twoTo63 * twoTo63) + Int128(5), twoTo63);
    EXPECT_EQ(wide.mQuotient, twoTo63);
    EXPECT_EQ(wide.mRemainder, Int128(5));
}

TEST(Int128, RoundsQuotientsToTheNearestHalfwayUp) {
    EXPECT_EQ(RoundedQuotient(5, 2), 3);
    EXPECT_EQ(RoundedQuotient(-5, 2), -2);
    EXPECT_EQ(RoundedQuotient(7, 2), 4);
    EXPECT_EQ(RoundedQuotient(-7, 2), -3);
    EXPECT_EQ(RoundedQuotient(1, 3), 0);
    EXPECT_EQ(RoundedQuotient(2, 3), 1);
    EXPECT_EQ(RoundedQuotient(-1, 3), 0);
    EXPECT_EQ(RoundedQuotient(-2, 3), -1);
    EXPECT_EQ(RoundedQuotient(-6, 3), -2);
    for (std::int64_t denominator = 1; denominator <= 9; ++denominator) {
        for (std::int64_t numerator = -60; numerator <= 60; ++numerator) {
            ASSERT_EQ(RoundedQuotient(numerator, denominator),
                      NearestHalfUp(numerator, denominator));
            // Adding a whole number to the quotient moves the result by it exactly.
            ASSERT_EQ(RoundedQuotient(numerator + 7 * denominator, denominator),
                      RoundedQuotient(numerator, denominator) + 7);
        }
    }
}

TEST(Int128, RoundsWideQuotientsExactly) {
    const Int128 twoTo63 = Int128::FromWords(0, std::uint64_t{1} << 63);
    const Int128 twoTo93 = Multiply(std::int64_t{1} << 31, k2To62);
    const Int128 half = Int128(k2To62); // half of 2^63
    // (2^93 + 2^62) / 2^63 = 2^30 + 1/2 rounds up, and its negative rounds up too.
    EXPECT_EQ(RoundedQuotient(twoTo93 + half, twoTo63), (std::int64_t{1} << 30) + 1);
    EXPECT_EQ(RoundedQuotient(-twoTo93 - half, twoTo63), -(std::int64_t{1} << 30));
    // One below the half rounds down.
    EXPECT_EQ(RoundedQuotient(twoTo93 + half - Int128(1), twoTo63), std::int64_t{1} << 30);
    EXPECT_EQ(RoundedQuotient(-twoTo93 - half - Int128(1), twoTo63), -(std::int64_t{1} << 30) - 1);
    // A quotient at the edge of 64 bits.
    EXPECT_EQ(RoundedQuotient(Multiply(kMax, 3), 3), kMax);
    EXPECT_EQ(RoundedQuotient(Multiply(kMin, 3), 3), kMin);
}
