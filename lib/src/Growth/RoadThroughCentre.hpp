#pragma once

#include "Geometry/Grid.hpp"
#include "Growth/Directions.hpp"
#include "Growth/MainStreets.hpp"
#include "Growth/PhaseOutline.hpp"
#include "Layout/Layout.hpp"

#include <CityGrammar/Result.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// A first Phase of the village edge, whose District Kinds all lay out `plain_rows`, grows along one
// Main Street through the Centre (GrowFirstPhaseAsLater in Growth/LaterPhase.hpp): the road, its
// outline and the land on both sides of it. The sketch is in metres, with doubles, and every point
// is on the grid as soon as it is decided (ADR 0009). Directions come from PickDirection and Turn,
// with square roots alone, never from angles (ADR 0001). Every random value comes from
// Hash(seed, StreamId::Growth, Phase 0, GrowthRoll, ...). Nothing of the Layout changes (ADR 0005).

namespace CityGrammar::Detail {

/// How much longer the outline is along the road than across it.
inline constexpr double kRoadOutlineLong = 1.5;

/// How many points the outline has, one every 30 degrees of its ellipse, before its dents are
/// left out.
inline constexpr std::size_t kRoadOutlinePoints = 12;

/// How far each arm of the road is planned from the Centre, in metres: further than any outline
/// reaches with its road through the fields.
inline constexpr double kRoadWayM = 20'000.0;

/// The road through the Centre and the shape of the land round it, which don't depend on the size.
struct RoadSketch {
    /// The directions of the two arms of the road from the Centre, counter-clockwise from east.
    std::array<Direction, 2> mArms = {};
    /// The direction along the outline: halfway between the first arm and the opposite of the
    /// second.
    Direction mAlong = {};
    /// The corners of the outline of 1 square metre round the Centre, counter-clockwise, in metres
    /// from the Centre: its convex hull, without the points that lie inside it.
    std::vector<PointM> mUnitOutline = {};
};

/// The road through the Centre of a first Phase of the village edge, with every random value from
/// `seed`:
/// - One arm leaves the Centre in the direction that PickDirection gives for
///   GrowthRoll::RoadDirection over the whole circle. The other leaves it the opposite way, turned
///   by up to 15 degrees either way, as GrowthRoll::RoadBend decides: by Turn, with a part up to
///   tan 15 degrees = 2 - sqrt 3. So the road bends a little at the Centre.
/// - The outline: an ellipse round the Centre, kRoadOutlineLong times as long along the road
///   (RoadSketch::mAlong) as across it, with kRoadOutlinePoints points at the directions of every
///   second step of the table round the circle (DirectionRoundCircle 1, 3, ... 23), each moved in
///   or out by up to kEdgeMoves of its distance from the Centre, as GrowthRoll::RoadEdge decides
///   for it, as the edge of a later Phase moves. Of those, the points that lie inside the line
///   through their neighbours are left out, until none does, so that the outline has no inward
///   corner for a street to cut. The land on the inner side of the bend still has one at the
///   Centre, where FillLand cuts it.
[[nodiscard]] RoadSketch SketchRoad(std::uint64_t seed);

/// The Main Streets of `road` through `centre`, `widthM` wide, for TryLayout in
/// Growth/LaterPhase.cpp: the two arms in the order of RoadSketch::mArms, each a
/// MainStreetStart::NewRoad whose way runs from the Centre kRoadWayM straight on. The one road is
/// two Main Streets that meet at the Centre, because every Main Street runs outwards: a later
/// Phase takes each over from its last point.
[[nodiscard]] LaterMainStreets RoadMainStreets(const RoadSketch& road, const GridPoint& centre,
                                               double widthM);

/// The land of a first Phase along `road`, whose Main Streets are `mainStreets` (RoadMainStreets),
/// for the land that `request` asks for:
/// - The outline: RoadSketch::mUnitOutline scaled round the Centre so that it gives the land asked
///   for, its corners rounded to the grid.
/// - The tips: where each arm crosses the outline, rounded to the grid.
/// - Two sides, a full ring: side 0 from the Centre out along the first arm, round the outline
///   counter-clockwise to the tip of the second arm and back to the Centre, side 1 the rest. Their
///   edges along the arms are Main Streets, those along the outline have no street.
/// - Its streets: each arm from the Centre to its tip, as wide as the Main Streets.
/// Returns ErrorCode::OutOfRange when the land asked for is so large that the outline reaches
/// beyond kRoadWayM less kFieldRoadM. Precondition: the land asked for is above 0.
[[nodiscard]] Result<PhaseOutline> OutlineAlongRoad(const RoadSketch& road,
                                                    const LaterMainStreets& mainStreets,
                                                    const OutlineRequest& request) noexcept;

} // namespace CityGrammar::Detail
