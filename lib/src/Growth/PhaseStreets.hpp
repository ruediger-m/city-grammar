#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"

#include <span>
#include <vector>

// The last corrections to the centre lines of a later Phase, once all of its streets are laid out:
// what rounding to the grid left on them, and streets that run on out of the land across each
// other. The older streets never change (ADR 0005).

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

} // namespace CityGrammar::Detail
