#pragma once

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"
#include "Facades/GablesAndRoof.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Facades/ExampleWalls.hpp"
#include "unit/Roofs/SkeletonOutlines.hpp"

#include <CityGrammar/Result.hpp>

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

// Whole buildings with the rules of `buildings` on their walls, gables and roofs, which the tests
// of gables and roofs check and the GLB tool writes side by side.
namespace WholeBuildings {

using CityGrammar::Result;
using CityGrammar::Detail::Building;
using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::Evaluator;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::Place;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RoofKind;
using CityGrammar::Detail::RuleFile;
using ExampleWalls::Heights;

/// The street to the south, and every other edge free.
inline std::vector<EdgeSide> StreetFirst(std::size_t count) {
    std::vector<EdgeSide> sides{EdgeSide::Street};
    sides.resize(count, EdgeSide::Other);
    return sides;
}

/// A row house: the street to the south, shared walls to the east and west, a yard to the north.
inline std::vector<EdgeSide> RowHouse() {
    return {EdgeSide::Street, EdgeSide::SharedWall, EdgeSide::Other, EdgeSide::SharedWall};
}

/// A building on `outline`, from the ground to its eaves at `eavesM`, measured from the origin.
inline Building Make(Ring outline, std::vector<EdgeSide> sides, RoofKind roof, double slope,
                     double eavesM) {
    return {.mOutline = std::move(outline),
            .mSides = std::move(sides),
            .mWallBottomM = 0.0,
            .mEavesM = eavesM,
            .mRoof = roof,
            .mSlope = slope,
            .mParapetM = 0.0,
            .mZero = GridPoint{}};
}

/// The building of the ticket: 10 m along the street, which is to the south, and 8 m deep, with its
/// eaves at 5 m and its ridge along the street.
inline Building TicketBuilding(double slope, RoofKind roof = RoofKind::Gabled) {
    return Make(SkeletonOutlines::Rectangle(0.0, 0.0, 10.0, 8.0), StreetFirst(4), roof, slope, 5.0);
}

/// The heights of the storeys of the building of the ticket: its top storey ends at its eaves.
inline Heights TicketHeights() {
    return {.mBaseM = 0.5, .mGroundFloorM = 3.0, .mStoreyM = 1.5, .mStoreys = 2.0};
}

/// The place of the building numbered `building` on one Lot.
inline Place BuildingPlace(std::size_t building = 0) {
    const std::uint64_t key = CityGrammar::Detail::KeyOfRepeatedPart(0, 0, building);
    return Place{.mBuilding = key, .mPiece = key};
}

/// What MakeGablesAndRoof makes of `building`, whose mesh is `mesh`, with the only District Kind
/// of `file` and a new Evaluator.
inline Result<FacadeMesh> GablesAndRoofOf(const RuleFile& file, const Building& building,
                                          const BuildingMesh& mesh, const FactValues& facts,
                                          const BuildingLook& look,
                                          LevelOfDetail detail = LevelOfDetail::Full,
                                          const Place& place = BuildingPlace()) {
    Evaluator evaluator(file, 0, ExampleWalls::kSeed);
    return CityGrammar::Detail::MakeGablesAndRoof(
        building, mesh, evaluator, file.mDistrictKinds.at(0), facts, look, place, detail);
}

/// A building to look at: its building, the rules of `buildings` and its look.
struct Example {
    std::string mName;
    Building mBuilding;
    std::string mBuildings;
    Heights mHeights;
    BuildingLook mLook;
};

/// The rules of the building of the ticket with 4 dormers at the street and a chimney behind.
inline std::string DormersAndChimney() {
    return "StreetRoof = \"across { repeat 2.5: Dormer }\"\n"
           "CourtyardRoof = \"across { rest: Plain | 2: Chimney | rest: Plain }\"";
}

/// The buildings the GLB tool writes: a tenement with a mansard and a row of dormers, a village
/// house with timber framing in its gables and a chimney, a building with solar panels, and a
/// hipped building with dormers.
inline std::vector<Example> All() {
    std::vector<Example> all;
    BuildingLook slate = ExampleWalls::Look();
    slate.mRoofColour = ExampleWalls::ColourIndex("slate");
    slate.mUpperRoofColour = slate.mRoofColour;
    const Heights tenement{.mBaseM = 0.9, .mGroundFloorM = 3.9, .mStoreyM = 3.5, .mStoreys = 4.0};
    all.push_back(
        {.mName = "tenement with a mansard",
         .mBuilding = Make(SkeletonOutlines::Rectangle(0.0, 0.0, 18.0, 12.5), RowHouse(),
                           RoofKind::Mansard, 1.0, 0.9 + 3.9 + 0.3 + (3.0 * 3.5) + 0.45),
         .mBuildings =
             "StreetWall = \"up { building.base_height + building.ground_floor_height: Ground | "
             "0.3: Band | repeat building.storey_height: Floor | rest: Cornice }\"\n"
             "CourtyardWall = \"up { building.base_height + building.ground_floor_height: Plain | "
             "0.3: Band | repeat building.storey_height: Floor | rest: Plain }\"\n"
             "Ground = \"across { repeat 2.7: Window | 3.6: Gateway | repeat 2.7: Window }\"\n"
             "Floor = \"across { repeat 2.7: Window }\"\n"
             "StreetRoof = \"across { repeat 2.7: Dormer }\"\n"
             "CourtyardRoof = \"across { 3: Plain | 2: Chimney | rest: Plain | 2: Chimney | 3: "
             "Plain }\"",
         .mHeights = tenement,
         .mLook = slate});
    all.push_back(
        {.mName = "village house",
         .mBuilding = Make(SkeletonOutlines::Rectangle(0.0, 0.0, 12.0, 9.0), StreetFirst(4),
                           RoofKind::Gabled, 1.0, 0.4 + 2.8 + 2.7),
         .mBuildings =
             "StreetWall = \"up { building.base_height + building.ground_floor_height: Ground | "
             "rest: Upper }\"\n"
             "CourtyardWall = \"up { building.base_height + building.ground_floor_height: Plain | "
             "rest: Upper }\"\n"
             "Ground = \"across { repeat 2.4: ShutteredWindow | 2.2: Door | repeat 2.4: "
             "ShutteredWindow }\"\n"
             "Upper = \"across { 1.4: TimberWall | repeat 1.8: TimberWindow | 1.4: TimberWall }\"\n"
             "Gable = \"up { 2.4: Upper | rest: TimberWall }\"\n"
             "CourtyardRoof = \"across { rest: Plain | 2: Chimney | 2: Plain }\"",
         .mHeights = {.mBaseM = 0.4, .mGroundFloorM = 2.8, .mStoreyM = 2.7, .mStoreys = 2.0},
         .mLook = ExampleWalls::Look("dark_frame", 0.9, 1.2, 0.8)});
    all.push_back({.mName = "building with solar panels",
                   .mBuilding = TicketBuilding(0.75),
                   .mBuildings = "StreetWall = \"up { 0.5: Plain | 3: Ground | rest: Floor }\"\n"
                                 "Ground = \"across { repeat 2.5: Window }\"\n"
                                 "Floor = \"across { repeat 2.5: Window }\"\n"
                                 "Gable = \"up { 2.4: Attic | rest: Plain }\"\n"
                                 "Attic = \"across { rest: Plain | 2: Window | rest: Plain }\"\n"
                                 "StreetRoof = \"SolarPanels\"\n"
                                 "CourtyardRoof = \"SolarPanels\"",
                   .mHeights = TicketHeights(),
                   .mLook = ExampleWalls::Look("white_frame", 0.9, 1.25, 0.75)});
    all.push_back(
        {.mName = "hipped building with dormers",
         .mBuilding = Make(SkeletonOutlines::Rectangle(0.0, 0.0, 12.0, 10.0), StreetFirst(4),
                           RoofKind::Hipped, 0.9, 6.5),
         .mBuildings = "StreetWall = \"up { 0.5: Plain | 3: Ground | rest: Floor }\"\n"
                       "Ground = \"across { repeat 2.5: Window }\"\n"
                       "Floor = \"across { repeat 2.5: Window }\"\n"
                       "StreetRoof = \"across { repeat 2.5: Dormer }\"\n"
                       "CourtyardRoof = \"across { rest: Plain | 2: Chimney | rest: "
                       "Plain }\"",
         .mHeights = {.mBaseM = 0.5, .mGroundFloorM = 3.0, .mStoreyM = 3.0, .mStoreys = 2.0},
         .mLook = ExampleWalls::Look("white_frame", 1.0, 1.4, 0.85)});
    return all;
}

} // namespace WholeBuildings
