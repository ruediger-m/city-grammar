#pragma once

#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Colours.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Walls with the rules of `buildings` on them, which the tests of facades check and the GLB tool
// writes side by side: the facts of a building, its look, and a wall along the east axis.
namespace ExampleWalls {

using CityGrammar::Result;
using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::Evaluator;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadeWall;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::KeyOfRepeatedPart;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::Place;
using CityGrammar::Detail::RuleFile;

/// The seed of every example.
inline constexpr std::uint64_t kSeed = 42;

/// The index in Colours() of the colour called `name`, which exists.
inline std::size_t ColourIndex(std::string_view name) {
    return CityGrammar::Detail::FindColour(name).value_or(0);
}

/// The text of a Rule File with one District Kind, `town`, whose `buildings` hold `buildings`,
/// and whose choices are `choices`.
inline std::string RuleFileText(std::string_view buildings, std::string_view choices = {}) {
    std::string text = "format = 1\nera = \"Test\"\n\n";
    if (!choices.empty()) {
        text += "[town.choices]\n" + std::string(choices) + "\n\n";
    }
    text +=
        "[town.placement]\nLot = \"Front\"\n\n[town.buildings]\n" + std::string(buildings) + "\n";
    return text;
}

/// The heights of a building's storeys, in metres, and how many it has.
struct Heights {
    double mBaseM = 0.9;
    double mGroundFloorM = 3.9;
    double mStoreyM = 3.5;
    double mStoreys = 4.0;

    /// Where its top storey ends.
    [[nodiscard]] double TopM() const {
        return mBaseM + mGroundFloorM + (mStoreyM * (mStoreys - 1.0));
    }
};

/// The facts of Buildings for a whole building with `heights`, all but the three of a piece.
inline FactValues BuildingFacts(const Heights& heights = {}) {
    FactValues facts;
    facts.Set("rank", std::string("big_city"));
    facts.Set("region", std::string("north"));
    facts.Set("centre.distance", 300.0);
    facts.Set("phase.main_buildings", 400.0);
    facts.Set("street.main", true);
    facts.Set("building.storeys", heights.mStoreys);
    facts.Set("building.eaves_height", heights.TopM());
    facts.Set("building.corner", false);
    facts.Set("building.roof", std::string("gabled"));
    facts.Set("building.part", std::string("main_building"));
    facts.Set("building.amenity", std::string("none"));
    facts.Set("building.base_height", heights.mBaseM);
    facts.Set("building.ground_floor_height", heights.mGroundFloorM);
    facts.Set("building.storey_height", heights.mStoreyM);
    facts.Set("building.depth", 12.0);
    return facts;
}

/// A look with white frames and windows 1.15 m wide and 2.1 m high, their sills 0.85 m above the
/// floor.
inline BuildingLook Look(std::string_view frame = "white_frame", double widthM = 1.15,
                         double heightM = 2.1, double sillM = 0.85) {
    BuildingLook look;
    look.mWallColour = ColourIndex("cream");
    look.mGroundFloorColour = look.mWallColour;
    look.mRoofColour = ColourIndex("red");
    look.mUpperRoofColour = look.mRoofColour;
    look.mFrameColour = ColourIndex(frame);
    look.mWindowWidthM = widthM;
    look.mWindowHeightM = heightM;
    look.mWindowSillM = sillM;
    return look;
}

/// A wall along the east axis from the zero point, `lengthM` long, with the street to the south.
inline FacadeWall WallAlongEast(double lengthM, double eavesM, EdgeSide side = EdgeSide::Street) {
    return {.mStart = GridPoint{},
            .mEnd = GridPoint{.mEast = CityGrammar::Detail::MetresToGu(lengthM), .mNorth = 0},
            .mZero = GridPoint{},
            .mEavesM = eavesM,
            .mSide = side};
}

/// The place of the wall numbered `wall` of the building numbered `building` on one Lot.
inline Place WallPlace(std::size_t wall = 0, std::size_t building = 0) {
    const std::uint64_t buildingKey = KeyOfRepeatedPart(0, 0, building);
    return Place{.mBuilding = buildingKey,
                 .mPiece = CityGrammar::Detail::KeyOfPart(buildingKey, wall)};
}

/// What MakeFacade makes of `wall` with the only District Kind of `file`, with a new Evaluator.
inline Result<FacadeMesh> FacadeOf(const RuleFile& file, const FacadeWall& wall,
                                   const FactValues& facts, const BuildingLook& look,
                                   LevelOfDetail detail = LevelOfDetail::Full,
                                   const Place& place = WallPlace()) {
    Evaluator evaluator(file, 0, kSeed);
    return CityGrammar::Detail::MakeFacade(wall, evaluator, file.mDistrictKinds.at(0), facts, look,
                                           place, detail);
}

/// A wall to look at: its rules, its building and its length.
struct Example {
    std::string mName;
    std::string mBuildings;
    Heights mHeights;
    BuildingLook mLook;
    double mLengthM = 18.0;
    /// The height of its eaves, in metres.
    double mEavesM = 15.3;
};

/// The wall of the ticket: 18 m long, with 3 rows of 6 windows above its ground floor.
inline Example TicketWall() {
    return {.mName = "ticket wall",
            .mBuildings = "StreetWall = \"up { building.base_height + "
                          "building.ground_floor_height: Plain | repeat building.storey_height: "
                          "Floor | rest: Plain }\"\nFloor = \"across { repeat 2.7: Window }\"",
            .mHeights = {},
            .mLook = Look(),
            .mLengthM = 18.0,
            .mEavesM = 15.3};
}

/// A tenement 18 m long with two bays, each 3 m from an end of the wall, from the band above the
/// ground floor up to the eaves, and a cornice between them.
inline Example TenementWithBays() {
    return {.mName = "tenement with bays",
            .mBuildings =
                "StreetWall = \"up { building.base_height + building.ground_floor_height: Ground "
                "| 0.3: Band | rest: Upper }\"\n"
                "Ground = \"across { repeat 2.7: Window | 3.6: Gateway | repeat 2.7: Window }\"\n"
                "Upper = \"across { 3: Floors | 3: Bay | rest: Floors | 3: Bay | 3: Floors }\"\n"
                "Floors = \"up { repeat building.storey_height: Floor | rest: Cornice }\"\n"
                "Floor = \"across { repeat 3: Window }\"",
            .mHeights = {.mBaseM = 0.9, .mGroundFloorM = 3.9, .mStoreyM = 3.5, .mStoreys = 4.0},
            .mLook = Look(),
            .mLengthM = 18.0,
            .mEavesM = 0.9 + 3.9 + 0.3 + (3.0 * 3.5) + 0.45};
}

/// The walls the GLB tool writes, each at the street: a tenement, the same with two bays, a
/// village house with timber framing, and shops with balconies above.
inline std::vector<Example> All() {
    std::vector<Example> all;
    all.push_back(
        {.mName = "tenement",
         .mBuildings =
             "StreetWall = \"up { building.base_height + building.ground_floor_height: Ground | "
             "0.3: Band | repeat building.storey_height: Floor | rest: Cornice }\"\n"
             "Ground = \"across { repeat 2.7: Window | 3.6: Gateway | repeat 2.7: Window }\"\n"
             "Floor = \"across { repeat 2.7: Window }\"",
         .mHeights = {.mBaseM = 0.9, .mGroundFloorM = 3.9, .mStoreyM = 3.5, .mStoreys = 4.0},
         .mLook = Look(),
         .mLengthM = 18.0,
         .mEavesM = 0.9 + 3.9 + 0.3 + (3.0 * 3.5) + 0.45});
    all.push_back(TenementWithBays());
    all.push_back(
        {.mName = "village house",
         .mBuildings =
             "StreetWall = \"up { building.base_height + building.ground_floor_height: Ground | "
             "rest: Upper }\"\n"
             "Ground = \"across { repeat 2.4: ShutteredWindow | 2.2: Door | repeat 2.4: "
             "ShutteredWindow }\"\n"
             "Upper = \"across { 1.4: TimberWall | repeat 1.8: TimberWindow | 1.4: TimberWall }\"",
         .mHeights = {.mBaseM = 0.4, .mGroundFloorM = 2.8, .mStoreyM = 2.7, .mStoreys = 2.0},
         .mLook = Look("dark_frame", 0.9, 1.2, 0.8),
         .mLengthM = 12.0,
         .mEavesM = 0.4 + 2.8 + 2.7});
    all.push_back(
        {.mName = "shops with balconies",
         .mBuildings =
             "StreetWall = \"up { building.base_height + building.ground_floor_height: Ground | "
             "repeat building.storey_height: Floor | rest: Cornice }\"\n"
             "Ground = \"across { rest: Shops | 2.2: Door | rest: Shops }\"\n"
             "Floor = \"across { repeat 3.4: Opening }\"\n"
             "Opening = [{ when = \"storey.top\", do = \"Window\" }, { do = \"Balcony\" }]",
         .mHeights = {.mBaseM = 0.3, .mGroundFloorM = 4.2, .mStoreyM = 3.1, .mStoreys = 5.0},
         .mLook = Look("white_frame", 1.4, 1.9, 0.8),
         .mLengthM = 20.0,
         .mEavesM = 0.3 + 4.2 + (4.0 * 3.1) + 0.6});
    return all;
}

} // namespace ExampleWalls
