#pragma once

#include "Geometry/Grid.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Layout/Layout.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// A first Phase beside the river: what it gives up of its District and its streets to the river's
// land and what lies behind it, and how much of its streets is left. Every decision on the grid is
// exact (ADR 0001): where a street meets the edge of the land it keeps out of, and on which side
// of it each piece lies.

namespace CityGrammar::Detail {

/// How far a street keeps from the river's land beyond its half width, in metres, so that the land
/// of its flat end and of the corners where it meets other streets stays out of it.
inline constexpr double kStreetClearOfBankM = 1.0;

/// How far the District stops short of the ends of the widest streets that the river cuts, in
/// metres, so that each of them runs across its edge.
inline constexpr double kDistrictShortOfStreetEndsM = 2.0;

/// Parts of the District narrower than twice this, in metres, are left out where the river cuts
/// it: the needles and slivers that the cut leaves along the Bank.
inline constexpr double kBankSliverM = 8.0;

/// Pieces of a street shorter than this, in metres, that a cut leaves are left out.
inline constexpr double kLeastStreetPieceM = 1.0;

/// The pieces of `path`, each at least two points, without two the same one after the other, that
/// lie outside `area` (an area of outer rings and holes in canonical form), or inside it when
/// `inside`; a piece on its edge counts as inside `area` in neither case. Where the path crosses an
/// edge of `area`, the crossing point is rounded to the grid (IntersectSegments). The pieces are in
/// order along `path`. Precondition: every point lies within the grid limit.
[[nodiscard]] std::vector<Path> PathPieces(const Path& path, std::span<const Ring> area,
                                           bool inside);

/// The street front of the land of a District, in metres: of `outline` without the land of
/// `streets` (StreetLand) and `amenities`, the edges whose middles lie on the land of the streets
/// grown by kStreetReachGu (StreetFrontM), as Lots find their street front. Returns std::nullopt
/// when Clipper2 fails, which on the grid is our bug. Preconditions: those of StreetLand, and
/// `outline` and `amenities` are in canonical form.
[[nodiscard]] std::optional<double> DistrictFrontM(std::span<const Street> streets,
                                                   const Rings& outline, const Rings& amenities);

/// What the river leaves of a first Phase.
struct BesideRiver {
    /// The District's outline on the Centre's side.
    Rings mOutline = {};
    /// The streets that are left, in their order, a street that the river cuts into several pieces
    /// as several streets, in order along it.
    std::vector<Street> mStreets = {};
    /// Whether the river took anything of the District or of a street.
    bool mChanged = false;
};

/// What `river`, laid out by LayRiverAndRailway, leaves of a first Phase whose District has
/// `outline`, whose streets are `streets` and whose Centre is `centre`:
/// - The land given up is the river's land, the water and the Bank on both sides, and everything
///   behind it, as CutByLines takes it. The District gives it up grown by the largest half width of
///   `streets`, kStreetClearOfBankM and kDistrictShortOfStreetEndsM, so that every street that the
///   cut ends runs across the District's edge. It keeps the part of the rest of its outline that
///   holds the Centre, or else the largest. Of that, parts narrower than twice kBankSliverM are
///   left out: it is shrunk by kBankSliverM and grown back by as much, with mitred corners, and
///   again only the part with the Centre, or else the largest, stays.
/// - A street ends kStreetClearOfBankM beyond its half width before the land given up (PathPieces),
///   and pieces shorter than kLeastStreetPieceM go. Of the pieces left, those that aren't joined to
///   the street nearest the Centre (NearestStreet), by shared points through other pieces, go too.
/// When the land given up touches neither the outline nor a street, everything stays as it is.
/// Returns std::nullopt when Clipper2 fails, which on the grid is our bug. Preconditions: `outline`
/// is in canonical form, every street meets the preconditions of StreetLand, and everything lies
/// within about kLineReachM of the Centre.
[[nodiscard]] std::optional<BesideRiver> CutAtRiver(const Line& river, const Rings& outline,
                                                    std::span<const Street> streets,
                                                    const GridPoint& centre);

} // namespace CityGrammar::Detail
