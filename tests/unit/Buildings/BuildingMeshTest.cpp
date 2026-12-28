#include "Buildings/BuildingMesh.hpp"

#include "Basics/RunTasks.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/Facts.hpp"
#include "unit/Buildings/ExampleBuildings.hpp"
#include "unit/Buildings/MeshChecks.hpp"
#include "unit/Roofs/SkeletonChecks.hpp"
#include "unit/Roofs/SkeletonOutlines.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using CityGrammar::Detail::Building;
using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::kGridLimitGu;
using CityGrammar::Detail::kGridUnitsPerMetre;
using CityGrammar::Detail::MakeBuildingMesh;
using CityGrammar::Detail::MeshPiece;
using CityGrammar::Detail::MeshPoint;
using CityGrammar::Detail::PieceKind;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RoofKind;
using ExampleBuildings::Make;
using SkeletonOutlines::At;
using SkeletonOutlines::Family;
using SkeletonOutlines::Rectangle;

// Tests of the buildings' meshes: the buildings of the ticket, each checked closed by the tests'
// own check, sameness however an outline is given and wherever it stands, and random outlines of
// every family with every roof.

namespace {

// Positions and heights that `float` rounds, in metres.
constexpr double kFloatM = 1e-5;

// How far a building at the edge of the grid may lie from the same one at its origin, in metres.
constexpr double kFarM = 1e-4;

// Volumes, in cubic metres.
constexpr double kVolume = 1e-3;

// The measures of the ticket, given to the millimetre.
constexpr double kMillimetre = 5e-4;

// The seeds tried for each family, as for the roofs.
constexpr std::uint64_t kSeeds = 1000;

// The failures reported for a family before its test stops.
constexpr int kMostFailures = 5;

// The mesh of a building, checked sound by the tests' own check.
BuildingMesh SoundMesh(const Building& building) {
    BuildingMesh mesh = MakeBuildingMesh(building);
    EXPECT_EQ(MeshChecks::FaultOf(mesh, building), "");
    return mesh;
}

std::vector<std::pair<std::string, Building>>::const_iterator
Find(const std::vector<std::pair<std::string, Building>>& buildings, const std::string& name) {
    return std::find_if(buildings.begin(), buildings.end(),
                        [&name](const auto& named) { return named.first == name; });
}

Building Example(const std::string& name) {
    const std::vector<std::pair<std::string, Building>> all = ExampleBuildings::All();
    const auto found = Find(all, name);
    EXPECT_NE(found, all.end()) << name;
    return found == all.end() ? Building{} : found->second;
}

double TopOf(const BuildingMesh& mesh) {
    double top = -1e9;
    for (const MeshPoint& point : mesh.mPoints) {
        top = std::max(top, static_cast<double>(point.mPosition[1]));
    }
    return top;
}

// The positions of the mesh's points at a height, within kFloatM.
std::vector<std::array<float, 3>> PointsAt(const BuildingMesh& mesh, double upM) {
    std::vector<std::array<float, 3>> points;
    for (const MeshPoint& point : mesh.mPoints) {
        if (std::fabs(static_cast<double>(point.mPosition[1]) - upM) <= kFloatM &&
            std::find(points.begin(), points.end(), point.mPosition) == points.end()) {
            points.push_back(point.mPosition);
        }
    }
    return points;
}

std::size_t PiecesOf(const BuildingMesh& mesh, PieceKind kind) {
    return static_cast<std::size_t>(
        std::count_if(mesh.mPieces.begin(), mesh.mPieces.end(),
                      [kind](const MeshPiece& piece) { return piece.mKind == kind; }));
}

// The extent of points along x and z.
std::pair<double, double> ExtentOf(const std::vector<std::array<float, 3>>& points) {
    double lowX = 1e9;
    double highX = -1e9;
    double lowZ = 1e9;
    double highZ = -1e9;
    for (const std::array<float, 3>& point : points) {
        lowX = std::min(lowX, static_cast<double>(point[0]));
        highX = std::max(highX, static_cast<double>(point[0]));
        lowZ = std::min(lowZ, static_cast<double>(point[2]));
        highZ = std::max(highZ, static_cast<double>(point[2]));
    }
    return {highX - lowX, highZ - lowZ};
}

// The area of a kind's pieces seen from above, in square metres.
double AreaOf(const BuildingMesh& mesh, PieceKind kind) {
    double area = 0.0;
    for (const MeshPiece& piece : mesh.mPieces) {
        if (piece.mKind != kind) {
            continue;
        }
        for (std::size_t t = piece.mFirstTriangle; t < piece.mFirstTriangle + piece.mTriangleCount;
             ++t) {
            const auto& triangle = mesh.mTriangles[t];
            area +=
                MeshChecks::TwiceArea(MeshChecks::GroundOf(mesh.mPoints[triangle[0]].mPosition),
                                      MeshChecks::GroundOf(mesh.mPoints[triangle[1]].mPosition),
                                      MeshChecks::GroundOf(mesh.mPoints[triangle[2]].mPosition)) /
                2.0;
        }
    }
    return area;
}

} // namespace

TEST(BuildingMesh, EveryWallOfTheTicketsBuildingsGoesFromTheGroundToTheEaves) {
    for (const auto& [name, building] : ExampleBuildings::All()) {
        SCOPED_TRACE(name);
        const BuildingMesh mesh = SoundMesh(building);
        ASSERT_GE(mesh.mPieces.size(), building.mOutline.size());
        for (std::size_t edge = 0; edge < building.mOutline.size(); ++edge) {
            const MeshPiece& wall = mesh.mPieces[edge];
            EXPECT_EQ(wall.mKind, PieceKind::WallBelowEaves);
            EXPECT_EQ(wall.mEdge, edge);
            for (std::size_t i = 0; i < wall.mPointCount; ++i) {
                const float up = mesh.mPoints[wall.mFirstPoint + i].mPosition[1];
                EXPECT_TRUE(up == 0.0F || up == 3.0F) << up;
            }
        }
        EXPECT_EQ(PiecesOf(mesh, PieceKind::WallBelowEaves), building.mOutline.size());
    }
}

TEST(BuildingMesh, AGabledHouseHasItsRidgeAlongItsLength) {
    const Building building = Example("gabled 10 x 8");
    const BuildingMesh mesh = SoundMesh(building);
    EXPECT_EQ(mesh.mRoof, RoofKind::Gabled);
    // 3 m and a slope of 1.05 over half of 8 m.
    EXPECT_NEAR(TopOf(mesh), 7.2, kFloatM);
    const auto [alongX, alongZ] = ExtentOf(PointsAt(mesh, TopOf(mesh)));
    EXPECT_NEAR(alongX, 10.0, kFloatM);
    EXPECT_NEAR(alongZ, 0.0, kFloatM);
    EXPECT_NEAR(MeshChecks::VolumeOf(mesh, building), 408.0, kVolume);
    EXPECT_EQ(PiecesOf(mesh, PieceKind::WallAboveEaves), 2U);
    EXPECT_EQ(PiecesOf(mesh, PieceKind::FirstSlope), 2U);
}

TEST(BuildingMesh, AHippedHouseHasAShortRidge) {
    const Building building = Example("hipped 12 x 10");
    const BuildingMesh mesh = SoundMesh(building);
    EXPECT_EQ(mesh.mRoof, RoofKind::Hipped);
    EXPECT_NEAR(TopOf(mesh), 7.5, kFloatM);
    const auto [alongX, alongZ] = ExtentOf(PointsAt(mesh, TopOf(mesh)));
    EXPECT_NEAR(alongX, 2.0, kFloatM);
    EXPECT_NEAR(alongZ, 0.0, kFloatM);
    EXPECT_NEAR(MeshChecks::VolumeOf(mesh, building), 555.0, kVolume);
    EXPECT_EQ(PiecesOf(mesh, PieceKind::FirstSlope), 4U);
    EXPECT_EQ(PiecesOf(mesh, PieceKind::WallAboveEaves), 0U);
}

TEST(BuildingMesh, AHippedRoofOnADeepHouseIsNearlyFlatOnTop) {
    const Building building = Example("hipped 30 x 20");
    const BuildingMesh mesh = SoundMesh(building);
    EXPECT_EQ(mesh.mRoof, RoofKind::Hipped);
    // The slope changes 5.3 / 0.8 m from the edges, 5.3 m above the eaves.
    const double changeAtM = 5.3 / 0.8;
    EXPECT_NEAR(changeAtM, 6.625, kMillimetre);
    const std::vector<std::array<float, 3>> change = PointsAt(mesh, 3.0 + 5.3);
    ASSERT_EQ(change.size(), 4U);
    for (const std::array<float, 3>& point : change) {
        const auto x = static_cast<double>(point[0]);
        const auto z = static_cast<double>(point[2]);
        EXPECT_NEAR(std::min(x, 30.0 - x), changeAtM, kFloatM);
        EXPECT_NEAR(std::min(-z, 20.0 + z), changeAtM, kFloatM);
    }
    // Then 0.05 over the 10 - 6.625 m to the middle.
    const double ridgeM = 3.0 + 5.3 + 0.05 * (10.0 - changeAtM);
    EXPECT_NEAR(ridgeM, 8.469, kMillimetre);
    EXPECT_NEAR(TopOf(mesh), ridgeM, kFloatM);
    EXPECT_EQ(PiecesOf(mesh, PieceKind::FirstSlope), 4U);
    EXPECT_EQ(PiecesOf(mesh, PieceKind::SecondSlope), 4U);
}

TEST(BuildingMesh, AHippedRoofOnAHouseJustNotDeepEnoughKeepsItsSlope) {
    // 17 m deep is not more than 17 m deep, and one grid unit more is.
    for (const std::int64_t extraGu : {0, 1}) {
        const Ring outline{
            At(0, 0),
            At(30, 0),
            {.mEast = 30 * kGridUnitsPerMetre, .mNorth = 17 * kGridUnitsPerMetre + extraGu},
            {.mEast = 0, .mNorth = 17 * kGridUnitsPerMetre + extraGu}};
        const BuildingMesh mesh =
            SoundMesh(Make(outline, ExampleBuildings::Free(4), RoofKind::Hipped, 0.8));
        EXPECT_EQ(PiecesOf(mesh, PieceKind::SecondSlope), extraGu == 0 ? 0U : 4U);
    }
}

TEST(BuildingMesh, ASharedWallAlongTheRidgeTurnsIt) {
    const Building building = Example("gabled with a shared wall");
    const BuildingMesh mesh = SoundMesh(building);
    EXPECT_EQ(mesh.mRoof, RoofKind::Gabled);
    // Along the street, over the 12 m depth: 3 m and 0.75 times 6 m.
    EXPECT_NEAR(TopOf(mesh), 7.5, kFloatM);
    const auto [alongX, alongZ] = ExtentOf(PointsAt(mesh, TopOf(mesh)));
    EXPECT_NEAR(alongX, 9.0, kFloatM);
    EXPECT_NEAR(alongZ, 0.0, kFloatM);
    // The shared wall and the side opposite it are gables.
    EXPECT_EQ(PiecesOf(mesh, PieceKind::WallAboveEaves), 2U);
}

TEST(BuildingMesh, ABuildingWithThreeCornersGetsAHippedRoof) {
    const Building building = Example("three corners");
    const BuildingMesh mesh = SoundMesh(building);
    EXPECT_EQ(mesh.mRoof, RoofKind::Hipped);
    // Its incircle's radius is (9 + 12 - 15) / 2 = 3 m, at a slope of 0.65.
    EXPECT_NEAR(TopOf(mesh), 4.95, kFloatM);
    EXPECT_EQ(PointsAt(mesh, TopOf(mesh)).size(), 1U);
    // A rule, not a roof that couldn't be made.
    EXPECT_FALSE(mesh.mIsSimplerRoof);
}

TEST(BuildingMesh, APointInTheMiddleOfASideIsNoFourthCorner) {
    // The same three corners with a point in the middle of the south side, on its line and as far
    // off it as rounding to the grid can put it.
    for (const std::int64_t offGu : {0, -1}) {
        Building building = Example("three corners");
        building.mOutline = {
            At(0, 0), {.mEast = 6 * kGridUnitsPerMetre, .mNorth = offGu}, At(12, 0), At(0, 9)};
        building.mSides = ExampleBuildings::Free(4);
        const BuildingMesh mesh = SoundMesh(building);
        EXPECT_EQ(mesh.mRoof, RoofKind::Hipped) << offGu;
        EXPECT_FALSE(mesh.mIsSimplerRoof) << offGu;
        EXPECT_NEAR(TopOf(mesh), 4.95, kMillimetre) << offGu;
    }
}

TEST(BuildingMesh, ABuildingWithThreeCornersKeepsAFlatRoof) {
    Building building = Example("three corners");
    building.mRoof = RoofKind::Flat;
    building.mParapetM = 0.5;
    const BuildingMesh mesh = SoundMesh(building);
    EXPECT_EQ(mesh.mRoof, RoofKind::Flat);
    EXPECT_NEAR(TopOf(mesh), 3.5, kFloatM);
}

TEST(BuildingMesh, AFlatRoofHasAParapet) {
    const Building building = Example("flat 10 x 8");
    const BuildingMesh mesh = SoundMesh(building);
    EXPECT_EQ(mesh.mRoof, RoofKind::Flat);
    EXPECT_NEAR(TopOf(mesh), 3.45, kFloatM);
    // 240 m^3 below the eaves, and the parapet's 80 - 9.4 x 7.4 m^2, 0.45 m high.
    EXPECT_NEAR(MeshChecks::VolumeOf(mesh, building), 244.698, kVolume);
    // Its outer side, top and inner side on every edge.
    EXPECT_EQ(PiecesOf(mesh, PieceKind::Parapet), 12U);
    EXPECT_EQ(PiecesOf(mesh, PieceKind::FlatRoof), 1U);
}

TEST(BuildingMesh, AFlatRoofWithoutAHeightHasNoParapet) {
    Building building = Example("flat 10 x 8");
    building.mParapetM = 0.0;
    const BuildingMesh mesh = SoundMesh(building);
    EXPECT_EQ(PiecesOf(mesh, PieceKind::Parapet), 0U);
    EXPECT_NEAR(MeshChecks::VolumeOf(mesh, building), 240.0, kVolume);
}

TEST(BuildingMesh, ANarrowFlatRoofHasNoParapet) {
    const Building building = Example("flat 0.5 m wide");
    const BuildingMesh mesh = SoundMesh(building);
    EXPECT_EQ(mesh.mRoof, RoofKind::Flat);
    EXPECT_EQ(PiecesOf(mesh, PieceKind::Parapet), 0U);
    EXPECT_NEAR(TopOf(mesh), 3.0, kFloatM);
    // Just wide enough, 0.6 m and a grid unit, it has one.
    const Ring wider{At(0, 0),
                     At(10, 0),
                     {.mEast = 10 * kGridUnitsPerMetre, .mNorth = 614 + 1},
                     {.mEast = 0, .mNorth = 614 + 1}};
    Building widerBuilding = building;
    widerBuilding.mOutline = wider;
    EXPECT_EQ(PiecesOf(SoundMesh(widerBuilding), PieceKind::Parapet), 12U);
    // 0.6 m wide, its inner line would lose its sides.
    widerBuilding.mOutline = Rectangle(0, 0, 10, 0.6);
    EXPECT_EQ(PiecesOf(SoundMesh(widerBuilding), PieceKind::Parapet), 0U);
}

TEST(BuildingMesh, AParapetFollowsAConcaveOutline) {
    for (const auto& [name, outline] : ExampleBuildings::CorpusShapes()) {
        SCOPED_TRACE(name);
        const Building building =
            Make(outline, ExampleBuildings::Free(outline.size()), RoofKind::Flat, 1.0, 0.6);
        const BuildingMesh mesh = SoundMesh(building);
        EXPECT_EQ(PiecesOf(mesh, PieceKind::Parapet), 3 * outline.size());
        // Inside a line 0.3 m in from every edge of a right-angled outline, which has four more
        // outward corners than inward ones: its area, less 0.3 m times its length, plus four
        // squares of 0.3 m.
        double lengthM = 0.0;
        for (std::size_t i = 0; i < outline.size(); ++i) {
            const GridPoint& a = outline[i];
            const GridPoint& b = outline[(i + 1) % outline.size()];
            lengthM += CityGrammar::Detail::GuToMetres(std::abs(b.mEast - a.mEast) +
                                                       std::abs(b.mNorth - a.mNorth));
        }
        const double areaM = MeshChecks::AreaOf(MeshChecks::OutlineOf(building));
        EXPECT_NEAR(AreaOf(mesh, PieceKind::FlatRoof), areaM - (0.3 * lengthM) + (4 * 0.09), 1e-3);
    }
}

TEST(BuildingMesh, AMansardAndASteepRoofReachTheHeightsOfTheirRoofs) {
    // The heights that ProfiledRoofTest.cpp checks, plus 3 m.
    const BuildingMesh mansard = SoundMesh(Example("mansard"));
    EXPECT_EQ(mansard.mRoof, RoofKind::Mansard);
    EXPECT_NEAR(TopOf(mansard), 3.0 + 2.92 + 0.42 * (6.25 - 2.92 / 2.6), kFloatM);
    EXPECT_NEAR(TopOf(mansard), 8.073, kMillimetre);
    EXPECT_EQ(PiecesOf(mansard, PieceKind::SecondSlope), 2U);
    const BuildingMesh steep = SoundMesh(Example("steep to the street"));
    EXPECT_EQ(steep.mRoof, RoofKind::SteepToStreet);
    EXPECT_NEAR(TopOf(steep), 3.0 + 1.7 * 2.9 / 1.86, kFloatM);
    EXPECT_NEAR(TopOf(steep), 5.651, kMillimetre);
    EXPECT_EQ(PiecesOf(steep, PieceKind::Upright), 1U);
}

TEST(BuildingMesh, ACornerHouseGetsEveryRoof) {
    for (const RoofKind roof : ExampleBuildings::kRoofs) {
        SCOPED_TRACE(CityGrammar::Detail::NameOf(roof));
        const BuildingMesh mesh =
            SoundMesh(Make(ExampleBuildings::CornerHouseOutline(),
                           ExampleBuildings::kCornerHouseSides, roof, 0.9, 0.6));
        EXPECT_EQ(mesh.mRoof, roof);
        if (roof != RoofKind::Flat) {
            // Both shared walls go all the way up.
            EXPECT_GE(PiecesOf(mesh, PieceKind::WallAboveEaves), 2U);
        }
    }
}

TEST(BuildingMesh, TheLTUAndHShapesGetEveryRoof) {
    for (const auto& [name, outline] : ExampleBuildings::CorpusShapes()) {
        for (const RoofKind roof : ExampleBuildings::kRoofs) {
            SCOPED_TRACE(name + ", " + CityGrammar::Detail::NameOf(roof));
            const BuildingMesh mesh = SoundMesh(
                Make(outline, ExampleBuildings::StreetFirst(outline.size()), roof, 0.9, 0.6));
            EXPECT_EQ(mesh.mRoof, roof);
        }
    }
}

namespace {

// Adds a triangle with its own points, all with one normal.
void AddTriangle(BuildingMesh& mesh, const std::array<std::array<float, 3>, 3>& corners,
                 const std::array<float, 3>& normal) {
    const auto at = static_cast<std::uint32_t>(mesh.mPoints.size());
    for (const std::array<float, 3>& corner : corners) {
        mesh.mPoints.push_back({.mPosition = corner, .mNormal = normal});
    }
    mesh.mTriangles.push_back({at, at + 1, at + 2});
}

// Adds a flat triangle 1 cm wide, 20 m up, facing up and again facing down, so the mesh stays
// closed. Its lowest side runs east to west `insideM` south of the point, which lies inside it
// where `insideM` is above zero and outside where it is below.
void AddFlatPair(BuildingMesh& mesh, const MeshChecks::GroundPoint& point, double insideM) {
    const auto at = [](double eastM, double northM) {
        return std::array<float, 3>{static_cast<float>(eastM), 20.0F, static_cast<float>(-northM)};
    };
    const std::array<float, 3> a = at(point.mEast - 0.005, point.mNorth - insideM);
    const std::array<float, 3> b = at(point.mEast + 0.005, point.mNorth - insideM);
    const std::array<float, 3> c = at(point.mEast, point.mNorth - insideM + 0.01);
    AddTriangle(mesh, {a, b, c}, {0.0F, 1.0F, 0.0F});
    AddTriangle(mesh, {a, c, b}, {0.0F, -1.0F, 0.0F});
}

} // namespace

TEST(BuildingMesh, TheTestsOwnCheckFindsKnownMistakes) {
    const Building building = Example("gabled 10 x 8");
    const BuildingMesh mesh = SoundMesh(building);
    const auto expectFault = [&building](const BuildingMesh& broken, const std::string& fault) {
        const std::string found = MeshChecks::FaultOf(broken, building);
        EXPECT_NE(found.find(fault), std::string::npos) << fault << " / " << found;
    };
    // An index outside the points.
    BuildingMesh outside = mesh;
    outside.mTriangles.back()[2] = static_cast<std::uint32_t>(mesh.mPoints.size());
    expectFault(outside, "an index outside the points");
    // A triangle with two corners at one point.
    BuildingMesh pinched = mesh;
    pinched.mTriangles.back()[2] = pinched.mTriangles.back()[1];
    expectFault(pinched, "two corners at one point");
    // A triangle left out, which leaves a hole.
    BuildingMesh holed = mesh;
    holed.mTriangles.pop_back();
    expectFault(holed, "sides back");
    // A triangle twice.
    BuildingMesh twice = mesh;
    twice.mTriangles.push_back(mesh.mTriangles.back());
    expectFault(twice, "times the same way");
    // A triangle turned round.
    BuildingMesh turned = mesh;
    std::swap(turned.mTriangles.back()[1], turned.mTriangles.back()[2]);
    expectFault(turned, "not closed");
    // A corner moved off its neighbours', which opens a gap.
    BuildingMesh gap = mesh;
    gap.mPoints[gap.mTriangles.back()[0]].mPosition[1] += 0.01F;
    expectFault(gap, "not closed");
    // A normal that isn't of unit length.
    BuildingMesh longNormal = mesh;
    for (float& value : longNormal.mPoints.front().mNormal) {
        value *= 2.0F;
    }
    expectFault(longNormal, "isn't of unit length");
    // A normal turned inwards.
    BuildingMesh inwards = mesh;
    for (float& value : inwards.mPoints.back().mNormal) {
        value = -value;
    }
    expectFault(inwards, "points inwards");
    // Every triangle turned round, and every normal with it: closed, but inside out.
    BuildingMesh insideOut = mesh;
    for (auto& triangle : insideOut.mTriangles) {
        std::swap(triangle[1], triangle[2]);
    }
    for (MeshPoint& point : insideOut.mPoints) {
        for (float& value : point.mNormal) {
            value = -value;
        }
    }
    expectFault(insideOut, "the volume isn't above zero");
    // A floor under the walls: the sides along their bottom then have a side back.
    BuildingMesh floored = mesh;
    {
        const auto at = static_cast<std::uint32_t>(floored.mPoints.size());
        for (const GridPoint& point : building.mOutline) {
            floored.mPoints.push_back(
                {.mPosition = {static_cast<float>(CityGrammar::Detail::GuToMetres(point.mEast)),
                               static_cast<float>(building.mWallBottomM),
                               -static_cast<float>(CityGrammar::Detail::GuToMetres(point.mNorth))},
                 .mNormal = {0.0F, -1.0F, 0.0F}});
        }
        // Clockwise seen from above, so counter-clockwise from below.
        floored.mTriangles.push_back({at, at + 2, at + 1});
        floored.mTriangles.push_back({at, at + 3, at + 2});
    }
    expectFault(floored, "sides back");
    // A small flat triangle above the roof beside every point of the coverage check, both ways
    // round, so that each point lies near a side and none is tried.
    BuildingMesh crowded = mesh;
    const std::vector<MeshChecks::GroundPoint> outline = MeshChecks::OutlineOf(building);
    for (int i = 0; i <= MeshChecks::kLattice; ++i) {
        for (int j = 0; j <= MeshChecks::kLattice; ++j) {
            AddFlatPair(crowded, MeshChecks::LatticePoint(outline, i, j),
                        -0.5 * MeshChecks::kNearSideM);
        }
    }
    expectFault(crowded, "the coverage was tried at only 0 points");
    // A roof that covers the outline twice: a closed box above the roof. And one that covers
    // ground outside it: the same box in the notch of an L.
    for (const auto& [name, eastM, northM] :
         {std::tuple{std::string("gabled 10 x 8"), 2.0, 2.0},
          std::tuple{std::string("corner house, flat"), 20.0, 15.0}}) {
        SCOPED_TRACE(name);
        const Building below = Example(name);
        BuildingMesh covered = SoundMesh(below);
        Building box =
            Make(Rectangle(eastM, northM, 1, 1), ExampleBuildings::Free(4), RoofKind::Flat, 1.0);
        box.mWallBottomM = 10.0;
        box.mEavesM = 11.0;
        const BuildingMesh extra = MakeBuildingMesh(box);
        const auto base = static_cast<std::uint32_t>(covered.mPoints.size());
        covered.mPoints.insert(covered.mPoints.end(), extra.mPoints.begin(), extra.mPoints.end());
        for (const auto& triangle : extra.mTriangles) {
            covered.mTriangles.push_back(
                {triangle[0] + base, triangle[1] + base, triangle[2] + base});
        }
        // A floor under the box, so that only the roof's coverage is wrong.
        for (const auto& triangle : extra.mTriangles) {
            if (extra.mPoints[triangle[0]].mNormal[1] > 0.5F) {
                const auto at = static_cast<std::uint32_t>(covered.mPoints.size());
                for (const std::uint32_t index : triangle) {
                    MeshPoint floor = extra.mPoints[index];
                    floor.mPosition[1] = 10.0F;
                    floor.mNormal = {0.0F, -1.0F, 0.0F};
                    covered.mPoints.push_back(floor);
                }
                covered.mTriangles.push_back({at, at + 2, at + 1});
            }
        }
        const std::string found = MeshChecks::FaultOf(covered, below);
        EXPECT_NE(found.find("the roof covers"), std::string::npos) << found;
    }
}

TEST(BuildingMesh, TheTestsOwnCheckHoldsItsTolerancesOnBothSides) {
    const Building building = Example("gabled 10 x 8");
    const BuildingMesh mesh = SoundMesh(building);
    // A normal of nearly unit length passes, and one a little longer than the tolerance doesn't.
    for (const auto& [scale, fault] :
         {std::pair{1.0 + (0.5 * MeshChecks::kUnitTolerance), ""},
          std::pair{1.0 + (2.0 * MeshChecks::kUnitTolerance), "a normal isn't of unit length"}}) {
        BuildingMesh scaled = mesh;
        for (float& value : scaled.mPoints.front().mNormal) {
            value = static_cast<float>(static_cast<double>(value) * scale);
        }
        EXPECT_EQ(MeshChecks::FaultOf(scaled, building), fault) << scale;
    }
    // An upright sliver inside the building, both ways round with one normal, so that one of its
    // triangles faces inwards. Its normal counts only where it is thicker than kThinSquareM.
    constexpr float kHeightM = 0x1p-23F; // one step of a `float` between 1 and 2
    for (const auto& [factor, fault] :
         {std::pair{0.8, ""}, std::pair{1.2, "has a normal that points inwards"}}) {
        const auto lengthM =
            static_cast<float>(factor * MeshChecks::kThinSquareM / static_cast<double>(kHeightM));
        const std::array<float, 3> a{5.0F, 1.0F, -4.0F};
        const std::array<float, 3> b{5.0F + lengthM, 1.0F, -4.0F};
        const std::array<float, 3> c{5.0F, 1.0F + kHeightM, -4.0F};
        BuildingMesh sliver = mesh;
        AddTriangle(sliver, {a, b, c}, {0.0F, 0.0F, 1.0F});
        AddTriangle(sliver, {a, c, b}, {0.0F, 0.0F, 1.0F});
        const std::string found = MeshChecks::FaultOf(sliver, building);
        if (std::string(fault).empty()) {
            EXPECT_EQ(found, "") << factor;
        } else {
            EXPECT_NE(found.find(fault), std::string::npos) << factor << " / " << found;
        }
    }
    // A small flat triangle above the roof, both ways round, around a point that the coverage
    // check tries, which it then covers twice facing up and once facing down. The check skips the
    // point where a side of the triangle lies nearer than kNearSideM.
    const MeshChecks::GroundPoint tried =
        MeshChecks::LatticePoint(MeshChecks::OutlineOf(building), 5, 5);
    for (const auto& [factor, fault] : {std::pair{0.5, ""}, std::pair{2.0, "the roof covers"}}) {
        BuildingMesh covered = mesh;
        AddFlatPair(covered, tried, factor * MeshChecks::kNearSideM);
        const std::string found = MeshChecks::FaultOf(covered, building);
        if (std::string(fault).empty()) {
            EXPECT_EQ(found, "") << factor;
        } else {
            EXPECT_NE(found.find(fault), std::string::npos) << factor << " / " << found;
        }
    }
}

TEST(BuildingMesh, TheMeshSaysWhenARoofCantBeMade) {
    // Shared walls all round leave no edge to slope, so neither the mansard nor a simpler sloping
    // roof can be made.
    Building building = Example("mansard");
    building.mSides.assign(4, EdgeSide::SharedWall);
    building.mParapetM = 0.6;
    const BuildingMesh mesh = SoundMesh(building);
    EXPECT_EQ(mesh.mRoof, RoofKind::Flat);
    EXPECT_TRUE(mesh.mIsSimplerRoof);
    EXPECT_EQ(PiecesOf(mesh, PieceKind::Parapet), 12U);
    // A flat roof that was asked for isn't a simpler one, nor is a roof that can be made.
    building.mRoof = RoofKind::Flat;
    EXPECT_FALSE(SoundMesh(building).mIsSimplerRoof);
    EXPECT_FALSE(SoundMesh(Example("mansard")).mIsSimplerRoof);
}

TEST(BuildingMesh, ABuildingCanBeMadeInsideATask) {
    // Also one that gets a simpler roof: the library must not log from inside a task.
    Building building = Example("mansard");
    building.mSides.assign(4, EdgeSide::SharedWall);
    BuildingMesh mesh;
    const auto task = [&](std::size_t) {
        mesh = MakeBuildingMesh(building);
    };
    CityGrammar::Detail::RunTasks(nullptr, 1, task);
    EXPECT_EQ(MeshChecks::FaultOf(mesh, building), "");
    EXPECT_TRUE(mesh.mIsSimplerRoof);
}

namespace {

// A point in metres turned by the direction (a, b) and rounded to the grid, as a Layout holds it.
GridPoint TurnedAt(double eastM, double northM, int a, int b) {
    const double length = std::sqrt(static_cast<double>((a * a) + (b * b)));
    const double east = ((eastM * a) - (northM * b)) / length;
    const double north = ((eastM * b) + (northM * a)) / length;
    return At(east, north);
}

} // namespace

TEST(BuildingMesh, ATurnedBuildingKeepsItsSharedWallsAndGables) {
    // Rounding to the grid bends most sides with a point in the middle. A house 9 m along the
    // street and 12 m deep, whose neighbour covers 8 m of its side: the whole side is a gable up to
    // the ridge. And a free house with a point on a gable end, each piece on its own too short or
    // just long enough for a gable: it has the volume of the ticket's.
    int bent = 0;
    for (int a = 1; a <= 20; ++a) {
        for (int b = 1; b <= 20; ++b) {
            SCOPED_TRACE(std::to_string(a) + ", " + std::to_string(b));
            const Ring outline{TurnedAt(0, 0, a, b), TurnedAt(9, 0, a, b), TurnedAt(9, 8, a, b),
                               TurnedAt(9, 12, a, b), TurnedAt(0, 12, a, b)};
            const std::vector<EdgeSide> sides{EdgeSide::Street, EdgeSide::SharedWall,
                                              EdgeSide::Other, EdgeSide::Other, EdgeSide::Other};
            const std::int64_t cross =
                ((outline[2].mEast - outline[1].mEast) * (outline[3].mNorth - outline[2].mNorth)) -
                ((outline[2].mNorth - outline[1].mNorth) * (outline[3].mEast - outline[2].mEast));
            bent += cross != 0 ? 1 : 0;
            for (const RoofKind roof : ExampleBuildings::kRoofs) {
                const BuildingMesh mesh = SoundMesh(Make(outline, sides, roof, 0.75));
                EXPECT_EQ(mesh.mRoof, roof);
                // Both pieces of the shared side are walls all the way up.
                EXPECT_EQ(std::count_if(mesh.mPieces.begin(), mesh.mPieces.end(),
                                        [](const MeshPiece& piece) {
                                            return piece.mKind == PieceKind::WallAboveEaves &&
                                                   (piece.mEdge == 1U || piece.mEdge == 2U);
                                        }),
                          roof == RoofKind::Flat ? 0 : 2)
                    << CityGrammar::Detail::NameOf(roof);
                if (roof == RoofKind::Gabled) {
                    EXPECT_NEAR(TopOf(mesh), 7.5, 2e-3);
                    EXPECT_EQ(PiecesOf(mesh, PieceKind::FirstSlope), 2U);
                }
            }
            const Building free =
                Make({TurnedAt(0, 0, a, b), TurnedAt(10, 0, a, b), TurnedAt(10, 3, a, b),
                      TurnedAt(10, 8, a, b), TurnedAt(0, 8, a, b)},
                     ExampleBuildings::Free(5), RoofKind::Gabled, 1.05);
            EXPECT_NEAR(MeshChecks::VolumeOf(SoundMesh(free), free), 408.0, 0.2);
        }
    }
    // Most of the sides are bent, so the test isn't about straight ones.
    EXPECT_GT(bent, 300);
}

namespace {

// Pieces of one kind whose areas seen from above differ by no more than this, in square metres,
// count as the same.
constexpr double kSameAreaSquareM = 1e-3;

// How the first mesh differs from the other, after its points are moved by `toOther`, or nothing:
// in the roof made, in the count or the area seen from above of a piece kind, or in a point that
// has none within `toleranceM` on each axis in the other mesh, either way round.
template <typename Transform>
std::string DifferenceOf(const BuildingMesh& mesh, const BuildingMesh& other, double toleranceM,
                         Transform toOther) {
    if (mesh.mRoof != other.mRoof) {
        return std::string("the roofs differ: ") + CityGrammar::Detail::NameOf(mesh.mRoof) +
               " and " + CityGrammar::Detail::NameOf(other.mRoof);
    }
    for (const PieceKind kind :
         {PieceKind::WallBelowEaves, PieceKind::WallAboveEaves, PieceKind::Upright,
          PieceKind::FirstSlope, PieceKind::SecondSlope, PieceKind::FlatRoof, PieceKind::Parapet}) {
        const std::string name = std::to_string(static_cast<int>(kind));
        if (PiecesOf(mesh, kind) != PiecesOf(other, kind)) {
            return "the count of pieces of kind " + name + " differs";
        }
        if (std::fabs(AreaOf(mesh, kind) - AreaOf(other, kind)) > kSameAreaSquareM) {
            return "the area of pieces of kind " + name + " differs";
        }
    }
    std::vector<std::array<float, 3>> moved;
    for (const MeshPoint& point : mesh.mPoints) {
        moved.push_back(toOther(point.mPosition));
    }
    std::vector<std::array<float, 3>> others;
    for (const MeshPoint& point : other.mPoints) {
        others.push_back(point.mPosition);
    }
    const auto near = [toleranceM](const std::array<float, 3>& a, const std::array<float, 3>& b) {
        for (std::size_t i = 0; i < 3; ++i) {
            if (std::fabs(static_cast<double>(a[i]) - static_cast<double>(b[i])) > toleranceM) {
                return false;
            }
        }
        return true;
    };
    for (const auto& [points, them] : {std::pair{&moved, &others}, std::pair{&others, &moved}}) {
        for (const std::array<float, 3>& point : *points) {
            if (std::none_of(them->begin(), them->end(),
                             [&](const std::array<float, 3>& o) { return near(point, o); })) {
                return "no point near (" + std::to_string(point[0]) + ", " +
                       std::to_string(point[1]) + ", " + std::to_string(point[2]) + ")";
            }
        }
    }
    return "";
}

std::array<float, 3> Unmoved(const std::array<float, 3>& position) {
    return position;
}

// The buildings whose ridge doesn't depend on which edge comes first: every shape of the corpus
// with each roof, except the square ones, the T and the plus signs, whose ridge follows the first
// edge at the street.
std::vector<Building> BuildingsThatDontDependOnTheirStart() {
    std::vector<Building> buildings;
    std::vector<std::pair<Ring, std::vector<EdgeSide>>> shapes{
        {ExampleBuildings::CornerHouseOutline(), ExampleBuildings::kCornerHouseSides},
        {Rectangle(0, 0, 18, 12.5), ExampleBuildings::kRowHouse},
        {Rectangle(0, 0, 9, 12),
         {EdgeSide::Street, EdgeSide::SharedWall, EdgeSide::Other, EdgeSide::Other}},
        {{At(0, 0), At(12, 0), At(0, 9)}, ExampleBuildings::Free(3)},
        {SkeletonOutlines::Octagon(), ExampleBuildings::StreetFirst(8)},
        {SkeletonOutlines::Notched(), ExampleBuildings::StreetFirst(10)},
    };
    for (const auto& [name, outline] : ExampleBuildings::CorpusShapes()) {
        if (name != "T") {
            shapes.emplace_back(outline, ExampleBuildings::StreetFirst(outline.size()));
        }
    }
    for (const auto& [outline, sides] : shapes) {
        for (const RoofKind roof : ExampleBuildings::kRoofs) {
            buildings.push_back(Make(outline, sides, roof, 0.9, 0.6));
        }
    }
    return buildings;
}

} // namespace

TEST(BuildingMesh, TheSamenessCheckHoldsItsTolerancesOnBothSides) {
    const BuildingMesh mesh = SoundMesh(Example("flat 10 x 8"));
    // Every point moved a little less than the tolerance, and a little more.
    for (const auto& [factor, same] : {std::pair{0.8, true}, std::pair{1.2, false}}) {
        const double byM = factor * kFarM;
        const std::string difference =
            DifferenceOf(mesh, mesh, kFarM, [byM](std::array<float, 3> p) {
                p[0] = static_cast<float>(static_cast<double>(p[0]) + byM);
                return p;
            });
        EXPECT_EQ(difference.empty(), same) << factor << " / " << difference;
    }
    // Flat roofs one grid unit wider than the other, whose areas differ by less than
    // kSameAreaSquareM where they are 0.9 m deep, and by more where they are 1.2 m deep.
    for (const auto& [depthM, same] : {std::pair{0.9, true}, std::pair{1.2, false}}) {
        const double widthM = 10.0;
        const double wider = widthM + (1.0 / static_cast<double>(kGridUnitsPerMetre));
        const auto flat = [depthM](double eastM) {
            return SoundMesh(Make(Rectangle(0, 0, eastM, depthM), ExampleBuildings::Free(4),
                                  RoofKind::Flat, 1.0));
        };
        const std::string difference = DifferenceOf(flat(widthM), flat(wider), 0.01, Unmoved);
        EXPECT_EQ(difference.empty(), same) << depthM << " / " << difference;
        if (!same) {
            EXPECT_NE(difference.find("the area"), std::string::npos) << difference;
        }
    }
}

TEST(BuildingMesh, ABuildingIsTheSameMirroredMovedOrStartedElsewhere) {
    constexpr std::int64_t kEastGu = 123'456'789;
    constexpr std::int64_t kNorthGu = -98'765'432;
    for (const Building& building : BuildingsThatDontDependOnTheirStart()) {
        SCOPED_TRACE(SkeletonChecks::Describe(building.mOutline) + ", " +
                     CityGrammar::Detail::NameOf(building.mRoof));
        const BuildingMesh mesh = SoundMesh(building);
        // Mirrored east to west, with its sides.
        Building mirrored = building;
        mirrored.mOutline = SkeletonOutlines::Mirrored(building.mOutline);
        const std::size_t count = building.mSides.size();
        for (std::size_t edge = 0; edge < count; ++edge) {
            mirrored.mSides[edge] = building.mSides[(2 * count - 2 - edge) % count];
        }
        EXPECT_EQ(DifferenceOf(mesh, SoundMesh(mirrored), kFloatM,
                               [](std::array<float, 3> p) {
                                   p[0] = -p[0];
                                   return p;
                               }),
                  "");
        // Moved, with its zero point.
        Building moved = building;
        moved.mOutline = SkeletonOutlines::Moved(building.mOutline, kEastGu, kNorthGu);
        moved.mZero = {.mEast = kEastGu, .mNorth = kNorthGu};
        EXPECT_EQ(DifferenceOf(mesh, SoundMesh(moved), kFloatM, Unmoved), "");
        // Started at each of its other points.
        for (std::size_t first = 1; first < count; ++first) {
            Building started = building;
            started.mOutline = SkeletonOutlines::StartingAt(building.mOutline, first);
            for (std::size_t edge = 0; edge < count; ++edge) {
                started.mSides[edge] = building.mSides[(first + edge) % count];
            }
            EXPECT_EQ(DifferenceOf(mesh, SoundMesh(started), kFloatM, Unmoved), "");
        }
    }
}

TEST(BuildingMesh, ABuildingAtTheEdgeOfTheGridIsAsPreciseAsAtItsOrigin) {
    // Moved to where the grid ends, with its zero point moved along, it is the same to 0.1 mm.
    for (const Building& building : BuildingsThatDontDependOnTheirStart()) {
        SCOPED_TRACE(SkeletonChecks::Describe(building.mOutline) + ", " +
                     CityGrammar::Detail::NameOf(building.mRoof));
        for (const auto& [eastGu, northGu] :
             {std::pair{kGridLimitGu - 40 * kGridUnitsPerMetre,
                        kGridLimitGu - 40 * kGridUnitsPerMetre},
              std::pair{-kGridLimitGu, kGridLimitGu - 40 * kGridUnitsPerMetre},
              std::pair{-kGridLimitGu, -kGridLimitGu}}) {
            Building far = building;
            far.mOutline = SkeletonOutlines::Moved(building.mOutline, eastGu, northGu);
            far.mZero = {.mEast = eastGu, .mNorth = northGu};
            EXPECT_EQ(DifferenceOf(SoundMesh(building), SoundMesh(far), kFarM, Unmoved), "");
        }
    }
}

namespace {

// How many of a family's buildings got a simpler roof than the one asked for, and how many of
// those a flat one, over every outline and the five roofs, as the pull request that brought the
// meshes says. A building with three corners that gets the hipped roof by its rule counts as
// neither.
struct Counts {
    Family mFamily;
    int mOutlines;
    int mSimpler;
    int mFlat;
};

constexpr std::array<Counts, 6> kCounts{{
    {.mFamily = Family::Star, .mOutlines = 951, .mSimpler = 115, .mFlat = 68},
    {.mFamily = Family::CoarseStar, .mOutlines = 950, .mSimpler = 105, .mFlat = 56},
    {.mFamily = Family::Cells, .mOutlines = 985, .mSimpler = 25, .mFlat = 18},
    {.mFamily = Family::TurnedCells, .mOutlines = 981, .mSimpler = 69, .mFlat = 63},
    {.mFamily = Family::RoundedCells, .mOutlines = 979, .mSimpler = 35, .mFlat = 26},
    {.mFamily = Family::NearParallel, .mOutlines = 949, .mSimpler = 178, .mFlat = 108},
}};

// The building of a family's outline of a seed with a roof: random sides, walls from 0.5 m below
// the ground to 6 m, a slope from 0.3 to 1.2 and a parapet of 0.6 m, around a zero point at the
// middle of its box.
Building RandomBuilding(Family family, std::uint64_t seed, const Ring& outline, RoofKind roof) {
    const auto [lowEast, highEast] = std::minmax_element(
        outline.begin(), outline.end(),
        [](const GridPoint& a, const GridPoint& b) { return a.mEast < b.mEast; });
    const auto [lowNorth, highNorth] = std::minmax_element(
        outline.begin(), outline.end(),
        [](const GridPoint& a, const GridPoint& b) { return a.mNorth < b.mNorth; });
    return {.mOutline = outline,
            .mSides = SkeletonOutlines::RandomSides(family, seed, outline),
            .mWallBottomM = -0.5,
            .mEavesM = 6.0,
            .mRoof = roof,
            .mSlope = 0.3 + (0.1 * static_cast<double>(seed % 10)),
            .mParapetM = 0.6,
            .mZero = {.mEast = (lowEast->mEast + highEast->mEast) / 2,
                      .mNorth = (lowNorth->mNorth + highNorth->mNorth) / 2}};
}

} // namespace

class BuildingMeshProperties : public ::testing::TestWithParam<Family> {};

TEST_P(BuildingMeshProperties, EveryBuildingIsClosed) {
    // Every outline of the family with each of the five roofs on random sides. Every mesh must be
    // closed, without a triangle with two corners at one point, with normals that point outwards,
    // and covering its outline exactly once from above.
    const Family family = GetParam();
    const auto expected =
        std::find_if(kCounts.begin(), kCounts.end(),
                     [family](const Counts& counts) { return counts.mFamily == family; });
    ASSERT_NE(expected, kCounts.end());
    int outlines = 0;
    int simpler = 0;
    int flat = 0;
    int failures = 0;
    for (std::uint64_t seed = 0; seed < kSeeds && failures < kMostFailures; ++seed) {
        const std::optional<Ring> outline = SkeletonOutlines::RandomOutline(family, seed);
        if (!outline) {
            continue;
        }
        ++outlines;
        for (const RoofKind roof : ExampleBuildings::kRoofs) {
            const Building building = RandomBuilding(family, seed, *outline, roof);
            const BuildingMesh mesh = MakeBuildingMesh(building);
            if (mesh.mIsSimplerRoof) {
                ++simpler;
                flat += mesh.mRoof == RoofKind::Flat ? 1 : 0;
            }
            const std::string fault = MeshChecks::FaultOf(mesh, building);
            if (!fault.empty()) {
                ++failures;
                ADD_FAILURE() << SkeletonOutlines::NameOf(family) << " seed " << seed << ", "
                              << CityGrammar::Detail::NameOf(roof) << " made "
                              << CityGrammar::Detail::NameOf(mesh.mRoof) << ": " << fault
                              << "\n  outline " << SkeletonChecks::Describe(*outline);
            }
        }
    }
    EXPECT_EQ(outlines, expected->mOutlines);
    EXPECT_EQ(simpler, expected->mSimpler);
    EXPECT_EQ(flat, expected->mFlat);
}

// The parameter isn't called info: the macro has one of that name, which GCC's -Wshadow flags.
INSTANTIATE_TEST_SUITE_P(Families, BuildingMeshProperties,
                         ::testing::ValuesIn(SkeletonOutlines::kFamilies),
                         [](const ::testing::TestParamInfo<Family>& family) {
                             return std::string(SkeletonOutlines::NameOf(family.param));
                         });

TEST(BuildingMesh, ARoofThatCantBeMadeGivesWayToTheGabledOneThenTheHippedOne) {
    // Shapes of cells whose shared walls close off a part that no sloping face reaches, found
    // among the random outlines.
    const auto sides = [](std::initializer_list<int> values) {
        std::vector<EdgeSide> result;
        for (const int value : values) {
            result.push_back(static_cast<EdgeSide>(value));
        }
        return result;
    };
    const Ring stepped{{.mEast = 4096, .mNorth = 0},      {.mEast = 8192, .mNorth = 0},
                       {.mEast = 8192, .mNorth = 6144},   {.mEast = 24576, .mNorth = 6144},
                       {.mEast = 24576, .mNorth = 20480}, {.mEast = 16384, .mNorth = 20480},
                       {.mEast = 16384, .mNorth = 12288}, {.mEast = 0, .mNorth = 12288},
                       {.mEast = 0, .mNorth = 6144},      {.mEast = 4096, .mNorth = 6144}};
    for (const RoofKind roof : {RoofKind::Mansard, RoofKind::SteepToStreet, RoofKind::Hipped}) {
        SCOPED_TRACE(CityGrammar::Detail::NameOf(roof));
        const Building building =
            Make(stepped, sides({1, 1, 0, 0, 1, 0, 1, 1, 1, 0}), roof, 0.9, 0.6);
        const BuildingMesh mesh = SoundMesh(building);
        EXPECT_EQ(mesh.mRoof, RoofKind::Gabled);
        EXPECT_TRUE(mesh.mIsSimplerRoof);
    }
    const Ring plus{{.mEast = 16384, .mNorth = 26624}, {.mEast = 10240, .mNorth = 26624},
                    {.mEast = 10240, .mNorth = 18432}, {.mEast = 6144, .mNorth = 18432},
                    {.mEast = 6144, .mNorth = 26624},  {.mEast = 0, .mNorth = 26624},
                    {.mEast = 0, .mNorth = 10240},     {.mEast = 6144, .mNorth = 10240},
                    {.mEast = 6144, .mNorth = 6144},   {.mEast = 10240, .mNorth = 6144},
                    {.mEast = 10240, .mNorth = 10240}, {.mEast = 16384, .mNorth = 10240}};
    const Building building =
        Make(plus, sides({0, 1, 0, 0, 1, 1, 1, 0, 0, 0, 1, 2}), RoofKind::Gabled, 0.9, 0.6);
    const BuildingMesh mesh = SoundMesh(building);
    EXPECT_EQ(mesh.mRoof, RoofKind::Hipped);
}
