#include "Geometry/Grid.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Int128.hpp"

#include <cmath>
#include <cstdint>

namespace CityGrammar::Detail {

namespace {

// Multiplying by kGridUnitsPerMetre, a power of two, is exact in `double`.
constexpr double kGridUnitsPerMetreDouble = static_cast<double>(kGridUnitsPerMetre);

// Rounds to the nearest integer, halfway towards +∞, exactly. floor(gu + 0.5) would round
// 0.49999999999999994 up, because the addition rounds. gu - floor(gu) is exact instead: both lie
// within a factor of two of each other, or floor(gu) is 0 or -1, and a difference near 0.5 then
// has as many fraction bits as gu.
std::int64_t RoundHalfUp(double gu) noexcept {
    const double below = std::floor(gu);
    const auto rounded = static_cast<std::int64_t>(below);
    return gu - below >= 0.5 ? rounded + 1 : rounded;
}

} // namespace

bool MetresFitGrid(double metres) noexcept {
    if (!std::isfinite(metres)) {
        return false;
    }
    // Compared in metres first, so the conversion below stays within its precondition.
    const double limitM = static_cast<double>(kGridLimitGu + 1) / kGridUnitsPerMetreDouble;
    if (std::fabs(metres) >= limitM) {
        return false;
    }
    return IsWithinGridLimit(RoundHalfUp(metres * kGridUnitsPerMetreDouble));
}

std::int64_t MetresToGu(double metres) noexcept {
    CITY_GRAMMAR_ASSERT(std::isfinite(metres) && std::fabs(metres) <= 0x1p52,
                        "MetresToGu takes a finite value within 2^52 m");
    return RoundHalfUp(metres * kGridUnitsPerMetreDouble);
}

double GuToMetres(std::int64_t gu) noexcept {
    constexpr std::int64_t kExactLimit = std::int64_t{1} << 53;
    CITY_GRAMMAR_ASSERT(gu >= -kExactLimit && gu <= kExactLimit,
                        "GuToMetres takes a value within 2^53 grid units");
    return static_cast<double>(gu) / kGridUnitsPerMetreDouble;
}

double TwiceAreaToSquareMetres(const Int128& twiceAreaSquareGu) noexcept {
    // A square metre is 1024^2 square grid units, and the area is doubled: a power of two.
    constexpr double kTwiceSquareGuPerSquareMetre =
        2.0 * kGridUnitsPerMetreDouble * kGridUnitsPerMetreDouble;
    return ToDouble(twiceAreaSquareGu) / kTwiceSquareGuPerSquareMetre;
}

Int128 SquareMetresToTwiceArea(std::int64_t squareM) noexcept {
    return Int128(2 * squareM) * Int128(kGridUnitsPerMetre) * Int128(kGridUnitsPerMetre);
}

} // namespace CityGrammar::Detail
