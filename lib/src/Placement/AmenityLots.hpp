#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Placement/LotFrame.hpp"

#include <cstdint>
#include <optional>
#include <vector>

// What the Amenities of the Centre and those of later Phases lay out alike: open land on a Block,
// and a Lot at an edge with a street.

namespace CityGrammar::Detail {

/// How far beyond the street edge the rectangle of a Lot at an edge (LotAtEdge) reaches before it
/// is cut to its land, in metres, so that the cut, not rounding, gives that edge.
inline constexpr double kLotBeyondEdgeM = 1.0;

/// Adds each of `pieces`, tidied (TidyArea), as open land of `kind` on Block `block` of `layout`,
/// of no Lot, at the end of Layout::mOpenLand, in their order. A piece that tidying leaves empty
/// is left out.
void AddOpenLand(Layout& layout, std::uint32_t block, OpenLandKind kind, std::vector<Rings> pieces);

/// The Lot at the front edge of `frame`, a frame of an edge of the outer ring of `land`
/// (FrameOfEdge): the rectangle from `leftM` to `rightM` along `across`, and from
/// kLotBeyondEdgeM before the edge to `lengthM` behind it, cut to `land`, the largest piece
/// of it (Largest). The rectangle reaches beyond the edge so that the cut, not rounding, gives
/// that side. Empty when nothing is left, or less than `leastSquareM` square metres;
/// std::nullopt when Clipper2 failed, which on the grid is our bug. Positions are in metres in
/// `frame`, and the corners are rounded to the grid by LotFrame::ToGrid.
[[nodiscard]] std::optional<Rings> LotAtEdge(const Rings& land, const LotFrame& frame, double leftM,
                                             double rightM, double lengthM, double leastSquareM);

} // namespace CityGrammar::Detail
