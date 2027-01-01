#pragma once

#include "Geometry/Grid.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Points in metres and directions as vectors of length 1, for sketching the Centre and its Main
// Streets before they are rounded to the grid. Only + - * / and square roots (ADR 0001): a
// direction turns by adding a part of its left-hand direction, directions are compared with cross
// and dot products, and those round a circle come from a fixed table.

namespace CityGrammar::Detail {

/// A point on the ground, in metres east and north of the Settlement's origin.
struct PointM {
    double mEastM = 0.0;
    double mNorthM = 0.0;
};

/// A direction on the ground: a vector of length 1, up to rounding.
struct Direction {
    double mEast = 1.0;
    double mNorth = 0.0;
};

/// The number of directions in the table round the circle: one every 15 degrees.
inline constexpr std::size_t kDirectionsRoundCircle = 24;

/// The direction `step` steps of 15 degrees counter-clockwise from east, from a fixed table whose
/// values come from square roots alone. `step` counts modulo kDirectionsRoundCircle.
[[nodiscard]] Direction DirectionRoundCircle(std::size_t step) noexcept;

/// `east` and `north` scaled to length 1, or east when both are 0.
[[nodiscard]] Direction Normalised(double east, double north) noexcept;

/// The direction a quarter turn counter-clockwise from `direction`.
[[nodiscard]] Direction LeftOf(const Direction& direction) noexcept;

/// The opposite of `direction`.
[[nodiscard]] Direction Opposite(const Direction& direction) noexcept;

/// `direction` turned by adding `part` of its left-hand direction and scaling back to length 1:
/// counter-clockwise for a `part` above 0, clockwise below, by an angle whose tangent is `part`.
[[nodiscard]] Direction Turn(const Direction& direction, double part) noexcept;

/// `direction` turned by the angle of `by` from east: their product as complex numbers.
[[nodiscard]] Direction Rotate(const Direction& direction, const Direction& by) noexcept;

/// The dot product of two directions.
[[nodiscard]] double Dot(const Direction& a, const Direction& b) noexcept;

/// The cross product of two directions: above 0 when `b` lies counter-clockwise of `a`.
[[nodiscard]] double Cross(const Direction& a, const Direction& b) noexcept;

/// How far `to` lies counter-clockwise of `from`, as a number from 0 to below 4 that grows with
/// the angle between them, a quarter turn per unit, without being proportional to it. So two such
/// turns can be compared, though not added.
[[nodiscard]] double TurnCounterClockwise(const Direction& from, const Direction& to) noexcept;

/// A direction picked by `roll`, in [0, 1): one of the first `steps` of the table round the circle
/// and a turn within the next 15 degrees, so that the directions from east to `steps` times 15
/// degrees counter-clockwise are about equally likely. Precondition: 0 < `steps` <=
/// kDirectionsRoundCircle.
[[nodiscard]] Direction PickDirection(double roll, std::size_t steps) noexcept;

/// `point` moved `lengthM` metres in `direction`.
[[nodiscard]] PointM Moved(const PointM& point, const Direction& direction,
                           double lengthM) noexcept;

/// The direction from `from` to `to`, or east when they are the same point.
[[nodiscard]] Direction DirectionFrom(const PointM& from, const PointM& to) noexcept;

/// The distance between two points, in metres.
[[nodiscard]] double DistanceBetweenM(const PointM& a, const PointM& b) noexcept;

/// The point of the segment from `a` to `b` nearest `point`; `a` when the segment has no length.
[[nodiscard]] PointM NearestOnSegment(const PointM& point, const PointM& a,
                                      const PointM& b) noexcept;

/// The point `share` of the way from `a` to `b`: `a` at 0, `b` at 1.
[[nodiscard]] PointM Mix(const PointM& a, const PointM& b, double share) noexcept;

/// The length of the line through `points`, in metres: 0 with fewer than two.
[[nodiscard]] double LengthM(std::span<const PointM> points) noexcept;

/// The grid point nearest `point`, by the grid's one rounding rule. Precondition: `point` lies
/// within the grid limit.
[[nodiscard]] GridPoint ToGrid(const PointM& point) noexcept;

/// `point` in metres, exactly.
[[nodiscard]] PointM ToMetres(const GridPoint& point) noexcept;

/// Each of `points` in metres, exactly, in the same order.
[[nodiscard]] std::vector<PointM> InMetres(std::span<const GridPoint> points);

} // namespace CityGrammar::Detail
