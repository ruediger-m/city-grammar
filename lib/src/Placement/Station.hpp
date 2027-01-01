#pragma once

#include "Growth/StationPlace.hpp"
#include "Layout/Layout.hpp"

#include <array>
#include <cstdint>

// The station in the Layout: its square as a Block with one Lot, its building, the row of trees
// along the front of the square and, on a large square, two greens. Its place comes from
// PlaceStation (Growth/StationPlace.hpp); what stands on it is measured from the middle of the
// place, along the railway and away from it, in metres, and rounded to the grid. The trees draw
// their crowns and models from Hash(seed, StreamId::Trees, TreeSite::Station, Block, tree,
// TreeRoll) (ADR 0001).

namespace CityGrammar::Detail {

/// The station's building: a Main Building of kStationStoreys storeys, with the heights of its
/// base, its ground floor and each storey above in metres, and a hipped roof of the slope
/// kStationRoofPitch. Its eaves lie at 9.6 m.
inline constexpr std::int32_t kStationStoreys = 2;
inline constexpr double kStationBaseM = 1.0;
inline constexpr double kStationGroundFloorM = 4.4;
inline constexpr double kStationStoreyM = 4.2;
inline constexpr double kStationRoofPitch = 0.8;

/// The row of trees along the front of the square: kStationTreesInsideM inside it, and on both
/// sides of the middle of the place, as far along the railway as kSmallStationTreesM say on the
/// small square and kLargeStationTreesM on the large one.
inline constexpr double kStationTreesInsideM = 8.0;
inline constexpr std::array<double, 2> kSmallStationTreesM = {10.0, 20.0};
inline constexpr std::array<double, 4> kLargeStationTreesM = {8.0, 18.0, 28.0, 38.0};

/// A tree of the station stands at least kStationTreeFromEdgeM inside the square and
/// kStationTreeFromBuildingM from every building.
inline constexpr double kStationTreeFromEdgeM = 1.0;
inline constexpr double kStationTreeFromBuildingM = 4.0;

/// The two greens of the large square: on both sides of the middle of the place, from
/// kStationGreenFromM to kStationGreenToM along the railway, and away from it from
/// kStationGreenNearM, or kStationGreenBeforeBuildingM in front of the building where that is
/// further, to kStationGreenFarM.
inline constexpr double kStationGreenFromM = 14.0;
inline constexpr double kStationGreenToM = 39.0;
inline constexpr double kStationGreenNearM = 19.5;
inline constexpr double kStationGreenFarM = 46.0;
inline constexpr double kStationGreenBeforeBuildingM = 4.0;

/// Takes the station at `place`, whose square has the size `square`, over into `layout`, in
/// District `district`, and adds at the end of each list (ADR 0005):
/// - a Block of the Amenity station, of StationPlace::mSquare, the building's land included;
/// - one Lot of the same Amenity that takes the whole Block;
/// - its building, a Main Building of StationPlace::mBuilding, in canonical form, on that Lot:
///   kStationStoreys storeys, the heights above, a hipped roof of kStationRoofPitch, its front
///   facing the street and every other wall the courtyard, no wall shared, and no rule that placed
///   it;
/// - on the large square the two greens, as open land of the kind Green of the Lot, the one
///   against the railway's direction first;
/// - the trees along the front, against the railway's direction first, each where it stands, as
///   TreePlanter::Plant says, inside the square and clear of the buildings; each draws its crown
///   and model as the other trees do, with `seed`;
/// - and Layout::mStation, which names the Lot, the front's edge of the building and
///   StationPlace::mMiddle.
/// A Layout that has a station already keeps it, and nothing is added. Preconditions: `place` comes
/// from PlaceStation for the railway of `layout` with `square`, and `district` indexes a District
/// of `layout`.
void TakeOverStation(Layout& layout, const StationPlace& place, StationSquare square,
                     std::uint32_t district, std::uint64_t seed);

} // namespace CityGrammar::Detail
