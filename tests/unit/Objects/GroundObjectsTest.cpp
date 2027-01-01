#include "Objects/GroundObjects.hpp"

#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Ground/Trees.hpp"
#include "Layout/Layout.hpp"
#include "Rules/Colours.hpp"
#include "fakes/FakeExecutors.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Objects/GroundChecks.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// The ground, the walls on open land and the trees of Layouts made by hand (#237): every colour at
// its height, walls closed from outside, a line in the log for an area left out, an empty Layout,
// and the same result on any number of threads.

using CityGrammar::ErrorCode;
using CityGrammar::Result;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::District;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::Footpath;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GroundObjects;
using CityGrammar::Detail::kWallDeepM;
using CityGrammar::Detail::kWallThickM;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::MakeGroundObjects;
using CityGrammar::Detail::MakeWallMesh;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::OpenLand;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::Tree;
using CityGrammar::Detail::TreeModel;
using CityGrammar::Detail::WallLine;
using CityGrammar::Testing::RecordingLogSink;
using CityGrammar::Testing::ShuffledExecutor;
using GroundChecks::Layer;

namespace {

GridPoint At(double eastM, double northM) {
    return {.mEast = MetresToGu(eastM), .mNorth = MetresToGu(northM)};
}

// A rectangle from (west, south) to (east, north), in metres, counter-clockwise from its lowest
// point.
Ring Rectangle(double westM, double southM, double eastM, double northM) {
    return {At(westM, southM), At(eastM, southM), At(eastM, northM), At(westM, northM)};
}

// A District of 200 m × 200 m with a street through it that runs out into the fields, and one of
// everything of the tables of the ticket: a Block without an Amenity and one with a green, a
// playground and a market square; each kind of open land, a green on a Block without an Amenity,
// on one with an Amenity and on a Lot with an Amenity; a pond, a footpath, a wall and a tree.
Layout EverythingOnce() {
    Layout layout;
    layout.mPhases.push_back({});
    layout.mCentre = At(100.0, 100.0);
    layout.mDistricts.push_back(District{.mOutline = {Rectangle(0.0, 0.0, 200.0, 200.0)},
                                         .mEra = "Pre-industrial",
                                         .mDistrictKind = "village"});
    layout.mStreets.push_back(Street{.mCentreLine = {At(-20.0, 100.0), At(220.0, 100.0)},
                                     .mHalfWidthGu = MetresToGu(5.0)});
    layout.mBlocks = {
        Block{.mArea = {Rectangle(0.0, 0.0, 40.0, 40.0)}},
        Block{.mArea = {Rectangle(50.0, 0.0, 90.0, 40.0)}, .mAmenity = AmenityKind::Green},
        Block{.mArea = {Rectangle(100.0, 0.0, 140.0, 40.0)}, .mAmenity = AmenityKind::Playground},
        Block{.mArea = {Rectangle(150.0, 0.0, 190.0, 40.0)}, .mAmenity = AmenityKind::MarketSquare},
        Block{.mArea = {Rectangle(0.0, 110.0, 190.0, 190.0)}},
    };
    layout.mLots = {
        Lot{.mBlock = 4, .mArea = {Rectangle(0.0, 110.0, 90.0, 190.0)}},
        Lot{.mBlock = 4,
            .mArea = {Rectangle(100.0, 110.0, 190.0, 190.0)},
            .mAmenity = AmenityKind::School},
    };
    layout.mOpenLand = {
        OpenLand{.mKind = OpenLandKind::Green,
                 .mBlock = 4,
                 .mArea = {Rectangle(0.0, 110.0, 20.0, 130.0)}},
        OpenLand{
            .mKind = OpenLandKind::Green, .mBlock = 1, .mArea = {Rectangle(55.0, 5.0, 65.0, 15.0)}},
        OpenLand{.mKind = OpenLandKind::Green,
                 .mBlock = 4,
                 .mLot = 1,
                 .mArea = {Rectangle(100.0, 110.0, 120.0, 130.0)}},
        OpenLand{.mKind = OpenLandKind::Garden,
                 .mBlock = 4,
                 .mLot = 0,
                 .mArea = {Rectangle(30.0, 110.0, 50.0, 130.0)}},
        OpenLand{.mKind = OpenLandKind::Courtyard,
                 .mBlock = 4,
                 .mLot = 0,
                 .mArea = {Rectangle(60.0, 110.0, 80.0, 130.0)}},
        OpenLand{.mKind = OpenLandKind::Playground,
                 .mBlock = 4,
                 .mLot = 0,
                 .mArea = {Rectangle(30.0, 140.0, 50.0, 160.0)}},
        OpenLand{.mKind = OpenLandKind::Square,
                 .mBlock = 4,
                 .mLot = 0,
                 .mArea = {Rectangle(60.0, 140.0, 80.0, 160.0)}},
    };
    layout.mWater.push_back({Rectangle(70.0, 20.0, 85.0, 35.0)});
    layout.mFootpaths.push_back(Footpath{.mCentreLine = {At(5.0, 170.0), At(85.0, 170.0)},
                                         .mHalfWidthGu = MetresToGu(1.0)});
    layout.mWalls.push_back(WallLine{
        .mBlock = 4, .mLot = 0, .mLine = {At(2.0, 180.0), At(40.0, 180.0), At(40.0, 188.0)}});
    layout.mTrees.push_back(Tree{
        .mPlace = At(10.0, 150.0), .mCrownRadiusGu = MetresToGu(2.5), .mModel = TreeModel::Dark});
    return layout;
}

// The area of each layer of the ground, in square metres.
std::map<Layer, double> AreasOf(const GroundObjects& objects) {
    const GroundChecks::GroundLayers layers =
        GroundChecks::LayersOf(objects.mGround, objects.mZero);
    EXPECT_EQ(layers.mFault, "");
    std::map<Layer, double> areas;
    for (const auto& [layer, triangles] : layers.mTriangles) {
        areas[layer] = GroundChecks::SquareMetresOf(triangles);
    }
    return areas;
}

// Whether two meshes are the same, point for point.
bool Same(const FacadeMesh& a, const FacadeMesh& b) {
    if (a.mPoints.size() != b.mPoints.size() || a.mTriangles != b.mTriangles ||
        a.mParts.size() != b.mParts.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.mPoints.size(); ++i) {
        if (a.mPoints[i].mPosition != b.mPoints[i].mPosition ||
            a.mPoints[i].mNormal != b.mPoints[i].mNormal) {
            return false;
        }
    }
    for (std::size_t i = 0; i < a.mParts.size(); ++i) {
        const auto& p = a.mParts[i];
        const auto& q = b.mParts[i];
        if (p.mColour != q.mColour || p.mFirstPoint != q.mFirstPoint ||
            p.mPointCount != q.mPointCount || p.mFirstTriangle != q.mFirstTriangle ||
            p.mTriangleCount != q.mTriangleCount) {
            return false;
        }
    }
    return true;
}

// The length of a line, in metres.
double LengthM(const Path& line) {
    double lengthM = 0.0;
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        lengthM += CityGrammar::Detail::DistanceM(line[i], line[i + 1]);
    }
    return lengthM;
}

} // namespace

TEST(GroundObjects, FindsEachColourOfTheTablesAtItsHeight) {
    const GroundObjects objects = MakeGroundObjects(EverythingOnce(), nullptr, nullptr).value();
    const std::map<Layer, double> expected = {
        // 150 m beyond the street's ends at -20 m and 220 m, and the District's sides.
        {{"field", -60}, 540.0 * 500.0},
        {{"land", -30}, 200.0 * 200.0},
        {{"street", 0}, 240.0 * 10.0},
        {{"land", 30}, (40.0 * 40.0) + (190.0 * 80.0)},
        {{"park", 30}, 40.0 * 40.0},
        {{"path", 30}, 40.0 * 40.0},
        {{"square", 30}, 40.0 * 40.0},
        // The green on the Block with a green, and the one on the Lot with a school.
        {{"park", 60}, 100.0 + 400.0},
        // The green on the Block without an Amenity, and the garden.
        {{"garden", 60}, 400.0 + 400.0},
        {{"courtyard", 60}, 400.0},
        {{"path", 60}, 400.0},
        {{"square", 60}, 400.0},
        {{"water", 60}, 15.0 * 15.0},
        {{"path", 90}, 80.0 * 2.0},
    };
    const std::map<Layer, double> areas = AreasOf(objects);
    ASSERT_EQ(areas.size(), expected.size());
    for (const auto& [layer, squareM] : expected) {
        SCOPED_TRACE(layer.mColour + " at " + std::to_string(layer.mUpMm) + " mm");
        ASSERT_TRUE(areas.contains(layer));
        EXPECT_NEAR(areas.at(layer), squareM, 1e-6);
    }
    // One part for each colour, in the order of Colours().
    for (std::size_t i = 1; i < objects.mGround.mParts.size(); ++i) {
        EXPECT_LT(objects.mGround.mParts[i - 1].mColour, objects.mGround.mParts[i].mColour);
    }
    EXPECT_EQ(objects.mZero, At(100.0, 100.0));
}

TEST(GroundObjects, PlacesEachTreeWithItsCrownRadiusAndTheSharedModels) {
    const GroundObjects objects = MakeGroundObjects(EverythingOnce(), nullptr, nullptr).value();
    ASSERT_EQ(objects.mTrees.size(), 1U);
    const auto& tree = objects.mTrees.front();
    // 10 m east and 150 m north of a grid point, from the Centre at (100 m, 100 m).
    EXPECT_EQ(tree.mPositionM, (std::array{-90.0, 0.0, -50.0}));
    EXPECT_EQ(tree.mSize, 2.5);
    EXPECT_EQ(tree.mModel, TreeModel::Dark);
    const auto colours = CityGrammar::Detail::Colours();
    for (const auto& [model, leaves] :
         {std::pair{TreeModel::Light, "light_leaves"}, std::pair{TreeModel::Dark, "dark_leaves"}}) {
        const FacadeMesh& mesh = objects.mTreeModels.at(static_cast<std::size_t>(model));
        ASSERT_EQ(mesh.mParts.size(), 2U);
        EXPECT_EQ(colours[mesh.mParts[0].mColour].mName, leaves);
        EXPECT_EQ(colours[mesh.mParts[1].mColour].mName, "trunk");
        const CityGrammar::Detail::TreeMesh made = CityGrammar::Detail::MakeTreeMesh(model);
        EXPECT_EQ(mesh.mParts[0].mTriangleCount, made.mCrown.mTriangles.size());
        EXPECT_EQ(mesh.mParts[1].mTriangleCount, made.mTrunk.mTriangles.size());
    }
}

TEST(GroundObjects, MakesTheWallsOfTheLayoutInPlinth) {
    const Layout layout = EverythingOnce();
    const GroundObjects objects = MakeGroundObjects(layout, nullptr, nullptr).value();
    ASSERT_EQ(objects.mWalls.mParts.size(), 1U);
    EXPECT_EQ(CityGrammar::Detail::Colours()[objects.mWalls.mParts[0].mColour].mName, "plinth");
    EXPECT_EQ(GroundChecks::WallFault(objects.mWalls, -kWallDeepM), "");
    EXPECT_NEAR(GroundChecks::UpwardSquareMetres(objects.mWalls),
                kWallThickM * LengthM(layout.mWalls[0].mLine), 1e-3);
}

TEST(GroundObjects, AWallWithACornerAndAGateIsClosedFromOutside) {
    // An L with its corner at (10, 0), a gate of 2 m, and a straight line after it.
    const std::vector<Path> lines = {{At(0.0, 0.0), At(10.0, 0.0), At(10.0, 8.0)},
                                     {At(10.0, 10.0), At(10.0, 20.0)}};
    const FacadeMesh walls = MakeWallMesh(lines, At(5.0, 5.0));
    ASSERT_FALSE(walls.mTriangles.empty());
    EXPECT_EQ(GroundChecks::WallFault(walls, -kWallDeepM), "");
    // A mitred corner covers exactly the thickness along the whole line.
    EXPECT_NEAR(GroundChecks::UpwardSquareMetres(walls), kWallThickM * (10.0 + 8.0 + 10.0), 1e-4);
    float lowestM = 0.0F;
    float highestM = 0.0F;
    for (const auto& point : walls.mPoints) {
        lowestM = std::min(lowestM, point.mPosition[1]);
        highestM = std::max(highestM, point.mPosition[1]);
        // Nothing stands in the gate, from 3 m to 5 m north of the zero point.
        const float northM = -point.mPosition[2];
        EXPECT_FALSE(northM > 3.0F && northM < 5.0F);
    }
    EXPECT_FLOAT_EQ(lowestM, -0.1F);
    EXPECT_FLOAT_EQ(highestM, 1.8F);
}

TEST(GroundObjects, AWallThatTurnsBackOrClosesOnItselfIsClosedFromOutside) {
    const std::vector<Path> lines = {
        // A turn back so sharp that the wall is two pieces there, which overlap.
        {At(0.0, 0.0), At(10.0, 0.0), At(0.0, 1.0)},
        // A square that ends where it began.
        {At(20.0, 0.0), At(30.0, 0.0), At(30.0, 10.0), At(20.0, 10.0), At(20.0, 0.0)},
        // A point twice, and a line of one point, which gives nothing.
        {At(40.0, 0.0), At(40.0, 0.0), At(50.0, 0.0)},
        {At(60.0, 0.0)},
    };
    const FacadeMesh walls = MakeWallMesh(lines, GridPoint{});
    EXPECT_EQ(GroundChecks::WallFault(walls, -kWallDeepM), "");
    const FacadeMesh square = MakeWallMesh(std::vector<Path>{lines[1]}, GridPoint{});
    EXPECT_NEAR(GroundChecks::UpwardSquareMetres(square), kWallThickM * 40.0, 1e-4);
    // Four sides, an outer and an inner face each, and the top: no ends.
    EXPECT_EQ(square.mTriangles.size(), 4U * 3U * 2U);
    EXPECT_TRUE(MakeWallMesh(std::vector<Path>{lines[3]}, GridPoint{}).mTriangles.empty());
}

TEST(GroundObjects, SaysInTheLogHowManyAreasWereLeftOut) {
    Layout layout = EverythingOnce();
    // A Block whose hole takes all of it: no land is left to cut into triangles.
    const Ring outer = Rectangle(150.0, 150.0, 160.0, 160.0);
    const Ring hole(outer.rbegin(), outer.rend());
    layout.mBlocks.push_back(Block{.mArea = {outer, hole}});
    RecordingLogSink sink;
    const GroundObjects objects = MakeGroundObjects(layout, nullptr, &sink).value();
    const auto records = sink.RecordsFrom(CityGrammar::LogSource::Settlement);
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].mLevel, CityGrammar::LogLevel::Warning);
    EXPECT_NE(records[0].mMessage.find("1 of 18 flat areas"), std::string::npos)
        << records[0].mMessage;
    // The rest is there.
    EXPECT_EQ(AreasOf(objects).size(), 14U);

    RecordingLogSink quiet;
    static_cast<void>(MakeGroundObjects(EverythingOnce(), nullptr, &quiet).value());
    EXPECT_TRUE(quiet.Records().empty());
}

TEST(GroundObjects, AnEmptyLayoutGivesNothing) {
    RecordingLogSink sink;
    const GroundObjects objects = MakeGroundObjects(Layout{}, nullptr, &sink).value();
    EXPECT_TRUE(objects.mGround.mTriangles.empty());
    EXPECT_TRUE(objects.mGround.mParts.empty());
    EXPECT_TRUE(objects.mWalls.mTriangles.empty());
    EXPECT_TRUE(objects.mTrees.empty());
    EXPECT_TRUE(objects.mTreeModels[0].mTriangles.empty());
    EXPECT_TRUE(objects.mTreeModels[1].mTriangles.empty());
    EXPECT_TRUE(sink.Records().empty());
}

TEST(GroundObjects, GivesTheSameOnOneAndOnEightThreadsAndInAnyOrder) {
    const Layout layout = EverythingOnce();
    const GroundObjects alone = MakeGroundObjects(layout, nullptr, nullptr).value();
    CityGrammar::ThreadPool one(1);
    CityGrammar::ThreadPool eight(8);
    ShuffledExecutor shuffled(7);
    for (CityGrammar::Executor* executor :
         std::array<CityGrammar::Executor*, 3>{&one, &eight, &shuffled}) {
        const GroundObjects objects = MakeGroundObjects(layout, executor, nullptr).value();
        EXPECT_TRUE(Same(objects.mGround, alone.mGround));
        EXPECT_TRUE(Same(objects.mWalls, alone.mWalls));
    }
}

TEST(GroundObjects, MakesNothingMoreWhenTheFlagIsSet) {
    const std::atomic<bool> stop = true;
    const Result<GroundObjects> stopped =
        MakeGroundObjects(EverythingOnce(), nullptr, nullptr, &stop);
    ASSERT_FALSE(stopped.has_value());
    EXPECT_EQ(stopped.error().mCode, ErrorCode::Stopped);
    const std::atomic<bool> going = false;
    const Result<GroundObjects> made =
        MakeGroundObjects(EverythingOnce(), nullptr, nullptr, &going);
    ASSERT_TRUE(made.has_value());
    EXPECT_FALSE(made->mGround.mTriangles.empty());
}
