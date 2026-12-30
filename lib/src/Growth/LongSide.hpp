#pragma once

#include "Growth/Directions.hpp"
#include "Growth/PieceStreets.hpp"

#include <cstddef>
#include <functional>
#include <span>

// Which direction the long side of the Blocks of a convex piece follows, for
// `grids_between_main_streets` and `cut_in_two`: the one that leaves the fewest pointed Blocks.

namespace CityGrammar::Detail {

/// How long an edge of a piece has to be, in metres, for BestLongSide to try its direction.
inline constexpr double kLongSideEdgeM = 60.0;

/// How much better for each Block another direction has to be than that of the edge named first:
/// in general, and when it is the direction of an edge on a Main Street.
inline constexpr double kLongSideBetter = 0.14;
inline constexpr double kLongSideBetterOnMainStreet = 0.05;

/// The largest cosine of a corner of a Block that BestLongSide counts as sharp: about 50 degrees.
inline constexpr double kSharpCornerCosine = 0.64;

/// How far a point of a Block may lie off the line through its neighbours, in metres, for
/// BestLongSide to drop it before it counts the corners.
inline constexpr double kCornerToleranceM = 6.0;

/// The direction of edge `edge` of `piece`, from point `edge` to the next. Precondition: `edge`
/// indexes an edge.
[[nodiscard]] Direction EdgeDirection(const StreetPiece& piece, std::size_t edge) noexcept;

/// The edge of `piece` whose direction the long side of its Blocks follows best. It tries the
/// direction of `firstEdge` and of every edge longer than kLongSideEdgeM, each direction once:
/// one within about 6 degrees of a direction tried before counts as the same, but one at a right
/// angle to it doesn't, because the rows then run the other way. For each, `layOut` lays out the
/// streets, and of each of its Blocks (PieceStreets::mBlocksM), with every point less than
/// kCornerToleranceM off the line through its neighbours dropped, it counts the corners whose
/// cosine is above kSharpCornerCosine, and one more when the Block has fewer than four corners. The
/// direction with the fewest for each Block wins, where any but that of `firstEdge` counts
/// kLongSideBetter more for each Block, or kLongSideBetterOnMainStreet if `onMainStreetOfEachEdge`
/// says its edge is on a Main Street. The first of them wins when two are as good, and `firstEdge`
/// when no direction gives a Block. Preconditions: `firstEdge` indexes an edge, and
/// `onMainStreetOfEachEdge` has one entry for each.
[[nodiscard]] std::size_t BestLongSide(const StreetPiece& piece, std::size_t firstEdge,
                                       std::span<const bool> onMainStreetOfEachEdge,
                                       const std::function<PieceStreets(const Direction&)>& layOut);

} // namespace CityGrammar::Detail
