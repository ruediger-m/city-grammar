#pragma once

#include "Geometry/Int128.hpp"

#include <compare>
#include <cstdint>
#include <vector>

// The grid every Layout coordinate lies on (ADR 0001): std::int64_t grid units of 1/1024 m, within
// ±2^30 units of the Settlement's origin. Grid units never mix with metres: MetresToGu,
// GuToMetres, TwiceAreaToSquareMetres and SquareMetresToTwiceArea convert between them, and no
// other code in lib/ scales by kGridUnitsPerMetre.

namespace CityGrammar::Detail {

/// Grid units in one metre. 1/1024 m converts exactly to and from `double`, which 1 mm wouldn't.
inline constexpr std::int64_t kGridUnitsPerMetre = 1024;

/// The largest grid coordinate: 2^30 units, about 1,048 km. Every Layout coordinate stays within
/// ±kGridLimitGu, so differences stay below 2^31 and the exact predicates fit in 64 and 128 bits.
inline constexpr std::int64_t kGridLimitGu = std::int64_t{1} << 30;

/// A point on the grid, in grid units east and north of the Settlement's origin.
struct GridPoint {
    std::int64_t mEast = 0;
    std::int64_t mNorth = 0;

    friend constexpr bool operator==(const GridPoint&, const GridPoint&) noexcept = default;

    /// Grid order, the one total order on grid points: lower north first, then lower east. A
    /// canonical ring starts at its lowest point in this order, and along any line it runs in one
    /// direction.
    friend constexpr std::strong_ordering operator<=>(const GridPoint& a,
                                                      const GridPoint& b) noexcept {
        if (const std::strong_ordering north = a.mNorth <=> b.mNorth; north != 0) {
            return north;
        }
        return a.mEast <=> b.mEast;
    }
};

/// A closed ring of grid points: its last point joins its first, which isn't repeated.
using Ring = std::vector<GridPoint>;

/// A region as rings: outer rings counter-clockwise and holes clockwise, once canonical.
using Rings = std::vector<Ring>;

/// An open path of grid points, such as a street's centre line.
using Path = std::vector<GridPoint>;

/// Whether a value in grid units lies within ±kGridLimitGu.
[[nodiscard]] constexpr bool IsWithinGridLimit(std::int64_t gu) noexcept {
    return gu >= -kGridLimitGu && gu <= kGridLimitGu;
}

/// Whether a point lies within ±kGridLimitGu on both axes.
[[nodiscard]] constexpr bool IsWithinGridLimit(const GridPoint& point) noexcept {
    return IsWithinGridLimit(point.mEast) && IsWithinGridLimit(point.mNorth);
}

/// Whether a value in metres is finite and rounds to within ±kGridLimitGu, so that a host's value
/// can be checked before MetresToGu converts it.
[[nodiscard]] bool MetresFitGrid(double metres) noexcept;

/// The grid units nearest a value in metres. A value halfway between two grid units goes to the
/// higher one, towards +∞: the grid's one rounding rule, which RoundedQuotient shares, so the
/// result doesn't depend on where the value came from. Precondition: `metres` is finite and lies
/// within ±2^52 m.
[[nodiscard]] std::int64_t MetresToGu(double metres) noexcept;

/// A value in grid units as metres, exactly: grid units within ±2^53 are exact in `double`, and
/// dividing by a power of two doesn't round. Precondition: `gu` lies within ±2^53.
[[nodiscard]] double GuToMetres(std::int64_t gu) noexcept;

/// Turns twice an area in square grid units, as TwiceSignedArea in Geometry/Polygon.hpp gives it,
/// into the area in square metres. Dividing by 2 * 1024^2, a power of two, doesn't round, so the
/// result is exact whenever `twiceAreaSquareGu` is exact as a `double`, below 2^53 in magnitude,
/// and otherwise as near as ToDouble rounds it.
[[nodiscard]] double TwiceAreaToSquareMetres(const Int128& twiceAreaSquareGu) noexcept;

/// Twice `squareM` whole square metres in square grid units, as TwiceSignedArea in
/// Geometry/Polygon.hpp gives an area, exactly, so that an area is compared with a limit in whole
/// numbers. Precondition: `squareM` lies within ±2^40.
[[nodiscard]] Int128 SquareMetresToTwiceArea(std::int64_t squareM) noexcept;

} // namespace CityGrammar::Detail
