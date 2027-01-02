#include "Growth/PhaseStreets.hpp"

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

// The last corrections to the streets of a later Phase, each on streets made by hand (#306).

using CityGrammar::Detail::CutCrossingRunOuts;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::kRoundingGu;
using CityGrammar::Detail::MergeNearPoints;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::TurnOntoOlderStreets;

namespace {

// The point `eastM`, `northM` in metres, moved `eastGu` grid units east.
GridPoint AtM(double eastM, double northM, std::int64_t eastGu = 0) {
    return {MetresToGu(eastM) + eastGu, MetresToGu(northM)};
}

Street Of(Path line) {
    return {.mCentreLine = std::move(line), .mHalfWidthGu = MetresToGu(5.0)};
}

// Measured from random-41 of the list of 200 (#365): an older street ends at a point of the
// border street, and a new street 20 m wide goes on from its end a little off its line. The
// border street meets the new street at a sharp angle there, and the mitre of their corner reaches
// past the older street onto an older building on the other side of the border street.
struct GoesOnAtAnAngle {
    std::array<Street, 1> mOlder;
    std::vector<Street> mRound;
    Street mGoesOn;
    std::vector<Footprint> mBuildings;
};

GoesOnAtAnAngle RandomFortyOne() {
    return {
        .mOlder = {Street{.mCentreLine = {AtM(-93.462, -118.217), AtM(-4.756, -7.045), AtM(0, 0)},
                          .mHalfWidthGu = MetresToGu(7.5)}},
        .mRound = {Street{.mCentreLine = {AtM(49.511, -27.947), AtM(0, 0), AtM(-84.08, 67.075)},
                          .mHalfWidthGu = MetresToGu(8.0)}},
        .mGoesOn = {.mCentreLine = {AtM(0, 0), AtM(33.461, 127.138), AtM(52.296, 198.707)},
                    .mHalfWidthGu = MetresToGu(10.0)},
        .mBuildings = {
            Footprint{.mOutline = {AtM(-0.582, -33.882), AtM(12.245, -17.805), AtM(1.794, -10.747),
                                   AtM(1.293, -11.489), AtM(-10.353, -26.085)}}}};
}

} // namespace

TEST(PhaseStreets, TwoPointsThatRoundingLeftBesideEachOtherBecomeTheFirstInEveryStreet) {
    std::vector<Street> round = {Of({AtM(0, 0), AtM(50, 0), AtM(50, 0, kRoundingGu), AtM(100, 0)})};
    std::vector<Street> fill = {Of({AtM(50, 0, kRoundingGu), AtM(50, 80)})};
    MergeNearPoints({}, round, fill);
    ASSERT_EQ(round.size(), 1U);
    ASSERT_EQ(fill.size(), 1U);
    EXPECT_EQ(round[0].mCentreLine, (Path{AtM(0, 0), AtM(50, 0), AtM(100, 0)}));
    EXPECT_EQ(fill[0].mCentreLine, (Path{AtM(50, 0), AtM(50, 80)}));
}

TEST(PhaseStreets, TwoPointsFurtherApartThanRoundingStay) {
    const Path line = {AtM(0, 0), AtM(50, 0), AtM(50, 0, kRoundingGu + 1), AtM(100, 0)};
    std::vector<Street> round = {Of(line)};
    std::vector<Street> fill;
    MergeNearPoints({}, round, fill);
    EXPECT_EQ(round[0].mCentreLine, line);
}

TEST(PhaseStreets, OfTwoPointsBesideEachOtherTheOneAnOlderStreetHoldsStays) {
    const std::array<Street, 1> older = {Of({AtM(50, -80), AtM(50, 0, 1)})};
    std::vector<Street> round = {Of({AtM(0, 0), AtM(50, 0), AtM(50, 0, 1), AtM(100, 0)})};
    std::vector<Street> fill;
    MergeNearPoints(older, round, fill);
    EXPECT_EQ(round[0].mCentreLine, (Path{AtM(0, 0), AtM(50, 0, 1), AtM(100, 0)}));
    // Both held by older streets, both stay.
    const std::array<Street, 2> both = {older[0], Of({AtM(50, -80), AtM(50, 0)})};
    const Path line = {AtM(0, 0), AtM(50, 0), AtM(50, 0, 1), AtM(100, 0)};
    round = {Of(line)};
    MergeNearPoints(both, round, fill);
    EXPECT_EQ(round[0].mCentreLine, line);
}

TEST(PhaseStreets, AStreetNoLongerThanRoundingGoes) {
    std::vector<Street> round = {Of({AtM(0, 0), AtM(100, 0)})};
    std::vector<Street> fill = {Of({AtM(100, 0), AtM(100, 0, 1)}),
                                Of({AtM(100, 0, 1), AtM(100, 50)})};
    MergeNearPoints({}, round, fill);
    ASSERT_EQ(fill.size(), 1U);
    EXPECT_EQ(fill[0].mCentreLine, (Path{AtM(100, 0), AtM(100, 50)}));
}

TEST(PhaseStreets, OfTwoStreetsThatRunOutOfTheLandAcrossEachOtherOnlyTheFirstIsCut) {
    // Land of 100 m by 100 m. Two streets end at its northern edge and run on across each other.
    const std::array<Rings, 1> outline = {
        Rings{{AtM(0, 0), AtM(100, 0), AtM(100, 100), AtM(0, 100)}}};
    const Path second = {AtM(60, 0), AtM(60, 100), AtM(40, 110)};
    std::vector<Street> fill = {Of({AtM(40, 0), AtM(40, 100), AtM(60, 110)}), Of(second)};
    CutCrossingRunOuts({}, {}, fill, outline);
    EXPECT_EQ(fill[0].mCentreLine, (Path{AtM(40, 0), AtM(40, 100)}));
    EXPECT_EQ(fill[1].mCentreLine, second);
    // The same at the start of a line.
    fill = {Of({AtM(60, 110), AtM(40, 100), AtM(40, 0)}), Of(second)};
    CutCrossingRunOuts({}, {}, fill, outline);
    EXPECT_EQ(fill[0].mCentreLine, (Path{AtM(40, 100), AtM(40, 0)}));
}

TEST(PhaseStreets, ARunOutThatMeetsNothingOrThatAnotherStreetHoldsStays) {
    const std::array<Rings, 1> outline = {
        Rings{{AtM(0, 0), AtM(100, 0), AtM(100, 100), AtM(0, 100)}}};
    const Path alone = {AtM(40, 0), AtM(40, 100), AtM(40, 110)};
    std::vector<Street> fill = {Of(alone)};
    CutCrossingRunOuts({}, {}, fill, outline);
    EXPECT_EQ(fill[0].mCentreLine, alone);
    // An older street and one round the land each hold the end of a run-out.
    const std::array<Street, 1> other = {Of({AtM(40, 110), AtM(90, 110)})};
    CutCrossingRunOuts(other, {}, fill, outline);
    EXPECT_EQ(fill[0].mCentreLine, alone);
    CutCrossingRunOuts({}, other, fill, outline);
    EXPECT_EQ(fill[0].mCentreLine, alone);
}

TEST(PhaseStreets,
     AStreetThatGoesOnFromAnOlderOneAtAnAngleTurnsOntoItsLineWhereItsCornerCoversAnOlderBuilding) {
    const GoesOnAtAnAngle made = RandomFortyOne();
    std::vector<Street> fill = {made.mGoesOn};
    ASSERT_TRUE(TurnOntoOlderStreets(made.mOlder, made.mRound, fill, {}));
    EXPECT_EQ(fill[0].mCentreLine, made.mGoesOn.mCentreLine);
    ASSERT_TRUE(TurnOntoOlderStreets(made.mOlder, made.mRound, fill, made.mBuildings));
    const Path& line = fill[0].mCentreLine;
    ASSERT_EQ(line.size(), 4U);
    EXPECT_EQ(line[0], AtM(0, 0));
    EXPECT_EQ(line[2], made.mGoesOn.mCentreLine[1]);
    // It turns two of its half widths from the end, on the line of the older street's last
    // segment.
    const double eastM = CityGrammar::Detail::GuToMetres(line[1].mEast);
    const double northM = CityGrammar::Detail::GuToMetres(line[1].mNorth);
    EXPECT_NEAR(std::hypot(eastM, northM), 20.0, 0.01);
    EXPECT_NEAR((eastM * -7.045) - (northM * -4.756), 0.0, 0.1);
    // Once turned, it is left as it is.
    ASSERT_TRUE(TurnOntoOlderStreets(made.mOlder, made.mRound, fill, made.mBuildings));
    EXPECT_EQ(fill[0].mCentreLine.size(), 4U);
}

TEST(PhaseStreets,
     AStreetThatGoesOnFromAnOlderOneIsNotTurnedWhereTheTurnMeetsAStreetOrStillCovers) {
    const GoesOnAtAnAngle made = RandomFortyOne();
    // A short street between the new street and the line of the older one, which the turn would
    // cross.
    std::vector<Street> round = made.mRound;
    round.push_back(Of({AtM(8, 10), AtM(8, 13)}));
    std::vector<Street> fill = {made.mGoesOn};
    ASSERT_TRUE(TurnOntoOlderStreets(made.mOlder, round, fill, made.mBuildings));
    EXPECT_EQ(fill[0].mCentreLine, made.mGoesOn.mCentreLine);
    // A building on the border street, which the land of the streets at the end still covers once
    // the new street is turned.
    std::vector<Footprint> buildings = made.mBuildings;
    buildings.push_back(
        Footprint{.mOutline = {AtM(18, -13), AtM(22, -13), AtM(22, -9), AtM(18, -9)}});
    ASSERT_TRUE(TurnOntoOlderStreets(made.mOlder, made.mRound, fill, buildings));
    EXPECT_EQ(fill[0].mCentreLine, made.mGoesOn.mCentreLine);
}

TEST(PhaseStreets, AStreetThatGoesOnStraightOrTurnsOffTooFarIsNotTurned) {
    const GoesOnAtAnAngle made = RandomFortyOne();
    // Straight on along the older street's last segment, and at a right angle to it.
    for (const Path& line :
         {Path{AtM(0, 0), AtM(47.56, 70.45)}, Path{AtM(0, 0), AtM(70.45, -47.56)}}) {
        Street goesOn = made.mGoesOn;
        goesOn.mCentreLine = line;
        std::vector<Street> fill = {goesOn};
        ASSERT_TRUE(TurnOntoOlderStreets(made.mOlder, made.mRound, fill, made.mBuildings));
        EXPECT_EQ(fill[0].mCentreLine, line);
    }
}
