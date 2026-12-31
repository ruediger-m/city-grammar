#pragma once

#include "Geometry/Grid.hpp"

#include <optional>
#include <span>
#include <vector>

namespace CityGrammar::Detail {

/// The land that `pieces` cover together, as separate areas in the canonical form a Layout keeps:
/// each an outer ring and then its holes, every ring simple, sorted by their outer rings, with no
/// point where a ring runs straight on.
///
/// On a slanted Lot, pieces that were cut along one line meet only up to rounding to the grid. So a
/// gap of up to 2 * kRoundingGu between them is closed, and a strip of land as thin as that, such
/// as one between a building and the edge of its Lot, is left out. Along slanted edges the result
/// may lie a grid unit or two beside the pieces. Along the grid's axes it is exact. Areas that only
/// touch at a point stay apart, and an area that touches itself is split there into simple rings.
/// Where rounding to the grid leaves edges of a ring crossing, as at the tip of a notch that the
/// growing closes, the loops that rounding explains are cut off (CutRoundingLoops), and a ring that
/// is no more than rounding is left out (IsRounding, both in Layout/Rounding.hpp).
///
/// Returns std::nullopt when Clipper2 fails, which on the grid is our bug (Geometry/Clipper.hpp).
/// Preconditions: each piece is a ring of an area, outer rings counter-clockwise and holes
/// clockwise, and every point lies well within the grid limit.
[[nodiscard]] std::optional<std::vector<Rings>> JoinLand(std::span<const Ring> pieces) noexcept;

} // namespace CityGrammar::Detail
