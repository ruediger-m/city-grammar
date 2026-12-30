#pragma once

#include <compare>
#include <cstdint>

namespace CityGrammar::Detail {

/// A signed 128-bit integer, our own because MSVC has no `__int128`. The exact predicates multiply
/// 64-bit values and add and compare the products, which reach about 2^126. It holds two's
/// complement in two 64-bit words, so +, - and * wrap modulo 2^128 and are exact whenever the true
/// result lies within [-2^127, 2^127). Every caller keeps its results within that range, and its
/// comment shows the bound.
class Int128 {
public:
    /// Zero.
    constexpr Int128() noexcept = default;

    /// The value of a 64-bit integer. Implicit, as between built-in integers.
    constexpr Int128(std::int64_t value) noexcept
        : mHigh(value < 0 ? ~std::uint64_t{0} : 0), mLow(static_cast<std::uint64_t>(value)) {}

    /// The value high * 2^64 + low.
    [[nodiscard]] static constexpr Int128 FromWords(std::int64_t high, std::uint64_t low) noexcept {
        Int128 result;
        result.mHigh = static_cast<std::uint64_t>(high);
        result.mLow = low;
        return result;
    }

    /// The upper 64 bits, signed.
    [[nodiscard]] constexpr std::int64_t High() const noexcept {
        return static_cast<std::int64_t>(mHigh);
    }

    /// The lower 64 bits.
    [[nodiscard]] constexpr std::uint64_t Low() const noexcept { return mLow; }

    /// -1, 0 or +1.
    [[nodiscard]] constexpr int Sign() const noexcept {
        if (High() < 0) {
            return -1;
        }
        return (mHigh | mLow) == 0 ? 0 : 1;
    }

    /// Whether the value fits in `std::int64_t`.
    [[nodiscard]] constexpr bool FitsInt64() const noexcept {
        return mHigh == (static_cast<std::int64_t>(mLow) < 0 ? ~std::uint64_t{0} : 0);
    }

    friend constexpr Int128 operator+(const Int128& a, const Int128& b) noexcept {
        Int128 sum;
        sum.mLow = a.mLow + b.mLow;
        sum.mHigh = a.mHigh + b.mHigh + (sum.mLow < a.mLow ? 1U : 0U);
        return sum;
    }

    friend constexpr Int128 operator-(const Int128& value) noexcept {
        Int128 negated;
        negated.mLow = ~value.mLow + 1U;
        negated.mHigh = ~value.mHigh + (negated.mLow == 0 ? 1U : 0U);
        return negated;
    }

    friend constexpr Int128 operator-(const Int128& a, const Int128& b) noexcept { return a + -b; }

    /// The product modulo 2^128, which is exact when it fits. Two's complement makes the
    /// unsigned product of the words the signed one too.
    friend constexpr Int128 operator*(const Int128& a, const Int128& b) noexcept {
        Int128 product = MultiplyWords(a.mLow, b.mLow);
        product.mHigh += a.mHigh * b.mLow + a.mLow * b.mHigh;
        return product;
    }

    friend constexpr bool operator==(const Int128&, const Int128&) noexcept = default;

    friend constexpr std::strong_ordering operator<=>(const Int128& a, const Int128& b) noexcept {
        if (const std::strong_ordering high = a.High() <=> b.High(); high != 0) {
            return high;
        }
        return a.mLow <=> b.mLow;
    }

private:
    // The full 128-bit product of two unsigned 64-bit words, from four 32-bit products. The
    // middle sum can't overflow: it is at most (2^32 - 1) * 2 + (2^32 - 1)^2 = 2^64 - 1.
    [[nodiscard]] static constexpr Int128 MultiplyWords(std::uint64_t a, std::uint64_t b) noexcept {
        constexpr std::uint64_t kLowHalf = 0xFFFFFFFFU;
        const std::uint64_t aLow = a & kLowHalf;
        const std::uint64_t aHigh = a >> 32U;
        const std::uint64_t bLow = b & kLowHalf;
        const std::uint64_t bHigh = b >> 32U;
        const std::uint64_t lowLow = aLow * bLow;
        const std::uint64_t highLow = aHigh * bLow;
        const std::uint64_t lowHigh = aLow * bHigh;
        const std::uint64_t middle = (lowLow >> 32U) + (highLow & kLowHalf) + lowHigh;
        Int128 product;
        product.mHigh = aHigh * bHigh + (highLow >> 32U) + (middle >> 32U);
        product.mLow = (middle << 32U) | (lowLow & kLowHalf);
        return product;
    }

    std::uint64_t mHigh = 0;
    std::uint64_t mLow = 0;
};

/// The exact product of two 64-bit integers. It always fits: its magnitude is at most 2^126.
[[nodiscard]] constexpr Int128 Multiply(std::int64_t a, std::int64_t b) noexcept {
    return Int128(a) * Int128(b);
}

/// The value as a double: exact up to 2^53 in magnitude, and rounded to nearest up to 2^64. Twice
/// any area on the grid, one ring's or the sum of rings that don't overlap, is at most 2^63, as
/// the grid is 2^31 grid units wide. Beyond 2^64 the last bit may be off.
[[nodiscard]] constexpr double ToDouble(const Int128& value) noexcept {
    constexpr double kTwoTo64 = 18446744073709551616.0;
    // The low word of a small negative value is close to 2^64, where a double holds only multiples
    // of 2048, so the magnitude is converted. That of -2^127 is right as an unsigned word.
    const bool isNegative = value.Sign() < 0;
    const Int128 magnitude = isNegative ? -value : value;
    const auto high = static_cast<double>(static_cast<std::uint64_t>(magnitude.High()));
    const double result = (high * kTwoTo64) + static_cast<double>(magnitude.Low());
    return isNegative ? -result : result;
}

/// The quotient of a division, rounded towards 0, and what remains of the numerator.
struct Division {
    /// The whole quotient.
    Int128 mQuotient = {};
    /// The remainder, from 0 to the denominator less 1.
    Int128 mRemainder = {};
};

/// numerator / denominator as a whole quotient and a remainder, exactly. Preconditions:
/// numerator >= 0 and denominator > 0.
[[nodiscard]] Division Divide(const Int128& numerator, const Int128& denominator) noexcept;

/// The integer nearest numerator / denominator, halfway towards +∞: the grid's one rounding
/// rule (Geometry/Grid.hpp). It commutes with adding an integer, so a point rounded as an offset
/// from any grid point lands on the same grid point. Preconditions: denominator > 0, both lie
/// within ±2^125, and the result fits in `std::int64_t`.
[[nodiscard]] std::int64_t RoundedQuotient(const Int128& numerator,
                                           const Int128& denominator) noexcept;

} // namespace CityGrammar::Detail
