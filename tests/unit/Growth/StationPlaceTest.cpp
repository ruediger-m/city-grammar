#include "Growth/StationPlace.hpp"

#include "Basics/Hash.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/Directions.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Plan/DrawLayout.hpp"
#include "unit/Growth/LinesVillages.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <ios>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

// Where the station stands: its place at the edge of the railway's land, its building, its square
// and the first points of the street to it.

using CityGrammar::CompassSide;
using CityGrammar::RailwaySettings;
using CityGrammar::Rank;
using CityGrammar::Result;
using CityGrammar::RiverSettings;
using CityGrammar::Detail::Boolean;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::Direction;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::Hash;
using CityGrammar::Detail::kRoundingGu;
using CityGrammar::Detail::LandTouches;
using CityGrammar::Detail::LayRiverAndRailway;
using CityGrammar::Detail::Line;
using CityGrammar::Detail::LineKind;
using CityGrammar::Detail::LinesInput;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::OffsetJoin;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PathCap;
using CityGrammar::Detail::PlaceStation;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::RailwayValues;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RiverAndRailway;
using CityGrammar::Detail::StationInput;
using CityGrammar::Detail::StationPlace;
using CityGrammar::Detail::StationSquare;
using CityGrammar::Detail::StreamId;
using CityGrammar::Detail::ToGrid;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using CityGrammar::Detail::WidenPaths;
using LinesVillages::FirstPhase;
using LinesVillages::SquareAround;

namespace {

// The width of a Main Street with its pavements that the tests give, in metres.
constexpr double kStreetWidthM = 24.0;

// How much the land of the street, which only meets the square along its front and one side, may
// overlap the square, in square metres: slivers where the points of both were rounded to the grid
// on their own, about a grid unit wide along the edges they share. Over 200 seeds the most is
// about 0.09 m².
constexpr double kRoundingSquareM = 0.25;

// The Borough's Centre that the lines and the station keep out of: a square of this half side.
constexpr double kBoroughCentreHalfSideM = 200.0;

// How many seeds the test over many seeds tries.
constexpr std::uint64_t kSeeds = 200;

GridPoint At(double eastM, double northM) {
    return ToGrid({.mEastM = eastM, .mNorthM = northM});
}

double AreaSquareM(std::span<const Ring> area) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(area));
}

Rings Widened(const Path& path, double halfWidthM) {
    const std::optional<Rings> land = WidenPaths(
        std::span<const Path>(&path, 1), MetresToGu(halfWidthM), OffsetJoin::Mitre, PathCap::Butt);
    EXPECT_TRUE(land.has_value());
    return land.value_or(Rings{});
}

// A railway outside a Borough whose centre line and line of the land are `points`, with the Centre
// on its left.
Line HandRailway(const std::vector<GridPoint>& points) {
    Line line{.mKind = LineKind::Railway,
              .mCentreLine = points,
              .mLandLine = points,
              .mValues = RailwayValues(false)};
    line.mWidthM = 2.0 * line.mValues.mHalfLandM;
    line.mLand = Widened(line.mLandLine, line.mValues.mHalfLandM);
    return line;
}

// A straight railway from east to west, 200 m north of the Centre at the origin, so that the edge
// of its land lies 184 m north of it.
RiverAndRailway StraightRailway() {
    return {.mRailway = HandRailway({At(5000.0, 200.0), At(-5000.0, 200.0)})};
}

// The area of `a` that lies in `b`, in square metres.
double OverlapSquareM(std::span<const Ring> a, std::span<const Ring> b) {
    const std::optional<Rings> overlap = Boolean(BooleanOperation::Intersection, a, b);
    EXPECT_TRUE(overlap.has_value());
    return overlap.has_value() ? AreaSquareM(*overlap) : 0.0;
}

// How far `point` lies from the middle of the place in the direction away from the railway, in
// metres.
double AwayM(const StationPlace& place, const GridPoint& point) {
    return (GuToMetres(point.mEast - place.mMiddle.mEast) * place.mAway.mEast) +
           (GuToMetres(point.mNorth - place.mMiddle.mNorth) * place.mAway.mNorth);
}

// Whether `point` lies on an edge of `land`, to rounding: less than kRoundingGu from it.
bool OnEdgeOf(const GridPoint& point, std::span<const Ring> land) {
    for (const Ring& ring : land) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            if (CityGrammar::Detail::PointNearerSegment(point, ring[i], ring[(i + 1) % ring.size()],
                                                        kRoundingGu)) {
                return true;
            }
        }
    }
    return false;
}

// Checks that the square of `place` ends at the railway's land along its whole back edge: every
// point of it but the two corners of the front, and the middle of every edge but the front and
// the two sides, lies on an edge of the railway's land.
void CheckBackEdge(const StationPlace& place, const Line& railway, double depthM) {
    ASSERT_EQ(place.mSquare.size(), 1U);
    const Ring& ring = place.mSquare.front();
    std::vector<bool> front(ring.size());
    std::size_t corners = 0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        front[i] = AwayM(place, ring[i]) > depthM - 0.01;
        corners += front[i] ? 1U : 0U;
    }
    ASSERT_EQ(corners, 2U);
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const GridPoint& from = ring[i];
        const GridPoint& to = ring[(i + 1) % ring.size()];
        if (!front[i]) {
            EXPECT_TRUE(OnEdgeOf(from, railway.mLand))
                << "point " << i << " of the square lies off the railway's land";
        }
        if (!front[i] && !front[(i + 1) % ring.size()]) {
            const GridPoint middle{.mEast = (from.mEast + to.mEast) / 2,
                                   .mNorth = (from.mNorth + to.mNorth) / 2};
            EXPECT_TRUE(OnEdgeOf(middle, railway.mLand))
                << "edge " << i << " of the square leaves the railway's land";
        }
    }
}

// The land of a street of `widthM` along the points of the street of `place`.
Rings StreetLand(const StationPlace& place, double widthM) {
    return Widened(Path(place.mStreet.begin(), place.mStreet.end()), widthM / 2.0);
}

// Checks everything the station at `place` promises, for `lines` and `input`:
// - the square and the building overlap neither the railway's land, nor the river's, nor the land
//   to keep out of;
// - the square ends at the railway's land along its whole back edge;
// - the building lies in the square, with right angles, and its front faces away from the railway;
// - the land of a street of 24 m along its points overlaps neither the square nor the railway's
//   land.
void CheckStation(const StationPlace& place, const RiverAndRailway& lines,
                  const StationInput& input) {
    const Line& railway = *lines.mRailway;
    const bool large = input.mSquare == StationSquare::Large;
    const double depthM = large ? CityGrammar::Detail::kLargeStationSquareDepthM
                                : CityGrammar::Detail::kSmallStationSquareDepthM;
    const Rings building{place.mBuilding};
    ASSERT_EQ(place.mBuilding.size(), 4U);
    EXPECT_GT(TwiceSignedArea(place.mBuilding), CityGrammar::Detail::Int128{0});
    for (const Rings* land : {&place.mSquare, &building}) {
        EXPECT_EQ(OverlapSquareM(*land, railway.mLand), 0.0);
        if (!input.mKeepOut.empty()) {
            const std::optional<bool> touch = LandTouches(*land, input.mKeepOut);
            ASSERT_TRUE(touch.has_value());
            EXPECT_FALSE(*touch) << "the station touches the land to keep out of";
        }
        if (lines.mRiver.has_value()) {
            const std::optional<bool> touch = LandTouches(*land, lines.mRiver->mLand);
            ASSERT_TRUE(touch.has_value());
            EXPECT_FALSE(*touch) << "the station touches the river's land";
        }
    }
    const std::optional<bool> buildingOnRailway = LandTouches(building, railway.mLand);
    ASSERT_TRUE(buildingOnRailway.has_value());
    EXPECT_FALSE(*buildingOnRailway);
    ASSERT_NO_FATAL_FAILURE(CheckBackEdge(place, railway, depthM));

    const std::optional<Rings> outside =
        Boolean(BooleanOperation::Difference, building, place.mSquare);
    ASSERT_TRUE(outside.has_value());
    EXPECT_TRUE(outside->empty()) << "the building reaches beyond the square";
    // Right angles, up to the rounding of its corners to the grid.
    for (std::size_t i = 0; i < 4; ++i) {
        const GridPoint& a = place.mBuilding[i];
        const GridPoint& b = place.mBuilding[(i + 1) % 4];
        const GridPoint& c = place.mBuilding[(i + 2) % 4];
        const double dot = (GuToMetres(b.mEast - a.mEast) * GuToMetres(c.mEast - b.mEast)) +
                           (GuToMetres(b.mNorth - a.mNorth) * GuToMetres(c.mNorth - b.mNorth));
        EXPECT_LT(std::abs(dot), 0.05) << "corner " << i;
    }
    // The front is an edge of the building, and lies further from the railway than the back.
    const auto front = std::ranges::find(place.mBuilding, place.mFront[0]);
    ASSERT_NE(front, place.mBuilding.end());
    const std::size_t at = static_cast<std::size_t>(front - place.mBuilding.begin());
    EXPECT_EQ(place.mBuilding[(at + 1) % 4], place.mFront[1]);
    const double frontM = (AwayM(place, place.mFront[0]) + AwayM(place, place.mFront[1])) / 2.0;
    const double backM = (AwayM(place, place.mBuilding[(at + 2) % 4]) +
                          AwayM(place, place.mBuilding[(at + 3) % 4])) /
                         2.0;
    EXPECT_NEAR(frontM - backM,
                CityGrammar::Detail::kStationBuildingFrontM -
                    CityGrammar::Detail::kStationBuildingBackM,
                0.01);
    // Away from the railway means away from its land: just behind the middle of the place lies the
    // railway's land, just in front of it the square.
    const PointM middle = CityGrammar::Detail::ToMetres(place.mMiddle);
    EXPECT_NE(
        CityGrammar::Detail::Locate(railway.mLand.front(),
                                    ToGrid(CityGrammar::Detail::Moved(
                                        middle, CityGrammar::Detail::Opposite(place.mAway), 1.0))),
        CityGrammar::Detail::RingSide::Outside);
    EXPECT_EQ(CityGrammar::Detail::Locate(place.mSquare.front(), ToGrid(CityGrammar::Detail::Moved(
                                                                     middle, place.mAway, 1.0))),
              CityGrammar::Detail::RingSide::Inside);

    const Rings street = StreetLand(place, kStreetWidthM);
    EXPECT_LT(OverlapSquareM(street, place.mSquare), kRoundingSquareM);
    EXPECT_EQ(OverlapSquareM(street, railway.mLand), 0.0);
}

// The station of `lines` and `input`, checked, or nothing when no place is left.
std::optional<StationPlace> PlaceAndCheck(const RiverAndRailway& lines, const StationInput& input) {
    const Result<std::optional<StationPlace>> place = PlaceStation(lines, input);
    EXPECT_TRUE(place.has_value());
    if (!place.has_value() || !place->has_value()) {
        return std::nullopt;
    }
    CheckStation(**place, lines, input);
    return *place;
}

// The station of `lines` and `input`, which has to find a place. A test that goes on to read it
// calls this inside ASSERT_NO_FATAL_FAILURE.
StationPlace Placed(const RiverAndRailway& lines, const StationInput& input) {
    const Result<std::optional<StationPlace>> place = PlaceStation(lines, input);
    EXPECT_TRUE(place.has_value() && place->has_value());
    if (!place.has_value() || !place->has_value()) {
        return StationPlace{};
    }
    CheckStation(**place, lines, input);
    return **place;
}

// The input of the tests with a straight railway: the Centre at the origin, a street of 24 m.
StationInput StraightInput(std::uint64_t seed = 1) {
    return {.mSeed = seed, .mMainStreetWidthM = kStreetWidthM};
}

// A rectangle from `west` to `east` and from `south` to `north`, in metres, counter-clockwise.
Ring Rectangle(double westM, double southM, double eastM, double northM) {
    return {At(westM, southM), At(eastM, southM), At(eastM, northM), At(westM, northM)};
}

} // namespace

// ---- Each rule by itself, beside a straight railway

TEST(StationPlace, StandsWhereTheEdgeOfTheRailwaysLandComesNearestTheCentre) {
    const RiverAndRailway lines = StraightRailway();
    for (const StationSquare square : {StationSquare::Small, StationSquare::Large}) {
        StationInput input = StraightInput();
        input.mSquare = square;
        StationPlace place;
        ASSERT_NO_FATAL_FAILURE(place = Placed(lines, input));
        const bool large = square == StationSquare::Large;
        const double halfM = large ? 45.0 : 27.0;
        const double frontM = 184.0 - (large ? 58.0 : 52.0);
        EXPECT_EQ(place.mMiddle, At(0.0, 184.0));
        EXPECT_EQ(place.mAlong.mEast, -1.0);
        EXPECT_EQ(place.mAway.mNorth, -1.0);
        Rings expected{Rectangle(-halfM, frontM, halfM, 184.0)};
        CityGrammar::Detail::MakeCanonical(expected);
        EXPECT_EQ(place.mSquare, expected);
        // The building lies 1.5 to 15.5 m from the edge, its front to the south, towards the
        // Centre, and the building on the left of it.
        EXPECT_EQ(place.mBuilding,
                  (Ring{At(22.5, 182.5), At(-22.5, 182.5), At(-22.5, 168.5), At(22.5, 168.5)}));
        EXPECT_EQ(place.mFront, (std::array{At(-22.5, 168.5), At(22.5, 168.5)}));
        const double cornerM = place.mStreetTurnsAlong ? -(halfM + 12.0) : halfM + 12.0;
        EXPECT_EQ(place.mStreet, (std::array{At(0.0, frontM - 12.0), At(cornerM, frontM - 12.0),
                                             At(cornerM, 172.0)}));
    }
}

TEST(StationPlace, WithoutAPassageChanceDecidesWhereTheStreetTurns) {
    const RiverAndRailway lines = StraightRailway();
    std::array<std::size_t, 2> turns{};
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        StationPlace place;
        ASSERT_NO_FATAL_FAILURE(place = Placed(lines, StraightInput(seed)));
        const double roll = CityGrammar::Detail::RollOfLine(
            seed, LineKind::Railway, CityGrammar::Detail::LineRoll::StationTurn);
        EXPECT_EQ(place.mStreetTurnsAlong, roll < 0.5) << seed;
        ++turns[place.mStreetTurnsAlong ? 1 : 0];
    }
    EXPECT_GT(turns[0], 0U);
    EXPECT_GT(turns[1], 0U);
}

TEST(StationPlace, APassageNearbyCountsFurtherAwayAndTheStreetTurnsAwayFromIt) {
    const RiverAndRailway lines = StraightRailway();
    // A Passage on the centre line straight north of the Centre: the places less than 150 m from
    // it count 400 m further away and more, so the first ones beyond, 160 m to the east and to the
    // west, are as good. The one further along the railway, which runs to the west, counts.
    StationInput input = StraightInput();
    input.mPassages = {At(0.0, 200.0)};
    StationPlace place;
    ASSERT_NO_FATAL_FAILURE(place = Placed(lines, input));
    EXPECT_EQ(place.mMiddle, At(-160.0, 184.0));
    EXPECT_TRUE(place.mStreetTurnsAlong);
    EXPECT_EQ(place.mStreet[2], At(-160.0 - 39.0, 172.0));
    // A Passage to the west of the place, nearer than the first but not less than 150 m from it:
    // the street turns east, against the railway.
    input.mPassages = {At(0.0, 200.0), At(-310.0, 200.0)};
    StationPlace east;
    ASSERT_NO_FATAL_FAILURE(east = Placed(lines, input));
    EXPECT_EQ(east.mMiddle, At(-160.0, 184.0));
    EXPECT_FALSE(east.mStreetTurnsAlong);
    EXPECT_EQ(east.mStreet[2], At(-160.0 + 39.0, 172.0));
}

TEST(StationPlace, APlaceNearTheRiversLandCountsFurtherAway) {
    // The river's land from 60 to 160 m east of the Centre: the places less than 110 m from it,
    // from 40 m west on, count 900 m further away.
    RiverAndRailway lines = StraightRailway();
    Line river{.mKind = LineKind::River, .mCentreLine = {At(110.0, -3000.0), At(110.0, 3000.0)}};
    river.mLandLine = river.mCentreLine;
    river.mLand = Widened(river.mLandLine, 50.0);
    lines.mRiver = river;
    EXPECT_EQ(Placed(lines, StraightInput()).mMiddle, At(-60.0, 184.0));
    // Without the river it would stand straight north of the Centre.
    lines.mRiver.reset();
    EXPECT_EQ(Placed(lines, StraightInput()).mMiddle, At(0.0, 184.0));
}

TEST(StationPlace, APlaceWhoseSquareWouldTouchTheLandToKeepOutOfDoesntCount) {
    const RiverAndRailway lines = StraightRailway();
    // Land between the edge of the railway's land and the front of the square, which every square
    // within 77 m of the middle would touch, and the street along its front none.
    StationInput input = StraightInput();
    input.mKeepOut = {Rectangle(-50.0, 150.0, 50.0, 160.0)};
    // A Passage far in the east, so that the street turns west, away from the land.
    input.mPassages = {At(3000.0, 200.0)};
    StationPlace place;
    ASSERT_NO_FATAL_FAILURE(place = Placed(lines, input));
    EXPECT_EQ(place.mMiddle, At(-80.0, 184.0));
    EXPECT_TRUE(place.mStreetTurnsAlong);
    // A square that only meets the land counts as touching it.
    input.mKeepOut = {Rectangle(-53.0, 150.0, -27.0, 160.0)};
    input.mPassages.clear();
    EXPECT_NE(Placed(lines, input).mMiddle, At(0.0, 184.0));
}

TEST(StationPlace, APlaceWhoseStreetWouldTouchTheLandToKeepOutOfDoesntCount) {
    const RiverAndRailway lines = StraightRailway();
    // Land beside the square in the middle, where its street turns to the railway: a Passage far
    // in the east turns the street west.
    StationInput input = StraightInput();
    input.mKeepOut = {Rectangle(-45.0, 160.0, -40.0, 170.0)};
    input.mPassages = {At(3000.0, 200.0)};
    // 20 m to the west, the square would touch it; 20 m to the east, neither touches it.
    EXPECT_EQ(Placed(lines, input).mMiddle, At(20.0, 184.0));
}

TEST(StationPlace, NoPlaceIsLeftWhenEverySquareWouldTouchTheLandToKeepOutOf) {
    const RiverAndRailway lines = StraightRailway();
    StationInput input = StraightInput();
    input.mKeepOut = {Rectangle(-1000.0, 150.0, 1000.0, 160.0)};
    const Result<std::optional<StationPlace>> place = PlaceStation(lines, input);
    ASSERT_TRUE(place.has_value());
    EXPECT_FALSE(place->has_value());
    // So does a river whose land lies along the railway's on the Centre's side.
    RiverAndRailway besideRiver = StraightRailway();
    Line river{.mKind = LineKind::River, .mCentreLine = {At(5000.0, 160.0), At(-5000.0, 160.0)}};
    river.mLandLine = river.mCentreLine;
    river.mLand = Widened(river.mLandLine, 10.0);
    besideRiver.mRiver = river;
    const Result<std::optional<StationPlace>> none = PlaceStation(besideRiver, StraightInput());
    ASSERT_TRUE(none.has_value());
    EXPECT_FALSE(none->has_value());
}

TEST(StationPlace, APassageFurtherAwayThan150mChangesNothingButTheSideTheStreetTurnsTo) {
    const RiverAndRailway lines = StraightRailway();
    for (std::uint64_t seed = 0; seed < 4; ++seed) {
        SCOPED_TRACE(seed);
        StationPlace by;
        ASSERT_NO_FATAL_FAILURE(by = Placed(lines, StraightInput(seed)));
        // The Passage lies 200 m from the place on the side the street turns to without it.
        StationInput input = StraightInput(seed);
        input.mPassages = {At(by.mStreetTurnsAlong ? -200.0 : 200.0, 200.0)};
        StationPlace place;
        ASSERT_NO_FATAL_FAILURE(place = Placed(lines, input));
        EXPECT_EQ(place.mMiddle, by.mMiddle);
        EXPECT_EQ(place.mSquare, by.mSquare);
        EXPECT_EQ(place.mBuilding, by.mBuilding);
        EXPECT_EQ(place.mFront, by.mFront);
        EXPECT_EQ(place.mStreet[0], by.mStreet[0]);
        EXPECT_NE(place.mStreetTurnsAlong, by.mStreetTurnsAlong);
        // The street turns round the other corner, as far from the middle.
        for (const std::size_t i : {1U, 2U}) {
            EXPECT_EQ(place.mStreet[i].mEast, -by.mStreet[i].mEast);
            EXPECT_EQ(place.mStreet[i].mNorth, by.mStreet[i].mNorth);
        }
    }
}

TEST(StationPlace, WhereTheRailwayBendsTheSquareFollowsItsLandAndTheBuildingMovesAway) {
    // A railway that bends away from the Centre 5 m in 100 straight north of it: the nearest place
    // lies about 10 m east of the bend, where the land to the west of it comes nearer by about
    // 1.2 m behind the building.
    const RiverAndRailway lines{
        .mRailway = HandRailway({At(1500.0, 141.0), At(0.0, 216.0), At(-1500.0, 141.0)})};
    for (const StationSquare square : {StationSquare::Small, StationSquare::Large}) {
        StationInput input = StraightInput();
        input.mSquare = square;
        StationPlace place;
        ASSERT_NO_FATAL_FAILURE(place = Placed(lines, input));
        const double backM =
            std::min(AwayM(place, place.mBuilding[0]), AwayM(place, place.mBuilding[1]));
        EXPECT_GT(backM, CityGrammar::Detail::kStationBuildingBackM + 1.0);
        // Still 1.5 m from the railway's land where it comes nearest, measured away from the
        // railway: at right angles to the land that slopes by a tenth, a little less.
        const Ring& land = lines.mRailway->mLand.front();
        EXPECT_FALSE(CityGrammar::Detail::RingsNearer(place.mBuilding, land, MetresToGu(1.49)));
        EXPECT_TRUE(CityGrammar::Detail::RingsNearer(place.mBuilding, land, MetresToGu(1.5)));
        // The back edge of the square follows both sides of the bend.
        EXPECT_GT(place.mSquare.front().size(), 4U);
    }
}

TEST(StationPlace, APlaceWhereTheRailwayBendsAwayFromTheSquareDoesntCount) {
    // A railway that turns away from the Centre by 45 degrees, far more sharply than
    // LayRiverAndRailway lets one bend. The edge of its land turns 6.6 m west of the place nearest
    // the Centre. Where the square reaches more than 16 m, half the railway's land, beyond that
    // turn, its back would end in the open, off the land.
    const RiverAndRailway lines{
        .mRailway = HandRailway({At(1500.0, 200.0), At(0.0, 200.0), At(-1500.0, 1700.0)})};
    StationInput input = StraightInput();
    StationPlace small;
    ASSERT_NO_FATAL_FAILURE(small = Placed(lines, input));
    EXPECT_EQ(small.mMiddle, At(20.0, 184.0));
    // The large square reaches 18 m further to each side, so it has to stand another 20 m east.
    input.mSquare = StationSquare::Large;
    StationPlace large;
    ASSERT_NO_FATAL_FAILURE(large = Placed(lines, input));
    EXPECT_EQ(large.mMiddle, At(40.0, 184.0));
}

// ---- Over many seeds

namespace {

// The distances of the railway from the Centre that the test over many seeds tries, in metres.
constexpr std::array<double, 4> kRailwayDistancesM = {150.0, 330.0, 430.0, 1500.0};
constexpr std::array<CompassSide, 4> kSides = {CompassSide::North, CompassSide::East,
                                               CompassSide::South, CompassSide::West};

// One case of the test over many seeds.
struct SeedCase {
    std::uint64_t mSeed = 0;
    bool mRiver = false;
    bool mBorough = false;
    CompassSide mSide = CompassSide::North;
    double mDistanceM = 0.0;
};

// The case of `seed`: each seed takes the next of the 64 ways to combine a river or none, a
// Borough or none, a side and a distance, so that 200 seeds try each at least three times.
SeedCase CaseOf(std::uint64_t seed) {
    return {.mSeed = seed,
            .mRiver = seed % 2 == 1,
            .mBorough = (seed / 2) % 2 == 1,
            .mSide = kSides[(seed / 4) % 4],
            .mDistanceM = kRailwayDistancesM[(seed / 16) % 4]};
}

// The first Phase beside which the lines and the station of a case outside a Borough lie: a
// village of 60.
FirstPhase VillageOf(std::uint64_t seed) {
    std::optional<FirstPhase> phase = LinesVillages::Grow("village", 60, Rank::Village, seed);
    EXPECT_TRUE(phase.has_value());
    return std::move(phase).value_or(FirstPhase{});
}

// Where the rays from `centre` in `directions` first cross `line`, as the middles of Passages.
std::vector<GridPoint> RaysAcross(const GridPoint& centre, std::span<const Direction> directions,
                                  const Path& line) {
    const PointM from = CityGrammar::Detail::ToMetres(centre);
    std::vector<GridPoint> passages;
    for (const Direction& direction : directions) {
        std::optional<double> nearestM;
        for (std::size_t i = 0; i + 1 < line.size(); ++i) {
            const PointM a = CityGrammar::Detail::ToMetres(line[i]);
            const PointM b = CityGrammar::Detail::ToMetres(line[i + 1]);
            const double eastM = b.mEastM - a.mEastM;
            const double northM = b.mNorthM - a.mNorthM;
            const double across = (direction.mEast * northM) - (direction.mNorth * eastM);
            if (across == 0.0) {
                continue;
            }
            const double toEastM = a.mEastM - from.mEastM;
            const double toNorthM = a.mNorthM - from.mNorthM;
            const double alongRayM = ((toEastM * northM) - (toNorthM * eastM)) / across;
            const double share =
                ((toEastM * direction.mNorth) - (toNorthM * direction.mEast)) / across;
            if (alongRayM > 0.0 && share >= 0.0 && share <= 1.0) {
                nearestM = std::min(nearestM.value_or(alongRayM), alongRayM);
            }
        }
        if (nearestM.has_value()) {
            passages.push_back(ToGrid(CityGrammar::Detail::Moved(from, direction, *nearestM)));
        }
    }
    return passages;
}

// The lines and the input of the station of a case.
struct Laid {
    RiverAndRailway mLines = {};
    StationInput mInput = {};
    FirstPhase mPhase = {};
};

std::optional<Laid> LayCase(const SeedCase& seedCase) {
    Laid laid;
    LinesInput lines{
        .mSeed = seedCase.mSeed,
        .mBorough = seedCase.mBorough,
        .mRailway = RailwaySettings{.mSide = seedCase.mSide, .mDistanceM = seedCase.mDistanceM}};
    if (seedCase.mRiver) {
        lines.mRiver = RiverSettings{};
    }
    std::vector<Direction> streets = {{.mEast = 1.0, .mNorth = 0.0},
                                      {.mEast = 0.0, .mNorth = 1.0},
                                      {.mEast = -1.0, .mNorth = 0.0},
                                      {.mEast = 0.0, .mNorth = -1.0}};
    if (seedCase.mBorough) {
        lines.mKeepOut = {SquareAround({}, kBoroughCentreHalfSideM)};
    } else {
        laid.mPhase = VillageOf(seedCase.mSeed);
        lines.mCentre = laid.mPhase.mLayout.mCentre;
        lines.mFirstPhase = laid.mPhase.mOutline;
        lines.mMainStreets = laid.mPhase.mMainStreets;
        lines.mKeepOut = laid.mPhase.mOutline;
        streets = laid.mPhase.mMainStreets;
    }
    const Result<RiverAndRailway> made = LayRiverAndRailway(lines);
    EXPECT_TRUE(made.has_value());
    if (!made.has_value()) {
        return std::nullopt;
    }
    laid.mLines = *made;
    laid.mInput = {.mSeed = seedCase.mSeed,
                   .mCentre = lines.mCentre,
                   .mPassages = RaysAcross(lines.mCentre, streets, made->mRailway->mCentreLine),
                   .mMainStreetWidthM = kStreetWidthM,
                   .mKeepOut = lines.mKeepOut};
    return laid;
}

} // namespace

TEST(StationPlace, TheStationHoldsBesideTheRailwaysOfManySeeds) {
    std::array<std::size_t, 2> placed{};
    std::array<std::size_t, 2> none{};
    std::size_t withPassages = 0;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const SeedCase seedCase = CaseOf(seed);
        SCOPED_TRACE(std::format("seed {}, river {}, borough {}, side {}, {} m", seed,
                                 seedCase.mRiver, seedCase.mBorough,
                                 static_cast<int>(seedCase.mSide), seedCase.mDistanceM));
        std::optional<Laid> laid = LayCase(seedCase);
        ASSERT_TRUE(laid.has_value());
        withPassages += laid->mInput.mPassages.empty() ? 0U : 1U;
        for (const StationSquare square : {StationSquare::Small, StationSquare::Large}) {
            SCOPED_TRACE(square == StationSquare::Large ? "large" : "small");
            laid->mInput.mSquare = square;
            const std::size_t size = square == StationSquare::Large ? 1 : 0;
            const std::optional<StationPlace> place = PlaceAndCheck(laid->mLines, laid->mInput);
            ++(place.has_value() ? placed : none)[size];
        }
    }
    std::printf("With the small square, %zu of %zu cases have no place for the station; with the "
                "large one, %zu. %zu cases have Passages.\n",
                none[0], static_cast<std::size_t>(kSeeds), none[1], withPassages);
    EXPECT_EQ(placed[0] + none[0], kSeeds);
    EXPECT_EQ(placed[1] + none[1], kSeeds);
    // Most cases find a place, so the checks above ran.
    EXPECT_GE(placed[0], kSeeds * 9 / 10);
    EXPECT_GE(placed[1], kSeeds * 9 / 10);
    EXPECT_GT(withPassages, 0U);
}

TEST(StationPlace, TheSameInputGivesTheSameStationOnEverySystem) {
    std::uint64_t hash = 0;
    const auto add = [&](std::span<const GridPoint> points) {
        for (const GridPoint& point : points) {
            hash = Hash(hash, StreamId::Choice, point.mEast, point.mNorth);
        }
    };
    for (const std::uint64_t seed : {3U, 21U, 38U, 54U}) {
        std::optional<Laid> laid = LayCase(CaseOf(seed));
        ASSERT_TRUE(laid.has_value());
        for (const StationSquare square : {StationSquare::Small, StationSquare::Large}) {
            laid->mInput.mSquare = square;
            const Result<std::optional<StationPlace>> place =
                PlaceStation(laid->mLines, laid->mInput);
            ASSERT_TRUE(place.has_value());
            hash = Hash(hash, StreamId::Choice, place->has_value());
            if (!place->has_value()) {
                continue;
            }
            const StationPlace& station = **place;
            add(std::span(&station.mMiddle, 1));
            for (const Ring& ring : station.mSquare) {
                add(ring);
            }
            add(station.mBuilding);
            add(station.mFront);
            add(station.mStreet);
            hash = Hash(hash, StreamId::Choice, station.mStreetTurnsAlong);
        }
    }
    EXPECT_EQ(hash, 0x677f90c63598b779ULL) << std::format("{:#x}", hash);
}

// ---- Pictures

namespace {

constexpr CityGrammar::Rgb8 kWaterColour{.mRed = 110, .mGreen = 160, .mBlue = 215};
constexpr CityGrammar::Rgb8 kBankColour{.mRed = 170, .mGreen = 205, .mBlue = 150};
constexpr CityGrammar::Rgb8 kRailwayColour{.mRed = 150, .mGreen = 140, .mBlue = 135};
constexpr CityGrammar::Rgb8 kLineColour{.mRed = 40, .mGreen = 40, .mBlue = 40};
constexpr CityGrammar::Rgb8 kCentreColour{.mRed = 200, .mGreen = 190, .mBlue = 180};
constexpr CityGrammar::Rgb8 kSquareColour{.mRed = 235, .mGreen = 215, .mBlue = 160};
constexpr CityGrammar::Rgb8 kBuildingColour{.mRed = 180, .mGreen = 70, .mBlue = 60};
constexpr CityGrammar::Rgb8 kStreetColour{.mRed = 90, .mGreen = 90, .mBlue = 90};
constexpr CityGrammar::Rgb8 kPassageColour{.mRed = 220, .mGreen = 40, .mBlue = 40};

// The side of the square that a picture shows, in metres, around the middle between the Centre and
// the station.
constexpr double kPictureSideM = 900.0;

void AddShape(CityGrammar::Plan& plan, CityGrammar::ShapeKind kind, CityGrammar::Rgb8 colour,
              double opacity, std::span<const Ring> rings, double widthM = 0.0) {
    CityGrammar::Shape shape{.mKind = kind,
                             .mColour = colour,
                             .mWidthM = widthM,
                             .mLines = {.mFirst = static_cast<std::uint32_t>(plan.mLines.size())},
                             .mOpacity = opacity};
    for (const Ring& ring : rings) {
        plan.mLines.push_back({.mFirst = static_cast<std::uint32_t>(plan.mPoints.size()),
                               .mCount = static_cast<std::uint32_t>(ring.size())});
        for (const GridPoint& point : ring) {
            plan.mPoints.push_back(
                {.mEast = GuToMetres(point.mEast), .mNorth = GuToMetres(point.mNorth)});
        }
        ++shape.mLines.mCount;
    }
    plan.mShapes.push_back(shape);
}

void WritePng(const CityGrammar::Plan& plan, const std::string& name) {
    const CityGrammar::PlanImage image = CityGrammar::RasterisePlan(plan, 1200);
    const Result<std::vector<std::uint8_t>> png = CityGrammar::EncodePng(image);
    ASSERT_TRUE(png.has_value());
    std::ofstream out(std::string(CITY_GRAMMAR_TEST_OUTPUT "/") + name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(png->data()),
              static_cast<std::streamsize>(png->size()));
    EXPECT_TRUE(out.good());
}

} // namespace

// Pictures of six stations of the test over many seeds, two of them with the large square, and of
// one of the cases without a place: `station-*.png` among the tests' pictures. The street is drawn
// 24 m wide along its three points, and the Passages as red dots.
TEST(StationPlace, DrawsSixStationsAndACaseWithoutAPlace) {
    using CityGrammar::ShapeKind;
    std::size_t drawn = 0;
    for (const auto& [seed, square] :
         {std::pair{5U, StationSquare::Small}, std::pair{18U, StationSquare::Small},
          std::pair{23U, StationSquare::Small}, std::pair{40U, StationSquare::Small},
          std::pair{20U, StationSquare::Large}, std::pair{45U, StationSquare::Large},
          std::pair{25U, StationSquare::Small}}) {
        SCOPED_TRACE(seed);
        std::optional<Laid> laid = LayCase(CaseOf(seed));
        ASSERT_TRUE(laid.has_value());
        laid->mInput.mSquare = square;
        const std::optional<StationPlace> place = PlaceAndCheck(laid->mLines, laid->mInput);
        ASSERT_EQ(place.has_value(), seed != 25U);
        CityGrammar::Plan plan;
        if (CaseOf(seed).mBorough) {
            plan.mPaper = {.mRed = 245, .mGreen = 242, .mBlue = 235};
            const Ring centre = SquareAround({}, kBoroughCentreHalfSideM);
            AddShape(plan, ShapeKind::Area, kCentreColour, 1.0, std::span<const Ring>(&centre, 1));
        } else {
            plan = CityGrammar::Detail::DrawLayout(laid->mPhase.mLayout);
        }
        const RiverAndRailway& lines = laid->mLines;
        AddShape(plan, ShapeKind::Area, kRailwayColour, 0.85, lines.mRailway->mLand);
        AddShape(plan, ShapeKind::Stroke, kLineColour, 1.0,
                 std::span<const Ring>(&lines.mRailway->mCentreLine, 1), 1.5);
        if (lines.mRiver.has_value()) {
            AddShape(plan, ShapeKind::Area, kBankColour, 0.85, lines.mRiver->mLand);
            AddShape(plan, ShapeKind::Area, kWaterColour, 1.0, lines.mRiver->mWater);
        }
        if (place.has_value()) {
            AddShape(plan, ShapeKind::Area, kStreetColour, 0.9, StreetLand(*place, kStreetWidthM));
            AddShape(plan, ShapeKind::Area, kSquareColour, 1.0, place->mSquare);
            AddShape(plan, ShapeKind::Area, kBuildingColour, 1.0,
                     std::span<const Ring>(&place->mBuilding, 1));
        }
        for (const GridPoint& passage : laid->mInput.mPassages) {
            const Ring dot = SquareAround(passage, 6.0);
            AddShape(plan, ShapeKind::Area, kPassageColour, 1.0, std::span<const Ring>(&dot, 1));
        }
        // Without a place, the picture shows the railway where it comes nearest the Centre.
        const GridPoint& centre = laid->mInput.mCentre;
        const GridPoint middle = place.has_value()
                                     ? place->mMiddle
                                     : ToGrid(CityGrammar::Detail::Moved(
                                           CityGrammar::Detail::ToMetres(centre),
                                           lines.mRailway->mSide, lines.mRailway->mDistanceM));
        plan.mArea = {.mEast = (GuToMetres(centre.mEast + middle.mEast) - kPictureSideM) / 2.0,
                      .mNorth = (GuToMetres(centre.mNorth + middle.mNorth) - kPictureSideM) / 2.0,
                      .mWidthM = kPictureSideM,
                      .mHeightM = kPictureSideM};
        WritePng(plan, std::format("station-{}-{}.png", seed,
                                   !place.has_value()               ? "none"
                                   : square == StationSquare::Large ? "large"
                                                                    : "small"));
        ++drawn;
    }
    EXPECT_EQ(drawn, 7U);
}
