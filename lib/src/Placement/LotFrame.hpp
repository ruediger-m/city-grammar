#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

// Where the street of a Lot is, and the frame that Placement cuts the Lot in: `across` along its
// front, left to right as seen from the street, and `back` from the street into the Lot. Directions
// are unit vectors, worked out with `sqrt` alone, and points go back to the grid only through
// MetresToGu (ADR 0001).

namespace CityGrammar::Detail {

/// The frame of a Lot with its street on one side. Positions in it are in metres from the start of
/// the front, the first point of the front edge in the Lot's counter-clockwise canonical ring.
struct LotFrame {
    /// The start of the front edge.
    GridPoint mOrigin = {};
    /// The front edge's index in the Lot's outer ring: it runs from that point to the next.
    std::size_t mFrontEdge = 0;
    /// `across` as a unit vector, east and north.
    double mAcrossEast = 1.0;
    double mAcrossNorth = 0.0;
    /// The smallest and the largest `across` position of the Lot's corners, in metres.
    double mLeftM = 0.0;
    double mRightM = 0.0;
    /// The smallest and the largest `back` position of the Lot's corners, in metres. The front
    /// lies at 0.
    double mFrontM = 0.0;
    double mBackM = 0.0;
    /// `lot.depth`: the smallest extent along `back` at the `across` position of each corner, in
    /// metres. The left or right end counts only when a side runs along `back` there, up to
    /// rounding to the grid. The tip of a leaning side doesn't, because any Lot has a depth of 0
    /// there.
    double mDepthM = 0.0;

    /// `lot.width`: the Lot's extent along `across`, in metres.
    [[nodiscard]] double WidthM() const noexcept { return mRightM - mLeftM; }

    /// The grid point at `acrossM` and `backM`, rounded by MetresToGu from the origin.
    [[nodiscard]] GridPoint ToGrid(double acrossM, double backM) const noexcept;

    /// The `across` position of a grid point, in metres.
    [[nodiscard]] double AcrossOf(const GridPoint& point) const noexcept;

    /// The `back` position of a grid point, in metres.
    [[nodiscard]] double BackOf(const GridPoint& point) const noexcept;
};

/// The land of `layout`'s streets (StreetLand) grown by kStreetReachGu, against which a Lot's edges
/// are found at a street; std::nullopt when Clipper2 fails, which on the grid is our bug.
[[nodiscard]] std::optional<Rings> StreetReach(const Layout& layout) noexcept;

/// `outline` grown by kRoundingGu, with mitred corners, to find what lies on it within rounding;
/// `outline` itself when Clipper2 fails, which on the grid is our bug.
[[nodiscard]] Rings GrownByRounding(const Ring& outline);

/// Whether the middle of the edge from `from` to `to` lies on the land `reach`, an area of outer
/// rings and holes such as StreetReach gives: inside an outer ring or on its edge, and not inside a
/// hole. Exact.
[[nodiscard]] bool MiddleOnLand(std::span<const Ring> reach, const GridPoint& from,
                                const GridPoint& to) noexcept;

/// Whether the middle of the edge from `from` to `to` lies inside the land `land`, not on its
/// edges: inside an outer ring and neither inside a hole nor on its edge. Exact.
[[nodiscard]] bool MiddleInsideLand(std::span<const Ring> land, const GridPoint& from,
                                    const GridPoint& to) noexcept;

/// Whether the wall from `from` to `to`, an edge of a building's counter-clockwise outline, looks
/// at a street across nothing but open land of its Lot: the line from the wall's middle, outwards
/// at right angles to it, leaves the Lot `lot` through an edge at a street (MiddleOnLand on
/// `reach`), and meets none of the Lot's buildings `buildings` before that. How far away the street
/// is doesn't matter, and nor do walls on open land or Bays, which only stand on a wall.
/// `buildings` may hold the building itself, whose other walls can stand in the way too. Which
/// edges the line meets is exact. Which of them comes first is compared as a `double`.
/// Preconditions: `from` and `to` differ, the middle lies inside `lot`, and every point lies within
/// the grid limit.
[[nodiscard]] bool LooksAtStreet(const GridPoint& from, const GridPoint& to,
                                 std::span<const Ring> lot, std::span<const Footprint> buildings,
                                 std::span<const Ring> reach) noexcept;

/// The frame whose `across` runs along the line from `from` to `to`, with `back` to its left, and
/// whose extents and depth are those of the ring `outline`, which needn't touch the line, such as
/// a ring piece of `around` along a side of its Block. mFrontEdge stays 0. Precondition: `from` and
/// `to` differ.
[[nodiscard]] LotFrame FrameOfLine(const GridPoint& from, const GridPoint& to,
                                   const Ring& outline) noexcept;

/// The frame of the Lot with the outer ring `outline`, canonical and counter-clockwise, whose front
/// is its edge `edge`. Precondition: `edge` indexes an edge of `outline` that isn't a single point.
[[nodiscard]] LotFrame FrameOfEdge(const Ring& outline, std::size_t edge) noexcept;

/// The indices of the edges of the outer ring `outline` whose middle lies on `reach`
/// (MiddleOnLand): the edges at a street, in ring order.
[[nodiscard]] std::vector<std::size_t> StreetEdges(const Ring& outline,
                                                   std::span<const Ring> reach);

/// `lot.corner`: the two of the edges `edges` of `outline` at which a street front turns by more
/// than 45 degrees: whose directions a and b have |cross(a, b)| > dot(a, b). A street front is a
/// run of edges with no other edge between them, so streets at two opposite sides of a Lot make no
/// corner. Of several such pairs, it is the one with the fewest edges between, then the first in
/// the order of `edges`. The second edge follows the first round the ring, so the corner lies at
/// the end of the first and the start of the second. std::nullopt when there are none. Exact, with
/// no angles (ADR 0001). Precondition: `edges` index edges of `outline`, each once, in ring order,
/// as StreetEdges gives them.
[[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>>
CornerEdges(const Ring& outline, std::span<const std::size_t> edges) noexcept;

/// The street front of a corner Lot: the run of the edges `edges` of `outline` with no other edge
/// between them that holds the edge `edge`, in ring order from its first edge. All of `edges`, in
/// their order, when every edge of `outline` is at a street. Precondition: `edges` index edges of
/// `outline`, each once, in ring order, as StreetEdges gives them, and hold `edge`.
[[nodiscard]] std::vector<std::size_t>
StreetFront(const Ring& outline, std::span<const std::size_t> edges, std::size_t edge);

/// The frame of the Lot with the outer ring `outline`, canonical and counter-clockwise: its front
/// is the longest of its edges at a street `streetEdges` (StreetEdges), the first of them when two
/// are as long. std::nullopt when there are none. Precondition: `streetEdges` index edges of
/// `outline`.
[[nodiscard]] std::optional<LotFrame> FrameOfLot(const Ring& outline,
                                                 std::span<const std::size_t> streetEdges) noexcept;

/// The index of the street whose centre line lies nearest `point`, the first of them when two lie
/// as near; std::nullopt when `streets` is empty.
[[nodiscard]] std::optional<std::size_t> NearestStreet(std::span<const Street> streets,
                                                       const GridPoint& point) noexcept;

/// The squared length of the edge from `from` to `to`, in square grid units, exact. Precondition:
/// both lie within the grid limit.
[[nodiscard]] std::uint64_t SquaredLength(const GridPoint& from, const GridPoint& to) noexcept;

/// The index of the longest edge of `ring`, the first of them when two are as long. 0 for an empty
/// ring. Precondition: every point lies within the grid limit.
[[nodiscard]] std::size_t LongestEdge(const Ring& ring) noexcept;

/// `block.depth`: the extent of the outer ring `outline` at right angles to its longest side, the
/// first of them when two are as long, in metres. 0 for fewer than two points.
[[nodiscard]] double BlockDepthM(const Ring& outline) noexcept;

/// The distance between two grid points, in metres.
[[nodiscard]] double DistanceM(const GridPoint& a, const GridPoint& b) noexcept;

} // namespace CityGrammar::Detail
