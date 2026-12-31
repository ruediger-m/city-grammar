#include "Objects/PartsOfBuildings.hpp"

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"
#include "fakes/FakeExecutors.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

// The parts of buildings made by hand: which square and District a building goes to, how a square
// with too much fills several parts, and how a part finds the building of a triangle.

using CityGrammar::ErrorCode;
using CityGrammar::Result;
using CityGrammar::Detail::BuildingObject;
using CityGrammar::Detail::BuildingOfTriangle;
using CityGrammar::Detail::BuildingTriangles;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GridVector;
using CityGrammar::Detail::kMostPartBytes;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MakePartsOfBuildings;
using CityGrammar::Detail::MeshPoint;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::PartBytesOf;
using CityGrammar::Detail::PartOfBuildings;
using CityGrammar::Detail::TrianglesOfBuilding;
using CityGrammar::Testing::ShuffledExecutor;
using CityGrammar::Testing::StoppingExecutor;

namespace {

// The bytes of one triangle with points of its own: three points and three indices.
constexpr std::uint64_t kTriangleBytes = (3 * sizeof(MeshPoint)) + (3 * sizeof(std::uint32_t));

// The Centre of the Layouts, far from the grid's origin.
GridPoint Centre() {
    return {.mEast = MetresToGu(1000.0), .mNorth = MetresToGu(2000.0)};
}

// The point `eastM` and `northM` from the Centre.
GridPoint FromCentre(double eastM, double northM) {
    return {.mEast = Centre().mEast + MetresToGu(eastM),
            .mNorth = Centre().mNorth + MetresToGu(northM)};
}

// A Layout of `districts` Districts with one Block and Lot each, and one Footprint for each entry
// of `districtOf`, on the Lot of that District.
Layout LayoutOf(std::size_t districts, const std::vector<std::uint32_t>& districtOf) {
    Layout layout;
    layout.mCentre = Centre();
    for (std::uint32_t d = 0; d < districts; ++d) {
        layout.mDistricts.emplace_back();
        layout.mBlocks.emplace_back();
        layout.mBlocks.back().mDistrict = d;
        layout.mLots.emplace_back();
        layout.mLots.back().mBlock = d;
    }
    for (const std::uint32_t district : districtOf) {
        layout.mFootprints.emplace_back();
        layout.mFootprints.back().mLot = district;
    }
    return layout;
}

// A mesh of `triangles` triangles, each with points of its own, shared out over `colours` in turn
// and joined by colour. Its points lie in front of the zero point and look along +z, its front.
FacadeMesh MeshOf(std::size_t triangles, const std::vector<std::size_t>& colours = {0}) {
    FacadeMesh mesh;
    for (std::size_t c = 0; c < colours.size(); ++c) {
        FacadePart part{.mColour = colours[c],
                        .mFirstPoint = mesh.mPoints.size(),
                        .mPointCount = 0,
                        .mFirstTriangle = mesh.mTriangles.size(),
                        .mTriangleCount = 0};
        for (std::size_t t = c; t < triangles; t += colours.size()) {
            const auto first = static_cast<std::uint32_t>(mesh.mPoints.size());
            const auto upM = static_cast<float>(t % 7);
            mesh.mPoints.push_back({.mPosition = {0.0F, upM, 1.0F}, .mNormal = {0.0F, 0.0F, 1.0F}});
            mesh.mPoints.push_back({.mPosition = {1.0F, upM, 1.0F}, .mNormal = {0.0F, 0.0F, 1.0F}});
            mesh.mPoints.push_back(
                {.mPosition = {0.0F, upM + 1.0F, 1.0F}, .mNormal = {0.0F, 0.0F, 1.0F}});
            mesh.mTriangles.push_back({first, first + 1, first + 2});
        }
        part.mPointCount = mesh.mPoints.size() - part.mFirstPoint;
        part.mTriangleCount = mesh.mTriangles.size() - part.mFirstTriangle;
        if (part.mTriangleCount > 0) {
            mesh.mParts.push_back(part);
        }
    }
    return mesh;
}

// An object of Footprint `footprint` at `zero`, facing north, with `triangles` triangles.
BuildingObject ObjectOf(std::uint32_t footprint, const GridPoint& zero, std::size_t triangles,
                        const std::vector<std::size_t>& colours = {0}) {
    return {.mFootprints = {footprint},
            .mZero = zero,
            .mFacing = {.mEast = 0, .mNorth = 1},
            .mMesh = MeshOf(triangles, colours)};
}

// The parts of `objects`, on one thread.
std::vector<PartOfBuildings> PartsOf(const Layout& layout,
                                     const std::vector<BuildingObject>& objects) {
    Result<std::vector<PartOfBuildings>> parts = MakePartsOfBuildings(layout, objects, nullptr);
    EXPECT_TRUE(parts.has_value());
    return parts.has_value() ? std::move(parts).value() : std::vector<PartOfBuildings>{};
}

// The buildings of `part`, each once, in the order they first come.
std::vector<std::uint32_t> BuildingsOf(const PartOfBuildings& part) {
    std::vector<std::uint32_t> buildings;
    for (const BuildingTriangles& run : part.mRuns) {
        if (std::ranges::find(buildings, run.mBuilding) == buildings.end()) {
            buildings.push_back(run.mBuilding);
        }
    }
    return buildings;
}

TEST(PartsOfBuildings, PutsAZeroPointOnTheLineWestAndSouthOfTheCentreIntoTheSquareEastAndNorth) {
    const Layout layout = LayoutOf(1, {0, 0, 0, 0, 0, 0, 0});
    const std::vector<BuildingObject> objects = {
        // On the line between squares -2 and -1 to the east, inside square -1 to the north.
        ObjectOf(0, FromCentre(-90.0, -45.0), 1),
        // On the corner between four squares, west and south of the Centre.
        ObjectOf(1, FromCentre(-90.0, -90.0), 1),
        // A grid unit west and south of the Centre.
        ObjectOf(2, {.mEast = Centre().mEast - 1, .mNorth = Centre().mNorth - 1}, 1),
        // On the Centre.
        ObjectOf(3, Centre(), 1),
        // A grid unit short of the line 90 m east and north.
        ObjectOf(4, {.mEast = Centre().mEast + MetresToGu(90.0) - 1, .mNorth = Centre().mNorth}, 1),
        // On the line 90 m east.
        ObjectOf(5, FromCentre(90.0, 0.0), 1),
        // On the line between squares -2 and -1 to the north, inside square -1 to the east.
        ObjectOf(6, FromCentre(-45.0, -90.0), 1),
    };
    const std::vector<PartOfBuildings> parts = PartsOf(layout, objects);
    // South to north, then west to east.
    const std::vector<std::pair<std::int64_t, std::int64_t>> squares = {{-1, -1}, {0, 0}, {1, 0}};
    ASSERT_EQ(parts.size(), squares.size());
    const std::vector<std::vector<std::uint32_t>> buildings = {{0, 1, 2, 6}, {3, 4}, {5}};
    for (std::size_t i = 0; i < parts.size(); ++i) {
        EXPECT_EQ(parts[i].mSquareEast, squares[i].first) << i;
        EXPECT_EQ(parts[i].mSquareNorth, squares[i].second) << i;
        EXPECT_EQ(parts[i].mZero,
                  FromCentre((static_cast<double>(squares[i].first) * 90.0) + 45.0,
                             (static_cast<double>(squares[i].second) * 90.0) + 45.0))
            << i;
        EXPECT_EQ(BuildingsOf(parts[i]), buildings[i]) << i;
    }
}

TEST(PartsOfBuildings, OrdersThePartsByDistrictThenBySquareFromSouthToNorthAndWestToEast) {
    const Layout layout = LayoutOf(2, {1, 0, 0, 0, 1});
    const std::vector<BuildingObject> objects = {
        ObjectOf(0, FromCentre(10.0, 10.0), 1),  ObjectOf(1, FromCentre(100.0, 10.0), 1),
        ObjectOf(2, FromCentre(10.0, 100.0), 1), ObjectOf(3, FromCentre(-10.0, 10.0), 1),
        ObjectOf(4, FromCentre(20.0, 20.0), 1),
    };
    const std::vector<PartOfBuildings> parts = PartsOf(layout, objects);
    ASSERT_EQ(parts.size(), 4U);
    const std::array<std::uint32_t, 4> districts = {0, 0, 0, 1};
    const std::array<std::int64_t, 4> east = {-1, 1, 0, 0};
    const std::array<std::int64_t, 4> north = {0, 0, 1, 0};
    const std::array<std::vector<std::uint32_t>, 4> buildings = {
        std::vector<std::uint32_t>{3}, std::vector<std::uint32_t>{1}, std::vector<std::uint32_t>{2},
        std::vector<std::uint32_t>{0, 4}};
    for (std::size_t i = 0; i < parts.size(); ++i) {
        EXPECT_EQ(parts[i].mDistrict, districts[i]) << i;
        EXPECT_EQ(parts[i].mSquareEast, east[i]) << i;
        EXPECT_EQ(parts[i].mSquareNorth, north[i]) << i;
        EXPECT_EQ(BuildingsOf(parts[i]), buildings[i]) << i;
    }
}

TEST(PartsOfBuildings, FillsSeveralPartsOfASquareThatHasTooMuchInTheOrderOfTheObjects) {
    // Three of these fill a part to just 2 MB, and a fourth doesn't fit.
    const std::size_t triangles = kMostPartBytes / 3 / kTriangleBytes;
    const Layout layout = LayoutOf(1, {0, 0, 0, 0, 0, 0, 0});
    std::vector<BuildingObject> objects;
    for (std::uint32_t i = 0; i < 7; ++i) {
        objects.push_back(ObjectOf(i, FromCentre(1.0 + i, 1.0), triangles));
    }
    const std::vector<PartOfBuildings> parts = PartsOf(layout, objects);
    ASSERT_EQ(parts.size(), 3U);
    EXPECT_EQ(BuildingsOf(parts[0]), (std::vector<std::uint32_t>{0, 1, 2}));
    EXPECT_EQ(BuildingsOf(parts[1]), (std::vector<std::uint32_t>{3, 4, 5}));
    EXPECT_EQ(BuildingsOf(parts[2]), (std::vector<std::uint32_t>{6}));
    for (const PartOfBuildings& part : parts) {
        EXPECT_EQ(part.mSquareEast, 0);
        EXPECT_EQ(part.mSquareNorth, 0);
        EXPECT_LE(PartBytesOf(part.mMesh), kMostPartBytes);
    }
    EXPECT_EQ(PartBytesOf(parts[0].mMesh), 3 * triangles * kTriangleBytes);
    EXPECT_GT(PartBytesOf(parts[0].mMesh) + (triangles * kTriangleBytes), kMostPartBytes);
}

TEST(PartsOfBuildings, MakesABuildingAbove2MbAPartByItselfAndLeavesOutOneWithoutTriangles) {
    const std::size_t large = (kMostPartBytes / kTriangleBytes) + 1;
    const Layout layout = LayoutOf(1, {0, 0, 0, 0});
    const std::vector<BuildingObject> objects = {
        ObjectOf(0, FromCentre(1.0, 1.0), 10),
        ObjectOf(1, FromCentre(2.0, 1.0), large),
        ObjectOf(2, FromCentre(3.0, 1.0), 0),
        ObjectOf(3, FromCentre(4.0, 1.0), 10),
    };
    ASSERT_GT(PartBytesOf(objects[1].mMesh), kMostPartBytes);
    const std::vector<PartOfBuildings> parts = PartsOf(layout, objects);
    ASSERT_EQ(parts.size(), 3U);
    EXPECT_EQ(BuildingsOf(parts[0]), (std::vector<std::uint32_t>{0}));
    EXPECT_EQ(BuildingsOf(parts[1]), (std::vector<std::uint32_t>{1}));
    EXPECT_EQ(BuildingsOf(parts[2]), (std::vector<std::uint32_t>{3}));
    EXPECT_EQ(parts[1].mMesh.mTriangles.size(), large);
    for (const PartOfBuildings& part : parts) {
        EXPECT_TRUE(TrianglesOfBuilding(part, 2).empty());
    }
}

TEST(PartsOfBuildings, GivesNoPartsForNoBuildings) {
    const Layout layout = LayoutOf(1, {});
    const Result<std::vector<PartOfBuildings>> parts = MakePartsOfBuildings(layout, {}, nullptr);
    ASSERT_TRUE(parts.has_value());
    EXPECT_TRUE(parts->empty());
}

TEST(PartsOfBuildings, TurnsEachObjectFromItsFrontAndMovesItToTheMiddleOfTheSquare) {
    const Layout layout = LayoutOf(1, {0});
    BuildingObject object = ObjectOf(0, FromCentre(10.0, 20.0), 1);
    // Its front faces east: +z of the object, out of the front, is east.
    object.mFacing = GridVector{.mEast = 5, .mNorth = 0};
    object.mMesh.mPoints[0].mPosition = {0.0F, 3.0F, 1.0F};
    object.mMesh.mPoints[1].mPosition = {2.0F, 3.0F, 0.0F};
    const std::vector<PartOfBuildings> parts = PartsOf(layout, {object});
    ASSERT_EQ(parts.size(), 1U);
    ASSERT_EQ(parts[0].mMesh.mPoints.size(), 3U);
    // From the middle of the square, 45 m east and north, to the object's zero point.
    const MeshPoint& front = parts[0].mMesh.mPoints[0];
    EXPECT_FLOAT_EQ(front.mPosition[0], 10.0F - 45.0F + 1.0F);
    EXPECT_FLOAT_EQ(front.mPosition[1], 3.0F);
    EXPECT_FLOAT_EQ(front.mPosition[2], 45.0F - 20.0F);
    // Its +x, to the right as seen from in front of it, is north.
    const MeshPoint& right = parts[0].mMesh.mPoints[1];
    EXPECT_FLOAT_EQ(right.mPosition[0], 10.0F - 45.0F);
    EXPECT_FLOAT_EQ(right.mPosition[2], 45.0F - 20.0F - 2.0F);
    EXPECT_FLOAT_EQ(front.mNormal[0], 1.0F);
    EXPECT_FLOAT_EQ(front.mNormal[1], 0.0F);
    EXPECT_NEAR(front.mNormal[2], 0.0F, 1e-7F);
}

TEST(PartsOfBuildings, GroupsTheTrianglesByColourThenByBuildingAndFindsTheBuildingOfEach) {
    const Layout layout = LayoutOf(1, {0, 0, 0});
    const std::vector<BuildingObject> objects = {
        ObjectOf(0, FromCentre(1.0, 1.0), 5, {2, 4}),
        ObjectOf(1, FromCentre(2.0, 1.0), 3, {1, 4}),
        ObjectOf(2, FromCentre(3.0, 1.0), 4, {2}),
    };
    const std::vector<PartOfBuildings> parts = PartsOf(layout, objects);
    ASSERT_EQ(parts.size(), 1U);
    const PartOfBuildings& part = parts[0];
    ASSERT_EQ(part.mMesh.mParts.size(), 3U);
    EXPECT_EQ(part.mMesh.mParts[0].mColour, 1U);
    EXPECT_EQ(part.mMesh.mParts[1].mColour, 2U);
    EXPECT_EQ(part.mMesh.mParts[2].mColour, 4U);
    // Colour 1: building 1's 2; colour 2: building 0's 3 and building 2's 4; colour 4: building
    // 0's 2 and building 1's 1.
    const std::vector<std::uint32_t> expected = {1, 1, 0, 0, 0, 2, 2, 2, 2, 0, 0, 1};
    ASSERT_EQ(part.mMesh.mTriangles.size(), expected.size());
    for (std::size_t t = 0; t < expected.size(); ++t) {
        EXPECT_EQ(BuildingOfTriangle(part, t), expected[t]) << t;
    }
    const std::vector<BuildingTriangles> ofZero = TrianglesOfBuilding(part, 0);
    ASSERT_EQ(ofZero.size(), 2U);
    EXPECT_EQ(ofZero[0].mFirstTriangle, 2U);
    EXPECT_EQ(ofZero[0].mTriangleCount, 3U);
    EXPECT_EQ(ofZero[1].mFirstTriangle, 9U);
    EXPECT_EQ(ofZero[1].mTriangleCount, 2U);
    EXPECT_TRUE(TrianglesOfBuilding(part, 7).empty());
}

TEST(PartsOfBuildings, ReturnsStoppedWhenTheFlagIsSet) {
    const Layout layout = LayoutOf(1, {0});
    const std::vector<BuildingObject> objects = {ObjectOf(0, Centre(), 1)};
    ShuffledExecutor executor;
    const std::atomic<bool> stop = true;
    const Result<std::vector<PartOfBuildings>> parts =
        MakePartsOfBuildings(layout, objects, &executor, &stop);
    ASSERT_FALSE(parts.has_value());
    EXPECT_EQ(parts.error().mCode, ErrorCode::Stopped);
}

TEST(PartsOfBuildings, ReturnsStoppedWhenTheFlagIsSetWhileThePartsAreMade) {
    // Three squares, so three tasks; the flag is set as the second begins.
    const Layout layout = LayoutOf(1, {0, 0, 0});
    const std::vector<BuildingObject> objects = {ObjectOf(0, FromCentre(1.0, 1.0), 1),
                                                 ObjectOf(1, FromCentre(100.0, 1.0), 1),
                                                 ObjectOf(2, FromCentre(200.0, 1.0), 1)};
    std::atomic<bool> stop = false;
    StoppingExecutor executor(stop, 1);
    const Result<std::vector<PartOfBuildings>> parts =
        MakePartsOfBuildings(layout, objects, &executor, &stop);
    ASSERT_TRUE(executor.StoppedAt().has_value());
    EXPECT_EQ(executor.Tasks(), 3U);
    ASSERT_FALSE(parts.has_value());
    EXPECT_EQ(parts.error().mCode, ErrorCode::Stopped);
}

} // namespace
