#pragma once

#include "Geometry/Grid.hpp"
#include "Growth/Directions.hpp"

#include <cstdint>
#include <vector>

// The Centre of a first Phase that grows as a later one (GrowFirstPhaseAsLater in
// Growth/LaterPhase.hpp): the directions of its Main Streets and the square round it. Directions
// come from Turn and Rotate, with square roots alone, never from angles (ADR 0001). Every random
// value comes from Hash(seed, StreamId::Growth, Phase 0, GrowthRoll, ...).

namespace CityGrammar::Detail {

/// The side of the square round the Centre, in metres.
inline constexpr double kCentreSquareSideM = 80.0;

/// The Centre of a first Phase that grows as a later one, as it is sketched.
struct CentreSquareSketch {
    /// The directions of its Main Streets from the Centre, counter-clockwise from the first.
    std::vector<Direction> mStreets = {};
    /// The square round the Centre, kCentreSquareSideM on each side, lined up with the first Main
    /// Street: one ring, counter-clockwise and canonical, its corners rounded to the grid.
    Ring mSquare = {};
};

/// The Centre at `centre` of a first Phase that grows as a later one, with every random value from
/// `seed`:
/// - Four or five Main Streets, as GrowthRoll::CentreStreetCount decides, below a half four.
/// - Their directions spread evenly, 90 or 72 degrees apart, counter-clockwise from the one that
///   PickDirection gives for GrowthRoll::CentreStreetsDirection over the whole circle. 72 degrees
///   is the direction ((sqrt 5 - 1) / 4, sqrt(10 + 2 sqrt 5) / 4), which Rotate turns by.
/// - Each turned by up to a quarter of the gap to the next one, either way, as
///   GrowthRoll::CentreStreetTurn decides for it: by Turn, with a part up to tan 22.5 degrees =
///   sqrt 2 - 1, or tan 18 degrees = sqrt(1 - 2 / sqrt 5).
/// - The square: kCentreSquareSideM on each side round the Centre, its sides along and across the
///   first Main Street once it is turned.
/// Precondition: the square lies within the grid limit.
[[nodiscard]] CentreSquareSketch SketchCentreSquare(std::uint64_t seed, const GridPoint& centre);

} // namespace CityGrammar::Detail
