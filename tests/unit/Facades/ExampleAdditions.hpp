#pragma once

#include "Buildings/BuildingMesh.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "unit/Buildings/ExampleBuildings.hpp"
#include "unit/Facades/ExampleWalls.hpp"
#include "unit/Facades/WholeBuildings.hpp"
#include "unit/Roofs/SkeletonOutlines.hpp"

#include <string>
#include <utility>
#include <vector>

// Buildings with eaves, a plinth and a floor that is set back, which the tests of
// MakeBuildingAdditions check and the GLB tool writes side by side.
namespace ExampleAdditions {

using CityGrammar::Detail::Building;
using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::RoofKind;

/// The look of the tests: cream walls, a red roof whose upper part is slate, eaves `overhangM`
/// out, a plinth `plinthM` high and a floor set back by `setBackM`.
inline BuildingLook Look(double overhangM = 0.35, double plinthM = 0.0, double setBackM = 0.0) {
    BuildingLook look = ExampleWalls::Look();
    look.mUpperRoofColour = ExampleWalls::ColourIndex("slate");
    look.mEavesOverhangM = overhangM;
    look.mPlinthHeightM = plinthM;
    look.mSetBackFloorM = setBackM;
    return look;
}

/// The house of the ticket: 10 m along the street, which is to the south, 8 m deep, its eaves at
/// 5 m, and a gabled roof with a slope of 1.05 whose ridge runs along the street.
inline Building House(RoofKind roof = RoofKind::Gabled, double slope = 1.05) {
    return WholeBuildings::TicketBuilding(slope, roof);
}

/// The L of the skeleton's corpus, 30 m by 20 m with arms 10 m wide, its first edge at the street,
/// its eaves at 5 m.
inline Building LHouse(RoofKind roof = RoofKind::Hipped) {
    return WholeBuildings::Make(SkeletonOutlines::LShape(10, 10), ExampleBuildings::StreetFirst(6),
                                roof, 1.05, 5.0);
}

/// A house of 18 m by 12 m with a flat roof and its eaves at 14 m, the street to the south, with
/// shared walls on its short sides or not.
inline Building FlatHouse(bool sharedWalls) {
    const EdgeSide shortSide = sharedWalls ? EdgeSide::SharedWall : EdgeSide::Other;
    return WholeBuildings::Make(SkeletonOutlines::Rectangle(0.0, 0.0, 18.0, 12.0),
                                {EdgeSide::Street, shortSide, EdgeSide::Other, shortSide},
                                RoofKind::Flat, 1.0, 14.0);
}

/// A building to look at, with its look.
struct Example {
    std::string mName;
    Building mBuilding;
    BuildingLook mLook;
};

/// The buildings the GLB tool writes: the house of the ticket with each of the five roofs, an L,
/// and a house with a floor that is set back, each with a plinth of 0.55 m.
inline std::vector<Example> All() {
    std::vector<Example> all;
    const BuildingLook look = Look(0.35, 0.55);
    for (const auto& [name, roof] :
         {std::pair{"flat", RoofKind::Flat}, std::pair{"gabled", RoofKind::Gabled},
          std::pair{"hipped", RoofKind::Hipped}, std::pair{"mansard", RoofKind::Mansard},
          std::pair{"steep to the street", RoofKind::SteepToStreet}}) {
        all.push_back({.mName = name, .mBuilding = House(roof), .mLook = look});
    }
    all.push_back({.mName = "L", .mBuilding = LHouse(), .mLook = look});
    all.push_back({.mName = "floor that is set back",
                   .mBuilding = FlatHouse(false),
                   .mLook = Look(0.35, 0.55, 2.2)});
    return all;
}

} // namespace ExampleAdditions
