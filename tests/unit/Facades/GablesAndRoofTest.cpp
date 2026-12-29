#include "Facades/GablesAndRoof.hpp"

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Facades/ExampleWalls.hpp"
#include "unit/Facades/FacadeChecks.hpp"
#include "unit/Facades/WholeBuildings.hpp"
#include "unit/Roofs/SkeletonOutlines.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using CityGrammar::ErrorCode;
using CityGrammar::Result;
using CityGrammar::Detail::Building;
using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::KeyOfGable;
using CityGrammar::Detail::KeyOfRoofSide;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::MakeBuildingMesh;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Place;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RoofKind;
using CityGrammar::Detail::RuleFile;
using ExampleWalls::BuildingFacts;
using ExampleWalls::ColourIndex;
using ExampleWalls::Look;
using ExampleWalls::RuleFileText;
using FacadeChecks::Distance;
using FacadeChecks::ReadBuildings;
using FacadeChecks::Turned;
using SkeletonOutlines::At;
using SkeletonOutlines::Rectangle;
using WholeBuildings::BuildingPlace;
using WholeBuildings::TicketBuilding;
using WholeBuildings::TicketHeights;

namespace {

// What MakeGablesAndRoof makes of `building`, failing the test on a mistake or a fault of the mesh.
FacadeMesh Made(const RuleFile& file, const Building& building,
                LevelOfDetail detail = LevelOfDetail::Full, const BuildingLook& look = Look(),
                const Place& place = BuildingPlace(),
                const FactValues& facts = BuildingFacts(TicketHeights())) {
    const BuildingMesh mesh = MakeBuildingMesh(building);
    Result<FacadeMesh> made =
        WholeBuildings::GablesAndRoofOf(file, building, mesh, facts, look, detail, place);
    if (!made.has_value()) {
        ADD_FAILURE() << made.error().mMessage;
        return {};
    }
    EXPECT_EQ(FacadeChecks::FaultOf(made.value()), "");
    return std::move(made).value();
}

// What MakeGablesAndRoof makes of `building` with the rules `buildings`.
FacadeMesh Made(std::string_view buildings, const Building& building,
                LevelOfDetail detail = LevelOfDetail::Full, const BuildingLook& look = Look()) {
    const std::optional<RuleFile> file = ReadBuildings(buildings);
    if (!file.has_value()) {
        return {};
    }
    return Made(*file, building, detail, look);
}

// A face of a mesh: the indices of its points, from its fan of triangles.
struct MeshFace {
    std::size_t mColour = 0;
    std::vector<std::uint32_t> mPoints;
};

// The faces of `mesh`. Each has points of its own, and its triangles share its first point.
std::vector<MeshFace> FacesOf(const FacadeMesh& mesh) {
    std::vector<MeshFace> faces;
    for (const FacadePart& part : mesh.mParts) {
        std::optional<std::uint32_t> first;
        for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
             ++t) {
            const auto& triangle = mesh.mTriangles[t];
            if (first != triangle[0]) {
                faces.push_back({.mColour = part.mColour, .mPoints = {}});
                first = triangle[0];
            }
            for (const std::uint32_t index : triangle) {
                if (std::ranges::find(faces.back().mPoints, index) == faces.back().mPoints.end()) {
                    faces.back().mPoints.push_back(index);
                }
            }
        }
    }
    return faces;
}

// A box around points of a mesh, in metres: east, up and north.
struct Box {
    double mMinEast = 1e9;
    double mMaxEast = -1e9;
    double mMinUp = 1e9;
    double mMaxUp = -1e9;
    double mMinNorth = 1e9;
    double mMaxNorth = -1e9;
    std::array<float, 3> mNormal{};
};

Box BoxOf(const FacadeMesh& mesh, const MeshFace& face) {
    Box box;
    for (const std::uint32_t index : face.mPoints) {
        const auto& position = mesh.mPoints[index].mPosition;
        const double east = static_cast<double>(position[0]);
        const double up = static_cast<double>(position[1]);
        const double north = -static_cast<double>(position[2]);
        box.mMinEast = std::min(box.mMinEast, east);
        box.mMaxEast = std::max(box.mMaxEast, east);
        box.mMinUp = std::min(box.mMinUp, up);
        box.mMaxUp = std::max(box.mMaxUp, up);
        box.mMinNorth = std::min(box.mMinNorth, north);
        box.mMaxNorth = std::max(box.mMaxNorth, north);
        box.mNormal = mesh.mPoints[index].mNormal;
    }
    return box;
}

// The boxes of the faces of `mesh` in the colour called `colour`.
std::vector<Box> BoxesOf(const FacadeMesh& mesh, std::string_view colour) {
    std::vector<Box> boxes;
    for (const MeshFace& face : FacesOf(mesh)) {
        if (face.mColour == ColourIndex(colour)) {
            boxes.push_back(BoxOf(mesh, face));
        }
    }
    return boxes;
}

// The faces of `boxes` that look the way of (east, up, north), give or take rounding.
std::vector<Box> Looking(const std::vector<Box>& boxes, double east, double up, double north) {
    std::vector<Box> looking;
    for (const Box& box : boxes) {
        const double dot = (static_cast<double>(box.mNormal[0]) * east) +
                           (static_cast<double>(box.mNormal[1]) * up) -
                           (static_cast<double>(box.mNormal[2]) * north);
        if (dot > 0.999) {
            looking.push_back(box);
        }
    }
    return looking;
}

// The dormers of `mesh`: the box of each front, which looks out and is white, or slate.
std::vector<Box> DormerFronts(const FacadeMesh& mesh, std::string_view walls = "white") {
    std::vector<Box> fronts;
    for (const Box& box : BoxesOf(mesh, walls)) {
        if (std::fabs(static_cast<double>(box.mNormal[1])) < 1e-6 &&
            std::fabs(box.mMaxNorth - box.mMinNorth) < 1e-4 &&
            std::fabs(box.mMaxEast - box.mMinEast) > 1e-4) {
            fronts.push_back(box);
        }
    }
    return fronts;
}

std::size_t Count(const FacadeMesh& mesh, std::string_view colour) {
    return BoxesOf(mesh, colour).size();
}

constexpr double kNear = 1e-4;

} // namespace

// ---- Dormers

TEST(GablesAndRoof, PutsFourDormersAtTheStreetOfTheBuildingOfTheTicket) {
    const std::string rules = "StreetRoof = \"across { repeat 2.5: Dormer }\"";
    for (const double slope : {1.05, 0.75}) {
        const FacadeMesh mesh = Made(rules, TicketBuilding(slope));
        const std::vector<Box> fronts = DormerFronts(mesh);
        ASSERT_EQ(fronts.size(), 4U) << slope;
        for (std::size_t i = 0; i < fronts.size(); ++i) {
            const Box& front = fronts[i];
            // At the street, to the south, 1.2 m from the wall, in the middle of its piece.
            EXPECT_NEAR(front.mMinNorth, 1.2, kNear);
            EXPECT_NEAR((front.mMinEast + front.mMaxEast) / 2.0,
                        1.25 + (2.5 * static_cast<double>(i)), kNear);
            EXPECT_NEAR(front.mMaxEast - front.mMinEast, 1.3, kNear);
            EXPECT_GT(front.mNormal[2], 0.999F);
            // Its eaves 1.5 m above its foot, and its ridge 0.45 m higher.
            const double footM = 5.0 + (1.2 * slope);
            EXPECT_NEAR(front.mMaxUp, footM + 1.5 + 0.45, kNear);
            EXPECT_NEAR(front.mMinUp, footM - 0.1, kNear);
        }
        // Nothing behind.
        for (const auto& point : mesh.mPoints) {
            EXPECT_LT(-point.mPosition[2], 4.0F);
        }
    }
    EXPECT_TRUE(DormerFronts(Made(rules, TicketBuilding(0.6))).empty());
}

TEST(GablesAndRoof, MakesADormerInBothLevels) {
    const std::string rules = "StreetRoof = \"across { rest: Plain | 4: Dormer | rest: Plain }\"";
    const FacadeMesh full = Made(rules, TicketBuilding(1.05));
    const FacadeMesh simpler = Made(rules, TicketBuilding(1.05), LevelOfDetail::Simpler);
    for (const FacadeMesh* mesh : {&full, &simpler}) {
        const bool isFull = mesh == &full;
        // Half as wide as its piece, from 4 m to 6 m: 1.6 m at most.
        const std::vector<Box> fronts = DormerFronts(*mesh);
        ASSERT_EQ(fronts.size(), 1U);
        EXPECT_NEAR(fronts[0].mMinEast, 4.2, kNear);
        EXPECT_NEAR(fronts[0].mMaxEast, 5.8, kNear);
        // Two sides, and two halves of a roof, which stick out 0.15 m in full.
        EXPECT_EQ(Count(*mesh, "white"), 3U);
        const std::vector<Box> roof = BoxesOf(*mesh, "red");
        ASSERT_EQ(roof.size(), 2U);
        const double overhangM = isFull ? 0.15 : 0.0;
        EXPECT_NEAR(std::min(roof[0].mMinEast, roof[1].mMinEast), 4.2 - overhangM, kNear);
        EXPECT_NEAR(std::max(roof[0].mMaxEast, roof[1].mMaxEast), 5.8 + overhangM, kNear);
        EXPECT_NEAR(roof[0].mMinNorth, 1.2 - overhangM, kNear);
        const double ridgeM = 5.0 + 1.26 + 1.95;
        EXPECT_NEAR(roof[0].mMaxUp, ridgeM, kNear);
        // The ridge runs back until it meets the roof, at the height of its ridge.
        EXPECT_NEAR(roof[0].mMaxNorth, (ridgeM - 5.0) / 1.05, kNear);
        // A window 0.2 m from its sides, from 0.3 m above its foot to 0.12 m below its eaves.
        const std::vector<Box> glass = BoxesOf(*mesh, "glass");
        ASSERT_FALSE(glass.empty());
        const std::vector<Box> frames = BoxesOf(*mesh, "white_frame");
        ASSERT_EQ(frames.size(), 1U);
        EXPECT_NEAR(frames[0].mMinEast, 4.4 - 0.07, kNear);
        EXPECT_NEAR(frames[0].mMaxEast, 5.6 + 0.07, kNear);
        EXPECT_NEAR(frames[0].mMinUp, 6.26 + 0.3 - 0.07, kNear);
        EXPECT_NEAR(frames[0].mMaxUp, 6.26 + 1.5 - 0.12 + 0.07, kNear);
        EXPECT_EQ(glass.size(), isFull ? 2U : 1U);
    }
    EXPECT_GT(full.mTriangles.size(), simpler.mTriangles.size());
}

TEST(GablesAndRoof, GivesADormerOnASlateRoofSlateWalls) {
    BuildingLook look = Look();
    look.mRoofColour = ColourIndex("slate");
    const FacadeMesh mesh =
        Made("StreetRoof = \"across { rest: Plain | 4: Dormer | rest: Plain }\"",
             TicketBuilding(1.05), LevelOfDetail::Full, look);
    EXPECT_EQ(DormerFronts(mesh, "slate").size(), 1U);
    EXPECT_EQ(Count(mesh, "slate"), 5U);
    EXPECT_EQ(Count(mesh, "white"), 0U);
}

TEST(GablesAndRoof, LeavesOutADormerWithoutRoomBesideIt) {
    // At the gable's end, a dormer 1.3 m wide needs a piece 1.9 m wide for 0.3 m of room.
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        EXPECT_EQ(DormerFronts(Made("StreetRoof = \"across { 1.92: Dormer | rest: Plain }\"",
                                    TicketBuilding(1.05), detail))
                      .size(),
                  1U);
        EXPECT_TRUE(DormerFronts(Made("StreetRoof = \"across { 1.88: Dormer | rest: Plain }\"",
                                      TicketBuilding(1.05), detail))
                        .empty());
    }
}

TEST(GablesAndRoof, HasTheSameDormersInBothLevels) {
    // A dormer 1.3 m wide needs 1.6 m for its roof, which sticks out in the full level only.
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        EXPECT_EQ(DormerFronts(Made("StreetRoof = \"across { rest: Plain | 1.61: Dormer | rest: "
                                    "Plain }\"",
                                    TicketBuilding(1.05), detail))
                      .size(),
                  1U);
        EXPECT_TRUE(DormerFronts(Made("StreetRoof = \"across { rest: Plain | 1.59: Dormer | rest: "
                                      "Plain }\"",
                                      TicketBuilding(1.05), detail))
                        .empty());
    }
}

TEST(GablesAndRoof, LeavesOutADormerWhoseRidgeDoesNotMeetItsSide) {
    // With a slope of 0.65 the roof's ridge is 2.6 m above the eaves, and the dormer's 0.78 m +
    // 1.95 m: its ridge would run over the roof's.
    EXPECT_TRUE(DormerFronts(Made("StreetRoof = \"Dormer\"", TicketBuilding(0.65))).empty());
    EXPECT_EQ(DormerFronts(Made("StreetRoof = \"Dormer\"", TicketBuilding(0.7))).size(), 1U);
}

TEST(GablesAndRoof, StandsDormersOnAMansard) {
    const Building building = WholeBuildings::Make(
        Rectangle(0.0, 0.0, 18.0, 12.5), WholeBuildings::kRowHouse, RoofKind::Mansard, 1.0, 15.0);
    const FacadeMesh mesh = Made(
        "StreetRoof = \"across { repeat 2.7: Dormer }\"\nCourtyardRoof = \"StreetRoof\"", building);
    const std::vector<Box> fronts = DormerFronts(mesh);
    ASSERT_EQ(fronts.size(), 12U);
    for (const Box& front : fronts) {
        const bool street = front.mNormal[2] > 0.0F;
        // 0.35 m from the wall, on the slope of 2.6, and 1.75 m high to its eaves.
        EXPECT_NEAR(street ? front.mMinNorth : 12.5 - front.mMinNorth, 0.35, kNear);
        const double footM = 15.0 + (0.35 * 2.6);
        EXPECT_NEAR(front.mMinUp, footM - 0.1, kNear);
        EXPECT_NEAR(front.mMaxUp, footM + 1.75 + 0.45, kNear);
    }
    // The ridge meets the upper slope of 0.42 from 2.92 m on.
    const std::vector<Box> roof = BoxesOf(mesh, "red");
    ASSERT_FALSE(roof.empty());
    const double ridgeM = 0.35 * 2.6 + 1.75 + 0.45;
    const double meetM = (2.92 / 2.6) + ((ridgeM - 2.92) / 0.42);
    double furthest = 0.0;
    for (const Box& box : roof) {
        furthest = std::max(furthest, std::min(box.mMaxNorth, 12.5 - box.mMinNorth));
    }
    EXPECT_NEAR(furthest, meetM, kNear);
}

TEST(GablesAndRoof, StandsDormersOnBothSidesOfARoofSteepToTheStreet) {
    // 20 m deep: on a building less deep, the steep face at the street ends below 2.9 m, and the
    // dormer's ridge would meet the face behind.
    const Building building =
        WholeBuildings::Make(Rectangle(0.0, 0.0, 18.0, 20.0), WholeBuildings::kRowHouse,
                             RoofKind::SteepToStreet, 1.0, 15.0);
    const FacadeMesh mesh = Made(
        "StreetRoof = \"across { repeat 3: Dormer }\"\nCourtyardRoof = \"StreetRoof\"", building);
    const std::vector<Box> fronts = DormerFronts(mesh);
    const std::vector<Box> street = Looking(fronts, 0.0, 0.0, -1.0);
    const std::vector<Box> yard = Looking(fronts, 0.0, 0.0, 1.0);
    EXPECT_EQ(street.size(), 6U);
    EXPECT_EQ(yard.size(), 6U);
    for (const Box& front : street) {
        // 0.35 m from the wall on the slope of 1.7.
        EXPECT_NEAR(front.mMinNorth, 0.35, kNear);
        EXPECT_NEAR(front.mMinUp, 15.0 + (0.35 * 1.7) - 0.1, kNear);
    }
    for (const Box& front : yard) {
        // 1.2 m from the wall, above the upright 0.9 m, on the slope of 0.16.
        EXPECT_NEAR(20.0 - front.mMaxNorth, 1.2, kNear);
        EXPECT_NEAR(front.mMinUp, 15.0 + 0.9 + (1.2 * 0.16) - 0.1, kNear);
    }
}

TEST(GablesAndRoof, StandsDormersAtTheStreetOfARoofSteepToTheStreetOnAFront12Point5MDeep) {
    // The ridge lies 2.65 m above the eaves, 1.56 m from the wall. A dormer 0.35 m from the wall
    // stands on the slope of 1.7 at 0.595 m, and its ridge lies 1.5 m + 0.45 m higher, at 2.545 m.
    const Building shallow =
        WholeBuildings::Make(Rectangle(0.0, 0.0, 18.0, 12.5), WholeBuildings::kRowHouse,
                             RoofKind::SteepToStreet, 1.0, 15.0);
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        const std::vector<Box> fronts =
            DormerFronts(Made("StreetRoof = \"across { repeat 3: Dormer }\"", shallow, detail));
        ASSERT_EQ(fronts.size(), 6U);
        for (const Box& front : fronts) {
            EXPECT_NEAR(front.mMinNorth, 0.35, kNear);
            EXPECT_NEAR(front.mMaxUp, 15.0 + (0.35 * 1.7) + 1.5 + 0.45, kNear);
        }
    }
}

TEST(GablesAndRoof, StandsDormersOnAHippedRoofWithoutReachingOverTheHip) {
    const Building building =
        WholeBuildings::Make(Rectangle(0.0, 0.0, 12.0, 10.0), WholeBuildings::StreetFirst(4),
                             RoofKind::Hipped, 0.9, 6.0);
    const FacadeMesh mesh = Made("StreetRoof = \"across { repeat 2.5: Dormer }\"", building);
    // Of four pieces 3 m wide, the outer two would reach over the hips.
    const std::vector<Box> fronts = DormerFronts(mesh);
    ASSERT_EQ(fronts.size(), 2U);
    EXPECT_NEAR(fronts[0].mMinEast, 4.5 - 0.75, kNear);
    EXPECT_NEAR(fronts[1].mMaxEast, 7.5 + 0.75, kNear);
    // Seen from above, all of them lies on the side at the street, between its hips.
    for (const std::string_view colour : {"white", "red", "white_frame", "glass"}) {
        for (const Box& box : BoxesOf(mesh, colour)) {
            EXPECT_LE(box.mMaxNorth, box.mMinEast + 1e-6) << colour;
            EXPECT_LE(box.mMaxNorth, 12.0 - box.mMaxEast + 1e-6) << colour;
        }
    }
}

TEST(GablesAndRoof, GivesABuildingTheDormersOfTheRoofItGot) {
    // A mansard on three corners can't be made: the building gets a hipped roof with a slope of
    // 0.65, and its dormers stand 1.2 m from the wall.
    const Building building =
        WholeBuildings::Make({At(0, 0), At(24, 0), At(0, 18)}, WholeBuildings::StreetFirst(3),
                             RoofKind::Mansard, 1.0, 5.0);
    const FacadeMesh mesh =
        Made("StreetRoof = \"across { 6: Plain | 4: Dormer | rest: Plain }\"", building);
    const std::vector<Box> fronts = DormerFronts(mesh);
    ASSERT_EQ(fronts.size(), 1U);
    EXPECT_NEAR(fronts[0].mMinNorth, 1.2, kNear);
    EXPECT_NEAR(fronts[0].mMaxUp, 5.0 + (1.2 * 0.65) + 1.5 + 0.45, kNear);
}

// ---- Chimneys

TEST(GablesAndRoof, PutsOneChimneyBehindTheBuildingOfTheTicket) {
    const std::string rules =
        "CourtyardRoof = \"across { rest: Plain | 2: Chimney | rest: Plain }\"";
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        const FacadeMesh mesh = Made(rules, TicketBuilding(1.05), detail);
        const std::vector<Box> chimney = BoxesOf(mesh, "chimney");
        // Four sides and a top.
        ASSERT_EQ(chimney.size(), 5U);
        Box all;
        for (const Box& face : chimney) {
            all.mMinEast = std::min(all.mMinEast, face.mMinEast);
            all.mMaxEast = std::max(all.mMaxEast, face.mMaxEast);
            all.mMinNorth = std::min(all.mMinNorth, face.mMinNorth);
            all.mMaxNorth = std::max(all.mMaxNorth, face.mMaxNorth);
            all.mMinUp = std::min(all.mMinUp, face.mMinUp);
            all.mMaxUp = std::max(all.mMaxUp, face.mMaxUp);
        }
        // 0.7 m along the eaves and 0.45 m across, its middle 0.7 m from the ridge, 4 m from the
        // wall at the back.
        EXPECT_NEAR(all.mMinEast, 4.65, kNear);
        EXPECT_NEAR(all.mMaxEast, 5.35, kNear);
        EXPECT_NEAR(all.mMinNorth, 4.7 - 0.225, kNear);
        EXPECT_NEAR(all.mMaxNorth, 4.7 + 0.225, kNear);
        // It ends 0.8 m above the ridge, and begins 0.3 m below its lowest point on the roof.
        EXPECT_NEAR(all.mMaxUp, 10.0, kNear);
        EXPECT_NEAR(all.mMinUp, 5.0 + ((8.0 - 4.925) * 1.05) - 0.3, kNear);
        const std::vector<Box> slab = BoxesOf(mesh, "plinth");
        if (detail == LevelOfDetail::Full) {
            ASSERT_EQ(slab.size(), 6U);
            double lowest = 1e9;
            double highest = -1e9;
            double west = 1e9;
            for (const Box& face : slab) {
                lowest = std::min(lowest, face.mMinUp);
                highest = std::max(highest, face.mMaxUp);
                west = std::min(west, face.mMinEast);
            }
            EXPECT_NEAR(lowest, 10.0, kNear);
            EXPECT_NEAR(highest, 10.12, kNear);
            EXPECT_NEAR(west, 4.59, kNear);
        } else {
            EXPECT_TRUE(slab.empty());
        }
    }
}

TEST(GablesAndRoof, LeavesOutAChimneyThatDoesNotFitItsPiece) {
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        EXPECT_EQ(Count(Made("CourtyardRoof = \"across { rest: Plain | 0.7: Chimney | rest: Plain "
                             "}\"",
                             TicketBuilding(1.05), detail),
                        "chimney"),
                  5U);
        EXPECT_EQ(Count(Made("CourtyardRoof = \"across { rest: Plain | 0.69: Chimney | rest: "
                             "Plain }\"",
                             TicketBuilding(1.05), detail),
                        "chimney"),
                  0U);
    }
}

TEST(GablesAndRoof, KeepsAChimneyAtTheVeryEndOfTheRoofHoweverTheBuildingIsTurned) {
    for (const std::string_view cut :
         {"0.7: Chimney | rest: Plain", "rest: Plain | 0.7: Chimney"}) {
        const std::optional<RuleFile> file =
            ReadBuildings("StreetRoof = \"across { " + std::string(cut) + " }\"");
        ASSERT_TRUE(file.has_value());
        for (int degrees = 0; degrees < 360; degrees += 5) {
            // Turned by any angle, its corners are rounded to the grid.
            const double angle = static_cast<double>(degrees) * 3.14159265358979 / 180.0;
            Building building = TicketBuilding(1.05);
            for (GridPoint& point : building.mOutline) {
                const auto east = static_cast<double>(point.mEast);
                const auto north = static_cast<double>(point.mNorth);
                point = {
                    .mEast = std::llround((east * std::cos(angle)) - (north * std::sin(angle))),
                    .mNorth = std::llround((east * std::sin(angle)) + (north * std::cos(angle)))};
            }
            EXPECT_EQ(Count(Made(*file, building), "chimney"), 5U) << cut << " at " << degrees;
        }
    }
}

TEST(GablesAndRoof, MovesAChimneyNearerTheWallWhenItsPieceEndsBefore) {
    const FacadeMesh mesh =
        Made("CourtyardRoof = \"up { 2: Low | rest: Plain }\"\nLow = \"across { rest: Plain | 1: "
             "Chimney | rest: Plain }\"",
             TicketBuilding(1.05));
    const std::vector<Box> chimney = BoxesOf(mesh, "chimney");
    ASSERT_EQ(chimney.size(), 5U);
    double south = 1e9;
    for (const Box& face : chimney) {
        south = std::min(south, face.mMinNorth);
    }
    // Its piece ends 2 m from the wall at the back, at 6 m north.
    EXPECT_NEAR(south, 6.0, kNear);
    // A piece shallower than the chimney has none.
    EXPECT_EQ(Count(Made("CourtyardRoof = \"up { 0.4: Low | rest: Plain }\"\nLow = \"across { "
                         "rest: Plain | 1: Chimney | rest: Plain }\"",
                         TicketBuilding(1.05)),
                    "chimney"),
              0U);
}

// ---- Solar panels

namespace {

// The building of the ticket turned by `quarters` right angles counter-clockwise about its middle,
// with the same edges at the street.
Building Turned(const Building& building, int quarters) {
    Building turned = building;
    for (int i = 0; i < quarters; ++i) {
        turned.mOutline = SkeletonOutlines::Turned(turned.mOutline, 0, 1);
    }
    return turned;
}

} // namespace

TEST(GablesAndRoof, LaysSolarPanelsOnlyOnTheSouthernSide) {
    const std::string rules = "StreetRoof = \"SolarPanels\"\nCourtyardRoof = \"SolarPanels\"";
    const FacadeMesh mesh = Made(rules, TicketBuilding(0.75));
    const std::vector<Box> panels = BoxesOf(mesh, "solar");
    ASSERT_EQ(panels.size(), 16U);
    std::set<long> rows;
    std::set<long> columns;
    for (const Box& panel : panels) {
        // On the side to the south, 0.07 m above it, facing up and south.
        EXPECT_GT(panel.mNormal[2], 0.0F);
        EXPECT_NEAR(panel.mMinUp, 5.0 + (0.75 * panel.mMinNorth) + 0.07, kNear);
        EXPECT_NEAR(panel.mMaxEast - panel.mMinEast, 1.02, kNear);
        EXPECT_NEAR((panel.mMaxNorth - panel.mMinNorth) * 1.25, 1.7, kNear);
        rows.insert(std::lround(panel.mMinNorth * 1000.0));
        columns.insert(std::lround(panel.mMinEast * 1000.0));
    }
    EXPECT_EQ(rows.size(), 2U);
    EXPECT_EQ(columns.size(), 8U);
    // In the middle: 8 columns are 8.72 m wide, 2 rows 3.48 m long on a slope 5 m long.
    EXPECT_NEAR(static_cast<double>(*columns.begin()) / 1000.0, 0.64, 1e-3);
    EXPECT_NEAR(static_cast<double>(*rows.begin()) / 1000.0, (2.5 - 1.74) / 1.25, 1e-3);

    const FacadeMesh simpler = Made(rules, TicketBuilding(0.75), LevelOfDetail::Simpler);
    const std::vector<Box> face = BoxesOf(simpler, "solar");
    ASSERT_EQ(face.size(), 1U);
    // One face over all 16 panels, in their slope.
    EXPECT_GT(face[0].mNormal[2], 0.0F);
    EXPECT_NEAR(face[0].mMinEast, 0.64, kNear);
    EXPECT_NEAR(face[0].mMaxEast, 9.36, kNear);
    EXPECT_NEAR(face[0].mMinNorth, (2.5 - 1.74) / 1.25, kNear);
    EXPECT_NEAR(face[0].mMaxNorth, (2.5 + 1.74) / 1.25, kNear);
    EXPECT_NEAR(face[0].mMinUp, 5.0 + (0.75 * face[0].mMinNorth) + 0.07, kNear);
    EXPECT_NEAR(face[0].mMaxUp, 5.0 + (0.75 * face[0].mMaxNorth) + 0.07, kNear);
}

TEST(GablesAndRoof, LaysSolarPanelsOnOneSideOnlyHoweverTheBuildingIsTurned) {
    const std::string rules = "StreetRoof = \"SolarPanels\"\nCourtyardRoof = \"SolarPanels\"";
    for (int quarters = 1; quarters < 4; ++quarters) {
        const FacadeMesh mesh = Made(rules, Turned(TicketBuilding(0.75), quarters));
        const std::vector<Box> panels = BoxesOf(mesh, "solar");
        ASSERT_EQ(panels.size(), 16U) << quarters;
        for (const Box& panel : panels) {
            for (std::size_t axis = 0; axis < 3; ++axis) {
                EXPECT_NEAR(panel.mNormal[axis], panels[0].mNormal[axis], 1e-6) << quarters;
            }
        }
        if (quarters == 2) {
            // The side at the yard now faces south.
            EXPECT_GT(panels[0].mNormal[2], 0.0F);
        } else {
            // Both sides face east or west: the first edge's side counts, the one at the street,
            // which faces east after a quarter turn and west after three.
            EXPECT_NEAR(panels[0].mNormal[2], 0.0F, 1e-6);
            if (quarters == 1) {
                EXPECT_GT(panels[0].mNormal[0], 0.0F);
            } else {
                EXPECT_LT(panels[0].mNormal[0], 0.0F);
            }
        }
    }
}

TEST(GablesAndRoof, LaysSolarPanelsWhereTheyOnlyJustFit) {
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        const FacadeMesh fits =
            Made("StreetRoof = \"across { rest: Plain | 1.03: SolarPanels | rest: Plain }\"",
                 TicketBuilding(0.75), detail);
        const std::vector<Box> panels = BoxesOf(fits, "solar");
        ASSERT_EQ(panels.size(), detail == LevelOfDetail::Full ? 2U : 1U);
        EXPECT_NEAR(panels[0].mMaxEast - panels[0].mMinEast, 1.02, kNear);
        EXPECT_EQ(Count(Made("StreetRoof = \"across { rest: Plain | 1.01: SolarPanels | rest: "
                             "Plain }\"",
                             TicketBuilding(0.75), detail),
                        "solar"),
                  0U);
        // 0.5 m from the gable's end, in the middle of its piece.
        EXPECT_EQ(Count(Made("StreetRoof = \"across { 2.03: SolarPanels | rest: Plain }\"",
                             TicketBuilding(0.75), detail),
                        "solar"),
                  detail == LevelOfDetail::Full ? 2U : 1U);
        EXPECT_EQ(Count(Made("StreetRoof = \"across { 2.01: SolarPanels | rest: Plain }\"",
                             TicketBuilding(0.75), detail),
                        "solar"),
                  0U);
    }
}

TEST(GablesAndRoof, LaysSolarPanelsOnTheLowerSlopeOfAMansard) {
    const Building building = WholeBuildings::Make(
        Rectangle(0.0, 0.0, 18.0, 12.5), WholeBuildings::kRowHouse, RoofKind::Mansard, 1.0, 15.0);
    const FacadeMesh mesh = Made("StreetRoof = \"SolarPanels\"", building);
    const std::vector<Box> panels = BoxesOf(mesh, "solar");
    // The lower slope is 1.123 m deep and 3.13 m long, and the side 18 m wide: one row of 15.
    ASSERT_EQ(panels.size(), 15U);
    for (const Box& panel : panels) {
        EXPECT_NEAR(panel.mMinUp, 15.0 + (2.6 * panel.mMinNorth) + 0.07, kNear);
        EXPECT_LT(panel.mMaxNorth, 2.92 / 2.6);
    }
}

TEST(GablesAndRoof, LaysSolarPanelsOnTheUpperSlopeOfAMansardWhenTheirPieceLiesOnItAlone) {
    const Building building = WholeBuildings::Make(
        Rectangle(0.0, 0.0, 18.0, 12.5), WholeBuildings::kRowHouse, RoofKind::Mansard, 1.0, 15.0);
    const double changeM = 2.92 / 2.6;
    const std::vector<Box> panels =
        BoxesOf(Made("StreetRoof = \"up { 1.2: Plain | rest: SolarPanels }\"", building), "solar");
    // The piece is 5.05 m deep and 5.48 m long on the slope of 0.42: two rows of 15, as three
    // would come nearer than 0.5 m to the ridge.
    ASSERT_EQ(panels.size(), 30U);
    for (const Box& panel : panels) {
        EXPECT_GT(panel.mMinNorth, 1.2);
        EXPECT_NEAR(panel.mMinUp, 15.0 + 2.92 + (0.42 * (panel.mMinNorth - changeM)) + 0.07, kNear);
    }
    // A piece that begins on the lower slope lies on both, and there is no room for a panel on
    // what it has of the lower one.
    EXPECT_EQ(
        Count(Made("StreetRoof = \"up { 1.1: Plain | rest: SolarPanels }\"", building), "solar"),
        0U);
}

TEST(GablesAndRoof, LaysAsManySolarPanelsAsFitExactly) {
    const Building building =
        WholeBuildings::Make(Rectangle(0.0, 0.0, 40.0, 8.0), WholeBuildings::StreetFirst(4),
                             RoofKind::Gabled, 0.75, 5.0);
    // Columns of 1.02 m with gaps of 0.08 m: 6 are 6.52 m wide, and 11 are 12.02 m.
    for (const auto& [width, columns] :
         {std::pair<std::string_view, std::size_t>{"6.52", 6}, {"6.51", 5}, {"12.02", 11}}) {
        EXPECT_EQ(Count(Made("StreetRoof = \"across { 2: Plain | " + std::string(width) +
                                 ": SolarPanels | rest: Plain }\"",
                             building),
                        "solar"),
                  2 * columns)
            << width;
    }
}

// ---- Gables

TEST(GablesAndRoof, PutsTheTwoMiddleWindowsInEachGable) {
    const BuildingLook look = Look("white_frame", 0.9, 1.25, 0.75);
    const FacadeMesh mesh = Made("Gable = \"up { 2.4: Floor | rest: Plain }\"\n"
                                 "Floor = \"across { repeat 2: Window }\"",
                                 TicketBuilding(1.05), LevelOfDetail::Full, look);
    const std::vector<Box> frames = BoxesOf(mesh, "white_frame");
    ASSERT_EQ(frames.size(), 4U);
    std::map<long, std::vector<double>> byGable;
    for (const Box& frame : frames) {
        // In the gables to the east and west, 0.75 m above the eaves.
        EXPECT_NEAR(frame.mMinUp, 5.75 - 0.07, kNear);
        EXPECT_NEAR(frame.mMaxEast, frame.mMinEast, kNear);
        byGable[std::lround(frame.mMinEast)].push_back((frame.mMinNorth + frame.mMaxNorth) / 2.0);
    }
    ASSERT_EQ(byGable.size(), 2U);
    for (auto& [east, middles] : byGable) {
        std::ranges::sort(middles);
        ASSERT_EQ(middles.size(), 2U);
        EXPECT_NEAR(middles[0], 3.0, kNear) << east;
        EXPECT_NEAR(middles[1], 5.0, kNear) << east;
    }
}

TEST(GablesAndRoof, HasTheSameWindowsInAGableInBothLevels) {
    // At a courtyard, the simpler level leaves out the frame, which is wider than the panes.
    const BuildingLook look = Look("white_frame", 0.9, 1.25, 0.75);
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        const auto has = [&](std::string_view fromEndM) {
            return Count(Made("Gable = \"across { " + std::string(fromEndM) +
                                  ": Plain | 1.4: Window | rest: Plain }\"",
                              TicketBuilding(1.05), detail, look),
                         "glass") > 0;
        };
        EXPECT_FALSE(has("1.9"));
        EXPECT_TRUE(has("1.96"));
    }
}

TEST(GablesAndRoof, CutsTimberFramingOffAlongTheGable) {
    const FacadeMesh mesh = Made("Gable = \"TimberWall\"", TicketBuilding(1.05));
    const std::vector<Box> timber = BoxesOf(mesh, "timber");
    ASSERT_FALSE(timber.empty());
    std::size_t cut = 0;
    for (const MeshFace& face : FacesOf(mesh)) {
        for (const std::uint32_t index : face.mPoints) {
            // Below the gable's slopes, which rise 1.05 m for each metre from its ends.
            const auto& position = mesh.mPoints[index].mPosition;
            const double north = -static_cast<double>(position[2]);
            const double roofM = 5.0 + (1.05 * std::min(north, 8.0 - north));
            EXPECT_LE(static_cast<double>(position[1]), roofM + 1e-5);
        }
        cut += face.mPoints.size() != 4 ? 1U : 0U;
    }
    EXPECT_GT(cut, 0U);
    // The posts reach up to the gable's slopes on both sides.
    double highest = 0.0;
    for (const Box& box : timber) {
        highest = std::max(highest, box.mMaxUp);
    }
    EXPECT_GT(highest, 5.0 + (1.05 * 3.9));
}

TEST(GablesAndRoof, KeepsTheTimberFramingOfAWindowThatDoesNotFitTheGable) {
    // The window, 2.1 m high from 0.85 m above the eaves, reaches up to 2.95 m plus its frame,
    // where the gable is narrower than it in pieces 1 m wide at its ends.
    const FacadeMesh mesh = Made("Gable = \"across { 1: TimberWindow | rest: Plain }\"",
                                 TicketBuilding(1.05), LevelOfDetail::Full, Look("dark_frame"));
    EXPECT_FALSE(BoxesOf(mesh, "timber").empty());
    EXPECT_TRUE(BoxesOf(mesh, "dark_frame").empty());
    EXPECT_TRUE(BoxesOf(mesh, "glass").empty());
    const FacadeMesh middle =
        Made("Gable = \"across { rest: Plain | 2: TimberWindow | rest: Plain }\"",
             TicketBuilding(1.05), LevelOfDetail::Full, Look("dark_frame"));
    EXPECT_EQ(BoxesOf(middle, "dark_frame").size(), 2U);
}

TEST(GablesAndRoof, LeavesTheShapesOfARoofPlainInAGable) {
    EXPECT_TRUE(
        Made("Gable = \"across { rest: Plain | 2: Dormer | rest: Plain }\"", TicketBuilding(1.05))
            .mTriangles.empty());
    EXPECT_TRUE(Made("Gable = \"Chimney\"", TicketBuilding(1.05)).mTriangles.empty());
    EXPECT_TRUE(Made("Gable = \"SolarPanels\"", TicketBuilding(1.05)).mTriangles.empty());
}

TEST(GablesAndRoof, LeavesTheShapesOfAWallPlainOnARoof) {
    EXPECT_TRUE(Made("StreetRoof = \"across { repeat 2: Window }\"\n"
                     "CourtyardRoof = \"TimberWall\"",
                     TicketBuilding(1.05))
                    .mTriangles.empty());
}

TEST(GablesAndRoof, LeavesABayPlainInAGableAndOnARoof) {
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        EXPECT_TRUE(Made("Gable = \"across { rest: Plain | 3: Bay | rest: Plain }\"",
                         TicketBuilding(1.05), detail)
                        .mTriangles.empty());
        EXPECT_TRUE(Made("Gable = \"Bay\"", TicketBuilding(1.05), detail).mTriangles.empty());
        EXPECT_TRUE(Made("StreetRoof = \"across { rest: Plain | 3: Bay | rest: Plain }\"\n"
                         "CourtyardRoof = \"Bay\"",
                         TicketBuilding(1.05), detail)
                        .mTriangles.empty());
    }
}

TEST(GablesAndRoof, SetsTheFactsOfTheTopStoreyAndOfWhatTheSurfaceFaces) {
    // Edge 0 is at the street, its gable faces a yard.
    const std::string rules =
        "Gable = [{ when = \"storey.top and storey.number >= 2 and storey.number <= 2 and "
        "wall.faces is courtyard\", "
        "do = \"across { rest: Plain | 2: Window | rest: Plain }\" }]\n"
        "StreetRoof = [{ when = \"storey.top and wall.faces is street\", do = \"Chimney\" }]\n"
        "CourtyardRoof = [{ when = \"wall.faces is courtyard\", do = \"Chimney\" }]";
    const FacadeMesh mesh = Made(rules, TicketBuilding(1.05));
    EXPECT_EQ(Count(mesh, "chimney"), 10U);
    EXPECT_EQ(Count(mesh, "white_frame"), 2U);
}

// ---- Nothing

TEST(GablesAndRoof, GivesNothingForASharedWallAFlatRoofNoRulesOrWallsAndRoofs) {
    const std::string rules = "Gable = \"across { rest: Plain | 2: Window | rest: Plain }\"\n"
                              "StreetRoof = \"Chimney\"\nCourtyardRoof = \"Chimney\"";
    // The gables of a row house are its shared walls.
    const Building row = WholeBuildings::Make(
        Rectangle(0.0, 0.0, 10.0, 8.0), WholeBuildings::kRowHouse, RoofKind::Gabled, 1.05, 5.0);
    const FacadeMesh rowMesh = Made(rules, row);
    EXPECT_EQ(Count(rowMesh, "white_frame"), 0U);
    EXPECT_EQ(Count(rowMesh, "chimney"), 10U);
    // The building of the ticket has both.
    const FacadeMesh building = Made(rules, TicketBuilding(1.05));
    EXPECT_EQ(Count(building, "white_frame"), 2U);
    EXPECT_EQ(Count(building, "chimney"), 10U);
    EXPECT_TRUE(Made(rules, TicketBuilding(1.05, RoofKind::Flat)).mTriangles.empty());
    EXPECT_TRUE(Made(rules, TicketBuilding(1.05), LevelOfDetail::WallsAndRoofs).mTriangles.empty());
    EXPECT_TRUE(Made("StreetWall = \"Window\"", TicketBuilding(1.05)).mTriangles.empty());
}

// ---- Keys and Choices

namespace {

// For each of 40 buildings, whether the gables over edges 0 and 2 have a window and the sides
// over edges 1 and 3 a chimney. The building is 10 m along the street and 12 m deep, so its gables
// are at the street and the yard.
std::vector<std::array<bool, 4>> Marks(const RuleFile& file, RoofKind roof) {
    const Building building = WholeBuildings::Make(Rectangle(0.0, 0.0, 10.0, 12.0),
                                                   WholeBuildings::StreetFirst(4), roof, 1.05, 5.0);
    const BuildingMesh mesh = MakeBuildingMesh(building);
    std::vector<std::array<bool, 4>> marks;
    for (std::size_t i = 0; i < 40; ++i) {
        const Result<FacadeMesh> made = WholeBuildings::GablesAndRoofOf(
            file, building, mesh, BuildingFacts(TicketHeights()),
            Look("white_frame", 0.9, 1.25, 0.75), LevelOfDetail::Full, BuildingPlace(i));
        EXPECT_TRUE(made.has_value());
        std::array<bool, 4> mark{};
        if (made.has_value()) {
            EXPECT_EQ(FacadeChecks::FaultOf(*made), "") << i;
            for (const Box& box : BoxesOf(*made, "white_frame")) {
                mark[box.mMinNorth < 6.0 ? 0 : 2] = true;
            }
            for (const Box& box : BoxesOf(*made, "chimney")) {
                mark[box.mMinEast > 5.0 ? 1 : 3] = true;
            }
        }
        marks.push_back(mark);
    }
    return marks;
}

const std::string kMark =
    "Mark = \"across { 3.5: Plain | 1.5: Window | 1.5: Chimney | rest: Plain }\"";

} // namespace

TEST(GablesAndRoof, GivesEachGableAndEachSideOfTheRoofAKeyOfItsOwn) {
    EXPECT_NE(KeyOfGable(7, 1), KeyOfGable(7, 2));
    EXPECT_NE(KeyOfGable(7, 1), KeyOfRoofSide(7, 1));
    EXPECT_NE(KeyOfGable(7, 1), KeyOfGable(8, 1));
    EXPECT_NE(KeyOfGable(7, 1), CityGrammar::Detail::KeyOfPart(7, 1));
}

TEST(GablesAndRoof, RollsTwoGablesDifferently) {
    const std::optional<RuleFile> file = ReadBuildings(
        "Gable = \"Roll\"\nRoll = [{ chance = 50, do = \"Mark\" }, { do = \"Plain\" }]\n" + kMark);
    ASSERT_TRUE(file.has_value());
    std::size_t differ = 0;
    std::size_t both = 0;
    for (const auto& mark : Marks(*file, RoofKind::Gabled)) {
        differ += mark[0] != mark[2] ? 1U : 0U;
        both += mark[0] && mark[2] ? 1U : 0U;
    }
    EXPECT_GT(differ, 5U);
    EXPECT_GT(both, 2U);
}

TEST(GablesAndRoof, RollsAGableAndTheSideOfTheRoofAboveTheSameEdgeDifferently) {
    // On a gabled roof, edge 0 has a gable; on a hipped one, a side of the roof, keyed apart.
    const std::optional<RuleFile> file = ReadBuildings(
        "Gable = \"Roll\"\nStreetRoof = \"Roll\"\nRoll = [{ chance = 50, do = \"Mark\" }, { do = "
        "\"Plain\" }]\nMark = \"across { 3.5: Plain | 1.5: Window | 1.5: Chimney | rest: Plain "
        "}\"");
    ASSERT_TRUE(file.has_value());
    const std::vector<std::array<bool, 4>> gabled = Marks(*file, RoofKind::Gabled);
    const std::vector<std::array<bool, 4>> hipped = Marks(*file, RoofKind::Hipped);
    // A chimney on the side at the street of the hipped roof stands at its middle, 5 m east.
    std::size_t differ = 0;
    std::size_t rolled = 0;
    for (std::size_t i = 0; i < gabled.size(); ++i) {
        const bool window = gabled[i][0];
        const bool chimney = hipped[i][1] || hipped[i][3];
        differ += window != chimney ? 1U : 0U;
        rolled += window ? 1U : 0U;
    }
    EXPECT_GT(differ, 5U);
    EXPECT_GT(rolled, 5U);
}

TEST(GablesAndRoof, GivesAChoicePerBuildingOneResultForAllGablesAndSides) {
    const std::optional<RuleFile> file =
        ReadBuildings("Gable = [{ when = \"trim is yes\", do = \"Mark\" }]\n"
                      "StreetRoof = \"Gable\"\nCourtyardRoof = \"Gable\"\n" +
                          kMark,
                      "trim = { per = \"building\", from = \"50%: yes | 50%: no\" }");
    ASSERT_TRUE(file.has_value());
    std::size_t all = 0;
    std::size_t none = 0;
    for (const auto& mark : Marks(*file, RoofKind::Gabled)) {
        const auto count = std::ranges::count(mark, true);
        EXPECT_TRUE(count == 0 || count == 4) << count;
        all += count == 4 ? 1U : 0U;
        none += count == 0 ? 1U : 0U;
    }
    EXPECT_GT(all, 2U);
    EXPECT_GT(none, 2U);
}

// ---- Mistakes

TEST(GablesAndRoof, ReportsRulesThatCallEachOtherWithTheLineOfTheCase) {
    for (const std::string_view start : {"Gable", "StreetRoof"}) {
        const std::optional<RuleFile> file =
            ReadBuildings(std::string(start) + " = \"Ping\"\nPing = \"Pong\"\nPong = \"Ping\"");
        ASSERT_TRUE(file.has_value());
        const Building building = TicketBuilding(1.05);
        const Result<FacadeMesh> made = WholeBuildings::GablesAndRoofOf(
            *file, building, MakeBuildingMesh(building), BuildingFacts(TicketHeights()), Look());
        ASSERT_FALSE(made.has_value());
        EXPECT_EQ(made.error().mCode, ErrorCode::RuleFileInvalid);
        EXPECT_EQ(made.error().mLine, 9);
        EXPECT_EQ(made.error().mColumn, 9);
        EXPECT_EQ(made.error().mKeyPath, "town.buildings.Ping");
        EXPECT_NE(made.error().mMessage.find("64"), std::string::npos) << made.error().mMessage;
    }
}

TEST(GablesAndRoof, ReportsTooManyPartsOnAGableOrASideWithTheirCase) {
    for (const auto& [start, surface] :
         {std::pair<std::string_view, std::string_view>{"Gable", "gable"},
          {"CourtyardRoof", "side of a roof"}}) {
        const std::optional<RuleFile> file = ReadBuildings(
            "Other = \"Plain\"\n" + std::string(start) + " = \"across { repeat 0.0005: Plain }\"");
        ASSERT_TRUE(file.has_value());
        const Building building = TicketBuilding(1.05);
        const Result<FacadeMesh> made = WholeBuildings::GablesAndRoofOf(
            *file, building, MakeBuildingMesh(building), BuildingFacts(TicketHeights()), Look());
        ASSERT_FALSE(made.has_value());
        EXPECT_EQ(made.error().mCode, ErrorCode::RuleFileInvalid);
        EXPECT_EQ(made.error().mLine, 9);
        EXPECT_EQ(made.error().mColumn, start.size() + 5);
        EXPECT_EQ(made.error().mKeyPath, "town.buildings." + std::string(start));
        EXPECT_NE(made.error().mMessage.find("10000"), std::string::npos);
        EXPECT_NE(made.error().mMessage.find(surface), std::string::npos) << made.error().mMessage;
    }
    // Each gable counts its own parts: 2 gables of 8 m in pieces of 0.001 m are 16,000 parts.
    const std::optional<RuleFile> file =
        ReadBuildings("Gable = \"across { repeat 0.001: Plain }\"");
    ASSERT_TRUE(file.has_value());
    Made(*file, TicketBuilding(1.05));
}

// ---- Geometry

TEST(GablesAndRoof, GivesABuildingAt45DegreesAndOneFarFromTheZeroPointTheMeshOfOneAlongTheGrid) {
    const std::string rules =
        "Gable = \"up { 2.4: Floor | rest: TimberWall }\"\n"
        "Floor = \"across { repeat 2: Window }\"\n"
        "StreetRoof = \"across { repeat 2.5: Dormer }\"\n"
        "CourtyardRoof = \"across { 1: Plain | 2: Chimney | rest: SolarPanels }\"";
    const std::optional<RuleFile> file = ReadBuildings(rules);
    ASSERT_TRUE(file.has_value());
    const BuildingLook look = Look("white_frame", 0.9, 1.25, 0.75);
    // An exact rectangle at 45 degrees, its sides within half a grid unit of 10 m and 8 m.
    const auto side = [](double metres) {
        return std::llround(static_cast<double>(MetresToGu(metres)) / std::sqrt(2.0));
    };
    const std::int64_t a = side(10.0);
    const std::int64_t b = side(8.0);
    const auto length = [](std::int64_t gu) {
        return CityGrammar::Detail::GuToMetres(
            std::llround(static_cast<double>(gu) * std::sqrt(2.0)));
    };
    for (const double slope : {1.05, 0.75}) {
        // The side at the yard faces south, so that it has the solar panels.
        const Building along = WholeBuildings::Make(
            Rectangle(0.0, 0.0, length(a), length(b)),
            {EdgeSide::Other, EdgeSide::Other, EdgeSide::Street, EdgeSide::Other}, RoofKind::Gabled,
            slope, 5.0);
        Building slanted = along;
        slanted.mOutline = {GridPoint{.mEast = 0, .mNorth = 0}, GridPoint{.mEast = a, .mNorth = a},
                            GridPoint{.mEast = a - b, .mNorth = a + b},
                            GridPoint{.mEast = -b, .mNorth = b}};
        const FacadeMesh alongMesh = Made(*file, along, LevelOfDetail::Full, look);
        ASSERT_GT(Count(alongMesh, "solar"), 0U);
        ASSERT_GT(Count(alongMesh, "chimney"), 0U);
        ASSERT_GT(Count(alongMesh, "timber"), 0U);
        ASSERT_GT(DormerFronts(alongMesh).size(), 0U) << slope;
        const double half = std::sqrt(0.5);
        EXPECT_LT(Distance(Made(*file, slanted, LevelOfDetail::Full, look),
                           Turned(alongMesh, half, half, 0.0, 0.0)),
                  0.001)
            << slope;
        // 1,500 m east and 900 m south of the zero point.
        Building far = along;
        far.mOutline =
            SkeletonOutlines::Moved(along.mOutline, MetresToGu(1500.0), MetresToGu(-900.0));
        EXPECT_LT(Distance(Made(*file, far, LevelOfDetail::Full, look),
                           Turned(alongMesh, 1.0, 0.0, 1500.0, -900.0)),
                  0.001)
            << slope;
    }
}

TEST(GablesAndRoof, MakesTheWholeBuildingsInBothLevels) {
    for (const WholeBuildings::Example& example : WholeBuildings::All()) {
        const std::optional<RuleFile> file = ReadBuildings(example.mBuildings);
        ASSERT_TRUE(file.has_value());
        const FactValues facts = BuildingFacts(example.mHeights);
        const FacadeMesh full = Made(*file, example.mBuilding, LevelOfDetail::Full, example.mLook,
                                     BuildingPlace(), facts);
        const FacadeMesh simpler = Made(*file, example.mBuilding, LevelOfDetail::Simpler,
                                        example.mLook, BuildingPlace(), facts);
        EXPECT_GT(full.mTriangles.size(), simpler.mTriangles.size()) << example.mName;
        EXPECT_FALSE(simpler.mTriangles.empty()) << example.mName;
    }
}
