#include "Growth/RiverBank.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// What the river leaves of a first Phase (Growth/RiverBank.hpp): pieces of a path inside and
// outside an area, the street front of a District's land, and the cut of a District and its
// streets at the river.

using CityGrammar::CompassSide;
using CityGrammar::Result;
using CityGrammar::RiverSettings;
using CityGrammar::Detail::BesideRiver;
using CityGrammar::Detail::Boolean;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::CutAtRiver;
using CityGrammar::Detail::DistrictFrontM;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::LayRiverAndRailway;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PathPieces;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RiverAndRailway;
using CityGrammar::Detail::Street;

namespace {

// A point `east` and `north` metres from the origin.
GridPoint At(double east, double north) {
    return {.mEast = MetresToGu(east), .mNorth = MetresToGu(north)};
}

// The square from -`half` to `half` metres on both axes, counter-clockwise.
Ring Square(double half) {
    return {At(-half, -half), At(half, -half), At(half, half), At(-half, half)};
}

TEST(PathPieces, CutsAPathWhereItCrossesTheEdgesOfAnArea) {
    const Rings area = {Square(50.0)};
    const Path path = {At(-100.0, 0.0), At(100.0, 0.0)};
    EXPECT_EQ(PathPieces(path, area, false), (std::vector<Path>{{At(-100.0, 0.0), At(-50.0, 0.0)},
                                                                {At(50.0, 0.0), At(100.0, 0.0)}}));
    EXPECT_EQ(PathPieces(path, area, true), (std::vector<Path>{{At(-50.0, 0.0), At(50.0, 0.0)}}));
    // A path that turns inside keeps its point there.
    const Path bent = {At(-100.0, 0.0), At(0.0, 0.0), At(0.0, 100.0)};
    EXPECT_EQ(PathPieces(bent, area, true),
              (std::vector<Path>{{At(-50.0, 0.0), At(0.0, 0.0), At(0.0, 50.0)}}));
    // Wholly outside, it stays as it is.
    const Path away = {At(100.0, 100.0), At(200.0, 100.0)};
    EXPECT_EQ(PathPieces(away, area, false), std::vector<Path>{away});
    EXPECT_EQ(PathPieces(away, area, true), std::vector<Path>{});
}

// A piece along an edge lies neither inside nor outside; a hole counts as outside.
TEST(PathPieces, APieceOnAnEdgeIsNeitherInsideNorOutsideAndAHoleIsOutside) {
    const Path alongEdge = {At(-100.0, -50.0), At(100.0, -50.0)};
    const Rings square = {Square(50.0)};
    EXPECT_EQ(PathPieces(alongEdge, square, true), std::vector<Path>{});
    EXPECT_EQ(PathPieces(alongEdge, square, false),
              (std::vector<Path>{{At(-100.0, -50.0), At(-50.0, -50.0)},
                                 {At(50.0, -50.0), At(100.0, -50.0)}}));
    Ring hole = Square(20.0);
    std::ranges::reverse(hole);
    const Rings withHole = {Square(50.0), hole};
    const Path across = {At(-100.0, 0.0), At(100.0, 0.0)};
    EXPECT_EQ(
        PathPieces(across, withHole, true),
        (std::vector<Path>{{At(-50.0, 0.0), At(-20.0, 0.0)}, {At(20.0, 0.0), At(50.0, 0.0)}}));
}

// Only the edges of the land that face a street count, and the land of Amenities is none of it.
TEST(DistrictFrontM, CountsTheEdgesOfTheLandAlongTheStreets) {
    const Rings outline = {Square(50.0)};
    const std::vector<Street> streets = {
        {.mCentreLine = {At(-60.0, 0.0), At(60.0, 0.0)}, .mHalfWidthGu = MetresToGu(5.0)}};
    const std::optional<double> frontM = DistrictFrontM(streets, outline, {});
    ASSERT_TRUE(frontM.has_value());
    // Both sides of the street, 100 m each, within the square.
    EXPECT_NEAR(*frontM, 200.0, 0.01);
    const Rings amenity = {{At(-50.0, 5.0), At(0.0, 5.0), At(0.0, 50.0), At(-50.0, 50.0)}};
    const std::optional<double> withAmenity = DistrictFrontM(streets, outline, amenity);
    ASSERT_TRUE(withAmenity.has_value());
    EXPECT_NEAR(*withAmenity, 150.0, 0.01);
    EXPECT_EQ(DistrictFrontM({}, outline, {}), 0.0);
}

// A river east of the Centre, 300 m away, 45 m wide, without bends to speak of at this scale.
RiverAndRailway RiverEast(double distanceM) {
    const Result<RiverAndRailway> lines = LayRiverAndRailway(
        {.mSeed = 5,
         .mCentre = {},
         .mRiver =
             RiverSettings{.mSide = CompassSide::East, .mDistanceM = distanceM, .mWidthM = 45.0}});
    EXPECT_TRUE(lines.has_value());
    return lines.has_value() ? lines.value() : RiverAndRailway{};
}

// The District of a square round the Centre: a Main Street across it from west to east that
// reaches beyond the river; a lane joined to it, and another joined to that, which runs into the
// river; a lane on the river's land; and a lane in front of the river that only a lane behind it
// joins to the others.
struct Place {
    Rings mOutline;
    std::vector<Street> mStreets;
};

Place SquarePlace() {
    const std::int64_t mainHalfGu = MetresToGu(5.0);
    const std::int64_t laneHalfGu = MetresToGu(3.0);
    return {.mOutline = {Square(400.0)},
            .mStreets = {
                {.mCentreLine = {At(-500.0, 0.0), At(0.0, 0.0), At(100.0, 0.0), At(600.0, 0.0)},
                 .mHalfWidthGu = mainHalfGu,
                 .mIsMainStreet = true},
                {.mCentreLine = {At(100.0, 0.0), At(100.0, 150.0), At(100.0, 200.0)},
                 .mHalfWidthGu = laneHalfGu},
                {.mCentreLine = {At(100.0, 150.0), At(450.0, 150.0)}, .mHalfWidthGu = laneHalfGu},
                {.mCentreLine = {At(300.0, -300.0), At(300.0, 300.0)}, .mHalfWidthGu = laneHalfGu},
                {.mCentreLine = {At(200.0, -250.0), At(200.0, -150.0), At(450.0, -150.0)},
                 .mHalfWidthGu = laneHalfGu},
                {.mCentreLine = {At(450.0, -150.0), At(450.0, 150.0)}, .mHalfWidthGu = laneHalfGu},
            }};
}

TEST(CutAtRiver, GivesUpTheRiversLandAndWhatLiesBehindIt) {
    const RiverAndRailway lines = RiverEast(300.0);
    ASSERT_TRUE(lines.mRiver.has_value());
    const Place place = SquarePlace();
    const std::optional<BesideRiver> left =
        CutAtRiver(*lines.mRiver, place.mOutline, place.mStreets, GridPoint{});
    ASSERT_TRUE(left.has_value());
    EXPECT_TRUE(left->mChanged);
    // The District keeps out of the river's land and of what lies behind it.
    const Rings behind = {CityGrammar::Detail::LandBehind(*lines.mRiver)};
    for (const Rings* given : {&lines.mRiver->mLand, &behind}) {
        const std::optional<Rings> common =
            Boolean(BooleanOperation::Intersection, left->mOutline, *given);
        ASSERT_TRUE(common.has_value());
        EXPECT_TRUE(common->empty());
    }
    EXPECT_EQ(CityGrammar::Detail::Locate(left->mOutline.front(), GridPoint{}),
              CityGrammar::Detail::RingSide::Inside);
    // The Main Street ends before the Bank; the lane joined to it stays; the lane joined to that
    // ends before the Bank too; the lane on the river's land goes; and the lane that only a lane
    // behind the river joined is cut off from the Centre and goes.
    ASSERT_EQ(left->mStreets.size(), 3U);
    const Street& main = left->mStreets[0];
    EXPECT_TRUE(main.mIsMainStreet);
    EXPECT_EQ(main.mCentreLine.front(), At(-500.0, 0.0));
    // The water's middle lies 300 m east, and the river's land reaches 22.5 m and the Bank of 34 m
    // from there; the street keeps half its width and 1 m from it, give or take the bends.
    EXPECT_LT(main.mCentreLine.back().mEast, At(300.0 - 56.5 - 6.0, 0.0).mEast + MetresToGu(40.0));
    EXPECT_GT(main.mCentreLine.back().mEast, At(150.0, 0.0).mEast);
    EXPECT_EQ(left->mStreets[1], place.mStreets[1]);
    EXPECT_EQ(left->mStreets[2].mCentreLine.front(), At(100.0, 150.0));
    EXPECT_LT(left->mStreets[2].mCentreLine.back().mEast, At(300.0, 0.0).mEast);
    // No street reaches into the river's land.
    const std::optional<Rings> streetLand = CityGrammar::Detail::StreetLand(left->mStreets);
    ASSERT_TRUE(streetLand.has_value());
    const std::optional<Rings> onRiver =
        Boolean(BooleanOperation::Intersection, *streetLand, lines.mRiver->mLand);
    ASSERT_TRUE(onRiver.has_value());
    EXPECT_TRUE(onRiver->empty());
    // Every street that the cut ends runs on across the District's edge.
    const std::vector<Path> outside = PathPieces(main.mCentreLine, left->mOutline, false);
    ASSERT_FALSE(outside.empty());
    EXPECT_EQ(outside.back().back(), main.mCentreLine.back());
}

// A river that touches neither the District nor a street leaves both as they are, the lanes that
// the land behind a nearer river would cut off too.
TEST(CutAtRiver, LeavesEverythingAsItIsWhenTheRiverDoesntReachIt) {
    const RiverAndRailway lines = RiverEast(1500.0);
    ASSERT_TRUE(lines.mRiver.has_value());
    const Place place = SquarePlace();
    const std::optional<BesideRiver> left =
        CutAtRiver(*lines.mRiver, place.mOutline, place.mStreets, GridPoint{});
    ASSERT_TRUE(left.has_value());
    EXPECT_FALSE(left->mChanged);
    EXPECT_EQ(left->mOutline, place.mOutline);
    EXPECT_EQ(left->mStreets, place.mStreets);
}

// A narrow tongue of the District along the Bank, 10 m wide, is left out.
TEST(CutAtRiver, LeavesOutNeedlesAlongTheBank) {
    const RiverAndRailway lines = RiverEast(300.0);
    ASSERT_TRUE(lines.mRiver.has_value());
    Ring withTongue = {At(-200.0, -200.0), At(150.0, -200.0), At(150.0, -5.0),  At(240.0, -5.0),
                       At(240.0, 5.0),     At(150.0, 5.0),    At(150.0, 200.0), At(-200.0, 200.0)};
    const Rings outline = {withTongue};
    const std::vector<Street> streets = {
        {.mCentreLine = {At(-200.0, 100.0), At(100.0, 100.0)}, .mHalfWidthGu = MetresToGu(4.0)}};
    const std::optional<BesideRiver> left =
        CutAtRiver(*lines.mRiver, outline, streets, GridPoint{});
    ASSERT_TRUE(left.has_value());
    EXPECT_TRUE(left->mChanged);
    for (const Ring& ring : left->mOutline) {
        for (const GridPoint& point : ring) {
            EXPECT_LE(point.mEast, At(150.0, 0.0).mEast + 2);
        }
    }
    EXPECT_EQ(left->mStreets, streets);
}

// A tongue of the District along the Bank as wide as `widthM`, in metres, west of a river 300 m
// east: whether any of it is left after the cut.
bool TongueStays(double widthM) {
    const RiverAndRailway lines = RiverEast(300.0);
    EXPECT_TRUE(lines.mRiver.has_value());
    if (!lines.mRiver.has_value()) {
        return false;
    }
    const double half = widthM / 2.0;
    const Rings outline = {{At(-200.0, -200.0), At(150.0, -200.0), At(150.0, -half),
                            At(240.0, -half), At(240.0, half), At(150.0, half), At(150.0, 200.0),
                            At(-200.0, 200.0)}};
    const std::vector<Street> streets = {
        {.mCentreLine = {At(-200.0, 100.0), At(100.0, 100.0)}, .mHalfWidthGu = MetresToGu(4.0)}};
    const std::optional<BesideRiver> left =
        CutAtRiver(*lines.mRiver, outline, streets, GridPoint{});
    EXPECT_TRUE(left.has_value());
    if (!left.has_value()) {
        return false;
    }
    return std::ranges::any_of(left->mOutline, [](const Ring& ring) {
        return std::ranges::any_of(
            ring, [](const GridPoint& point) { return point.mEast > At(200.0, 0.0).mEast; });
    });
}

// The edge of kBankSliverM: a tongue narrower than twice it goes, a wider one stays.
TEST(CutAtRiver, KeepsATongueAlongTheBankOnlyWhenItIsTwiceKBankSliverMWide) {
    EXPECT_FALSE(TongueStays((2.0 * CityGrammar::Detail::kBankSliverM) - 1.0));
    EXPECT_TRUE(TongueStays((2.0 * CityGrammar::Detail::kBankSliverM) + 1.0));
}

// The piece of a street from `lengthM` metres before the land it keeps out of, running east into
// the river 300 m east: whether a piece is left after the cut.
bool StreetPieceStays(double lengthM) {
    const RiverAndRailway lines = RiverEast(300.0);
    EXPECT_TRUE(lines.mRiver.has_value());
    if (!lines.mRiver.has_value()) {
        return false;
    }
    const std::int64_t halfGu = MetresToGu(3.0);
    // Where a street along the east axis first meets the land it keeps out of.
    const Ring behind = CityGrammar::Detail::LandBehind(*lines.mRiver);
    const std::optional<Rings> given =
        Boolean(BooleanOperation::Union, lines.mRiver->mLand, std::span<const Ring>(&behind, 1));
    EXPECT_TRUE(given.has_value());
    const std::optional<Rings> keepOut = CityGrammar::Detail::OffsetRings(
        given.value_or(Rings{}), halfGu + MetresToGu(CityGrammar::Detail::kStreetClearOfBankM),
        CityGrammar::Detail::OffsetJoin::Mitre);
    EXPECT_TRUE(keepOut.has_value());
    const std::vector<Path> probe =
        PathPieces({At(0.0, 0.0), At(1000.0, 0.0)}, keepOut.value_or(Rings{}), false);
    EXPECT_FALSE(probe.empty());
    if (probe.empty()) {
        return false;
    }
    const GridPoint edge = probe.front().back();
    const std::vector<Street> streets = {
        {.mCentreLine = {{.mEast = edge.mEast - MetresToGu(lengthM), .mNorth = 0},
                         {.mEast = edge.mEast + MetresToGu(100.0), .mNorth = 0}},
         .mHalfWidthGu = halfGu}};
    const std::optional<BesideRiver> left =
        CutAtRiver(*lines.mRiver, {Square(100.0)}, streets, GridPoint{});
    EXPECT_TRUE(left.has_value());
    return left.has_value() && !left->mStreets.empty();
}

// The edge of kLeastStreetPieceM: a piece a little shorter goes, a little longer stays.
TEST(CutAtRiver, LeavesOutStreetPiecesShorterThanKLeastStreetPieceM) {
    EXPECT_FALSE(StreetPieceStays(CityGrammar::Detail::kLeastStreetPieceM - 0.1));
    EXPECT_TRUE(StreetPieceStays(CityGrammar::Detail::kLeastStreetPieceM + 0.1));
}

} // namespace
