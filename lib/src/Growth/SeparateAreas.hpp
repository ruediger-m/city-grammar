#pragma once

#include "Geometry/Grid.hpp"

#include <vector>

// The areas that a later Phase writes, its Districts and its green, as simple rings. Clipper2 may
// give one ring for two parts that touch at a point, and rounding to the grid may leave a hair or
// make a ring meet itself.

namespace CityGrammar::Detail {

/// The least area of a part that SeparateAreas keeps, in square metres: what is smaller is a sliver
/// that rounding left where Clipper2 joined pieces.
inline constexpr double kLeastDistrictPartSquareM = 1.0;

/// `area`, one or more outer rings and their holes, as areas whose rings pass no point twice, each
/// in canonical form, an outer ring first and then the holes inside it:
/// - Hairs go: a corner whose neighbours lie no more than kRoundingGu apart on each axis
///   (WithinRounding) is the tip of a spike that rounding to the grid left, as where the land of a
///   piece runs out to a point and back. It goes with the second neighbour.
/// - A ring that passes a point twice, or meets itself, becomes several, of which those under
///   kLeastDistrictPartSquareM go.
/// - Each hole goes to the outer ring that holds the most of its points inside, the first of those:
///   where a hole touches its outer ring, rounding can leave a corner of it just outside. A hole
///   with no point inside any outer ring goes to the first that holds all its points on its edges,
///   as one whose corners all touch its outer ring. Any other hole goes.
[[nodiscard]] std::vector<Rings> SeparateAreas(const Rings& area);

} // namespace CityGrammar::Detail
