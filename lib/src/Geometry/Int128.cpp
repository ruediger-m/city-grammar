#include "Geometry/Int128.hpp"

#include "Basics/Assert.hpp"

#include <cstdint>

namespace CityGrammar::Detail {

namespace {

// A non-negative 128-bit value as two unsigned words, for the division.
struct Words {
    std::uint64_t mHigh = 0;
    std::uint64_t mLow = 0;
};

constexpr bool IsLess(const Words& a, const Words& b) noexcept {
    return a.mHigh != b.mHigh ? a.mHigh < b.mHigh : a.mLow < b.mLow;
}

constexpr Words Minus(const Words& a, const Words& b) noexcept {
    Words difference;
    difference.mLow = a.mLow - b.mLow;
    difference.mHigh = a.mHigh - b.mHigh - (a.mLow < b.mLow ? 1U : 0U);
    return difference;
}

constexpr Words ToWords(const Int128& value) noexcept {
    return Words{.mHigh = static_cast<std::uint64_t>(value.High()), .mLow = value.Low()};
}

constexpr Int128 ToInt128(const Words& value) noexcept {
    return Int128::FromWords(static_cast<std::int64_t>(value.mHigh), value.mLow);
}

// Restoring long division, one bit at a time. 128 steps are cheap beside the work behind each
// rounded point. The remainder stays below the divisor, so doubling it never overflows.
constexpr void DivideWords(const Words& dividend, const Words& divisor, Words& quotient,
                           Words& remainder) noexcept {
    quotient = {};
    remainder = {};
    for (unsigned bit = 128; bit-- > 0;) {
        const std::uint64_t word = bit >= 64 ? dividend.mHigh : dividend.mLow;
        remainder.mHigh = (remainder.mHigh << 1U) | (remainder.mLow >> 63U);
        remainder.mLow = (remainder.mLow << 1U) | ((word >> (bit % 64U)) & 1U);
        if (!IsLess(remainder, divisor)) {
            remainder = Minus(remainder, divisor);
            const std::uint64_t mask = std::uint64_t{1} << (bit % 64U);
            if (bit >= 64) {
                quotient.mHigh |= mask;
            } else {
                quotient.mLow |= mask;
            }
        }
    }
}

// floor(numerator / denominator) for denominator > 0: the truncated quotient of the magnitudes,
// one lower for a negative numerator that doesn't divide exactly.
Int128 FloorQuotient(const Int128& numerator, const Int128& denominator) noexcept {
    const bool negative = numerator.Sign() < 0;
    Words quotient;
    Words remainder;
    DivideWords(ToWords(negative ? -numerator : numerator), ToWords(denominator), quotient,
                remainder);
    if (!negative) {
        return ToInt128(quotient);
    }
    const bool exact = (remainder.mHigh | remainder.mLow) == 0;
    return -ToInt128(quotient) - Int128(exact ? 0 : 1);
}

} // namespace

Division Divide(const Int128& numerator, const Int128& denominator) noexcept {
    CITY_GRAMMAR_ASSERT(numerator.Sign() >= 0 && denominator.Sign() > 0,
                        "Divide takes a numerator of at least 0 and a denominator above 0");
    Words quotient;
    Words remainder;
    DivideWords(ToWords(numerator), ToWords(denominator), quotient, remainder);
    return {.mQuotient = ToInt128(quotient), .mRemainder = ToInt128(remainder)};
}

std::int64_t RoundedQuotient(const Int128& numerator, const Int128& denominator) noexcept {
    constexpr Int128 kLimit = Int128::FromWords(std::int64_t{1} << 61, 0); // 2^125
    CITY_GRAMMAR_ASSERT(denominator.Sign() > 0, "RoundedQuotient takes a positive denominator");
    CITY_GRAMMAR_ASSERT(numerator <= kLimit && numerator >= -kLimit && denominator <= kLimit,
                        "RoundedQuotient takes values within 2^125");
    // The nearest integer, halfway up, is floor(n / d + 1/2) = floor((2n + d) / 2d). Within the
    // precondition 2n + d stays below 3 * 2^125 and 2d below 2^126.
    const Int128 quotient =
        FloorQuotient(numerator + numerator + denominator, denominator + denominator);
    CITY_GRAMMAR_ASSERT(quotient.FitsInt64(), "RoundedQuotient's result fits in 64 bits");
    return static_cast<std::int64_t>(quotient.Low());
}

} // namespace CityGrammar::Detail
