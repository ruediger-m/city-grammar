#include "Growth/CentreForms.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/LanesPhase.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

using CityGrammar::Detail::CentreForm;
using CityGrammar::Detail::CentreSketch;
using CityGrammar::Detail::DistanceM;
using CityGrammar::Detail::FindCentreForm;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::kBranchOffM;
using CityGrammar::Detail::kCrossingDrawings;
using CityGrammar::Detail::kCrossingStreets;
using CityGrammar::Detail::kFieldRoadM;
using CityGrammar::Detail::kLanesCrossingReachM;
using CityGrammar::Detail::kLanesCrossingStreets;
using CityGrammar::Detail::kMarketStreets;
using CityGrammar::Detail::kRoadLengthM;
using CityGrammar::Detail::kStreetStepM;
using CityGrammar::Detail::MeetOnlyAtSharedPoints;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::SketchCentre;
using CityGrammar::Detail::SketchedStreet;
using CityGrammar::Detail::StreetFrontM;

namespace {

GridPoint AtM(double eastM, double northM) {
    return {.mEast = MetresToGu(eastM), .mNorth = MetresToGu(northM)};
}

SketchedStreet StreetThrough(Path centreLine) {
    return {.mCentreLine = std::move(centreLine), .mBuiltPoints = 2};
}

double LengthM(const Path& line, std::size_t from, std::size_t to) {
    double lengthM = 0.0;
    for (std::size_t i = from + 1; i < to; ++i) {
        lengthM += DistanceM(line[i - 1], line[i]);
    }
    return lengthM;
}

} // namespace

TEST(CentreForms, AreFoundByTheirWords) {
    EXPECT_EQ(FindCentreForm("green"), CentreForm::Green);
    EXPECT_EQ(FindCentreForm("road"), CentreForm::Road);
    EXPECT_EQ(FindCentreForm("crossing"), CentreForm::Crossing);
    EXPECT_EQ(FindCentreForm("market"), CentreForm::Market);
    EXPECT_FALSE(FindCentreForm("ring").has_value());
}

TEST(CentreForms, LetStreetsMeetOnlyWhereBothHoldThePoint) {
    // A crossing where both hold the point.
    EXPECT_TRUE(MeetOnlyAtSharedPoints(
        std::vector<SketchedStreet>{StreetThrough({AtM(-10, 0), AtM(0, 0), AtM(10, 0)}),
                                    StreetThrough({AtM(0, -10), AtM(0, 0), AtM(0, 10)})}));
    // A crossing where neither does.
    EXPECT_FALSE(MeetOnlyAtSharedPoints(std::vector<SketchedStreet>{
        StreetThrough({AtM(-10, 0), AtM(10, 0)}), StreetThrough({AtM(0, -10), AtM(0, 10)})}));
    // A street that ends at the side of another one, which doesn't hold the point.
    EXPECT_FALSE(MeetOnlyAtSharedPoints(std::vector<SketchedStreet>{
        StreetThrough({AtM(-10, 0), AtM(10, 0)}), StreetThrough({AtM(0, 0), AtM(0, 10)})}));
    // One that does.
    EXPECT_TRUE(MeetOnlyAtSharedPoints(
        std::vector<SketchedStreet>{StreetThrough({AtM(-10, 0), AtM(0, 0), AtM(10, 0)}),
                                    StreetThrough({AtM(0, 0), AtM(0, 10)})}));
    // A street that crosses itself.
    EXPECT_FALSE(MeetOnlyAtSharedPoints(std::vector<SketchedStreet>{
        StreetThrough({AtM(0, 0), AtM(10, 0), AtM(10, 10), AtM(5, 10), AtM(5, -5)})}));
}

TEST(CentreForms, CountTheFrontOnBothSidesOfABuiltStreetButOnOneAlongTheGreen) {
    CentreSketch sketch;
    sketch.mStreets.push_back(
        {.mCentreLine = {AtM(0, 0), AtM(30, 0), AtM(30, 40), AtM(30, 500)}, .mBuiltPoints = 3});
    sketch.mStreets.push_back({.mCentreLine = {AtM(0, 0), AtM(-20, 0), AtM(-500, 0)},
                               .mBuiltPoints = 2,
                               .mFrontSides = 1});
    EXPECT_DOUBLE_EQ(StreetFrontM(sketch), (2.0 * 70.0) + 20.0);
    // Along the green for its first 50 m, then on as a road built 25 m more.
    sketch.mStreets.push_back(
        {.mCentreLine = {AtM(0, 0), AtM(0, -30), AtM(0, -50), AtM(0, -75), AtM(0, -500)},
         .mBuiltPoints = 4,
         .mGreenPoints = 3});
    EXPECT_DOUBLE_EQ(StreetFrontM(sketch), (2.0 * 70.0) + 20.0 + 50.0 + (2.0 * 25.0));
}

// Whether a street of `sketch` other than its street `self` holds `point`.
bool HeldByAnother(const CentreSketch& sketch, std::size_t self, const GridPoint& point) {
    for (std::size_t i = 0; i < sketch.mStreets.size(); ++i) {
        if (i != self && std::ranges::find(sketch.mStreets[i].mCentreLine, point) !=
                             sketch.mStreets[i].mCentreLine.end()) {
            return true;
        }
    }
    return false;
}

TEST(CentreForms, BuildTheRoadsThatLeaveTheGreenAndCountTheirFrontOnBothSides) {
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        SCOPED_TRACE(seed);
        const CentreSketch bare = SketchCentre(CentreForm::Green, {.mSeed = seed, .mFactor = 1.0});
        const CentreSketch built =
            SketchCentre(CentreForm::Green, {.mSeed = seed, .mFactor = 1.0, .mRoadBuiltM = 60.0});
        ASSERT_EQ(built.mStreets.size(), 2U);
        for (std::size_t i = 0; i < 2; ++i) {
            const SketchedStreet& street = built.mStreets[i];
            // Along the green, the same points as without the roads; beyond it, 60 m more built.
            EXPECT_EQ(street.mGreenPoints, bare.mStreets[i].mGreenPoints);
            EXPECT_EQ(bare.mStreets[i].mBuiltPoints, street.mGreenPoints);
            EXPECT_NEAR(LengthM(street.mCentreLine, street.mGreenPoints - 1, street.mBuiltPoints),
                        60.0, 0.05);
        }
        // Two roads with Main Buildings on both sides.
        EXPECT_NEAR(StreetFrontM(built) - StreetFrontM(bare), 4.0 * 60.0, 0.1);
        EXPECT_TRUE(MeetOnlyAtSharedPoints(built.mStreets));
    }
}

TEST(CentreForms, LeadSideRoadsFromTheMiddleOfEachSideOfTheGreen) {
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        SCOPED_TRACE(seed);
        const CentreSketch sketch = SketchCentre(
            CentreForm::Green,
            {.mSeed = seed, .mFactor = 1.4, .mRoadBuiltM = 40.0, .mSideRoadBuiltM = 50.0});
        ASSERT_EQ(sketch.mStreets.size(), 4U);
        ASSERT_TRUE(sketch.mGreen.has_value());
        for (std::size_t side = 2; side < 4; ++side) {
            const SketchedStreet& road = sketch.mStreets[side];
            // From a point of the street along the green, about across from the Centre.
            EXPECT_TRUE(HeldByAnother(sketch, side, road.mCentreLine.front()));
            EXPECT_LT(DistanceM(road.mCentreLine.front(), sketch.mCentre), 60.0);
            EXPECT_NEAR(LengthM(road.mCentreLine, 0, road.mBuiltPoints), 50.0, 0.05);
            EXPECT_EQ(road.mFrontSides, 2U);
        }
        // On either side of the green.
        EXPECT_GT(
            DistanceM(sketch.mStreets[2].mCentreLine.back(), sketch.mStreets[3].mCentreLine.back()),
            2.0 * kFieldRoadM);
        EXPECT_TRUE(MeetOnlyAtSharedPoints(sketch.mStreets));
    }
}

TEST(CentreForms, LeadSideRoadsFromTheMiddleOfEachHalfOfTheRoadToEitherSide) {
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        SCOPED_TRACE(seed);
        const CentreSketch bare = SketchCentre(CentreForm::Road, {.mSeed = seed, .mFactor = 2.0});
        const CentreSketch sketch = SketchCentre(
            CentreForm::Road, {.mSeed = seed, .mFactor = 2.0, .mSideRoadBuiltM = 70.0});
        ASSERT_EQ(sketch.mStreets.size(), 4U);
        const double halfM = kRoadLengthM * 2.0 / 2.0;
        for (std::size_t side = 2; side < 4; ++side) {
            const SketchedStreet& road = sketch.mStreets[side];
            EXPECT_TRUE(HeldByAnother(sketch, side, road.mCentreLine.front()));
            // Half way along its half of the road, so away from the church at the Centre.
            EXPECT_NEAR(DistanceM(road.mCentreLine.front(), sketch.mCentre), halfM / 2.0,
                        kStreetStepM);
            EXPECT_NEAR(LengthM(road.mCentreLine, 0, road.mBuiltPoints), 70.0, 0.05);
        }
        EXPECT_GT(
            DistanceM(sketch.mStreets[2].mCentreLine.back(), sketch.mStreets[3].mCentreLine.back()),
            2.0 * kFieldRoadM);
        EXPECT_NEAR(StreetFrontM(sketch) - StreetFrontM(bare), 4.0 * 70.0, 0.1);
        EXPECT_TRUE(MeetOnlyAtSharedPoints(sketch.mStreets));
    }
}

TEST(CentreForms, LetTwoMainStreetsOfACrossingMeetAtTheCentreAndTheOthersBranchOffFurtherOut) {
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        const CentreSketch sketch =
            SketchCentre(CentreForm::Crossing, {.mSeed = seed, .mFactor = 1.0});
        ASSERT_EQ(sketch.mStreets.size(), kCrossingStreets);
        EXPECT_EQ(sketch.mStreets[0].mCentreLine.front(), sketch.mCentre);
        EXPECT_EQ(sketch.mStreets[1].mCentreLine.front(), sketch.mCentre);
        const GridPoint& branch = sketch.mStreets[2].mCentreLine.front();
        const bool heldByFirstTwo = std::ranges::find(sketch.mStreets[0].mCentreLine, branch) !=
                                        sketch.mStreets[0].mCentreLine.end() ||
                                    std::ranges::find(sketch.mStreets[1].mCentreLine, branch) !=
                                        sketch.mStreets[1].mCentreLine.end();
        EXPECT_TRUE(heldByFirstTwo) << seed;
        EXPECT_NEAR(DistanceM(sketch.mCentre, branch), kBranchOffM, 3.0) << seed;
        EXPECT_FALSE(sketch.mChurchDirections.empty());
    }
}

TEST(CentreForms, BuildTheRoadAsLongAsItsSizeAndRunEachMainStreetOnIntoTheFields) {
    const CentreSketch sketch = SketchCentre(CentreForm::Road, {.mSeed = 4, .mFactor = 1.2});
    ASSERT_EQ(sketch.mStreets.size(), 2U);
    for (const SketchedStreet& street : sketch.mStreets) {
        EXPECT_EQ(street.mCentreLine.front(), sketch.mCentre);
        EXPECT_NEAR(LengthM(street.mCentreLine, 0, street.mBuiltPoints), kRoadLengthM * 1.2 / 2.0,
                    0.05);
        EXPECT_NEAR(LengthM(street.mCentreLine, street.mBuiltPoints - 1, street.mCentreLine.size()),
                    kFieldRoadM, 0.05);
    }
    EXPECT_NEAR(StreetFrontM(sketch), 2.0 * kRoadLengthM * 1.2, 0.1);
}

TEST(CentreForms, LetFiveMainStreetsOfALargeCrossingMeetOnlyWhereBothHoldThePoint) {
    std::size_t met = 0;
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        const CentreSketch sketch =
            SketchCentre(CentreForm::Crossing, {.mSeed = seed,
                                                .mFactor = 1.0,
                                                .mCrossingStreets = kLanesCrossingStreets,
                                                .mCrossingReachM = kLanesCrossingReachM});
        ASSERT_EQ(sketch.mStreets.size(), kLanesCrossingStreets);
        EXPECT_EQ(sketch.mStreets[0].mCentreLine.front(), sketch.mCentre);
        EXPECT_EQ(sketch.mStreets[1].mCentreLine.front(), sketch.mCentre);
        for (std::size_t street = 2; street < sketch.mStreets.size(); ++street) {
            EXPECT_NEAR(DistanceM(sketch.mCentre, sketch.mStreets[street].mCentreLine.front()),
                        kBranchOffM, 3.0);
        }
        met += MeetOnlyAtSharedPoints(sketch.mStreets) ? 1U : 0U;
    }
    // Growth leaves out a size where they meet otherwise; most don't.
    EXPECT_GT(met, 40U);
}

TEST(CentreForms, DrawFiveMainStreetsAgainThatCrossUntilTheyMeetWell) {
    std::size_t again = 0;
    for (std::uint64_t seed = 0; seed < 300; ++seed) {
        const auto meetWell = [&](std::size_t drawing) {
            return MeetOnlyAtSharedPoints(
                SketchCentre(CentreForm::Crossing, {.mSeed = seed,
                                                    .mFactor = 1.0,
                                                    .mCrossingStreets = kLanesCrossingStreets,
                                                    .mCrossingReachM = kLanesCrossingReachM,
                                                    .mCrossingDrawing = drawing})
                    .mStreets);
        };
        std::size_t drawing = 0;
        while (drawing < kCrossingDrawings && !meetWell(drawing)) {
            ++drawing;
        }
        EXPECT_LT(drawing, kCrossingDrawings) << seed;
        again += drawing > 0 ? 1U : 0U;
    }
    // Some seeds need it, but far from all.
    EXPECT_GT(again, 0U);
    EXPECT_LT(again, 75U);
}

TEST(CentreForms, RunMainStreetsRoundTheMarketSquareAndOutFromTheMiddleOfEachSide) {
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        SCOPED_TRACE(seed);
        const CentreSketch sketch =
            SketchCentre(CentreForm::Market, {.mSeed = seed, .mFactor = 1.0, .mStreetWidthM = 8.0});
        ASSERT_EQ(sketch.mStreets.size(), 4 + kMarketStreets);
        ASSERT_EQ(sketch.mMarketRing.size(), 8U);
        for (std::size_t side = 0; side < 4; ++side) {
            const SketchedStreet& round = sketch.mStreets[side];
            ASSERT_EQ(round.mCentreLine.size(), 3U);
            EXPECT_EQ(round.mFrontSides, 1U);
            // From one corner of the ring to the next, through the middle of the side.
            EXPECT_EQ(round.mCentreLine[0], sketch.mMarketRing[2 * side]);
            EXPECT_EQ(round.mCentreLine[1], sketch.mMarketRing[(2 * side) + 1]);
            EXPECT_EQ(round.mCentreLine[2], sketch.mMarketRing[((2 * side) + 2) % 8]);
            const SketchedStreet& out = sketch.mStreets[4 + side];
            EXPECT_EQ(out.mCentreLine.front(), round.mCentreLine[1]);
            EXPECT_EQ(out.mFrontSides, 2U);
            EXPECT_GT(DistanceM(sketch.mCentre, out.mCentreLine[out.mBuiltPoints - 1]),
                      DistanceM(sketch.mCentre, out.mCentreLine.front()) + 100.0);
        }
        // The ring runs counter-clockwise round the Centre, and holds a square of about
        // 48 + 8 by 29 + 8 m.
        EXPECT_GT(CityGrammar::Detail::TwiceSignedArea(
                      std::span<const CityGrammar::Detail::Ring>(&sketch.mMarketRing, 1)),
                  CityGrammar::Detail::Int128(0));
        EXPECT_EQ(CityGrammar::Detail::Locate(sketch.mMarketRing, sketch.mCentre),
                  CityGrammar::Detail::RingSide::Inside);
        EXPECT_TRUE(MeetOnlyAtSharedPoints(sketch.mStreets));
        EXPECT_FALSE(sketch.mChurchDirections.empty());
    }
}
