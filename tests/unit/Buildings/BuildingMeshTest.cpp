#include "Buildings/BuildingMesh.hpp"

#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Buildings/ExampleBuildings.hpp"
#include "unit/Buildings/MeshChecks.hpp"
#include "unit/Roofs/SkeletonChecks.hpp"
#include "unit/Roofs/SkeletonOutlines.hpp"

#include <CityGrammar/Log.hpp>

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
using CityGrammar::Testing::RecordingLogSink;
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
    BuildingMesh mesh = MakeBuildingMesh(building, nullptr);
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
    RecordingLogSink log;
    const BuildingMesh mesh = MakeBuildingMesh(building, &log);
    EXPECT_EQ(MeshChecks::FaultOf(mesh, building), "");
    EXPECT_EQ(mesh.mRoof, RoofKind::Hipped);
    // Its incircle's radius is (9 + 12 - 15) / 2 = 3 m, at a slope of 0.65.
    EXPECT_NEAR(TopOf(mesh), 4.95, kFloatM);
    EXPECT_EQ(PointsAt(mesh, TopOf(mesh)).size(), 1U);
    // A rule, not a roof that couldn't be made.
    EXPECT_TRUE(log.Records().empty());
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
        const BuildingMesh extra = MakeBuildingMesh(box, nullptr);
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

TEST(BuildingMesh, TheLogSaysWhenARoofCantBeMade) {
    // Shared walls all round leave no edge to slope, so neither the mansard nor a simpler sloping
    // roof can be made.
    Building building = Example("mansard");
    building.mSides.assign(4, EdgeSide::SharedWall);
    building.mParapetM = 0.6;
    RecordingLogSink log;
    const BuildingMesh mesh = MakeBuildingMesh(building, &log);
    EXPECT_EQ(MeshChecks::FaultOf(mesh, building), "");
    EXPECT_EQ(mesh.mRoof, RoofKind::Flat);
    EXPECT_EQ(PiecesOf(mesh, PieceKind::Parapet), 12U);
    const auto records = log.Records();
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].mLevel, CityGrammar::LogLevel::Debug);
    EXPECT_EQ(records[0].mSource, CityGrammar::LogSource::Settlement);
    EXPECT_EQ(records[0].mMessage,
              "A building with 4 corners got a flat roof, because its mansard roof couldn't be "
              "made.");
    // A roof that can be made writes nothing.
    RecordingLogSink quiet;
    (void)MakeBuildingMesh(Example("mansard"), &quiet);
    EXPECT_TRUE(quiet.Records().empty());
}

namespace {

// Each piece kind's count, and the positions of all points, both ways within a tolerance, after
// the first mesh's are moved by `toOther`.
template <typename Transform>
void ExpectSameMesh(const BuildingMesh& mesh, const BuildingMesh& other, double toleranceM,
                    Transform toOther) {
    EXPECT_EQ(mesh.mRoof, other.mRoof);
    for (const PieceKind kind :
         {PieceKind::WallBelowEaves, PieceKind::WallAboveEaves, PieceKind::Upright,
          PieceKind::FirstSlope, PieceKind::SecondSlope, PieceKind::FlatRoof, PieceKind::Parapet}) {
        EXPECT_EQ(PiecesOf(mesh, kind), PiecesOf(other, kind));
        EXPECT_NEAR(AreaOf(mesh, kind), AreaOf(other, kind), 1e-3);
    }
    std::vector<std::array<float, 3>> moved;
    for (const MeshPoint& point : mesh.mPoints) {
        moved.push_back(toOther(point.mPosition));
    }
    const auto near = [toleranceM](const std::array<float, 3>& a, const std::array<float, 3>& b) {
        for (std::size_t i = 0; i < 3; ++i) {
            if (std::fabs(static_cast<double>(a[i]) - static_cast<double>(b[i])) > toleranceM) {
                return false;
            }
        }
        return true;
    };
    const auto expectEach = [&near](const auto& points, const auto& others) {
        for (const std::array<float, 3>& point : points) {
            EXPECT_TRUE(std::any_of(others.begin(), others.end(),
                                    [&](const std::array<float, 3>& o) { return near(point, o); }))
                << "(" << point[0] << ", " << point[1] << ", " << point[2] << ")";
        }
    };
    std::vector<std::array<float, 3>> others;
    for (const MeshPoint& point : other.mPoints) {
        others.push_back(point.mPosition);
    }
    expectEach(moved, others);
    expectEach(others, moved);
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
        ExpectSameMesh(mesh, SoundMesh(mirrored), kFloatM, [](std::array<float, 3> p) {
            p[0] = -p[0];
            return p;
        });
        // Moved, with its zero point.
        Building moved = building;
        moved.mOutline = SkeletonOutlines::Moved(building.mOutline, kEastGu, kNorthGu);
        moved.mZero = {.mEast = kEastGu, .mNorth = kNorthGu};
        ExpectSameMesh(mesh, SoundMesh(moved), kFloatM, [](std::array<float, 3> p) { return p; });
        // Started at each of its other points.
        for (std::size_t first = 1; first < count; ++first) {
            Building started = building;
            started.mOutline = SkeletonOutlines::StartingAt(building.mOutline, first);
            for (std::size_t edge = 0; edge < count; ++edge) {
                started.mSides[edge] = building.mSides[(first + edge) % count];
            }
            ExpectSameMesh(mesh, SoundMesh(started), kFloatM,
                           [](std::array<float, 3> p) { return p; });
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
            ExpectSameMesh(SoundMesh(building), SoundMesh(far), 1e-4,
                           [](std::array<float, 3> p) { return p; });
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
    {.mFamily = Family::NearParallel, .mOutlines = 949, .mSimpler = 165, .mFlat = 93},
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
            const BuildingMesh mesh = MakeBuildingMesh(building, nullptr);
            const RoofKind asked =
                outline->size() == 3 && roof != RoofKind::Flat ? RoofKind::Hipped : roof;
            if (mesh.mRoof != asked) {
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
        RecordingLogSink log;
        const BuildingMesh mesh = MakeBuildingMesh(building, &log);
        EXPECT_EQ(MeshChecks::FaultOf(mesh, building), "");
        EXPECT_EQ(mesh.mRoof, RoofKind::Gabled);
        ASSERT_EQ(log.Records().size(), 1U);
        EXPECT_EQ(log.Records()[0].mMessage,
                  std::string("A building with 10 corners got a gabled roof, because its ") +
                      CityGrammar::Detail::NameOf(roof) + " roof couldn't be made.");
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
