#include "Facades/Facade.hpp"

#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Facades/ExampleWalls.hpp"
#include "unit/Facades/FacadeChecks.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using CityGrammar::ErrorCode;
using CityGrammar::Result;
using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::FacadeWall;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Place;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::RuleFile;
using ExampleWalls::BuildingFacts;
using ExampleWalls::ColourIndex;
using ExampleWalls::Heights;
using ExampleWalls::Look;
using ExampleWalls::RuleFileText;
using ExampleWalls::WallAlongEast;
using ExampleWalls::WallPlace;

namespace {

// Reads a Rule File with `buildings`, failing the test on a mistake.
std::optional<RuleFile> ReadBuildings(std::string_view buildings, std::string_view choices = {}) {
    const Result<RuleFile> read = ReadRuleFile(RuleFileText(buildings, choices));
    if (!read.has_value()) {
        ADD_FAILURE() << read.error().mMessage << " at " << read.error().mLine << ":"
                      << read.error().mColumn << ", " << read.error().mKeyPath;
        return std::nullopt;
    }
    return read.value();
}

// What MakeFacade makes, failing the test on a mistake or a fault of the mesh.
FacadeMesh Made(const RuleFile& file, const FacadeWall& wall, const FactValues& facts,
                const BuildingLook& look, LevelOfDetail detail = LevelOfDetail::Full,
                const Place& place = WallPlace()) {
    Result<FacadeMesh> made = ExampleWalls::FacadeOf(file, wall, facts, look, detail, place);
    if (!made.has_value()) {
        ADD_FAILURE() << made.error().mMessage;
        return {};
    }
    const std::string fault = FacadeChecks::FaultOf(made.value());
    EXPECT_EQ(fault, "");
    return std::move(made).value();
}

// The part of `mesh` in the colour called `colour`, or none.
std::optional<FacadePart> PartOf(const FacadeMesh& mesh, std::string_view colour) {
    for (const FacadePart& part : mesh.mParts) {
        if (part.mColour == ColourIndex(colour)) {
            return part;
        }
    }
    return std::nullopt;
}

// A face of a mesh as seen from the front of a wall along the east axis: its box in metres, east
// and up, and how far in front of the wall it lies, south.
struct FaceBox {
    double mLeftM = 0.0;
    double mRightM = 0.0;
    double mBottomM = 0.0;
    double mTopM = 0.0;
    double mBackM = 0.0;
    double mFrontM = 0.0;
};

// The boxes of the faces of `mesh` in the colour called `colour`, four points each.
std::vector<FaceBox> FacesOf(const FacadeMesh& mesh, std::string_view colour) {
    std::vector<FaceBox> faces;
    const std::optional<FacadePart> part = PartOf(mesh, colour);
    if (!part.has_value()) {
        return faces;
    }
    for (std::size_t p = part->mFirstPoint; p < part->mFirstPoint + part->mPointCount; p += 4) {
        FaceBox face{1e9, -1e9, 1e9, -1e9, 1e9, -1e9};
        for (std::size_t k = p; k < p + 4; ++k) {
            const auto& position = mesh.mPoints[k].mPosition;
            face.mLeftM = std::min(face.mLeftM, static_cast<double>(position[0]));
            face.mRightM = std::max(face.mRightM, static_cast<double>(position[0]));
            face.mBottomM = std::min(face.mBottomM, static_cast<double>(position[1]));
            face.mTopM = std::max(face.mTopM, static_cast<double>(position[1]));
            face.mBackM = std::min(face.mBackM, static_cast<double>(position[2]));
            face.mFrontM = std::max(face.mFrontM, static_cast<double>(position[2]));
        }
        faces.push_back(face);
    }
    return faces;
}

// The windows of `mesh` with frames of `frame`: how many stand in each row, by the height of their
// frame's bottom in millimetres.
std::map<long, std::size_t> WindowRows(const FacadeMesh& mesh,
                                       std::string_view frame = "white_frame") {
    std::map<long, std::size_t> rows;
    for (const FaceBox& face : FacesOf(mesh, frame)) {
        ++rows[std::lround(face.mBottomM * 1000.0)];
    }
    return rows;
}

FacadeMesh TicketMesh(LevelOfDetail detail, EdgeSide side = EdgeSide::Street) {
    const ExampleWalls::Example wall = ExampleWalls::TicketWall();
    // The same rules on a wall at a yard.
    const std::optional<RuleFile> file =
        ReadBuildings(wall.mBuildings + "\nCourtyardWall = \"StreetWall\"");
    if (!file.has_value()) {
        return {};
    }
    return Made(*file, WallAlongEast(wall.mLengthM, wall.mEavesM, side),
                BuildingFacts(wall.mHeights), wall.mLook, detail);
}

} // namespace

// ---- The wall of the ticket

TEST(Facade, PutsThreeRowsOfSixWindowsOnTheWallOfTheTicket) {
    const FacadeMesh mesh = TicketMesh(LevelOfDetail::Full);
    const std::map<long, std::size_t> rows = WindowRows(mesh);
    ASSERT_EQ(rows.size(), 3U);
    // Each storey is 3.5 m high, from 4.8 m up, and the sills are 0.85 m above the floor: the
    // frames start 0.07 m below them.
    const std::array<long, 3> bottomsMm = {5580, 9080, 12580};
    std::size_t row = 0;
    for (const auto& [bottomMm, count] : rows) {
        EXPECT_EQ(count, 6U);
        EXPECT_NEAR(static_cast<double>(bottomMm), static_cast<double>(bottomsMm.at(row)), 1.0);
        ++row;
    }
    // Six pieces of 3 m: each window in the middle of its own.
    std::vector<FaceBox> frames = FacesOf(mesh, "white_frame");
    std::ranges::sort(frames, {}, [](const FaceBox& face) { return face.mLeftM; });
    for (std::size_t i = 0; i < frames.size(); ++i) {
        // Three rows: each column holds three frames.
        const std::size_t column = i / 3;
        const double middleM = (3.0 * static_cast<double>(column)) + 1.5;
        EXPECT_NEAR((frames[i].mLeftM + frames[i].mRightM) / 2.0, middleM, 1e-4);
        EXPECT_NEAR(frames[i].mRightM - frames[i].mLeftM, 1.15 + 0.14, 1e-4);
    }
}

TEST(Facade, GivesTheWallOfTheTicketTheTrianglesOfEachLevel) {
    EXPECT_EQ(TicketMesh(LevelOfDetail::Full).mTriangles.size(), 180U);
    EXPECT_EQ(TicketMesh(LevelOfDetail::Simpler).mTriangles.size(), 72U);
    EXPECT_EQ(TicketMesh(LevelOfDetail::Simpler, EdgeSide::Other).mTriangles.size(), 36U);
    EXPECT_EQ(TicketMesh(LevelOfDetail::WallsAndRoofs).mTriangles.size(), 0U);
}

TEST(Facade, PutsARowOfWindowsInEveryUpperStorey) {
    const ExampleWalls::Example wall = ExampleWalls::TicketWall();
    const std::optional<RuleFile> file = ReadBuildings(wall.mBuildings);
    ASSERT_TRUE(file.has_value());
    std::size_t checked = 0;
    for (const double storeyM : {2.5, 3.0, 3.5}) {
        for (int storeys = 1; storeys <= 8; ++storeys) {
            const Heights heights{.mStoreyM = storeyM, .mStoreys = static_cast<double>(storeys)};
            // With 0.4 m of wall above the top storey.
            const FacadeMesh mesh = Made(*file, WallAlongEast(18.0, heights.TopM() + 0.4),
                                         BuildingFacts(heights), wall.mLook);
            const std::map<long, std::size_t> rows = WindowRows(mesh);
            EXPECT_EQ(rows.size(), static_cast<std::size_t>(storeys - 1))
                << storeys << " storeys of " << storeyM << " m";
            for (const auto& [bottomMm, count] : rows) {
                EXPECT_EQ(count, 6U);
            }
            ++checked;
        }
    }
    EXPECT_EQ(checked, 24U);
}

TEST(Facade, GivesEveryWindowOfAVillageWallItsShutters) {
    // A window 0.9 m wide with its shutters takes exactly the 1.9 m of its piece.
    const std::optional<RuleFile> file =
        ReadBuildings("StreetWall = \"across { repeat 1.9: ShutteredWindow | rest: Plain }\"");
    ASSERT_TRUE(file.has_value());
    const Heights heights{.mBaseM = 0.35, .mGroundFloorM = 2.6, .mStoreys = 1.0};
    for (const std::size_t windows : {1U, 6U, 7U, 8U, 20U}) {
        const double lengthM = (static_cast<double>(windows) * 1.9) + 0.6;
        const FacadeMesh mesh = Made(*file, WallAlongEast(lengthM, heights.TopM()),
                                     BuildingFacts(heights), Look("white_frame", 0.9, 1.25, 0.75));
        EXPECT_EQ(FacesOf(mesh, "white_frame").size(), windows);
        EXPECT_EQ(FacesOf(mesh, "shutter").size(), 2 * windows);
    }
}

TEST(Facade, GivesASharedWallNothing) {
    EXPECT_TRUE(TicketMesh(LevelOfDetail::Full, EdgeSide::SharedWall).mTriangles.empty());
}

TEST(Facade, LeavesAWallPlainWhenTheDistrictKindHasNoRuleForIt) {
    const std::optional<RuleFile> file = ReadBuildings("Floor = \"Window\"");
    ASSERT_TRUE(file.has_value());
    EXPECT_TRUE(Made(*file, WallAlongEast(10.0, 8.0), BuildingFacts(), Look()).mTriangles.empty());
}

TEST(Facade, StartsAWallAtAYardWithTheRuleCourtyardWall) {
    const std::optional<RuleFile> file =
        ReadBuildings("StreetWall = \"Band\"\nCourtyardWall = \"Cornice\"");
    ASSERT_TRUE(file.has_value());
    const FacadeMesh street = Made(*file, WallAlongEast(10.0, 0.3), BuildingFacts(), Look());
    const FacadeMesh yard =
        Made(*file, WallAlongEast(10.0, 0.3, EdgeSide::Other), BuildingFacts(), Look());
    ASSERT_EQ(FacesOf(street, "light_trim").size(), 5U);
    ASSERT_EQ(FacesOf(yard, "light_trim").size(), 5U);
    // A band sticks out 0.14 m, a cornice as far as it is high.
    EXPECT_NEAR(FacesOf(street, "light_trim")[0].mFrontM, 0.14, 1e-6);
    EXPECT_NEAR(FacesOf(yard, "light_trim")[0].mFrontM, 0.3, 1e-6);
}

// ---- Cuts

TEST(Facade, CutsAcrossFromTheLeftAndFromTheRightAsSeenFromOutside) {
    // In `buildings`, a side comes from a Choice of `left` and `right`.
    const std::string_view rules = "StreetWall = \"across from side { 2: Band }\"";
    const std::optional<RuleFile> left =
        ReadBuildings(rules, "side = { per = \"building\", from = \"100%: left\" }");
    const std::optional<RuleFile> right =
        ReadBuildings(rules, "side = { per = \"building\", from = \"100%: right\" }");
    ASSERT_TRUE(left.has_value() && right.has_value());
    // Along the east axis, with the street to the south: the left is to the west.
    const std::vector<FaceBox> west =
        FacesOf(Made(*left, WallAlongEast(10.0, 1.0), BuildingFacts(), Look()), "light_trim");
    const std::vector<FaceBox> east =
        FacesOf(Made(*right, WallAlongEast(10.0, 1.0), BuildingFacts(), Look()), "light_trim");
    ASSERT_FALSE(west.empty());
    ASSERT_FALSE(east.empty());
    EXPECT_NEAR(west[0].mLeftM, 0.0, 1e-6);
    EXPECT_NEAR(west[0].mRightM, 2.0, 1e-6);
    EXPECT_NEAR(east[0].mLeftM, 8.0, 1e-6);
    EXPECT_NEAR(east[0].mRightM, 10.0, 1e-6);
}

TEST(Facade, TurnsOnlyAcrossRound) {
    const std::optional<RuleFile> file =
        ReadBuildings("StreetWall = \"up from side { 0.5: Band }\"",
                      "side = { per = \"building\", from = \"100%: right\" }");
    ASSERT_TRUE(file.has_value());
    const std::vector<FaceBox> faces =
        FacesOf(Made(*file, WallAlongEast(10.0, 4.0), BuildingFacts(), Look()), "light_trim");
    ASSERT_FALSE(faces.empty());
    EXPECT_NEAR(faces[0].mBottomM, 0.0, 1e-6);
    EXPECT_NEAR(faces[0].mTopM, 0.5, 1e-6);
}

TEST(Facade, PutsTheSecondSizeOfARectangleAcrossTheCut) {
    // Across: the height from the bottom. Up: the width from the left.
    const std::optional<RuleFile> across =
        ReadBuildings("StreetWall = \"across { 1: Plain | 3 x 0.5: Band }\"");
    const std::optional<RuleFile> up =
        ReadBuildings("StreetWall = \"up { 1: Plain | 0.5 x 3: Band }\"");
    ASSERT_TRUE(across.has_value() && up.has_value());
    const std::vector<FaceBox> low =
        FacesOf(Made(*across, WallAlongEast(10.0, 4.0), BuildingFacts(), Look()), "light_trim");
    const std::vector<FaceBox> narrow =
        FacesOf(Made(*up, WallAlongEast(10.0, 4.0), BuildingFacts(), Look()), "light_trim");
    ASSERT_FALSE(low.empty());
    ASSERT_FALSE(narrow.empty());
    EXPECT_NEAR(low[0].mLeftM, 1.0, 1e-6);
    EXPECT_NEAR(low[0].mRightM, 4.0, 1e-6);
    EXPECT_NEAR(low[0].mBottomM, 0.0, 1e-6);
    EXPECT_NEAR(low[0].mTopM, 0.5, 1e-6);
    EXPECT_NEAR(narrow[0].mLeftM, 0.0, 1e-6);
    EXPECT_NEAR(narrow[0].mRightM, 3.0, 1e-6);
    EXPECT_NEAR(narrow[0].mBottomM, 1.0, 1e-6);
    EXPECT_NEAR(narrow[0].mTopM, 1.5, 1e-6);
}

TEST(Facade, GivesARectangleTheWholePieceWhenItsSecondSizeMissesItByRoundingOnly) {
    // The tolerance is 2 grid units, just under 2 mm: a band 3 mm lower than the wall keeps its
    // height, one 1 mm lower, or 1 mm higher, reaches exactly to the wall's top.
    std::size_t checked = 0;
    for (const auto& [heightM, topM] :
         {std::pair{3.997, 3.997}, std::pair{3.999, 4.0}, std::pair{4.001, 4.0}}) {
        const std::optional<RuleFile> file =
            ReadBuildings(std::format("StreetWall = \"across {{ 3 x {:.3f}: Band }}\"", heightM));
        ASSERT_TRUE(file.has_value());
        const std::vector<FaceBox> faces =
            FacesOf(Made(*file, WallAlongEast(10.0, 4.0), BuildingFacts(), Look()), "light_trim");
        ASSERT_FALSE(faces.empty()) << heightM;
        EXPECT_NEAR(faces[0].mBottomM, 0.0, 1e-6) << heightM;
        EXPECT_NEAR(faces[0].mTopM, topM, 1e-6) << heightM;
        ++checked;
    }
    EXPECT_EQ(checked, 3U);
}

TEST(Facade, TriesTheNextCaseWhenACutDoesNotApply) {
    using CityGrammar::Detail::CutDirection;
    using CityGrammar::Detail::Side;
    using CityGrammar::Detail::SideKind;
    // Too long, too high, `back`, and a Choice that names no side here.
    std::size_t checked = 0;
    for (const std::string_view first :
         {"across { 11: Cornice }", "across { 1 x 2: Cornice }", "back { 1: Cornice }",
          "across from side { 1: Cornice }"}) {
        const std::optional<RuleFile> file = ReadBuildings(
            "StreetWall = [{ do = \"" + std::string(first) + "\" }, { do = \"Band\" }]",
            // A Choice without a result here, since its only case doesn't apply.
            "side = { per = \"lot\", from = [{ when = \"centre.distance > 1000\", do = "
            "\"100%: left\" }] }");
        ASSERT_TRUE(file.has_value()) << first;
        const std::vector<FaceBox> faces =
            FacesOf(Made(*file, WallAlongEast(10.0, 1.0), BuildingFacts(), Look()), "light_trim");
        ASSERT_EQ(faces.size(), 5U) << first;
        EXPECT_NEAR(faces[0].mFrontM, 0.14, 1e-6) << first;
        ++checked;
    }
    // `around` and `from paired_side` exist only in Placement, so the reader refuses them here:
    // trees made by hand have them.
    const std::optional<RuleFile> file =
        ReadBuildings("StreetWall = [{ do = \"across { 1: Cornice }\" }, { do = \"Band\" }]");
    ASSERT_TRUE(file.has_value());
    for (const bool around : {true, false}) {
        RuleFile changed = *file;
        auto& rule = changed.mDistrictKinds[0].mBuildingsRules[0].mCases[0].mDo.mValue;
        if (around) {
            rule.mDirection = CutDirection::Around;
        } else {
            rule.mFrom = Side{.mKind = SideKind::PairedSide};
        }
        const std::vector<FaceBox> faces =
            FacesOf(Made(changed, WallAlongEast(10.0, 1.0), BuildingFacts(), Look()), "light_trim");
        ASSERT_EQ(faces.size(), 5U) << around;
        EXPECT_NEAR(faces[0].mFrontM, 0.14, 1e-6) << around;
        ++checked;
    }
    EXPECT_EQ(checked, 6U);
    // When no case applies, the wall stays plain.
    const std::optional<RuleFile> none = ReadBuildings("StreetWall = \"across { 11: Cornice }\"");
    ASSERT_TRUE(none.has_value());
    EXPECT_TRUE(Made(*none, WallAlongEast(10.0, 1.0), BuildingFacts(), Look()).mTriangles.empty());
}

TEST(Facade, LeavesTheShapesOfARoofPlainOnAWall) {
    for (const std::string_view shape : {"Dormer", "Chimney", "SolarPanels", "Plain"}) {
        const std::optional<RuleFile> file =
            ReadBuildings("StreetWall = \"" + std::string(shape) + "\"");
        ASSERT_TRUE(file.has_value()) << shape;
        EXPECT_TRUE(
            Made(*file, WallAlongEast(10.0, 6.0), BuildingFacts(), Look()).mTriangles.empty())
            << shape;
    }
}

// ---- Facts

TEST(Facade, SetsTheStoreyOfEachPieceAndWhetherItIsTheTopOne) {
    // The width of each cornice is the number of the storey, and the top storey's sticks out
    // 0.6 m, the others 0.14 m as bands.
    const std::optional<RuleFile> file = ReadBuildings(
        "StreetWall = \"up { building.base_height + building.ground_floor_height: Mark | repeat "
        "building.storey_height: Mark | rest: Mark }\"\n"
        "Mark = \"up { 0.5: Plain | 0.7: Line }\"\n"
        "Line = [{ when = \"storey.top\", do = \"across { storey.number: Cornice }\" }, "
        "{ do = \"across { storey.number: Band }\" }]");
    ASSERT_TRUE(file.has_value());
    // 3 storeys and 2 m above them: those 2 m count as the third.
    const Heights heights{.mStoreys = 3.0};
    const FacadeMesh mesh =
        Made(*file, WallAlongEast(10.0, heights.TopM() + 2.0), BuildingFacts(heights), Look());
    std::vector<FaceBox> fronts;
    for (const FaceBox& face : FacesOf(mesh, "light_trim")) {
        if (face.mFrontM - face.mBackM < 1e-6 && face.mBottomM < face.mTopM - 0.1) {
            fronts.push_back(face);
        }
    }
    std::ranges::sort(fronts, {}, [](const FaceBox& face) { return face.mBottomM; });
    ASSERT_EQ(fronts.size(), 4U);
    // Ground floor, storey 2, storey 3, and above the top storey.
    const std::array<double, 4> widths = {1.0, 2.0, 3.0, 3.0};
    // A cornice 0.7 m high sticks out 0.6 m.
    const std::array<double, 4> out = {0.14, 0.14, 0.6, 0.6};
    for (std::size_t i = 0; i < fronts.size(); ++i) {
        EXPECT_NEAR(fronts[i].mRightM - fronts[i].mLeftM, widths.at(i), 1e-6) << i;
        EXPECT_NEAR(fronts[i].mFrontM, out.at(i), 1e-6) << i;
    }
}

TEST(Facade, SetsWhatTheWallFaces) {
    const std::string rules = "Mark = [{ when = \"wall.faces is street\", do = \"Band\" }, "
                              "{ when = \"wall.faces is courtyard\", do = \"Cornice\" }]";
    const std::optional<RuleFile> file =
        ReadBuildings("StreetWall = \"Mark\"\nCourtyardWall = \"Mark\"\n" + rules);
    ASSERT_TRUE(file.has_value());
    const std::vector<FaceBox> street =
        FacesOf(Made(*file, WallAlongEast(10.0, 0.4), BuildingFacts(), Look()), "light_trim");
    const std::vector<FaceBox> yard =
        FacesOf(Made(*file, WallAlongEast(10.0, 0.4, EdgeSide::Other), BuildingFacts(), Look()),
                "light_trim");
    ASSERT_FALSE(street.empty());
    ASSERT_FALSE(yard.empty());
    EXPECT_NEAR(street[0].mFrontM, 0.14, 1e-6);
    EXPECT_NEAR(yard[0].mFrontM, 0.4, 1e-6);
}

// ---- Rolls

namespace {

// Which of `count` pieces of 1 m of a wall got a band, by a chance of 50 % each.
std::vector<bool> Banded(const RuleFile& file, const Place& place, std::size_t count = 40) {
    const FacadeMesh mesh = Made(file, WallAlongEast(static_cast<double>(count), 0.5),
                                 BuildingFacts(), Look(), LevelOfDetail::Full, place);
    std::vector<bool> banded(count, false);
    for (const FaceBox& face : FacesOf(mesh, "light_trim")) {
        const auto at = static_cast<std::size_t>(std::floor((face.mLeftM + face.mRightM) / 2.0));
        if (at < count) {
            banded[at] = true;
        }
    }
    return banded;
}

} // namespace

TEST(Facade, RollsTwoWallsWithDifferentKeysDifferently) {
    const std::optional<RuleFile> file =
        ReadBuildings("StreetWall = \"across { repeat 1: Piece }\"\n"
                      "Piece = [{ chance = 50, do = \"Band\" }, { do = \"Plain\" }]");
    ASSERT_TRUE(file.has_value());
    const std::vector<bool> first = Banded(*file, WallPlace(0));
    const std::vector<bool> second = Banded(*file, WallPlace(1));
    EXPECT_NE(first, second);
    EXPECT_EQ(first, Banded(*file, WallPlace(0)));
    EXPECT_GT(std::ranges::count(first, true), 5);
    EXPECT_GT(std::ranges::count(first, false), 5);
}

TEST(Facade, GivesAChoicePerBuildingOneResultForAllPiecesOfAWall) {
    const std::optional<RuleFile> file =
        ReadBuildings("StreetWall = \"across { repeat 1: Piece }\"\n"
                      "Piece = [{ when = \"trim is band\", do = \"Band\" }, { do = \"Plain\" }]",
                      "trim = { per = \"building\", from = \"50%: band | 50%: plain\" }");
    ASSERT_TRUE(file.has_value());
    std::size_t all = 0;
    std::size_t none = 0;
    for (std::size_t building = 0; building < 20; ++building) {
        const std::vector<bool> banded = Banded(*file, WallPlace(0, building));
        const auto count = std::ranges::count(banded, true);
        EXPECT_TRUE(count == 0 || count == 40) << count;
        all += count == 40 ? 1U : 0U;
        none += count == 0 ? 1U : 0U;
    }
    EXPECT_GT(all, 2U);
    EXPECT_GT(none, 2U);
}

TEST(Facade, AddingARuleChangesNoOtherRoll) {
    const std::string rules = "StreetWall = \"across { repeat 1: Piece }\"\n"
                              "Piece = [{ chance = 50, do = \"Band\" }, { do = \"Plain\" }]";
    const std::optional<RuleFile> file = ReadBuildings(rules);
    const std::optional<RuleFile> more =
        ReadBuildings("Other = [{ chance = 50, do = \"Band\" }, { do = \"Plain\" }]\n" + rules);
    ASSERT_TRUE(file.has_value() && more.has_value());
    for (std::size_t wall = 0; wall < 5; ++wall) {
        EXPECT_EQ(Banded(*file, WallPlace(wall)), Banded(*more, WallPlace(wall)));
    }
}

// ---- Mistakes

TEST(Facade, ReportsRulesThatCallEachOtherWithTheLineOfTheCase) {
    // The rules of `buildings` start on line 8.
    const std::optional<RuleFile> file =
        ReadBuildings("StreetWall = \"Ping\"\nPing = \"Pong\"\nPong = \"Ping\"");
    ASSERT_TRUE(file.has_value());
    const Result<FacadeMesh> made =
        ExampleWalls::FacadeOf(*file, WallAlongEast(10.0, 6.0), BuildingFacts(), Look());
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error().mCode, ErrorCode::RuleFileInvalid);
    // The wall's rule is level 1, so level 65, one too deep, is Pong, which the case of Ping names.
    EXPECT_EQ(made.error().mLine, 9);
    EXPECT_EQ(made.error().mColumn, 9);
    EXPECT_EQ(made.error().mKeyPath, "town.buildings.Ping");
    EXPECT_NE(made.error().mMessage.find("64"), std::string::npos) << made.error().mMessage;
}

TEST(Facade, ReportsACutThatMakesTooManyPartsWithItsCase) {
    const std::optional<RuleFile> file =
        ReadBuildings("StreetWall = [{ when = \"storey.number > 10\", do = \"Band\" },\n"
                      "              { do = \"across { repeat 0.001: Band }\" }]");
    ASSERT_TRUE(file.has_value());
    const Result<FacadeMesh> made =
        ExampleWalls::FacadeOf(*file, WallAlongEast(18.0, 6.0), BuildingFacts(), Look());
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error().mCode, ErrorCode::RuleFileInvalid);
    EXPECT_EQ(made.error().mLine, 9);
    EXPECT_EQ(made.error().mColumn, 23);
    EXPECT_EQ(made.error().mKeyPath, "town.buildings.StreetWall[1].do");
    EXPECT_NE(made.error().mMessage.find("10000"), std::string::npos) << made.error().mMessage;
}

TEST(Facade, CountsThePartsOfAllCutsOnAWallTogether) {
    // 100 rows of 100 pieces, and 100 rows: 10,100 parts.
    const std::optional<RuleFile> file = ReadBuildings(
        "StreetWall = \"up { repeat 0.1: Row }\"\nRow = \"across { repeat 0.1: Band }\"");
    ASSERT_TRUE(file.has_value());
    const Result<FacadeMesh> made =
        ExampleWalls::FacadeOf(*file, WallAlongEast(10.0, 10.0), BuildingFacts(), Look());
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error().mLine, 9);
    EXPECT_EQ(made.error().mKeyPath, "town.buildings.Row");
    // 99 rows of 100 are still allowed.
    const Result<FacadeMesh> fewer =
        ExampleWalls::FacadeOf(*file, WallAlongEast(9.9, 9.9), BuildingFacts(), Look());
    EXPECT_TRUE(fewer.has_value());
}

// ---- Geometry

namespace {

// `mesh`, every position turned by the rotation whose first column is (cos, sin) on the ground,
// east and north, and moved by (eastM, northM).
FacadeMesh Turned(const FacadeMesh& mesh, double cos, double sin, double eastM, double northM) {
    FacadeMesh turned = mesh;
    for (auto& point : turned.mPoints) {
        for (std::array<float, 3>* vector : {&point.mPosition, &point.mNormal}) {
            const double east = static_cast<double>((*vector)[0]);
            const double north = -static_cast<double>((*vector)[2]);
            const bool position = vector == &point.mPosition;
            const double newEast = (cos * east) - (sin * north) + (position ? eastM : 0.0);
            const double newNorth = (sin * east) + (cos * north) + (position ? northM : 0.0);
            (*vector)[0] = static_cast<float>(newEast);
            (*vector)[2] = static_cast<float>(-newNorth);
        }
    }
    return turned;
}

// The largest distance between the positions of two meshes of the same shape, or infinity when
// their shapes differ.
double Distance(const FacadeMesh& first, const FacadeMesh& second) {
    if (first.mPoints.size() != second.mPoints.size() || first.mTriangles != second.mTriangles) {
        return 1e9;
    }
    double most = 0.0;
    for (std::size_t i = 0; i < first.mPoints.size(); ++i) {
        for (std::size_t axis = 0; axis < 3; ++axis) {
            most =
                std::max(most, std::fabs(static_cast<double>(first.mPoints[i].mPosition[axis]) -
                                         static_cast<double>(second.mPoints[i].mPosition[axis])));
            most = std::max(most, std::fabs(static_cast<double>(first.mPoints[i].mNormal[axis]) -
                                            static_cast<double>(second.mPoints[i].mNormal[axis])));
        }
    }
    return most;
}

} // namespace

TEST(Facade, GivesAWallAt45DegreesAndOneFarFromTheZeroPointTheMeshOfOneAlongTheGrid) {
    for (const ExampleWalls::Example& example : ExampleWalls::All()) {
        const std::optional<RuleFile> file = ReadBuildings(example.mBuildings);
        ASSERT_TRUE(file.has_value());
        const FactValues facts = BuildingFacts(example.mHeights);
        // 45 degrees to the grid, north-east: its length is within half a grid unit of the
        // example's.
        const std::int64_t sideGu =
            std::llround(static_cast<double>(MetresToGu(example.mLengthM)) / std::sqrt(2.0));
        const double lengthM = CityGrammar::Detail::GuToMetres(sideGu) * std::sqrt(2.0);
        const FacadeMesh along =
            Made(*file, WallAlongEast(lengthM, example.mEavesM), facts, example.mLook);
        ASSERT_FALSE(along.mTriangles.empty());
        const FacadeWall slanted{.mStart = GridPoint{},
                                 .mEnd = GridPoint{.mEast = sideGu, .mNorth = sideGu},
                                 .mZero = GridPoint{},
                                 .mEavesM = example.mEavesM,
                                 .mSide = EdgeSide::Street};
        const double half = std::sqrt(0.5);
        EXPECT_LT(Distance(Made(*file, slanted, facts, example.mLook),
                           Turned(along, half, half, 0.0, 0.0)),
                  0.001)
            << example.mName;
        // 1,500 m east and 900 m south of the zero point, along the west axis.
        const GridPoint start{.mEast = MetresToGu(1500.0), .mNorth = MetresToGu(-900.0)};
        const FacadeWall far{
            .mStart = start,
            .mEnd = GridPoint{.mEast = start.mEast - MetresToGu(lengthM), .mNorth = start.mNorth},
            .mZero = GridPoint{},
            .mEavesM = example.mEavesM,
            .mSide = EdgeSide::Street};
        EXPECT_LT(Distance(Made(*file, far, facts, example.mLook),
                           Turned(along, -1.0, 0.0, 1500.0, -900.0)),
                  0.001)
            << example.mName;
    }
}

TEST(Facade, MakesTheExampleWallsInBothLevels) {
    for (const ExampleWalls::Example& example : ExampleWalls::All()) {
        const std::optional<RuleFile> file = ReadBuildings(example.mBuildings);
        ASSERT_TRUE(file.has_value());
        const FacadeWall wall = WallAlongEast(example.mLengthM, example.mEavesM);
        const FactValues facts = BuildingFacts(example.mHeights);
        const FacadeMesh full = Made(*file, wall, facts, example.mLook);
        const FacadeMesh simpler = Made(*file, wall, facts, example.mLook, LevelOfDetail::Simpler);
        EXPECT_GT(full.mTriangles.size(), simpler.mTriangles.size()) << example.mName;
        EXPECT_FALSE(simpler.mTriangles.empty()) << example.mName;
        // Everything stands in front of the wall, between its ends, and below its eaves, but the
        // slab of a balcony.
        for (const auto& point : full.mPoints) {
            EXPECT_GE(point.mPosition[0], -1e-4F);
            EXPECT_LE(point.mPosition[0], static_cast<float>(example.mLengthM) + 1e-4F);
            EXPECT_LE(point.mPosition[1], static_cast<float>(example.mEavesM) + 1e-4F);
            EXPECT_GE(point.mPosition[2], 0.0F);
        }
    }
}
