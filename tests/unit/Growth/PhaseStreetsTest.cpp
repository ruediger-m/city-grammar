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
    // Measured from random-41 of the list of 200 (#365): an older street ends at a point of the
    // border street, and a new street 20 m wide goes on from its end about 19 degrees off its line.
    // The border street meets the new street at 66 degrees there, and the mitre of their corner
    // reaches past the older street onto an older building on the other side of the border street.
    const std::array<Street, 1> older = {
        Street{.mCentreLine = {AtM(-93.462, -118.217), AtM(-4.756, -7.045), AtM(0, 0)},
               .mHalfWidthGu = MetresToGu(7.5)}};
    const std::array<Street, 1> round = {
        Street{.mCentreLine = {AtM(49.511, -27.947), AtM(0, 0), AtM(-84.08, 67.075)},
               .mHalfWidthGu = MetresToGu(8.0)}};
    const Street goesOn{.mCentreLine = {AtM(0, 0), AtM(33.461, 127.138), AtM(52.296, 198.707)},
                        .mHalfWidthGu = MetresToGu(10.0)};
    const std::array<Footprint, 1> buildings = {
        Footprint{.mOutline = {AtM(-0.582, -33.882), AtM(12.245, -17.805), AtM(1.794, -10.747),
                               AtM(1.293, -11.489), AtM(-10.353, -26.085)}}};
    std::vector<Street> fill = {goesOn};
    ASSERT_TRUE(TurnOntoOlderStreets(older, round, fill, {}));
    EXPECT_EQ(fill[0].mCentreLine, goesOn.mCentreLine);
    ASSERT_TRUE(TurnOntoOlderStreets(older, round, fill, buildings));
    const Path& line = fill[0].mCentreLine;
    ASSERT_EQ(line.size(), 4U);
    EXPECT_EQ(line[0], AtM(0, 0));
    EXPECT_EQ(line[2], goesOn.mCentreLine[1]);
    // It turns two of its half widths from the end, on the line of the older street's last
    // segment.
    const double eastM = CityGrammar::Detail::GuToMetres(line[1].mEast);
    const double northM = CityGrammar::Detail::GuToMetres(line[1].mNorth);
    EXPECT_NEAR(std::hypot(eastM, northM), 20.0, 0.01);
    EXPECT_NEAR((eastM * -7.045) - (northM * -4.756), 0.0, 0.1);
    // Once turned, it is left as it is.
    ASSERT_TRUE(TurnOntoOlderStreets(older, round, fill, buildings));
    EXPECT_EQ(fill[0].mCentreLine.size(), 4U);
}
