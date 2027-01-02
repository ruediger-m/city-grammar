#pragma once

#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"

#include <cstddef>
#include <optional>
#include <span>

namespace CityGrammar::Detail {

/// How far a piece of land between streets is shrunk to tell whether it is too thin to use, in
/// metres: a piece of which nothing is left is no Block. An estimate. Growth uses it for the green
/// it lays out, and AddBlocks, which asks more of a Block (kThinBlockShrinkM), for the loops that
/// it cuts off.
inline constexpr double kThinPieceShrinkM = 1.0;

/// The land that `streets` cover, as canonical rings: outer rings counter-clockwise and holes
/// clockwise, sorted by their first points, with no point where a ring runs straight on, so the
/// order of the streets doesn't show.
///
/// Each street covers its half width on both sides of its centre line, with flat ends. Where
/// streets share a point, the corner between them is filled: for every two segments of different
/// streets that meet there, the path made of both is widened by the smaller of their half widths,
/// with mitred joins and flat ends. Flat ends alone would leave a notch at a corner, and longer
/// ends would make a wide street stick out behind a narrow one.
///
/// Returns std::nullopt when Clipper2 fails, which on the grid is our bug (Geometry/Clipper.hpp),
/// and throws std::bad_alloc when there isn't enough memory. Preconditions: every centre line has
/// at least two points, no two of them the same in a row, every half width is above 0, and every
/// point lies within the grid limit with the widening.
[[nodiscard]] std::optional<Rings> StreetLand(std::span<const Street> streets);

/// The land of the streets of a finished Layout: that of `layout`'s streets (StreetLand) and its
/// Corner land (Layout::mCornerLand) together, as canonical rings as StreetLand gives them. Without
/// Corner land it is StreetLand alone, to the last point. Growth, which lays out streets, uses
/// StreetLand instead. Returns std::nullopt when Clipper2 fails, which on the grid is our bug, and
/// throws std::bad_alloc when there isn't enough memory.
/// Preconditions: as for StreetLand, and the rings of the Corner land are canonical.
[[nodiscard]] std::optional<Rings> StreetLandOf(const Layout& layout);

/// Whether `layout` has land of the streets at all: a street or a piece of Corner land.
[[nodiscard]] bool HasStreetLand(const Layout& layout) noexcept;

/// The land of the streets of `layout` (StreetLandOf), Corner land included, grown by
/// kStreetReachGu, against which a Lot's edges are found at a street; std::nullopt when Clipper2
/// fails, which on the grid is our bug. Throws std::bad_alloc when there isn't enough memory.
[[nodiscard]] std::optional<Rings> StreetReach(const Layout& layout);

/// Whether the middle of the edge from `from` to `to` lies on the land `reach`, an area of outer
/// rings and holes such as StreetReach gives: inside an outer ring or on its edge, and not inside a
/// hole. Exact.
[[nodiscard]] bool MiddleOnLand(std::span<const Ring> reach, const GridPoint& from,
                                const GridPoint& to) noexcept;

/// How long the edges of `area` whose middles lie on the land `reach` (MiddleOnLand) are together,
/// in metres: the street front of `area` when `reach` is what StreetReach gives.
[[nodiscard]] double StreetFrontM(std::span<const Ring> area, std::span<const Ring> reach) noexcept;

/// Whether `area` runs along the land of the streets for at least `leastM` metres, where `reach` is
/// what StreetReach gives, or its rings near `area`: with kMinStreetFrontM, what CheckLayout asks
/// of a Lot. It measures half the perimeter of the part of `area` on `reach`. std::nullopt when
/// Clipper2 fails, which on the grid is our bug.
[[nodiscard]] std::optional<bool> ReachesStreet(std::span<const Ring> area,
                                                std::span<const Ring> reach,
                                                double leastM = kMinStreetFrontM);

/// Whether the middle of the edge from `from` to `to` lies inside the land `land`, not on its
/// edges: inside an outer ring and neither inside a hole nor on its edge. Exact.
[[nodiscard]] bool MiddleInsideLand(std::span<const Ring> land, const GridPoint& from,
                                    const GridPoint& to) noexcept;

/// Twice the area that the ring `outline` and the land `land`, an area of outer rings and holes
/// such as StreetLand gives, have in common, in square grid units. std::nullopt when Clipper2
/// fails, which on the grid is our bug.
[[nodiscard]] std::optional<Int128> TwiceSquareGuOnLand(const Ring& outline,
                                                        std::span<const Ring> land);

/// Whether the land of `streets` (StreetLand) covers more than kMaxBuildingOnLandSquareM of one of
/// `buildings`, as CheckLayout counts a Footprint on the land of the streets. Growth asks it of the
/// streets it is about to lay out beside older buildings. std::nullopt when Clipper2 fails, which
/// on the grid is our bug. Preconditions: as for StreetLand.
[[nodiscard]] std::optional<bool> StreetsCoverABuilding(std::span<const Street> streets,
                                                        std::span<const Footprint> buildings);

/// The index of the street whose centre line lies nearest `point`, the first of them when two lie
/// as near; std::nullopt when `streets` is empty.
[[nodiscard]] std::optional<std::size_t> NearestStreet(std::span<const Street> streets,
                                                       const GridPoint& point) noexcept;

} // namespace CityGrammar::Detail
