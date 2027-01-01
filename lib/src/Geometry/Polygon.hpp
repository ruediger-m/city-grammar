#pragma once

#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

// Exact tests on one polygon given as a ring, such as a Block's edge: where a point lies, and
// whether the ring is simple.

namespace CityGrammar::Detail {

/// Where a point lies against a ring.
enum class RingSide : std::uint8_t {
    /// Outside the region the ring encloses.
    Outside,
    /// On one of the ring's edges, its ends included.
    OnEdge,
    /// Inside the region the ring encloses.
    Inside,
};

/// Where a point lies against a ring of either winding, exactly: a point inside is one the ring
/// winds around. Precondition: every point lies within the grid limit.
[[nodiscard]] RingSide Locate(std::span<const GridPoint> ring, const GridPoint& point) noexcept;

/// Where the middle of the segment from `from` to `to` lies against a ring of either winding,
/// exactly, as Locate would place it: the middle is worked on in half grid units, so it needn't lie
/// on the grid. Doubled, every coordinate stays within ±2^31, every difference within 2^32 and
/// every product within 2^63, which Int128 holds. Precondition: every point lies within the grid
/// limit.
[[nodiscard]] RingSide LocateMiddle(std::span<const GridPoint> ring, const GridPoint& from,
                                    const GridPoint& to) noexcept;

/// Twice the signed area of the regions the rings enclose, in square grid units, summed: outer
/// rings, counter-clockwise, count positive, and holes, clockwise, negative. Exact.
[[nodiscard]] Int128 TwiceSignedArea(std::span<const Ring> rings) noexcept;

/// The signed area of the regions the rings enclose, in square metres, as TwiceSignedArea counts
/// it.
[[nodiscard]] double SignedSquareMetres(std::span<const Ring> rings) noexcept;

/// The centroid of the regions the rings enclose, rounded to the grid by the grid's one rule, or
/// std::nullopt when their area is zero. Exact up to that rounding: each triangle of a fan
/// contributes its area, at most 2^62, times the sum of its corners' offsets from the origin, at
/// most 3 * 2^30, so the sums stay far within Int128. Precondition: every point lies within the
/// grid limit.
[[nodiscard]] std::optional<GridPoint> Centroid(std::span<const Ring> rings) noexcept;

/// Whether the regions that rings `a` and `b` enclose come nearer each other than `distanceGu`:
/// whether some point of one lies less than `distanceGu` from some point of the other. Regions that
/// share a point, or one of which holds the other, are 0 apart. Exact: the squares of a distance
/// and of an edge's length, at most 2^63 each, and their products, at most 2^126, are taken in
/// Int128. Every pair of edges is tried. Preconditions: every point lies within the grid limit,
/// each ring has at least three points, and 0 <= `distanceGu` <= 2^31.
[[nodiscard]] bool RingsNearer(std::span<const GridPoint> a, std::span<const GridPoint> b,
                               std::int64_t distanceGu) noexcept;

/// The square of a distance, exactly, as the fraction mNumerator / mDenominator.
struct SquaredDistance {
    /// The numerator, from 0 to 2^126.
    Int128 mNumerator = {};
    /// The denominator, from 1 to 2^63.
    Int128 mDenominator = Int128(1);

    /// Whether `a` is less than `b`, exactly: the whole parts first, then the remainders, whose
    /// cross products are each below the product of the denominators, at most 2^126.
    friend bool operator<(const SquaredDistance& a, const SquaredDistance& b) noexcept;
};

/// The square of the distance from `point` to the segment from `from` to `to`, its ends included,
/// exactly, in Int128. `from` and `to` may be the same point. Precondition: every point lies within
/// the grid limit.
[[nodiscard]] SquaredDistance SquaredDistanceToSegment(const GridPoint& point,
                                                       const GridPoint& from,
                                                       const GridPoint& to) noexcept;

/// Whether `point` lies less than `distanceGu` from the segment from `from` to `to`, its ends
/// included, exactly, in Int128. `from` and `to` may be the same point. Preconditions: every point
/// lies within the grid limit, and 0 <= `distanceGu` <= 2^31.
[[nodiscard]] bool PointNearerSegment(const GridPoint& point, const GridPoint& from,
                                      const GridPoint& to, std::int64_t distanceGu) noexcept;

/// Whether some point of the segment from `p` to `q` lies less than `distanceGu` from some point of
/// the segment from `r` to `s`: segments that share a point are 0 apart. Exact, as RingsNearer.
/// Preconditions: every point lies within the grid limit, and 0 <= `distanceGu` <= 2^31.
[[nodiscard]] bool SegmentsNearer(const GridPoint& p, const GridPoint& q, const GridPoint& r,
                                  const GridPoint& s, std::int64_t distanceGu) noexcept;

/// What keeps a ring from being a simple polygon.
struct RingDefect {
    /// What the defect is.
    enum class Kind : std::uint8_t {
        /// Point mFirst and the next point are the same, so the edge between them has no length.
        RepeatedPoint,
        /// Edge mFirst and edge mSecond meet where they shouldn't: two edges that aren't
        /// neighbours share a point, or two neighbours share more than their common end.
        EdgesMeet,
    };

    /// What the defect is.
    Kind mKind = Kind::RepeatedPoint;
    /// The point or the first edge, by index: edge i runs from point i to point i + 1.
    std::size_t mFirst = 0;
    /// The second edge, by index, above mFirst; for a repeated point, equal to mFirst.
    std::size_t mSecond = 0;
};

/// The first defect that keeps a ring of at least three points from being a simple polygon, or
/// std::nullopt when it is simple: no point repeats the next, no two edges meet except neighbours
/// at their common end, and so it encloses a positive area. Edges are tried in order of their
/// first index, then their second.
///
/// Exact for points in grid units or in any finer unit, as long as every coordinate lies within
/// ±2^60: differences then stay within 2^61, and every product it forms, at most 2^122, is taken
/// in Int128. Every pair of edges is tried, so the work grows with the square of the number of
/// points. Precondition: the ring has at least three points.
[[nodiscard]] std::optional<RingDefect> FindDefect(std::span<const GridPoint> ring) noexcept;

/// The squared length of the edge from `from` to `to`, in square grid units, exact. Precondition:
/// both lie within the grid limit.
[[nodiscard]] std::uint64_t SquaredLength(const GridPoint& from, const GridPoint& to) noexcept;

/// The index of the longest edge of `ring`, the first of them when two are as long. 0 for an empty
/// ring. Precondition: every point lies within the grid limit.
[[nodiscard]] std::size_t LongestEdge(const Ring& ring) noexcept;

/// The distance between two grid points, in metres.
[[nodiscard]] double DistanceM(const GridPoint& a, const GridPoint& b) noexcept;

} // namespace CityGrammar::Detail
