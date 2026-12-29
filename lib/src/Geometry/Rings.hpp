#pragma once

#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"

namespace CityGrammar::Detail {

/// Twice a ring's signed area, in square grid units: positive when it runs counter-clockwise.
/// Exact: each term is twice a triangle's area from the first point, at most 2^62, so the sum of
/// fewer than 2^64 of them fits in Int128. Precondition: every point lies within the grid limit.
[[nodiscard]] Int128 TwiceSignedArea(const Ring& ring) noexcept;

/// Drops the points where a ring runs straight on, or turns straight back, until none is left or
/// fewer than three points are. Clipper2 keeps such points where the pieces it joined or cut met,
/// so they would show how a region was made. Exact. Precondition: every point lies within the grid
/// limit.
void DropStraightPoints(Ring& ring);

/// Puts rings into the canonical form that the Layout keeps of Clipper2's output, so that how
/// Clipper2 orders its work never shows (ADR 0001):
/// - each ring loses repeated consecutive points, and a ring left with fewer than three goes;
/// - each ring starts at its lowest point in grid order, lowest north and then lowest east;
/// - the rings are sorted by their first points.
///
/// Where a ring passes its lowest point twice, it starts at the visit whose points then run
/// lowest, and rings that start at the same point are sorted by their following points, so the
/// order is total. Each ring keeps its orientation, which says whether it is an outer ring,
/// counter-clockwise, or a hole, clockwise: Clipper2 winds them so.
void MakeCanonical(Rings& rings);

/// Puts one area, its outer ring first and then its holes, into the canonical form a Layout keeps
/// of a piece: the outer ring stays first, canonical by itself, and the holes follow it,
/// canonical among themselves (MakeCanonical). When the outer ring goes, the area is left empty.
void MakeCanonicalArea(Rings& area);

/// Drops the straight points of every ring of `area` (DropStraightPoints), where the pieces that
/// Clipper2 joined or cut met, and puts it back into canonical form (MakeCanonicalArea), since
/// dropping a ring's lowest point moves its start. When the outer ring goes, the area is left
/// empty. Precondition: every point lies within the grid limit.
void TidyArea(Rings& area);

} // namespace CityGrammar::Detail
