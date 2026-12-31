#include "Growth/GrownLanes.hpp"

#include "Geometry/Grid.hpp"
#include "Growth/Directions.hpp"
#include "Growth/StreetNet.hpp"
#include "Layout/Layout.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GrowLanes;
using CityGrammar::Detail::kDeepestLane;
using CityGrammar::Detail::kLaneWidthChange;
using CityGrammar::Detail::LaneArea;
using CityGrammar::Detail::LaneSettings;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::StreetNet;
using CityGrammar::Detail::Way;

namespace {

// How far the Main Streets reach from the Centre, and how far the lanes may grow, in metres.
constexpr double kReachM = 260.0;
constexpr double kAreaM = 220.0;
constexpr std::uint64_t kSeeds = 6;

GridPoint AtM(double eastM, double northM) {
    return {.mEast = MetresToGu(eastM), .mNorth = MetresToGu(northM)};
}

// Four Main Streets, 15 m wide, from the Centre at the origin to the east, north, west and south,
// built all along, from which lanes grow.
StreetNet Crossing() {
    StreetNet net;
    constexpr std::array<std::pair<double, double>, 4> kArms = {
        {{1.0, 0.0}, {0.0, 1.0}, {-1.0, 0.0}, {0.0, -1.0}}};
    for (const auto& [east, north] : kArms) {
        net.AddChecked({.mLine = {AtM(0, 0), AtM(east * kReachM, north * kReachM)},
                        .mHalfWidthGuOfEachSegment = {MetresToGu(7.5)},
                        .mBuiltSegments = 1,
                        .mIsMainStreet = true,
                        .mGrowsLanes = true});
    }
    return net;
}

// The lanes of a village: 9 m wide, 55 m apart, following the Centre by 90 %, with `deadEnds` and
// `aboveFrontM` more street front than the Main Streets hold.
LaneSettings Village(const StreetNet& net, double deadEnds, double aboveFrontM) {
    return {.mWidthM = 9.0,
            .mJunctionsM = 55.0,
            .mFollowCentre = 0.9,
            .mDeadEnds = deadEnds,
            .mTargetFrontM = net.FrontM() + aboveFrontM};
}

// A square of kAreaM round the Centre; beyond it lie the fields.
LaneArea Square() {
    return {.mCentre = {}, .mInside = [](const PointM& point) {
                return std::abs(point.mEastM) < kAreaM && std::abs(point.mNorthM) < kAreaM;
            }};
}

// The Ways of `net` after the four Main Streets: the lanes.
std::vector<Way> LanesOf(const StreetNet& net) {
    return {net.Ways().begin() + 4, net.Ways().end()};
}

} // namespace

TEST(GrownLanes, AddsNoLaneWhenTheStreetFrontIsReachedAlready) {
    StreetNet net = Crossing();
    EXPECT_EQ(GrowLanes(net, Village(net, 0.0, 0.0), Square(), 1, 0), 0U);
    EXPECT_EQ(net.Ways().size(), 4U);
}

TEST(GrownLanes, GrowsLanesThatMeetOnlyAtSharedPointsWithinTheirWidthsAndDepth) {
    const std::int64_t roundingGu = 1;
    std::size_t lanes = 0;
    for (std::uint64_t seed = 1; seed <= kSeeds; ++seed) {
        StreetNet net = Crossing();
        const LaneSettings settings = Village(net, 0.15, 3000.0);
        const std::size_t added = GrowLanes(net, settings, Square(), seed, 0);
        EXPECT_EQ(added, net.Ways().size() - 4);
        EXPECT_TRUE(net.MeetOnlyAtSharedPoints());
        for (const Way& lane : LanesOf(net)) {
            EXPECT_FALSE(lane.mIsMainStreet);
            EXPECT_GE(lane.mDepth, 1U);
            EXPECT_LE(lane.mDepth, kDeepestLane);
            for (const std::int64_t halfWidthGu : lane.mHalfWidthGuOfEachSegment) {
                EXPECT_GE(halfWidthGu,
                          MetresToGu(settings.mWidthM * (1.0 - kLaneWidthChange) / 2.0) -
                              roundingGu);
                EXPECT_LE(halfWidthGu,
                          MetresToGu(settings.mWidthM * (1.0 + kLaneWidthChange) / 2.0) +
                              roundingGu);
            }
            ++lanes;
        }
    }
    EXPECT_GT(lanes, 5 * kSeeds);
}

TEST(GrownLanes, EndsALaneOnTheStreetItsStepCrosses) {
    // With junctions 24 m apart, a lane looks 12 m around the end of a step of 13 to 20 m, so a
    // step can cross a street that it had not come near before.
    std::size_t lanes = 0;
    for (std::uint64_t seed = 1; seed <= kSeeds; ++seed) {
        StreetNet net = Crossing();
        LaneSettings settings = Village(net, 0.0, 6000.0);
        settings.mJunctionsM = 24.0;
        lanes += GrowLanes(net, settings, Square(), seed, 0);
        EXPECT_TRUE(net.MeetOnlyAtSharedPoints());
        for (const Way& lane : LanesOf(net)) {
            EXPECT_FALSE(lane.mOpenEnd);
        }
    }
    EXPECT_GT(lanes, 5 * kSeeds);
}

TEST(GrownLanes, LeavesOpenEndsInTheFieldsOnlyByTheChanceDeadEnds) {
    std::size_t openWithout = 0;
    std::size_t openWithAll = 0;
    for (std::uint64_t seed = 1; seed <= kSeeds; ++seed) {
        for (const double deadEnds : {0.0, 1.0}) {
            StreetNet net = Crossing();
            GrowLanes(net, Village(net, deadEnds, 6000.0), Square(), seed, 0);
            for (const Way& lane : LanesOf(net)) {
                (deadEnds == 0.0 ? openWithout : openWithAll) += lane.mOpenEnd ? 1U : 0U;
            }
        }
    }
    EXPECT_EQ(openWithout, 0U);
    EXPECT_GT(openWithAll, 0U);
}

TEST(GrownLanes, GrowsMoreStreetFrontForALargerTarget) {
    for (std::uint64_t seed = 1; seed <= kSeeds; ++seed) {
        StreetNet smaller = Crossing();
        const double mainStreetsM = smaller.FrontM();
        const std::size_t fewer =
            GrowLanes(smaller, Village(smaller, 0.0, 400.0), Square(), seed, 0);
        StreetNet larger = Crossing();
        const std::size_t more = GrowLanes(larger, Village(larger, 0.0, 3000.0), Square(), seed, 0);
        EXPECT_GT(fewer, 0U);
        EXPECT_LE(fewer, more);
        EXPECT_GT(smaller.FrontM(), mainStreetsM);
        EXPECT_LT(smaller.FrontM(), larger.FrontM());
    }
}

TEST(GrownLanes, GrowsTheSameLanesForTheSameSeed) {
    StreetNet first = Crossing();
    GrowLanes(first, Village(first, 0.15, 3000.0), Square(), 7, 0);
    StreetNet again = Crossing();
    GrowLanes(again, Village(again, 0.15, 3000.0), Square(), 7, 0);
    StreetNet other = Crossing();
    GrowLanes(other, Village(other, 0.15, 3000.0), Square(), 8, 0);
    ASSERT_EQ(first.Ways().size(), again.Ways().size());
    for (std::size_t way = 0; way < first.Ways().size(); ++way) {
        EXPECT_EQ(first.Ways()[way].mLine, again.Ways()[way].mLine);
        EXPECT_EQ(first.Ways()[way].mHalfWidthGuOfEachSegment,
                  again.Ways()[way].mHalfWidthGuOfEachSegment);
    }
    EXPECT_NE(first.Ways().back().mLine, other.Ways().back().mLine);
}

namespace {

// A street from the west to the east along north 0, from which lanes grow to the north, and a
// street along north kAheadM that grows none, which they join. Before #303 a lane took the join
// without asking whether its last step comes near the land it keeps out of.
constexpr double kAheadM = 60.0;
// A strip as deep as a churchyard along the street ahead: a lane checks a step at its quarters, so
// it comes near a strip only as deep as about a quarter of a step.
constexpr double kStripFromM = 40.0;
constexpr double kStripToM = 52.0;
// The Ways of StreetAndStreetAhead, which come before the lanes in the StreetNet.
constexpr std::ptrdiff_t kStreets = 2;

StreetNet StreetAndStreetAhead() {
    StreetNet net;
    net.AddChecked({.mLine = {AtM(-kReachM, 0), AtM(kReachM, 0)},
                    .mHalfWidthGuOfEachSegment = {MetresToGu(7.5)},
                    .mBuiltSegments = 1,
                    .mIsMainStreet = true,
                    .mGrowsLanes = true});
    net.AddChecked({.mLine = {AtM(-kReachM, kAheadM), AtM(kReachM, kAheadM)},
                    .mHalfWidthGuOfEachSegment = {MetresToGu(7.5)},
                    .mBuiltSegments = 1,
                    .mIsMainStreet = true});
    return net;
}

// Lanes go only north of the first street.
LaneArea NorthOfTheStreet() {
    return {.mCentre = {.mEastM = 0.0, .mNorthM = -200.0}, .mInside = [](const PointM& point) {
                return std::abs(point.mEastM) < kAreaM && point.mNorthM > -1.0 &&
                       point.mNorthM < kAheadM + 40.0;
            }};
}

// The same, where lanes keep `keepOutM` out of a strip from north `fromM` to north `toM`.
LaneArea NorthOfTheStreetWithStrip(double fromM, double toM, double keepOutM) {
    LaneArea area = NorthOfTheStreet();
    area.mKeepOut = {{{.mEastM = -kReachM, .mNorthM = fromM},
                      {.mEastM = kReachM, .mNorthM = fromM},
                      {.mEastM = kReachM, .mNorthM = toM},
                      {.mEastM = -kReachM, .mNorthM = toM}}};
    area.mKeepOutM = keepOutM;
    return area;
}

// How many lanes of `net` reach north `northM`, each counted once.
std::size_t LanesThatReach(const StreetNet& net, double northM) {
    std::size_t reaching = 0;
    for (auto way = net.Ways().begin() + kStreets; way != net.Ways().end(); ++way) {
        const bool reaches = std::ranges::any_of(way->mLine, [northM](const GridPoint& point) {
            return point.mNorth >= MetresToGu(northM);
        });
        reaching += reaches ? 1U : 0U;
    }
    return reaching;
}

} // namespace

TEST(GrownLanes, JoinsNoStreetAcrossTheLandItKeepsOutOf) {
    std::size_t withoutStrip = 0;
    for (std::uint64_t seed = 1; seed <= kSeeds; ++seed) {
        StreetNet open = StreetAndStreetAhead();
        LaneSettings settings = Village(open, 0.0, 3000.0);
        settings.mFollowCentre = 0.0;
        GrowLanes(open, settings, NorthOfTheStreet(), seed, 0);
        withoutStrip += LanesThatReach(open, kStripToM);

        StreetNet kept = StreetAndStreetAhead();
        GrowLanes(kept, settings, NorthOfTheStreetWithStrip(kStripFromM, kStripToM, 2.0), seed, 0);
        EXPECT_EQ(LanesThatReach(kept, kStripToM), 0U) << "seed " << seed;
        EXPECT_TRUE(kept.MeetOnlyAtSharedPoints());
    }
    // Without the strip, lanes do join the street ahead, so the check above ran on lanes that
    // would cross it.
    EXPECT_GT(withoutStrip, kSeeds);
}

// In a town, the land that lanes keep out of begins on the centre line of a street, such as those
// round the market square. A lane may end on that street, but goes no farther.
TEST(GrownLanes, JoinsAStreetThatBordersTheLandItKeepsOutOf) {
    std::size_t joined = 0;
    for (std::uint64_t seed = 1; seed <= kSeeds; ++seed) {
        StreetNet net = StreetAndStreetAhead();
        LaneSettings settings = Village(net, 0.0, 3000.0);
        settings.mFollowCentre = 0.0;
        GrowLanes(net, settings, NorthOfTheStreetWithStrip(kAheadM, kAheadM + 30.0, 1.5), seed, 0);
        joined += LanesThatReach(net, kAheadM);
        EXPECT_EQ(LanesThatReach(net, kAheadM + 1.0), 0U) << "seed " << seed;
        EXPECT_TRUE(net.MeetOnlyAtSharedPoints());
    }
    EXPECT_GT(joined, kSeeds);
}
