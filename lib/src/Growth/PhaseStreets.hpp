#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"

#include <span>
#include <vector>

// The last corrections to the centre lines of a later Phase, once all of its streets are laid out:
// what rounding to the grid left on them, streets that run on out of the land across each other,
// and streets that go on from older ones at an angle where their corners reach onto older
// buildings. The older streets never change (ADR 0005).

namespace CityGrammar::Detail {

/// Makes each two points next to each other on a street of `round` or `fill` that are
/// WithinRounding one point, in every street of both: the one that a street of `older` holds, else
/// the first; two that older streets hold stay as they are. Rounding leaves such a pair where a new
/// street ends a grid unit beside a corner of the land, and the mitred joins of its land
/// (StreetLand) would make a spike of that tiny segment, as long as the street is wide. A street
/// left with fewer than two points goes.
void MergeNearPoints(std::span<const Street> older, std::vector<Street>& round,
                     std::vector<Street>& fill);

/// Cuts off where a street of `fill` runs on out of the land and meets another street there, as two
/// do that end beside the same corner of the land. That is the first or last segment of a street
/// with more than two points, whose end lies outside every area of `outline` and on no other
/// street, where the segment meets another street of `older`, `round` or `fill`. The streets are
/// cut in order, each against the others as they are by then, so of two that cross only the first
/// is cut. Exact.
void CutCrossingRunOuts(std::span<const Street> older, std::span<const Street> round,
                        std::vector<Street>& fill, std::span<const Rings> outline);

/// Turns each street of `fill` that goes on from the end of a street of `older` at an angle onto
/// the older street's line for the last two of its half widths, where the land of the streets
/// that share that end (StreetLand) would otherwise cover more than kMaxBuildingOnLandSquareM of
/// one of `buildings`, and the turned street doesn't: the corner of the land between the new
/// street and a border street that meets it at a sharp angle there can reach past the older
/// street onto the older Block beside it (#365). "At an angle" means between kStraightOnCosine
/// and kGoesOnCosine. A turn that would meet another street of `older`, `round` or `fill` isn't
/// made. Returns false when Clipper2 fails, which on the grid is our bug.
[[nodiscard]] bool TurnOntoOlderStreets(std::span<const Street> older,
                                        std::span<const Street> round, std::vector<Street>& fill,
                                        std::span<const Footprint> buildings);

/// The least cosine between a new street and the older one it goes on from at which it runs
/// straight on to the older street's end (TurnOntoOlderStreets).
inline constexpr double kStraightOnCosine = 0.996;

/// The least cosine between a new street and an older one for the new one to go on from it at all
/// (TurnOntoOlderStreets): a little below the cosine that kGoesOnDot stands for, the square root of
/// 1 - 0.42², about 0.907.
inline constexpr double kGoesOnCosine = 0.9;

} // namespace CityGrammar::Detail
