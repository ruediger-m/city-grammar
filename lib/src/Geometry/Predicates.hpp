#pragma once

#include "Geometry/Grid.hpp"

#include <cstdint>

// The exact predicates on grid points (ADR 0001): every answer is exact for points within
// ±kGridLimitGu, so splitting streets and walking around Blocks can't go wrong on nearly degenerate
// input. Each function's comment shows why its arithmetic fits.

namespace CityGrammar::Detail {

/// Twice the signed area of the triangle a, b, c: positive when a, b, c run counter-clockwise
/// (c lies left of the line from a to b), negative when clockwise and zero when collinear. Its
/// magnitude is at most 2^62, because a triangle within a square of side 2^31 covers at most half
/// of it, so it is exact in `std::int64_t` and so are the two products it subtracts.
/// Precondition: all three points lie within the grid limit.
[[nodiscard]] std::int64_t TwiceSignedArea(const GridPoint& a, const GridPoint& b,
                                           const GridPoint& c) noexcept;

/// +1 when a, b, c run counter-clockwise, -1 when clockwise and 0 when collinear.
/// Precondition: all three points lie within the grid limit.
[[nodiscard]] int Orientation(const GridPoint& a, const GridPoint& b, const GridPoint& c) noexcept;

/// For a, b, c counter-clockwise: +1 when d lies inside the circle through them, -1 outside and
/// 0 on it. A clockwise a, b, c flips the sign.
///
/// The determinant is computed from offsets to d, each within ±2^31. It expands into six products
/// of a squared offset (at most 2^62) and twice a triangle's signed area (at most 2^62, see
/// TwiceSignedArea): each at most 2^124 and their sum at most 6 * 2^124 < 2^127. So it is exact in
/// Int128 on the whole grid, and the inputs need no narrowing. Precondition: all four points lie
/// within the grid limit.
[[nodiscard]] int InCircle(const GridPoint& a, const GridPoint& b, const GridPoint& c,
                           const GridPoint& d) noexcept;

/// Whether one direction turns from another by more than 45°, and to which side.
enum class SharpTurn : std::uint8_t {
    /// It turns by 45° or less.
    None,
    /// It turns to the left, counter-clockwise, by more than 45° and less than 180°.
    Left,
    /// It turns to the right, clockwise, by more than 45° and less than 180°.
    Right,
    /// It turns straight back, by 180°.
    Back,
};

/// Whether direction `to` turns from direction `from` by more than 45°, and to which side: it does
/// when |cross(from, to)| > dot(from, to). The directions are compared as they are, not as unit
/// vectors: both sides scale by the product of their lengths, so the answer is the same, and exact
/// (ADR 0001). A direction is the difference of two grid points, so each of its coordinates is
/// within ±2^31, each product within 2^62 and each sum of two within 2^63, exact in Int128.
/// Preconditions: neither direction is zero, and each coordinate is within ±2 * kGridLimitGu.
[[nodiscard]] SharpTurn TurnsSharply(const GridPoint& from, const GridPoint& to) noexcept;

/// How two segments meet.
enum class SegmentContact : std::uint8_t {
    /// They share no point.
    None,
    /// Their interiors cross at one point.
    Crossing,
    /// They share one point, an end of at least one of them.
    Touching,
    /// They are collinear and share a segment of positive length.
    Overlapping,
};

/// Where two segments meet.
struct SegmentIntersection {
    /// How they meet.
    SegmentContact mContact = SegmentContact::None;
    /// For a crossing, the crossing point rounded to the grid; for touching segments, the point
    /// they share, exactly; for overlapping ones, the overlap's lower end in grid order.
    GridPoint mPoint;
    /// For overlapping segments, the overlap's upper end in grid order.
    GridPoint mOverlapEnd;
};

/// Where segment p-q meets segment r-s. A crossing point is rounded by the grid's one rule, each
/// coordinate to the nearest grid unit and halfway towards +∞, from its exact value: it doesn't
/// depend on which segment comes first or which way either runs. So a T-junction splits a street
/// at a grid point that both of its pieces pass through exactly.
///
/// The crossing's offset from p is (q - p) * d1 / (d1 - d2), with d1 and d2 twice the signed areas
/// of r, s, p and r, s, q: the numerator is at most 2^31 * 2^62 = 2^93 and the denominator at most
/// 2^63, both exact in Int128. Preconditions: all four points lie within the grid limit, p != q
/// and r != s.
[[nodiscard]] SegmentIntersection IntersectSegments(const GridPoint& p, const GridPoint& q,
                                                    const GridPoint& r,
                                                    const GridPoint& s) noexcept;

} // namespace CityGrammar::Detail
