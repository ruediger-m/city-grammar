#pragma once

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"
#include "Facades/GablesAndRoof.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Colours.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Buildings/ExampleBuildings.hpp"
#include "unit/Facades/ExampleWalls.hpp"
#include "unit/Roofs/SkeletonOutlines.hpp"

#include <CityGrammar/Result.hpp>

#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Whole buildings with the rules of `buildings` on their walls, gables and roofs, which the tests
// of gables and roofs and of whole buildings check and the GLB tool writes side by side.
namespace WholeBuildings {

using CityGrammar::Result;
using CityGrammar::Detail::Building;
using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::Evaluator;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::Place;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RoofKind;
using CityGrammar::Detail::RuleFile;
using ExampleWalls::Heights;

using ExampleBuildings::kRowHouse;
using ExampleBuildings::StreetFirst;

/// A building on `outline`, from the ground to its eaves at `eavesM`, measured from the origin.
inline Building Make(Ring outline, std::vector<EdgeSide> sides, RoofKind roof, double slope,
                     double eavesM) {
    Building building = ExampleBuildings::Make(std::move(outline), std::move(sides), roof, slope);
    building.mEavesM = eavesM;
    return building;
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
    /// Its fact `building.part`.
    std::string mPart = "main_building";
    /// Whether it has the turret of an old town hall.
    bool mTownHallTurret = false;
};

/// The keys of `buildings` that give a building `look` when MakeWholeBuilding works it out: its
/// colours and windows, and its eaves, plinth and floor that is set back where they are above 0.
/// Where they are 0, the District Kind says nothing, and WorkOutBuildingLook gives what it gives
/// then.
inline std::string LookKeys(const BuildingLook& look) {
    const auto name = [](std::size_t colour) {
        return "\"" + std::string(CityGrammar::Detail::Colours()[colour].mName) + "\"\n";
    };
    std::string keys = "wall_colour = " + name(look.mWallColour) +
                       "ground_floor_colour = " + name(look.mGroundFloorColour) +
                       "roof_colour = " + name(look.mRoofColour) +
                       "upper_roof_colour = " + name(look.mUpperRoofColour) +
                       "frame_colour = " + name(look.mFrameColour);
    const auto size = [&keys](std::string_view key, double valueM, bool always) {
        if (always || valueM > 0.0) {
            keys += std::format("{} = {}\n", key, valueM);
        }
    };
    size("window_width", look.mWindowWidthM, true);
    size("window_height", look.mWindowHeightM, true);
    size("window_sill", look.mWindowSillM, true);
    size("eaves_overhang", look.mEavesOverhangM, false);
    size("plinth_height", look.mPlinthHeightM, false);
    size("set_back_floor", look.mSetBackFloorM, false);
    return keys;
}

/// The rules of `buildings` of an example for MakeWholeBuilding: its rules and the keys of its
/// look.
inline std::string RulesOf(const Example& example) {
    return example.mBuildings + "\n" + LookKeys(example.mLook);
}

/// The facts of an example's whole building: those of its heights, with its roof and its part.
inline FactValues FactsOf(const Example& example) {
    FactValues facts = ExampleWalls::BuildingFacts(example.mHeights);
    facts.Set("building.roof", std::string(CityGrammar::Detail::RoofName(example.mBuilding.mRoof)));
    facts.Set("building.part", example.mPart);
    return facts;
}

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
         .mBuilding = Make(SkeletonOutlines::Rectangle(0.0, 0.0, 18.0, 12.5), kRowHouse,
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

/// The buildings that only the whole buildings have: a tenement with bays and a stone ground floor
/// between two neighbours, an old town house with timber framing, a town hall with its turret, a
/// shed, a garage, and a house with a floor that is set back.
inline std::vector<Example> More() {
    std::vector<Example> more;
    BuildingLook stone = ExampleWalls::Look();
    stone.mWallColour = ExampleWalls::ColourIndex("ochre");
    stone.mGroundFloorColour = ExampleWalls::ColourIndex("stone");
    stone.mRoofColour = ExampleWalls::ColourIndex("slate");
    stone.mUpperRoofColour = ExampleWalls::ColourIndex("tin");
    const ExampleWalls::Example bays = ExampleWalls::TenementWithBays();
    more.push_back(
        {.mName = "tenement with bays between neighbours",
         .mBuilding = Make(SkeletonOutlines::Rectangle(0.0, 0.0, 18.0, 12.5), kRowHouse,
                           RoofKind::Mansard, 1.0, bays.mEavesM),
         .mBuildings = bays.mBuildings +
                       "\nCourtyardWall = \"up { building.base_height + "
                       "building.ground_floor_height: Plain | repeat building.storey_height: "
                       "Floor | rest: Plain }\"\n"
                       "StreetRoof = \"across { repeat 3: Dormer }\"",
         .mHeights = bays.mHeights,
         .mLook = stone});
    BuildingLook timber = ExampleWalls::Look("dark_frame", 0.9, 1.2, 0.8);
    timber.mWallColour = ExampleWalls::ColourIndex("white");
    timber.mGroundFloorColour = ExampleWalls::ColourIndex("sand");
    timber.mRoofColour = ExampleWalls::ColourIndex("red_brown");
    timber.mUpperRoofColour = timber.mRoofColour;
    more.push_back(
        {.mName = "old town house with timber framing",
         .mBuilding = Make(SkeletonOutlines::Rectangle(0.0, 0.0, 9.0, 12.0), StreetFirst(4),
                           RoofKind::Gabled, 1.4, 0.4 + 2.8 + (2.0 * 2.7)),
         .mBuildings =
             "StreetWall = \"up { building.base_height + building.ground_floor_height: Ground | "
             "rest: Upper }\"\n"
             "CourtyardWall = \"up { building.base_height + building.ground_floor_height: Plain "
             "| rest: Upper }\"\n"
             "Ground = \"across { 1.2: Plain | 2.2: Door | repeat 2.4: ShutteredWindow }\"\n"
             "Upper = \"up { repeat building.storey_height: Floor | rest: Plain }\"\n"
             "Floor = \"across { 1.2: TimberWall | repeat 1.8: TimberWindow | 1.2: TimberWall "
             "}\"\n"
             "Gable = \"up { 2.4: Floor | rest: TimberWall }\"\n"
             "CourtyardRoof = \"across { rest: Plain | 2: Chimney | 2: Plain }\"",
         .mHeights = {.mBaseM = 0.4, .mGroundFloorM = 2.8, .mStoreyM = 2.7, .mStoreys = 3.0},
         .mLook = timber});
    BuildingLook townHall = ExampleWalls::Look("white_frame", 1.3, 2.4, 0.9);
    townHall.mWallColour = ExampleWalls::ColourIndex("ochre");
    townHall.mGroundFloorColour = townHall.mWallColour;
    townHall.mRoofColour = ExampleWalls::ColourIndex("red_brown");
    townHall.mUpperRoofColour = townHall.mRoofColour;
    more.push_back(
        {.mName = "town hall with its turret",
         .mBuilding = Make(SkeletonOutlines::Rectangle(0.0, 0.0, 20.0, 12.0), StreetFirst(4),
                           RoofKind::Gabled, 1.0, 10.0),
         .mBuildings =
             "StreetWall = \"up { building.base_height + building.ground_floor_height: Ground | "
             "0.3: Band | repeat building.storey_height: Floor | rest: Cornice }\"\n"
             "Ground = \"across { repeat 3: Window | 4: Gateway | repeat 3: Window }\"\n"
             "Floor = \"across { repeat 3: Window }\"",
         .mHeights = {.mBaseM = 0.6, .mGroundFloorM = 4.4, .mStoreyM = 4.2, .mStoreys = 2.0},
         .mLook = townHall,
         .mTownHallTurret = true});
    // A shed and a garage, whose rules of `buildings` are left out.
    const std::string ignored = "StreetWall = \"across { repeat 1: Window }\"\n"
                                "CourtyardWall = \"across { repeat 1: Window }\"\n"
                                "Gable = \"Window\"\nStreetRoof = \"Chimney\"\n"
                                "CourtyardRoof = \"Chimney\"";
    BuildingLook wood = ExampleWalls::Look();
    wood.mWallColour = ExampleWalls::ColourIndex("brown_wood");
    wood.mGroundFloorColour = wood.mWallColour;
    more.push_back(
        {.mName = "shed",
         .mBuilding = Make(SkeletonOutlines::Rectangle(0.0, 0.0, 4.0, 3.0), StreetFirst(4),
                           RoofKind::Gabled, 0.6, 2.6),
         .mBuildings = ignored,
         .mHeights = {.mBaseM = 0.0, .mGroundFloorM = 2.6, .mStoreyM = 2.6, .mStoreys = 1.0},
         .mLook = wood,
         .mPart = "shed"});
    BuildingLook garage = ExampleWalls::Look();
    garage.mWallColour = ExampleWalls::ColourIndex("grey");
    garage.mGroundFloorColour = garage.mWallColour;
    garage.mRoofColour = ExampleWalls::ColourIndex("tar");
    garage.mUpperRoofColour = garage.mRoofColour;
    more.push_back(
        {.mName = "garage",
         .mBuilding = Make(SkeletonOutlines::Rectangle(0.0, 0.0, 6.0, 3.5), StreetFirst(4),
                           RoofKind::Flat, 1.0, 2.8),
         .mBuildings = ignored,
         .mHeights = {.mBaseM = 0.0, .mGroundFloorM = 2.8, .mStoreyM = 2.8, .mStoreys = 1.0},
         .mLook = garage,
         .mPart = "garage"});
    BuildingLook setBack = ExampleWalls::Look();
    setBack.mWallColour = ExampleWalls::ColourIndex("grey");
    setBack.mGroundFloorColour = setBack.mWallColour;
    setBack.mRoofColour = ExampleWalls::ColourIndex("gravel");
    setBack.mUpperRoofColour = setBack.mRoofColour;
    setBack.mSetBackFloorM = 2.2;
    more.push_back(
        {.mName = "house with a floor that is set back",
         .mBuilding = Make(SkeletonOutlines::Rectangle(0.0, 0.0, 18.0, 12.0), StreetFirst(4),
                           RoofKind::Flat, 1.0, 14.0),
         .mBuildings =
             "StreetWall = \"up { building.base_height + building.ground_floor_height: Ground | "
             "repeat building.storey_height: Floor | rest: Plain }\"\n"
             "CourtyardWall = \"up { building.base_height + building.ground_floor_height: Plain "
             "| repeat building.storey_height: Floor | rest: Plain }\"\n"
             "Ground = \"across { rest: Shops | 2.2: Door | rest: Shops }\"\n"
             "Floor = \"across { repeat 3: Window }\"",
         .mHeights = {.mBaseM = 0.5, .mGroundFloorM = 3.5, .mStoreyM = 3.0, .mStoreys = 4.0},
         .mLook = setBack});
    return more;
}

} // namespace WholeBuildings
