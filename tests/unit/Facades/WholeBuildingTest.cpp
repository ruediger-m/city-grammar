#include "Facades/WholeBuilding.hpp"

#include "Buildings/BuildingMesh.hpp"
#include "Buildings/Gables.hpp"
#include "Facades/BuildingAdditions.hpp"
#include "Facades/Facade.hpp"
#include "Facades/FacadeShapes.hpp"
#include "Facades/GablesAndRoof.hpp"
#include "Facades/SurfaceRules.hpp"
#include "Facades/Turret.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Colours.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Buildings/ExampleBuildings.hpp"
#include "unit/Buildings/MeshChecks.hpp"
#include "unit/Facades/ExampleAdditions.hpp"
#include "unit/Facades/ExampleWalls.hpp"
#include "unit/Facades/FacadeChecks.hpp"
#include "unit/Facades/WholeBuildings.hpp"
#include "unit/Roofs/SkeletonOutlines.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace {

using CityGrammar::ErrorCode;
using CityGrammar::Result;
using CityGrammar::Detail::Building;
using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::Evaluator;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::FacadeWall;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::KeyOfPart;
using CityGrammar::Detail::kFacadeRoundingGu;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::MeshPiece;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::PieceKind;
using CityGrammar::Detail::Place;
using CityGrammar::Detail::RoofKind;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::WholeBuilding;
using CityGrammar::Detail::WholeBuildingInput;
using ExampleWalls::ColourIndex;
using SkeletonOutlines::At;
using SkeletonOutlines::Rectangle;
using WholeBuildings::BuildingPlace;
using WholeBuildings::Example;

constexpr std::array kLevels{LevelOfDetail::Full, LevelOfDetail::Simpler,
                             LevelOfDetail::WallsAndRoofs};

// The facts of the house of the ticket with `roof`, as a `part`.
FactValues HouseFacts(RoofKind roof = RoofKind::Gabled, std::string part = "main_building") {
    FactValues facts = ExampleWalls::BuildingFacts(WholeBuildings::TicketHeights());
    facts.Set("building.roof", std::string(CityGrammar::Detail::RoofName(roof)));
    facts.Set("building.part", std::move(part));
    return facts;
}

// What MakeWholeBuilding makes of `building` with the only District Kind of `file`, with a new
// Evaluator.
Result<WholeBuilding> WholeOf(const RuleFile& file, const Building& building,
                              const FactValues& facts, LevelOfDetail detail, bool turret = false,
                              const Place& place = BuildingPlace()) {
    Evaluator evaluator(file, 0, ExampleWalls::kSeed);
    return CityGrammar::Detail::MakeWholeBuilding({.mBuilding = building,
                                                   .mFacts = facts,
                                                   .mPlace = place,
                                                   .mTownHallTurret = turret,
                                                   .mDetail = detail},
                                                  evaluator, file.mDistrictKinds.at(0));
}

// The mesh of an example in `detail`, or none after a failure that the test reports.
std::optional<FacadeMesh> MeshOfExample(const Example& example, LevelOfDetail detail) {
    const std::optional<RuleFile> file =
        FacadeChecks::ReadBuildings(WholeBuildings::RulesOf(example));
    if (!file.has_value()) {
        return std::nullopt;
    }
    Result<WholeBuilding> made = WholeOf(*file, example.mBuilding, WholeBuildings::FactsOf(example),
                                         detail, example.mTownHallTurret);
    if (!made.has_value()) {
        ADD_FAILURE() << example.mName << ": " << made.error().mMessage;
        return std::nullopt;
    }
    return std::move(made).value().mMesh;
}

// Twice the area of triangle `t` of a mesh, in square metres.
template <class Mesh>
double TwiceAreaOf(const Mesh& mesh, std::size_t t) {
    const auto& triangle = mesh.mTriangles[t];
    const MeshChecks::Vector3 face = MeshChecks::CrossOf(
        MeshChecks::Minus(mesh.mPoints[triangle[1]].mPosition, mesh.mPoints[triangle[0]].mPosition),
        MeshChecks::Minus(mesh.mPoints[triangle[2]].mPosition,
                          mesh.mPoints[triangle[0]].mPosition));
    return std::sqrt(MeshChecks::DotOf(face, face));
}

// The area of each colour of a mesh, in square metres.
std::map<std::size_t, double> AreaByColour(const FacadeMesh& mesh) {
    std::map<std::size_t, double> areas;
    for (const FacadePart& part : mesh.mParts) {
        for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
             ++t) {
            areas[part.mColour] += TwiceAreaOf(mesh, t) / 2.0;
        }
    }
    return areas;
}

// Expects the areas of each colour, to 0.01 m², and no other colour.
void ExpectAreas(const std::map<std::size_t, double>& areas,
                 const std::map<std::size_t, double>& expected) {
    for (const auto& [colour, area] : areas) {
        const auto found = expected.find(colour);
        const std::string_view name = CityGrammar::Detail::Colours()[colour].mName;
        if (found == expected.end()) {
            ADD_FAILURE() << "a colour it shouldn't have: " << name << ", " << area << " m²";
            continue;
        }
        EXPECT_NEAR(area, found->second, 0.01) << name;
    }
    for (const auto& [colour, area] : expected) {
        EXPECT_TRUE(areas.contains(colour))
            << "no " << CityGrammar::Detail::Colours()[colour].mName << ", " << area << " m²";
    }
}

// A mesh's points and triangles as a BuildingMesh, which MeshChecks checks.
BuildingMesh AsBuildingMesh(const FacadeMesh& mesh) {
    BuildingMesh building;
    building.mPoints = mesh.mPoints;
    building.mTriangles = mesh.mTriangles;
    return building;
}

// A triangle as its colour, the positions of its corners in order, and its normal.
using TriangleKey = std::tuple<std::size_t, std::array<float, 3>, std::array<float, 3>,
                               std::array<float, 3>, std::array<float, 3>>;

// How often each triangle is in a mesh.
std::map<TriangleKey, int> TrianglesOf(const FacadeMesh& mesh) {
    std::map<TriangleKey, int> triangles;
    for (const FacadePart& part : mesh.mParts) {
        for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
             ++t) {
            const auto& triangle = mesh.mTriangles[t];
            ++triangles[{part.mColour, mesh.mPoints[triangle[0]].mPosition,
                         mesh.mPoints[triangle[1]].mPosition, mesh.mPoints[triangle[2]].mPosition,
                         mesh.mPoints[triangle[0]].mNormal}];
        }
    }
    return triangles;
}

void AddTriangles(const FacadeMesh& mesh, std::map<TriangleKey, int>& triangles) {
    for (const auto& [key, count] : TrianglesOf(mesh)) {
        triangles[key] += count;
    }
}

// The triangles of `whole` that aren't in `steps`, as many times as they are more often there.
std::map<TriangleKey, int> Beyond(const std::map<TriangleKey, int>& whole,
                                  const std::map<TriangleKey, int>& steps) {
    std::map<TriangleKey, int> beyond;
    for (const auto& [key, count] : whole) {
        const auto found = steps.find(key);
        const int more = count - (found == steps.end() ? 0 : found->second);
        if (more != 0) {
            beyond[key] = more;
        }
    }
    return beyond;
}

int CountOf(const std::map<TriangleKey, int>& triangles) {
    int count = 0;
    for (const auto& [key, times] : triangles) {
        count += times;
    }
    return count;
}

// Whether two meshes are the same, point for point.
bool Same(const FacadeMesh& first, const FacadeMesh& second) {
    if (first.mParts.size() != second.mParts.size()) {
        return false;
    }
    for (std::size_t p = 0; p < first.mParts.size(); ++p) {
        const FacadePart& a = first.mParts[p];
        const FacadePart& b = second.mParts[p];
        if (a.mColour != b.mColour || a.mFirstPoint != b.mFirstPoint ||
            a.mPointCount != b.mPointCount || a.mFirstTriangle != b.mFirstTriangle ||
            a.mTriangleCount != b.mTriangleCount) {
            return false;
        }
    }
    return FacadeChecks::Distance(first, second) == 0.0;
}

// The look keys of the tests of colours: ochre walls, a stone ground floor, a slate roof and tin
// above, or the walls as the ground floor with `oneWallColour`.
std::string ColourKeys(bool oneWallColour = false) {
    return std::string("wall_colour = \"ochre\"\n") +
           (oneWallColour ? "" : "ground_floor_colour = \"stone\"\n") +
           "roof_colour = \"slate\"\nupper_roof_colour = \"tin\"";
}

// ---- The colours of walls and roofs

TEST(WholeBuilding, GivesTheHouseItsThreeColoursInWallsAndRoofs) {
    const std::optional<RuleFile> file = FacadeChecks::ReadBuildings(
        "wall_colour = \"ochre\"\nground_floor_colour = \"stone\"\nroof_colour = \"slate\"");
    ASSERT_TRUE(file.has_value());
    const Result<WholeBuilding> made = WholeOf(*file, WholeBuildings::TicketBuilding(1.05),
                                               HouseFacts(), LevelOfDetail::WallsAndRoofs);
    ASSERT_TRUE(made.has_value());
    EXPECT_EQ(made->mRoof, RoofKind::Gabled);
    EXPECT_FALSE(made->mIsSimplerRoof);
    ExpectAreas(AreaByColour(made->mMesh), {{ColourIndex("stone"), 126.0},
                                            {ColourIndex("ochre"), 87.6},
                                            {ColourIndex("slate"), 116.0}});
}

TEST(WholeBuilding, MakesASharedGableABareFireWall) {
    const std::optional<RuleFile> file = FacadeChecks::ReadBuildings(ColourKeys());
    ASSERT_TRUE(file.has_value());
    Building building = WholeBuildings::TicketBuilding(1.05);
    building.mSides[1] = EdgeSide::SharedWall;
    const Result<WholeBuilding> made =
        WholeOf(*file, building, HouseFacts(), LevelOfDetail::WallsAndRoofs);
    ASSERT_TRUE(made.has_value());
    ExpectAreas(AreaByColour(made->mMesh), {{ColourIndex("stone"), 98.0},
                                            {ColourIndex("ochre"), 58.8},
                                            {ColourIndex("fire_wall"), 56.8},
                                            {ColourIndex("slate"), 116.0}});
}

TEST(WholeBuilding, CutsNothingWhenTheGroundFloorHasTheColourOfTheWalls) {
    const std::optional<RuleFile> file = FacadeChecks::ReadBuildings(ColourKeys(true));
    ASSERT_TRUE(file.has_value());
    const Building building = WholeBuildings::TicketBuilding(1.05);
    const Result<WholeBuilding> made =
        WholeOf(*file, building, HouseFacts(), LevelOfDetail::WallsAndRoofs);
    ASSERT_TRUE(made.has_value());
    ExpectAreas(AreaByColour(made->mMesh),
                {{ColourIndex("ochre"), 213.6}, {ColourIndex("slate"), 116.0}});
    EXPECT_EQ(made->mMesh.mTriangles.size(),
              CityGrammar::Detail::MakeBuildingMesh(building).mTriangles.size());
}

TEST(WholeBuilding, CutsNothingWhenTheGroundFloorReachesTheEaves) {
    const std::optional<RuleFile> file = FacadeChecks::ReadBuildings(ColourKeys());
    ASSERT_TRUE(file.has_value());
    const Building building = WholeBuildings::TicketBuilding(1.05);
    FactValues facts = HouseFacts();
    facts.Set("building.ground_floor_height", 4.5);
    const Result<WholeBuilding> made =
        WholeOf(*file, building, facts, LevelOfDetail::WallsAndRoofs);
    ASSERT_TRUE(made.has_value());
    // The walls below the eaves are all ground floor, the gables walls.
    ExpectAreas(AreaByColour(made->mMesh), {{ColourIndex("stone"), 180.0},
                                            {ColourIndex("ochre"), 33.6},
                                            {ColourIndex("slate"), 116.0}});
    EXPECT_EQ(made->mMesh.mTriangles.size(),
              CityGrammar::Detail::MakeBuildingMesh(building).mTriangles.size());
}

TEST(WholeBuilding, CutsNothingWhenRoundingLiftsTheEavesAboveTheGroundFloor) {
    const std::optional<RuleFile> file = FacadeChecks::ReadBuildings(ColourKeys());
    ASSERT_TRUE(file.has_value());
    // A house with one storey, whose eaves the Layout rounds to its grid: 0.2 mm too high.
    Building building = WholeBuildings::TicketBuilding(1.05);
    building.mEavesM = GuToMetres(MetresToGu(0.35 + 2.6));
    ASSERT_GT(building.mEavesM, 0.35 + 2.6);
    FactValues facts = HouseFacts();
    facts.Set("building.base_height", 0.35);
    facts.Set("building.ground_floor_height", 2.6);
    const Result<WholeBuilding> made =
        WholeOf(*file, building, facts, LevelOfDetail::WallsAndRoofs);
    ASSERT_TRUE(made.has_value());
    // The walls below the eaves are all ground floor, the gables walls.
    ExpectAreas(AreaByColour(made->mMesh), {{ColourIndex("stone"), 36.0 * building.mEavesM},
                                            {ColourIndex("ochre"), 33.6},
                                            {ColourIndex("slate"), 116.0}});
    EXPECT_EQ(made->mMesh.mTriangles.size(), 14U);
}

TEST(WholeBuilding, CutsTheWallsOnlyFromMoreThanTheRoundingBelowTheEaves) {
    const Building building = WholeBuildings::TicketBuilding(1.05);
    const BuildingMesh mesh = CityGrammar::Detail::MakeBuildingMesh(building);
    BuildingLook look = ExampleWalls::Look();
    look.mGroundFloorColour = ColourIndex("stone");
    const auto coloured = [&](std::int64_t belowEavesGu) {
        const double topM = building.mEavesM - GuToMetres(belowEavesGu);
        return CityGrammar::Detail::ColourWallsAndRoof(building, mesh, look, topM);
    };
    // Up to the rounding below the eaves, every wall below them is ground floor, whole.
    const double groundFloorM2 = 36.0 * (building.mEavesM - building.mWallBottomM);
    for (const std::int64_t belowEavesGu : {std::int64_t{0}, kFacadeRoundingGu}) {
        const FacadeMesh reaching = coloured(belowEavesGu);
        EXPECT_EQ(reaching.mTriangles.size(), mesh.mTriangles.size()) << belowEavesGu;
        EXPECT_NEAR(AreaByColour(reaching)[ColourIndex("stone")], groundFloorM2, 0.01)
            << belowEavesGu;
    }
    // One grid unit further down, the walls are cut there.
    const FacadeMesh cut = coloured(kFacadeRoundingGu + 1);
    EXPECT_GT(cut.mTriangles.size(), mesh.mTriangles.size());
    EXPECT_NEAR(AreaByColour(cut)[ColourIndex("stone")],
                groundFloorM2 - (36.0 * GuToMetres(kFacadeRoundingGu + 1)), 0.01);
}

TEST(WholeBuilding, StaysClosedButAtTheBottomOfItsWalls) {
    std::vector<std::pair<std::string, Building>> buildings;
    for (const RoofKind roof : ExampleBuildings::kRoofs) {
        buildings.emplace_back(CityGrammar::Detail::RoofName(roof),
                               WholeBuildings::TicketBuilding(1.05, roof));
    }
    buildings.emplace_back("L", ExampleAdditions::LHouse());
    buildings.emplace_back("row house", WholeBuildings::Make(Rectangle(0.0, 0.0, 10.0, 8.0),
                                                             ExampleBuildings::kRowHouse,
                                                             RoofKind::Gabled, 1.05, 5.0));
    int checked = 0;
    for (const bool cut : {true, false}) {
        const std::optional<RuleFile> file = FacadeChecks::ReadBuildings(ColourKeys(!cut));
        ASSERT_TRUE(file.has_value());
        for (const auto& [name, building] : buildings) {
            const Result<WholeBuilding> made =
                WholeOf(*file, building, HouseFacts(building.mRoof), LevelOfDetail::WallsAndRoofs);
            ASSERT_TRUE(made.has_value()) << name;
            EXPECT_EQ(MeshChecks::FaultOf(AsBuildingMesh(made->mMesh), building), "")
                << name << (cut ? ", cut" : ", not cut");
            EXPECT_EQ(AreaByColour(made->mMesh).contains(ColourIndex("stone")), cut) << name;
            ++checked;
        }
    }
    EXPECT_EQ(checked, 14);
}

// The colour of a piece of `mesh` by the table of the ticket, for a building whose edge 0 alone is
// at the street and which has no shared walls; for a wall below the eaves, that above the cut.
std::size_t TableColour(const MeshPiece& piece, RoofKind roof, const BuildingLook& look) {
    switch (piece.mKind) {
    case PieceKind::FirstSlope:
        return roof == RoofKind::SteepToStreet && piece.mEdge != 0 ? look.mUpperRoofColour
                                                                   : look.mRoofColour;
    case PieceKind::FlatRoof:
        return look.mRoofColour;
    case PieceKind::SecondSlope:
        return look.mUpperRoofColour;
    default:
        return look.mWallColour;
    }
}

TEST(WholeBuilding, GivesEveryRoofTheColoursOfTheTable) {
    const std::optional<RuleFile> file = FacadeChecks::ReadBuildings(ColourKeys());
    ASSERT_TRUE(file.has_value());
    BuildingLook look;
    look.mWallColour = ColourIndex("ochre");
    look.mGroundFloorColour = ColourIndex("stone");
    look.mRoofColour = ColourIndex("slate");
    look.mUpperRoofColour = ColourIndex("tin");
    std::vector<std::pair<std::string, Building>> buildings;
    for (const RoofKind roof : ExampleBuildings::kRoofs) {
        buildings.emplace_back(CityGrammar::Detail::RoofName(roof),
                               WholeBuildings::TicketBuilding(1.05, roof));
    }
    buildings.emplace_back("hipped, 20 m deep",
                           WholeBuildings::Make(Rectangle(0.0, 0.0, 30.0, 20.0),
                                                ExampleBuildings::StreetFirst(4), RoofKind::Hipped,
                                                0.9, 5.0));
    const double cutM = 0.5 + 3.0;
    for (const auto& [name, building] : buildings) {
        const BuildingMesh mesh = CityGrammar::Detail::MakeBuildingMesh(building);
        ASSERT_EQ(mesh.mRoof, building.mRoof) << name;
        std::map<std::size_t, double> expected;
        for (const MeshPiece& piece : mesh.mPieces) {
            double area = 0.0;
            for (std::size_t t = piece.mFirstTriangle;
                 t < piece.mFirstTriangle + piece.mTriangleCount; ++t) {
                area += TwiceAreaOf(mesh, t) / 2.0;
            }
            if (piece.mKind == PieceKind::WallBelowEaves) {
                const double lower =
                    (cutM - building.mWallBottomM) / (building.mEavesM - building.mWallBottomM);
                expected[look.mGroundFloorColour] += area * lower;
                area *= 1.0 - lower;
            }
            expected[TableColour(piece, mesh.mRoof, look)] += area;
        }
        const Result<WholeBuilding> made =
            WholeOf(*file, building, HouseFacts(building.mRoof), LevelOfDetail::WallsAndRoofs);
        ASSERT_TRUE(made.has_value()) << name;
        SCOPED_TRACE(name);
        ExpectAreas(AreaByColour(made->mMesh), expected);
        const bool upper = building.mRoof == RoofKind::Mansard ||
                           building.mRoof == RoofKind::SteepToStreet || name == "hipped, 20 m deep";
        EXPECT_EQ(expected.contains(look.mUpperRoofColour), upper);
    }
}

TEST(WholeBuilding, GivesAParapetTheColourOfTheWalls) {
    const std::optional<RuleFile> file = FacadeChecks::ReadBuildings(ColourKeys());
    ASSERT_TRUE(file.has_value());
    Building building = WholeBuildings::TicketBuilding(1.05, RoofKind::Flat);
    building.mParapetM = 0.45;
    const Result<WholeBuilding> made =
        WholeOf(*file, building, HouseFacts(RoofKind::Flat), LevelOfDetail::WallsAndRoofs);
    ASSERT_TRUE(made.has_value());
    // The parapet is 0.3 m thick, so the roof inside it is 9.4 m by 7.4 m. Its outer side has
    // 16.2 m², its top 10.44 and its inner side 15.12, beside the 54 of the walls above the cut.
    ExpectAreas(AreaByColour(made->mMesh), {{ColourIndex("stone"), 126.0},
                                            {ColourIndex("ochre"), 95.76},
                                            {ColourIndex("slate"), 69.56}});
}

TEST(WholeBuilding, TakesEdgesAlongOneLineAsOneSide) {
    // The house of the ticket, whose south side and west gable are two edges each. Only one edge of
    // the south side is at the street, and only one of the gable is a shared wall.
    const Building building =
        WholeBuildings::Make({At(0, 0), At(5, 0), At(10, 0), At(10, 8), At(0, 8), At(0, 4)},
                             {EdgeSide::Street, EdgeSide::Other, EdgeSide::Other, EdgeSide::Other,
                              EdgeSide::SharedWall, EdgeSide::Other},
                             RoofKind::Gabled, 1.05, 5.0);
    const std::optional<RuleFile> file = FacadeChecks::ReadBuildings(
        ColourKeys() + "\nStreetWall = \"Door\"\nCourtyardWall = \"Window\"");
    ASSERT_TRUE(file.has_value());
    const Result<WholeBuilding> plain =
        WholeOf(*file, building, HouseFacts(), LevelOfDetail::WallsAndRoofs);
    ASSERT_TRUE(plain.has_value());
    // The areas of the house with one gable as a shared wall.
    ExpectAreas(AreaByColour(plain->mMesh), {{ColourIndex("stone"), 98.0},
                                             {ColourIndex("ochre"), 58.8},
                                             {ColourIndex("fire_wall"), 56.8},
                                             {ColourIndex("slate"), 116.0}});

    const Result<WholeBuilding> full = WholeOf(*file, building, HouseFacts(), LevelOfDetail::Full);
    ASSERT_TRUE(full.has_value());
    bool westDoor = false;
    bool eastDoor = false;
    for (const auto& [key, count] : TrianglesOf(full->mMesh)) {
        const float east = std::get<1>(key)[0];
        if (std::get<0>(key) == ColourIndex("door")) {
            westDoor = westDoor || east < 5.0F;
            eastDoor = eastDoor || east > 5.0F;
        }
        if (std::get<0>(key) == ColourIndex("glass")) {
            EXPECT_GE(east, 0.0F) << "a window on the shared wall";
        }
    }
    EXPECT_TRUE(westDoor);
    EXPECT_TRUE(eastDoor);
}

TEST(WholeBuilding, SaysWhenTheRoofIsASimplerOneAndColoursTheOneThatWasMade) {
    const std::optional<RuleFile> file = FacadeChecks::ReadBuildings(ColourKeys());
    ASSERT_TRUE(file.has_value());
    // A stepped building without a wall at the street, on which a roof that is steep to the street
    // can't be made, so it gets a gabled one.
    const EdgeSide shared = EdgeSide::SharedWall;
    const EdgeSide other = EdgeSide::Other;
    const Building building = WholeBuildings::Make(
        {At(4, 0), At(8, 0), At(8, 6), At(24, 6), At(24, 20), At(16, 20), At(16, 12), At(0, 12),
         At(0, 6), At(4, 6)},
        {shared, shared, other, other, shared, other, shared, shared, shared, other},
        RoofKind::SteepToStreet, 0.9, 5.0);
    const Result<WholeBuilding> made =
        WholeOf(*file, building, HouseFacts(RoofKind::SteepToStreet), LevelOfDetail::WallsAndRoofs);
    ASSERT_TRUE(made.has_value());
    EXPECT_EQ(made->mRoof, RoofKind::Gabled);
    EXPECT_TRUE(made->mIsSimplerRoof);
    // A gabled roof has one colour, also on the sides that aren't at the street.
    const std::map<std::size_t, double> areas = AreaByColour(made->mMesh);
    EXPECT_TRUE(areas.contains(ColourIndex("slate")));
    EXPECT_FALSE(areas.contains(ColourIndex("tin")));
}

// ---- The steps

// The triangles that the steps give by themselves for `example` in `detail`, with the walls and
// the roof in their colours, as a new Evaluator makes them.
std::map<TriangleKey, int> StepsOf(const Example& example, const RuleFile& file,
                                   LevelOfDetail detail) {
    const Building& building = example.mBuilding;
    const FactValues facts = WholeBuildings::FactsOf(example);
    const Place place = BuildingPlace();
    Evaluator evaluator(file, 0, ExampleWalls::kSeed);
    const auto& kind = file.mDistrictKinds.at(0);
    const BuildingLook look =
        CityGrammar::Detail::WorkOutBuildingLook(evaluator, kind, facts, place);
    const BuildingMesh mesh = CityGrammar::Detail::MakeBuildingMesh(building);
    std::map<TriangleKey, int> triangles;
    AddTriangles(CityGrammar::Detail::ColourWallsAndRoof(building, mesh, look,
                                                         example.mHeights.mBaseM +
                                                             example.mHeights.mGroundFloorM),
                 triangles);
    const std::vector<EdgeSide> sides =
        CityGrammar::Detail::SidesAlongLines(building.mOutline, building.mSides);
    for (std::size_t edge = 0; edge < building.mOutline.size(); ++edge) {
        const FacadeWall wall{.mStart = building.mOutline[edge],
                              .mEnd = building.mOutline[(edge + 1) % building.mOutline.size()],
                              .mZero = building.mZero,
                              .mEavesM = building.mEavesM,
                              .mSide = sides[edge]};
        Place wallPlace = place;
        wallPlace.mPiece = KeyOfPart(place.mPiece, edge);
        const Result<FacadeMesh> facade =
            CityGrammar::Detail::MakeFacade(wall, evaluator, kind, facts, look, wallPlace, detail);
        EXPECT_TRUE(facade.has_value());
        if (facade.has_value()) {
            AddTriangles(*facade, triangles);
        }
    }
    const Result<FacadeMesh> gablesAndRoof = CityGrammar::Detail::MakeGablesAndRoof(
        building, mesh, evaluator, kind, facts, look, place, detail);
    EXPECT_TRUE(gablesAndRoof.has_value());
    if (gablesAndRoof.has_value()) {
        AddTriangles(*gablesAndRoof, triangles);
    }
    AddTriangles(CityGrammar::Detail::MakeBuildingAdditions(building, mesh, look, detail),
                 triangles);
    if (example.mTownHallTurret) {
        AddTriangles(CityGrammar::Detail::MakeTownHallTurret(building, mesh), triangles);
    }
    return triangles;
}

// The examples of WholeBuildings.hpp whose rules are carried out: all but the shed and the garage,
// which the tests of sheds and garages check.
std::vector<Example> ExamplesWithRules() {
    std::vector<Example> examples = WholeBuildings::All();
    for (Example& example : WholeBuildings::More()) {
        if (example.mPart != "shed" && example.mPart != "garage") {
            examples.push_back(std::move(example));
        }
    }
    return examples;
}

TEST(WholeBuilding, HasEveryTriangleOfTheStepsAndNoOthers) {
    int checked = 0;
    for (const Example& example : ExamplesWithRules()) {
        const std::optional<RuleFile> file =
            FacadeChecks::ReadBuildings(WholeBuildings::RulesOf(example));
        ASSERT_TRUE(file.has_value());
        for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
            const std::optional<FacadeMesh> whole = MeshOfExample(example, detail);
            ASSERT_TRUE(whole.has_value());
            const std::map<TriangleKey, int> steps = StepsOf(example, *file, detail);
            EXPECT_EQ(CountOf(Beyond(TrianglesOf(*whole), steps)), 0) << example.mName;
            EXPECT_EQ(CountOf(Beyond(steps, TrianglesOf(*whole))), 0) << example.mName;
            // The rules made something beside the walls and the roof.
            EXPECT_GT(whole->mTriangles.size(),
                      CityGrammar::Detail::MakeBuildingMesh(example.mBuilding).mTriangles.size() +
                          50)
                << example.mName;
            ++checked;
        }
    }
    EXPECT_EQ(checked, 16);
}

TEST(WholeBuilding, RollsEachWallAndTheRoofWithTheKeysOfTheSteps) {
    const Example example{.mName = "rolls",
                          .mBuilding = WholeBuildings::TicketBuilding(1.05),
                          .mBuildings =
                              "StreetWall = \"across { repeat 1: Piece }\"\n"
                              "CourtyardWall = \"across { repeat 1: Piece }\"\n"
                              "Piece = [{ chance = 50, do = \"Band\" }, { do = \"Plain\" }]\n"
                              "StreetRoof = \"across { repeat 1: OnRoof }\"\n"
                              "CourtyardRoof = \"across { repeat 1: OnRoof }\"\n"
                              "OnRoof = [{ chance = 50, do = \"Chimney\" }, { do = \"Plain\" }]",
                          .mHeights = WholeBuildings::TicketHeights(),
                          .mLook = ExampleWalls::Look()};
    const std::optional<RuleFile> file =
        FacadeChecks::ReadBuildings(WholeBuildings::RulesOf(example));
    ASSERT_TRUE(file.has_value());
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        const std::optional<FacadeMesh> whole = MeshOfExample(example, detail);
        ASSERT_TRUE(whole.has_value());
        EXPECT_EQ(TrianglesOf(*whole), StepsOf(example, *file, detail));
    }
    // The key decides what stands on a wall, so a wall with the key of another would show.
    const FacadeWall wall = ExampleWalls::WallAlongEast(10.0, 5.0);
    const FactValues facts = WholeBuildings::FactsOf(example);
    const Result<FacadeMesh> first = ExampleWalls::FacadeOf(
        *file, wall, facts, example.mLook, LevelOfDetail::Full, ExampleWalls::WallPlace(0));
    const Result<FacadeMesh> second = ExampleWalls::FacadeOf(
        *file, wall, facts, example.mLook, LevelOfDetail::Full, ExampleWalls::WallPlace(1));
    ASSERT_TRUE(first.has_value() && second.has_value());
    EXPECT_NE(TrianglesOf(*first), TrianglesOf(*second));
}

TEST(WholeBuilding, IsTheSameMadeTwiceAndAfterOtherBuildings) {
    for (const Example& example : WholeBuildings::All()) {
        const std::optional<RuleFile> file =
            FacadeChecks::ReadBuildings(WholeBuildings::RulesOf(example));
        ASSERT_TRUE(file.has_value());
        const FactValues facts = WholeBuildings::FactsOf(example);
        const WholeBuildingInput input{.mBuilding = example.mBuilding,
                                       .mFacts = facts,
                                       .mPlace = BuildingPlace(3),
                                       .mTownHallTurret = false,
                                       .mDetail = LevelOfDetail::Full};
        Evaluator fresh(*file, 0, ExampleWalls::kSeed);
        const Result<WholeBuilding> first =
            CityGrammar::Detail::MakeWholeBuilding(input, fresh, file->mDistrictKinds.at(0));
        ASSERT_TRUE(first.has_value());
        const Result<WholeBuilding> again =
            CityGrammar::Detail::MakeWholeBuilding(input, fresh, file->mDistrictKinds.at(0));
        ASSERT_TRUE(again.has_value());
        EXPECT_TRUE(Same(first->mMesh, again->mMesh)) << example.mName;

        Evaluator shared(*file, 0, ExampleWalls::kSeed);
        for (std::size_t other = 0; other < 3; ++other) {
            WholeBuildingInput before = input;
            before.mPlace = BuildingPlace(other);
            ASSERT_TRUE(
                CityGrammar::Detail::MakeWholeBuilding(before, shared, file->mDistrictKinds.at(0))
                    .has_value());
        }
        const Result<WholeBuilding> after =
            CityGrammar::Detail::MakeWholeBuilding(input, shared, file->mDistrictKinds.at(0));
        ASSERT_TRUE(after.has_value());
        EXPECT_TRUE(Same(first->mMesh, after->mMesh)) << example.mName;
    }
}

// ---- Sheds and garages

// The rules that a shed or a garage leaves out: something on every wall, gable and side of the
// roof.
constexpr std::string_view kRulesForAll =
    "StreetWall = \"across { repeat 1: Window }\"\n"
    "CourtyardWall = \"across { repeat 1: Window }\"\n"
    "Gable = \"Window\"\nStreetRoof = \"Chimney\"\nCourtyardRoof = \"Chimney\"\n"
    "wall_colour = \"brown_wood\"";

// The facts of a shed or a garage with one storey, its ground floor 2.6 m high.
FactValues PlainFacts(const std::string& part, RoofKind roof) {
    FactValues facts = ExampleWalls::BuildingFacts(
        {.mBaseM = 0.0, .mGroundFloorM = 2.6, .mStoreyM = 2.6, .mStoreys = 1.0});
    facts.Set("building.roof", std::string(CityGrammar::Detail::RoofName(roof)));
    facts.Set("building.part", part);
    return facts;
}

// The triangles of a shed or a garage beyond its walls, roof and additions, in `detail`.
std::map<TriangleKey, int> DoorTriangles(const RuleFile& file, const Building& building,
                                         const std::string& part, LevelOfDetail detail) {
    const FactValues facts = PlainFacts(part, building.mRoof);
    const Result<WholeBuilding> made = WholeOf(file, building, facts, detail);
    EXPECT_TRUE(made.has_value());
    if (!made.has_value()) {
        return {};
    }
    Evaluator evaluator(file, 0, ExampleWalls::kSeed);
    const BuildingLook look = CityGrammar::Detail::WorkOutBuildingLook(
        evaluator, file.mDistrictKinds.at(0), facts, BuildingPlace());
    const BuildingMesh mesh = CityGrammar::Detail::MakeBuildingMesh(building);
    std::map<TriangleKey, int> steps;
    AddTriangles(CityGrammar::Detail::ColourWallsAndRoof(building, mesh, look, 2.6), steps);
    AddTriangles(CityGrammar::Detail::MakeBuildingAdditions(building, mesh, look, detail), steps);
    EXPECT_EQ(CountOf(Beyond(steps, TrianglesOf(made->mMesh))), 0);
    return Beyond(TrianglesOf(made->mMesh), steps);
}

// The box around the corners of some triangles: lowest and highest x, y and z.
std::pair<std::array<float, 3>, std::array<float, 3>>
BoxOf(const std::map<TriangleKey, int>& triangles) {
    std::array<float, 3> low{1e9F, 1e9F, 1e9F};
    std::array<float, 3> high{-1e9F, -1e9F, -1e9F};
    for (const auto& [key, count] : triangles) {
        for (const std::array<float, 3>& corner :
             {std::get<1>(key), std::get<2>(key), std::get<3>(key)}) {
            for (std::size_t axis = 0; axis < 3; ++axis) {
                low[axis] = std::min(low[axis], corner[axis]);
                high[axis] = std::max(high[axis], corner[axis]);
            }
        }
    }
    return {low, high};
}

TEST(WholeBuilding, GivesAShedAndAGarageOneDoorAtTheStreetAndNothingElse) {
    const std::optional<RuleFile> file = FacadeChecks::ReadBuildings(kRulesForAll);
    ASSERT_TRUE(file.has_value());
    // 6 m at the street, to the south, and 4 m deep, under a gabled roof.
    const Building building =
        WholeBuildings::Make(Rectangle(0.0, 0.0, 6.0, 4.0), ExampleBuildings::StreetFirst(4),
                             RoofKind::Gabled, 0.6, 2.6);
    const std::size_t door = ColourIndex("door");
    double shedWidthM = 0.0;
    for (const std::string part : {"shed", "garage"}) {
        for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
            SCOPED_TRACE(part);
            const std::map<TriangleKey, int> extra = DoorTriangles(*file, building, part, detail);
            ASSERT_FALSE(extra.empty());
            bool hasDoor = false;
            for (const auto& [key, count] : extra) {
                hasDoor = hasDoor || std::get<0>(key) == door;
                // In front of the wall at the street, facing south.
                EXPECT_GT(std::get<4>(key)[2], 0.99F);
            }
            EXPECT_TRUE(hasDoor);
            const auto [low, high] = BoxOf(extra);
            EXPECT_GT(low[2], 0.0F);
            EXPECT_LT(high[2], 0.1F);
            // In the middle of the wall, one door wide.
            EXPECT_NEAR((static_cast<double>(low[0]) + static_cast<double>(high[0])) / 2.0, 3.0,
                        1e-5);
            EXPECT_LT(high[1], 2.6F);
            const double widthM = static_cast<double>(high[0]) - static_cast<double>(low[0]);
            if (part == "shed") {
                shedWidthM = widthM;
            } else {
                // A gateway is wider than a door.
                EXPECT_GT(widthM, shedWidthM + 1.0);
            }
        }
        EXPECT_TRUE(DoorTriangles(*file, building, part, LevelOfDetail::WallsAndRoofs).empty());
    }
}

TEST(WholeBuilding, PutsTheDoorOfAShedOnItsLongestFreeWallWhenNoneIsAtTheStreet) {
    const std::optional<RuleFile> file = FacadeChecks::ReadBuildings(kRulesForAll);
    ASSERT_TRUE(file.has_value());
    // 6 m east to west and 4 m deep: the south wall is shared, so the north one, 6 m long, beats
    // the east and west ones, 4 m.
    const Building building = WholeBuildings::Make(
        Rectangle(0.0, 0.0, 6.0, 4.0),
        {EdgeSide::SharedWall, EdgeSide::Other, EdgeSide::Other, EdgeSide::Other}, RoofKind::Flat,
        1.0, 2.6);
    const std::map<TriangleKey, int> extra =
        DoorTriangles(*file, building, "shed", LevelOfDetail::Full);
    ASSERT_FALSE(extra.empty());
    const auto [low, high] = BoxOf(extra);
    // North of the north wall, at 4 m north, which is -4 m south.
    EXPECT_LT(high[2], -4.0F);
    EXPECT_GT(low[2], -4.1F);
    EXPECT_NEAR((static_cast<double>(low[0]) + static_cast<double>(high[0])) / 2.0, 3.0, 1e-5);
}

TEST(WholeBuilding, PutsTheDoorAtTheStreetAlthoughAFreeWallIsLonger) {
    const std::optional<RuleFile> file = FacadeChecks::ReadBuildings(kRulesForAll);
    ASSERT_TRUE(file.has_value());
    // 4 m at the street, to the south, and 6 m deep: the east and west walls are longer.
    const Building building = WholeBuildings::Make(
        Rectangle(0.0, 0.0, 4.0, 6.0), ExampleBuildings::StreetFirst(4), RoofKind::Flat, 1.0, 2.6);
    for (const std::string part : {"shed", "garage"}) {
        SCOPED_TRACE(part);
        const std::map<TriangleKey, int> extra =
            DoorTriangles(*file, building, part, LevelOfDetail::Full);
        ASSERT_FALSE(extra.empty());
        for (const auto& [key, count] : extra) {
            EXPECT_GT(std::get<4>(key)[2], 0.99F);
        }
        const auto [low, high] = BoxOf(extra);
        EXPECT_GT(low[2], 0.0F);
        EXPECT_LT(high[2], 0.1F);
        EXPECT_NEAR((static_cast<double>(low[0]) + static_cast<double>(high[0])) / 2.0, 2.0, 1e-5);
    }
}

// The direction that the door of a shed faces, on a building without a wall at the street whose
// south wall is 6 m long and whose east wall is `eastWallM` long.
std::array<float, 3> DoorFacing(const RuleFile& file, double eastWallM) {
    const Building building =
        WholeBuildings::Make(Rectangle(0.0, 0.0, 6.0, eastWallM),
                             {EdgeSide::Other, EdgeSide::Other, EdgeSide::Other, EdgeSide::Other},
                             RoofKind::Flat, 1.0, 2.6);
    const std::map<TriangleKey, int> extra =
        DoorTriangles(file, building, "shed", LevelOfDetail::Full);
    EXPECT_FALSE(extra.empty());
    return extra.empty() ? std::array<float, 3>{} : std::get<4>(extra.begin()->first);
}

TEST(WholeBuilding, CountsWallsAsLongToACentimetreAsTheSameForTheDoor) {
    const std::optional<RuleFile> file = FacadeChecks::ReadBuildings(kRulesForAll);
    ASSERT_TRUE(file.has_value());
    // The east wall, after the south one, is 8 grid units longer, less than 1 cm: the south one,
    // the first, keeps the door.
    EXPECT_GT(DoorFacing(*file, 6.0 + (8.0 / 1024.0))[2], 0.99F);
    // 12 grid units longer, more than 1 cm: the east one has it.
    EXPECT_GT(DoorFacing(*file, 6.0 + (12.0 / 1024.0))[0], 0.99F);
}

TEST(WholeBuilding, GivesAShedTooSmallForADoorNone) {
    const std::optional<RuleFile> file = FacadeChecks::ReadBuildings(kRulesForAll);
    ASSERT_TRUE(file.has_value());
    // Eaves at 1.9 m leave the door less than its lowest height of 1.8 m.
    const Building low =
        WholeBuildings::Make(Rectangle(0.0, 0.0, 3.0, 2.0), ExampleBuildings::StreetFirst(4),
                             RoofKind::Gabled, 0.6, 1.9);
    EXPECT_TRUE(DoorTriangles(*file, low, "shed", LevelOfDetail::Full).empty());
    // A wall 0.7 m long leaves less than the narrowest opening of 0.45 m beside its frame.
    const Building narrow = WholeBuildings::Make(
        Rectangle(0.0, 0.0, 0.7, 0.6), ExampleBuildings::StreetFirst(4), RoofKind::Flat, 1.0, 2.6);
    EXPECT_TRUE(DoorTriangles(*file, narrow, "shed", LevelOfDetail::Full).empty());
}

// ---- The turret and mistakes

TEST(WholeBuilding, HasTheTurretOnlyWhenAskedFor) {
    const std::optional<RuleFile> file = FacadeChecks::ReadBuildings(ColourKeys());
    ASSERT_TRUE(file.has_value());
    const Building building = WholeBuildings::TicketBuilding(1.05);
    const FacadeMesh turret = CityGrammar::Detail::MakeTownHallTurret(
        building, CityGrammar::Detail::MakeBuildingMesh(building));
    ASSERT_FALSE(turret.mTriangles.empty());
    const std::map<TriangleKey, int> turretTriangles = TrianglesOf(turret);
    for (const LevelOfDetail detail : kLevels) {
        const Result<WholeBuilding> with = WholeOf(*file, building, HouseFacts(), detail, true);
        const Result<WholeBuilding> without = WholeOf(*file, building, HouseFacts(), detail, false);
        ASSERT_TRUE(with.has_value() && without.has_value());
        const std::map<TriangleKey, int> more =
            Beyond(TrianglesOf(with->mMesh), TrianglesOf(without->mMesh));
        EXPECT_EQ(more, turretTriangles);
        EXPECT_EQ(CountOf(Beyond(turretTriangles, TrianglesOf(without->mMesh))),
                  CountOf(turretTriangles));
    }
}

TEST(WholeBuilding, GivesTheMistakeOfARuleThatCallsItself) {
    // The rules of `buildings` start on line 8.
    const std::optional<RuleFile> file =
        FacadeChecks::ReadBuildings("StreetWall = \"Ping\"\nPing = \"Pong\"\nPong = \"Ping\"");
    ASSERT_TRUE(file.has_value());
    const Result<WholeBuilding> made =
        WholeOf(*file, WholeBuildings::TicketBuilding(1.05), HouseFacts(), LevelOfDetail::Full);
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error().mCode, ErrorCode::RuleFileInvalid);
    EXPECT_EQ(made.error().mLine, 9);
    EXPECT_EQ(made.error().mColumn, 9);
    EXPECT_EQ(made.error().mKeyPath, "town.buildings.Ping");
}

TEST(WholeBuilding, GivesTheMistakeOfARuleOnTheGables) {
    const std::optional<RuleFile> file = FacadeChecks::ReadBuildings("Gable = \"Gable\"");
    ASSERT_TRUE(file.has_value());
    const Result<WholeBuilding> made =
        WholeOf(*file, WholeBuildings::TicketBuilding(1.05), HouseFacts(), LevelOfDetail::Full);
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error().mCode, ErrorCode::RuleFileInvalid);
    EXPECT_EQ(made.error().mLine, 8);
    EXPECT_EQ(made.error().mKeyPath, "town.buildings.Gable");
}

TEST(WholeBuilding, HasOnlyGoodTrianglesForEveryBuildingInEveryLevel) {
    std::vector<Example> examples = WholeBuildings::All();
    for (Example& example : WholeBuildings::More()) {
        examples.push_back(std::move(example));
    }
    int checked = 0;
    for (const Example& example : examples) {
        for (const LevelOfDetail detail : kLevels) {
            const std::optional<FacadeMesh> mesh = MeshOfExample(example, detail);
            ASSERT_TRUE(mesh.has_value());
            EXPECT_EQ(FacadeChecks::FaultOf(*mesh), "")
                << example.mName << ", level " << static_cast<int>(detail);
            ++checked;
        }
    }
    EXPECT_EQ(checked, 30);
}

TEST(WholeBuilding, HasOnlyGoodTrianglesForTheBuildingsOfTheColourTests) {
    const std::optional<RuleFile> file = FacadeChecks::ReadBuildings(ColourKeys());
    ASSERT_TRUE(file.has_value());
    std::vector<std::pair<std::string, Building>> buildings;
    for (const RoofKind roof : ExampleBuildings::kRoofs) {
        buildings.emplace_back(CityGrammar::Detail::RoofName(roof),
                               WholeBuildings::TicketBuilding(1.05, roof));
    }
    buildings.emplace_back("hipped, 20 m deep",
                           WholeBuildings::Make(Rectangle(0.0, 0.0, 30.0, 20.0),
                                                ExampleBuildings::StreetFirst(4), RoofKind::Hipped,
                                                0.9, 5.0));
    buildings.emplace_back("L", ExampleAdditions::LHouse());
    int checked = 0;
    for (const auto& [name, building] : buildings) {
        for (const LevelOfDetail detail : kLevels) {
            const Result<WholeBuilding> made =
                WholeOf(*file, building, HouseFacts(building.mRoof), detail);
            ASSERT_TRUE(made.has_value()) << name;
            EXPECT_EQ(FacadeChecks::FaultOf(made->mMesh), "")
                << name << ", level " << static_cast<int>(detail);
            ++checked;
        }
    }
    EXPECT_EQ(checked, 21);
}

// A mesh of one triangle for each of `colours`, in that order, whose first position is `mark`.
FacadeMesh MarkedMesh(const std::vector<std::size_t>& colours, float mark) {
    FacadeMesh mesh;
    for (const std::size_t colour : colours) {
        const auto first = static_cast<std::uint32_t>(mesh.mPoints.size());
        mesh.mParts.push_back({.mColour = colour,
                               .mFirstPoint = mesh.mPoints.size(),
                               .mPointCount = 3,
                               .mFirstTriangle = mesh.mTriangles.size(),
                               .mTriangleCount = 1});
        for (const std::array<float, 3>& position :
             {std::array{mark, 0.0F, 0.0F}, std::array{mark + 1.0F, 0.0F, 0.0F},
              std::array{mark, 1.0F, 0.0F}}) {
            mesh.mPoints.push_back({.mPosition = position, .mNormal = {0.0F, 0.0F, 1.0F}});
        }
        mesh.mTriangles.push_back({first, first + 1, first + 2});
    }
    return mesh;
}

TEST(WholeBuilding, JoinsMeshesByColourAndThenInTheirOrder) {
    const std::size_t brick = ColourIndex("brick");
    const std::size_t slate = ColourIndex("slate");
    ASSERT_LT(brick, slate);
    const std::vector<FacadeMesh> meshes = {MarkedMesh({brick, slate}, 1.0F), MarkedMesh({}, 2.0F),
                                            MarkedMesh({brick}, 3.0F)};
    const FacadeMesh joined = CityGrammar::Detail::JoinMeshes(meshes);
    EXPECT_EQ(FacadeChecks::FaultOf(joined), "");
    ASSERT_EQ(joined.mParts.size(), 2U);
    EXPECT_EQ(joined.mParts[0].mColour, brick);
    EXPECT_EQ(joined.mParts[0].mTriangleCount, 2U);
    EXPECT_EQ(joined.mParts[1].mColour, slate);
    // Within a colour, the meshes in their order: the first, then the third.
    std::vector<float> marks;
    for (const auto& triangle : joined.mTriangles) {
        marks.push_back(joined.mPoints[triangle[0]].mPosition[0]);
    }
    EXPECT_EQ(marks, (std::vector<float>{1.0F, 3.0F, 1.0F}));
}

} // namespace
