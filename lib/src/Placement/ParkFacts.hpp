#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/BlockSides.hpp"
#include "Layout/Layout.hpp"

// The fact `street.park` of Placement (#369): whether an edge of the land that a rule works on, a
// Lot's front or a side of a ring of `around`, lies along a side of its Block that faces a park
// (Layout/BlockSides.hpp).

namespace CityGrammar::Detail {

/// How near the middle of an edge has to lie to a side of its Block, in metres, for EdgeFacesPark
/// to take that side.
inline constexpr double kOnBlockSideM = 1.0;

/// Whether the edge from `from` to `to` faces a park: of the sides of the Block with the area
/// `blockArea` and the sides `sides` (FindBlockSides), the one nearest the middle of the edge, the
/// first of those as near, lies less than kOnBlockSideM from it and faces a park
/// (SideFaces::Park). The middle is rounded to the grid, and the rest decided exactly. false when
/// `sides` doesn't have a side for each edge of `blockArea`, as for a Block that FindBlockSides
/// didn't see.
[[nodiscard]] bool EdgeFacesPark(const Rings& blockArea, const SidesOfBlock& sides,
                                 const GridPoint& from, const GridPoint& to) noexcept;

} // namespace CityGrammar::Detail
