#include "Basics/Hash.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/Directions.hpp"
#include "Growth/MainStreets.hpp"
#include "Growth/PhaseOutline.hpp"
#include "Growth/StreetNet.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Plan/DrawLayout.hpp"
#include "unit/Growth/LaterPhases.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <fstream>
#include <ios>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

// The Main Streets and the outline of a later Phase: on an old edge made by hand, a circle of
// 100 m, and on first Phases grown from the Pre-industrial Rule File.

using CityGrammar::Detail::Direction;
using CityGrammar::Detail::DirectionRoundCircle;
using CityGrammar::Detail::DistanceBetweenM;
using CityGrammar::Detail::Dot;
using CityGrammar::Detail::kBlockOutline;
using CityGrammar::Detail::kPlainRowsOutline;
using CityGrammar::Detail::LaterMainStreet;
using CityGrammar::Detail::LaterMainStreets;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MainStreetStart;
using CityGrammar::Detail::MiddleOf;
using CityGrammar::Detail::OutlineValues;
using CityGrammar::Detail::PhaseOutline;
using CityGrammar::Detail::PlanMainStreets;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::ToMetres;
using LaterPhases::CircleLayout;

namespace {

constexpr double kHectare = 10'000.0;

// How many seeds a case on the circle made by hand is checked with where the random values decide
// whether it comes to what it is about.
constexpr std::uint64_t kCircleSeeds = 40;

// How many seeds a case on the circle made by hand is checked with where the random values seldom
// bring it about.
constexpr std::uint64_t kManyCircleSeeds = 100;

LaterMainStreets PlanOn(const Layout& layout, double reachM, std::uint64_t seed = 1) {
    return PlanMainStreets(layout,
                           {.mSeed = seed, .mPhase = 1, .mWidthM = 16.0, .mReachM = reachM});
}

std::size_t CountOf(const LaterMainStreets& planned, MainStreetStart start) {
    return static_cast<std::size_t>(
        std::ranges::count(planned.mStreets, start, &LaterMainStreet::mStart));
}

PhaseOutline OutlineOn(const Layout& layout, double squareM, std::uint64_t seed = 1,
                       bool isBorough = false, const OutlineValues& values = kBlockOutline) {
    const LaterPhases::Later later =
        LaterPhases::GrowLater(layout, seed, squareM, values, isBorough);
    EXPECT_TRUE(later.mOutline.has_value()) << later.mOutline.error().mMessage;
    if (!later.mOutline.has_value()) {
        return {};
    }
    for (const std::string& mistake : LaterPhases::OutlineMistakes(
             layout, later.mMainStreets, *later.mOutline, squareM,
             {.mBorderWidthM = values.mBorderWidthM,
              .mLeastDepthM = isBorough ? CityGrammar::Detail::kBoroughLeastDepthM
                                        : values.mLeastDepthM,
              .mLargestDepthM = values.mLargestDepthM})) {
        ADD_FAILURE() << mistake;
    }
    return *later.mOutline;
}

} // namespace

// ---- The Main Streets

TEST(LaterMainStreets, FillTheGapsBetweenTwoMainStreetsOppositeEachOtherWithNewRoads) {
    const std::array<std::size_t, 2> mains = {0, 12};
    const Layout layout = CircleLayout(mains, {});
    const LaterMainStreets planned = PlanOn(layout, 250.0);
    ASSERT_EQ(planned.mStreets.size(), 4U);
    EXPECT_EQ(CountOf(planned, MainStreetStart::GoesOn), 2U);
    EXPECT_EQ(CountOf(planned, MainStreetStart::NewRoad), 2U);
    EXPECT_EQ(planned.mAdded, 2U);
    EXPECT_EQ(LaterPhases::GapMistake(planned), "");
    for (const LaterMainStreet& street : planned.mStreets) {
        if (street.mStart == MainStreetStart::NewRoad) {
            // From the old edge, straight away from the Centre, to the north or the south.
            EXPECT_NEAR(DistanceBetweenM(ToMetres(street.mWay.front()), {}), LaterPhases::kRadiusM,
                        1.0);
            EXPECT_NEAR(std::abs(street.mAtReach.mNorth), 1.0, 1e-6);
        } else {
            // It takes the points of the road through the fields, the one beyond 160 m and the
            // end at 300 m.
            ASSERT_TRUE(street.mOlder.has_value());
            EXPECT_EQ(street.mTakenPoints, 2U);
            EXPECT_EQ(street.mWay[2], layout.mStreets[*street.mOlder].mCentreLine.back());
        }
    }
    EXPECT_FALSE(LaterPhases::WaysCross(planned));
}

TEST(LaterMainStreets, LetALaneThatEndsAtTheOldEdgeInTheMiddleOfAGapRunOnAsAMainStreet) {
    const std::array<std::size_t, 2> mains = {0, 12};
    // A lane to the north, 15 degrees off the middle of the gap, within a quarter of it.
    const std::array<std::size_t, 1> lanes = {7};
    const Layout layout = CircleLayout(mains, lanes);
    const LaterMainStreets planned = PlanOn(layout, 250.0);
    ASSERT_EQ(planned.mStreets.size(), 4U);
    EXPECT_EQ(CountOf(planned, MainStreetStart::Lane), 1U);
    EXPECT_EQ(CountOf(planned, MainStreetStart::NewRoad), 1U);
    for (const LaterMainStreet& street : planned.mStreets) {
        if (street.mStart == MainStreetStart::Lane) {
            ASSERT_TRUE(street.mOlder.has_value());
            EXPECT_EQ(*street.mOlder, 2U);
            EXPECT_EQ(street.mWay.front(), layout.mStreets[2].mCentreLine.back());
            // Bent outwards: it heads north of the lane's own direction, 105 degrees, but not
            // further round than the bend allows.
            EXPECT_GT(street.mAtReach.mNorth, 0.9);
        }
    }
    // A lane further off the middle than a quarter of the gap is left alone.
    const std::array<std::size_t, 1> farLanes = {9};
    const LaterMainStreets withoutLane = PlanOn(CircleLayout(mains, farLanes), 250.0);
    EXPECT_EQ(CountOf(withoutLane, MainStreetStart::Lane), 0U);
    EXPECT_EQ(LaterPhases::GapMistake(planned), "");
}

TEST(LaterMainStreets, ForkOffANeighbourIntoAGapUnder125Degrees) {
    // Three Main Streets 120 degrees apart: each gap gets a fork.
    const std::array<std::size_t, 3> mains = {0, 8, 16};
    const Layout layout = CircleLayout(mains, {});
    std::size_t forks = 0;
    for (std::uint64_t seed = 1; seed <= 6; ++seed) {
        const LaterMainStreets planned = PlanOn(layout, 250.0, seed);
        EXPECT_EQ(planned.mStreets.size(), 6U);
        EXPECT_EQ(LaterPhases::GapMistake(planned), "");
        EXPECT_FALSE(LaterPhases::WaysCross(planned));
        for (std::size_t i = 0; i < planned.mStreets.size(); ++i) {
            const LaterMainStreet& street = planned.mStreets[i];
            if (street.mStart != MainStreetStart::Fork) {
                continue;
            }
            ++forks;
            ASSERT_TRUE(street.mForkOf.has_value());
            const LaterMainStreet& parent = planned.mStreets[*street.mForkOf];
            EXPECT_EQ(parent.mStart, MainStreetStart::GoesOn);
            // The parent holds the point where they part, 45 to 105 m outside the old edge, and so
            // does the road through the fields that it takes over there.
            const auto at = std::ranges::find(parent.mWay, street.mWay.front());
            EXPECT_NE(at, parent.mWay.end());
            ASSERT_TRUE(parent.mOlder.has_value());
            const CityGrammar::Detail::Path& older = layout.mStreets[*parent.mOlder].mCentreLine;
            EXPECT_NE(std::ranges::find(older, street.mWay.front()), older.end());
            const double outsideM =
                DistanceBetweenM(ToMetres(street.mWay.front()), {}) - LaterPhases::kRadiusM;
            EXPECT_GE(outsideM, 44.0);
            EXPECT_LE(outsideM, 106.0);
            // It heads for the middle of the gap between its neighbours at the reach, at least
            // 180 m beyond where it leaves.
            const std::size_t count = planned.mStreets.size();
            const Direction& before = planned.mStreets[(i + count - 1) % count].mAtReach;
            const Direction& after = planned.mStreets[(i + 1) % count].mAtReach;
            const PointM fork = ToMetres(street.mWay.front());
            const PointM heads = CityGrammar::Detail::Moved(
                {}, MiddleOf(before, after),
                std::max(250.0,
                         DistanceBetweenM(fork, {}) + CityGrammar::Detail::kForkHeadsBeyondM));
            ASSERT_EQ(street.mWay.size(), 2U);
            EXPECT_LT(DistanceBetweenM(heads, CityGrammar::Detail::NearestOnSegment(
                                                  heads, fork, ToMetres(street.mWay.back()))),
                      0.5);
        }
    }
    EXPECT_EQ(forks, 18U);
}

TEST(LaterMainStreets, ForkAtTheSamePlaceWhateverOtherGapIsFilledBefore) {
    // The gap from the first Main Street to the second is the same in both, 120 degrees wide. In
    // the second Layout the rest is one gap of 240 degrees, which is filled before it.
    const Layout three = CircleLayout(std::array<std::size_t, 3>{0, 8, 16}, {});
    const Layout two = CircleLayout(std::array<std::size_t, 2>{0, 8}, {});
    const Direction middle = DirectionRoundCircle(4);
    // The fork that heads for the middle of that gap.
    const auto forkInGap = [&](const LaterMainStreets& planned) {
        return std::ranges::find_if(planned.mStreets, [&](const LaterMainStreet& street) {
            return street.mStart == MainStreetStart::Fork && Dot(street.mAtReach, middle) > 0.9;
        });
    };
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        const LaterMainStreets ofThree = PlanOn(three, 250.0, seed);
        const LaterMainStreets ofTwo = PlanOn(two, 250.0, seed);
        EXPECT_EQ(CountOf(ofThree, MainStreetStart::NewRoad), 0U);
        EXPECT_EQ(CountOf(ofTwo, MainStreetStart::NewRoad), 1U);
        const auto inThree = forkInGap(ofThree);
        const auto inTwo = forkInGap(ofTwo);
        ASSERT_NE(inThree, ofThree.mStreets.end());
        ASSERT_NE(inTwo, ofTwo.mStreets.end());
        // Another fork off the same Main Street puts a point on the grid into its way, which can
        // move this one by a grid unit.
        EXPECT_LT(DistanceBetweenM(ToMetres(inThree->mWay.front()), ToMetres(inTwo->mWay.front())),
                  0.01)
            << "seed " << seed;
    }
}

TEST(LaterMainStreets, ForkOnlyWhereTheForkHasTurnedOffItsNeighbourByTheReach) {
    // The roads through the fields have points 160 m and 300 m from the Centre, where the forks
    // part. With a reach just under 185 m neither lies kForkWithinReachM inside it: a fork from
    // 160 m would still lie on its neighbour at the reach, and the gaps get new roads instead.
    static_assert(CityGrammar::Detail::kForkWithinReachM == 25.0);
    const Layout layout = CircleLayout(std::array<std::size_t, 3>{0, 8, 16}, {});
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        const LaterMainStreets planned = PlanOn(layout, 184.9, seed);
        EXPECT_EQ(CountOf(planned, MainStreetStart::Fork), 0U) << "seed " << seed;
        EXPECT_EQ(CountOf(planned, MainStreetStart::NewRoad), 3U) << "seed " << seed;
        EXPECT_EQ(LaterPhases::GapMistake(planned), "") << "seed " << seed;
        EXPECT_FALSE(LaterPhases::WaysCross(planned)) << "seed " << seed;
    }
    // With a reach just over 185 m, and with one of 250 m, the forks part at 160 m.
    for (const double reachM : {185.1, 250.0}) {
        SCOPED_TRACE(std::format("reach {} m", reachM));
        for (std::uint64_t seed = 1; seed <= 20; ++seed) {
            const LaterMainStreets planned = PlanOn(layout, reachM, seed);
            EXPECT_EQ(CountOf(planned, MainStreetStart::Fork), 3U) << "seed " << seed;
            for (const LaterMainStreet& street : planned.mStreets) {
                if (street.mStart == MainStreetStart::Fork) {
                    EXPECT_NEAR(DistanceBetweenM(ToMetres(street.mWay.front()), {}), 160.0, 0.01);
                }
            }
        }
    }
}

TEST(LaterMainStreets, KeepAForkThatStartsWhereItsMainStreetLeavesTheOldEdgeApart) {
    // The circle, and a fork of an older Phase that parts from the Main Street at 0 degrees where
    // that leaves the old edge, runs along the edge to the point at 15 degrees and out from there.
    // The Main Street leaves the old edge on the fork, but where the fork starts, and the fork
    // leaves it 26 m from the Main Street: they aren't one road, and both run on.
    Layout layout = CircleLayout(std::array<std::size_t, 3>{0, 8, 16}, {});
    const std::size_t mainStreet = 0;
    const std::size_t fork = layout.mStreets.size();
    const CityGrammar::Detail::Ring& edge = layout.mDistricts.front().mOutline.front();
    layout.mStreets.push_back(
        {.mCentreLine = {edge[0], edge[1],
                         ToGrid(Moved({}, CityGrammar::Detail::DirectionRoundCircle(2), 300.0))},
         .mHalfWidthGu = CityGrammar::Detail::MetresToGu(6.0),
         .mIsMainStreet = true});
    ASSERT_EQ(layout.mStreets[mainStreet].mCentreLine[1], ToGrid(PointM{160.0, 0.0}));
    for (std::uint64_t seed = 1; seed <= 5; ++seed) {
        const LaterMainStreets planned = PlanOn(layout, 150.0, seed);
        for (const std::size_t older : {mainStreet, fork}) {
            EXPECT_EQ(std::ranges::count(planned.mStreets, std::optional<std::size_t>{older},
                                         &LaterMainStreet::mOlder),
                      1)
                << "seed " << seed << ", street " << older;
        }
    }
}

TEST(LaterMainStreets, AreOneRoadWhereOneStartsAtTheLastPointOfTheOther) {
    // The circle, with a Main Street that ends on the old edge at 0 degrees, and a Main Street of
    // a later Phase that went on from its last point, runs inside the edge and leaves it 10 m
    // further north. Neither leaves the edge on the other's line, but they are one road: two Main
    // Streets 2 m apart made a side that ran round the whole town (#274).
    Layout layout = CircleLayout(std::array<std::size_t, 2>{8, 16}, {});
    const CityGrammar::Detail::Ring& edge = layout.mDistricts.front().mOutline.front();
    const std::size_t older = layout.mStreets.size();
    const std::size_t later = older + 1;
    layout.mStreets.push_back({.mCentreLine = {CityGrammar::Detail::GridPoint{}, edge[0]},
                               .mHalfWidthGu = CityGrammar::Detail::MetresToGu(6.0),
                               .mIsMainStreet = true});
    layout.mStreets.push_back(
        {.mCentreLine = {edge[0], ToGrid(PointM{95.0, 10.0}), ToGrid(PointM{300.0, 40.0})},
         .mHalfWidthGu = CityGrammar::Detail::MetresToGu(6.0),
         .mIsMainStreet = true});
    for (std::uint64_t seed = 1; seed <= 5; ++seed) {
        SCOPED_TRACE(seed);
        const LaterMainStreets planned = PlanOn(layout, 150.0, seed);
        EXPECT_EQ(std::ranges::count(planned.mStreets, std::optional<std::size_t>{older},
                                     &LaterMainStreet::mOlder),
                  0);
        EXPECT_EQ(std::ranges::count(planned.mStreets, std::optional<std::size_t>{later},
                                     &LaterMainStreet::mOlder),
                  1);
        EXPECT_FALSE(LaterPhases::WaysCross(planned));
    }
}

TEST(LaterMainStreets, LetAForkOfAnOlderPhaseRunOnBesideTheMainStreetItPartsFrom) {
    // A later Phase on the circle, whose fork parts from a Main Street on its road through the
    // fields: the fork leaves the old edge on that road, but where it starts, so the two aren't
    // one road, and both run on.
    const Layout circle = CircleLayout(std::array<std::size_t, 3>{0, 8, 16}, {});
    const LaterPhases::Later first =
        LaterPhases::GrowLater(circle, 5, 10.0 * kHectare, kPlainRowsOutline);
    ASSERT_TRUE(first.mOutline.has_value()) << first.mOutline.error().mMessage;
    const Layout layout = LaterPhases::WithPhase(circle, *first.mOutline);
    const LaterMainStreets planned =
        LaterPhases::GrowLater(layout, 5, 2.0 * kHectare, kPlainRowsOutline).mMainStreets;
    std::size_t forks = 0;
    for (const LaterMainStreet& fork : first.mMainStreets.mStreets) {
        if (fork.mStart != MainStreetStart::Fork) {
            continue;
        }
        // The street of the older Phase that the fork became, if its side was taken.
        for (std::size_t i = circle.mStreets.size(); i < layout.mStreets.size(); ++i) {
            if (!layout.mStreets[i].mIsMainStreet ||
                layout.mStreets[i].mCentreLine.front() != fork.mWay.front()) {
                continue;
            }
            ++forks;
            EXPECT_EQ(std::ranges::count(planned.mStreets, std::optional<std::size_t>{i},
                                         &LaterMainStreet::mOlder),
                      1)
                << "street " << i;
        }
    }
    EXPECT_GE(forks, 1U);
    EXPECT_EQ(LaterPhases::GapMistake(planned), "");
    EXPECT_FALSE(LaterPhases::WaysCross(planned));
}

TEST(LaterMainStreets, RunStraightAwayFromTheCentreWhereTheirWaysWouldCross) {
    // Two Main Streets that leave the old edge 30 degrees apart, their roads through the fields
    // bending towards each other.
    Layout layout = CircleLayout(std::array<std::size_t, 2>{12, 18}, {});
    for (const auto& [step, turn] :
         {std::pair{std::size_t{5}, std::size_t{10}}, std::pair{std::size_t{7}, std::size_t{2}}}) {
        const Direction way = DirectionRoundCircle(step);
        const PointM out = CityGrammar::Detail::Moved({}, way, 120.0);
        layout.mStreets.push_back(
            {.mCentreLine = {CityGrammar::Detail::GridPoint{}, CityGrammar::Detail::ToGrid(out),
                             CityGrammar::Detail::ToGrid(CityGrammar::Detail::Moved(
                                 out, DirectionRoundCircle(turn), 20.0))},
             .mHalfWidthGu = CityGrammar::Detail::MetresToGu(6.0),
             .mIsMainStreet = true});
    }
    const LaterMainStreets planned = PlanOn(layout, 400.0);
    EXPECT_FALSE(LaterPhases::WaysCross(planned));
    std::size_t straight = 0;
    for (const LaterMainStreet& street : planned.mStreets) {
        if (street.mOlder.has_value() && *street.mOlder >= 2 && street.mStraightOut) {
            ++straight;
            // From its last point straight away from the Centre.
            const PointM last = ToMetres(street.mWay[street.mWay.size() - 2]);
            const PointM far = ToMetres(street.mWay.back());
            EXPECT_GT(Dot(CityGrammar::Detail::DirectionFrom(last, far),
                          CityGrammar::Detail::DirectionFrom({}, last)),
                      0.999999);
        }
    }
    EXPECT_GE(straight, 1U);
    // Bent outwards, as the others are, they would cross.
    EXPECT_EQ(LaterPhases::GapMistake(planned), "");
}

TEST(LaterMainStreets, CountAnOlderStreetThatEndsWithinTwelveMetresOfTheOldEdgeAsEndingThere) {
    // Lanes due north and due south that end beyond a corner of the old edge, where the corner is
    // the nearest point of it: one just within kEndsAtEdgeM, one just beyond.
    using CityGrammar::Detail::kEndsAtEdgeM;
    Layout layout = CircleLayout(std::array<std::size_t, 2>{0, 12}, {});
    for (const auto& [step, beyondM] : {std::pair{std::size_t{6}, kEndsAtEdgeM - 0.1},
                                        std::pair{std::size_t{18}, kEndsAtEdgeM + 0.1}}) {
        const Direction way = DirectionRoundCircle(step);
        layout.mStreets.push_back(
            {.mCentreLine = {CityGrammar::Detail::ToGrid(CityGrammar::Detail::Moved({}, way, 50.0)),
                             CityGrammar::Detail::ToGrid(CityGrammar::Detail::Moved(
                                 {}, way, LaterPhases::kRadiusM + beyondM))},
             .mHalfWidthGu = CityGrammar::Detail::MetresToGu(3.0),
             .mIsMainStreet = false});
    }
    const std::vector<CityGrammar::Detail::OlderEnd> ends =
        CityGrammar::Detail::OlderEndsAt(layout, CityGrammar::Detail::OldEdgeOf(layout));
    ASSERT_EQ(ends.size(), 1U);
    EXPECT_EQ(ends.front().mStreet, 2U);
    EXPECT_EQ(ends.front().mPoint, layout.mStreets[2].mCentreLine.back());
    EXPECT_GT(ends.front().mArriving.mNorth, 0.999);
    EXPECT_NEAR(ends.front().mWidthM, 6.0, 1e-9);
}

// ---- The outline

TEST(PhaseOutline, BuildsAFullRingWhenItIsDeepEnough) {
    const Layout layout = CircleLayout(std::array<std::size_t, 4>{0, 6, 12, 18}, {});
    const PhaseOutline outline = OutlineOn(layout, 40.0 * kHectare);
    EXPECT_TRUE(outline.mIsFullRing);
    EXPECT_EQ(outline.mSides.size(), 4U);
    EXPECT_GE(outline.mDepthM, kBlockOutline.mLeastDepthM);
    EXPECT_FALSE(outline.mPart.has_value());
    // Four Main Streets and four border streets.
    EXPECT_EQ(outline.mStreets.size(), 8U);
}

TEST(PhaseOutline, LeadsEachLaneThatEndsAtTheOldEdgeOnToTheBorderStreet) {
    // Two lanes that end at the old edge away from the middles of their gaps, so that neither
    // becomes a Main Street.
    const Layout layout =
        CircleLayout(std::array<std::size_t, 4>{0, 6, 12, 18}, std::array<std::size_t, 2>{2, 10});
    const PhaseOutline outline = OutlineOn(layout, 40.0 * kHectare);
    ASSERT_TRUE(outline.mIsFullRing);
    ASSERT_EQ(outline.mLedOn.size(), 2U);
    std::vector<std::size_t> lanes;
    for (const CityGrammar::Detail::Street& led : outline.mLedOn) {
        ASSERT_EQ(led.mCentreLine.size(), 2U);
        EXPECT_FALSE(led.mIsMainStreet);
        // It starts where a lane ends, as wide as the lane.
        const auto lane = std::ranges::find_if(layout.mStreets, [&](const auto& street) {
            return !street.mIsMainStreet && street.mCentreLine.back() == led.mCentreLine.front();
        });
        ASSERT_NE(lane, layout.mStreets.end());
        lanes.push_back(static_cast<std::size_t>(lane - layout.mStreets.begin()));
        EXPECT_EQ(led.mHalfWidthGu, lane->mHalfWidthGu);
        // It ends at a point that a border street holds.
        EXPECT_TRUE(std::ranges::any_of(outline.mStreets, [&](const auto& street) {
            return !street.mIsMainStreet &&
                   std::ranges::find(street.mCentreLine, led.mCentreLine.back()) !=
                       street.mCentreLine.end();
        }));
    }
    std::ranges::sort(lanes);
    EXPECT_EQ(lanes, (std::vector<std::size_t>{4, 5}));
}

TEST(PhaseOutline, BendsTheBorderOutThroughTheEndOfAnOlderStreetThatEndsBeyondIt) {
    // As the streets of a later Phase do, which run on out of its land (#306): one lane at a corner
    // of the border street, about 109 m from the Centre, due north so that the corner lies on the
    // lane exactly, one between two corners, and one in the middle of a gap, which becomes a Main
    // Street. The border street crossed them before.
    Layout layout = CircleLayout(std::array<std::size_t, 3>{0, 8, 16}, {});
    const std::size_t mainStreets = layout.mStreets.size();
    const auto addLane = [&layout](const Direction& way) {
        layout.mStreets.push_back(
            {.mCentreLine = {CityGrammar::Detail::ToGrid(CityGrammar::Detail::Moved({}, way, 50.0)),
                             CityGrammar::Detail::ToGrid(
                                 CityGrammar::Detail::Moved({}, way, 111.0))},
             .mHalfWidthGu = CityGrammar::Detail::MetresToGu(3.0),
             .mIsMainStreet = false});
    };
    addLane(DirectionRoundCircle(6));
    addLane(MiddleOf(DirectionRoundCircle(9), DirectionRoundCircle(10)));
    addLane(DirectionRoundCircle(20));
    const PhaseOutline outline = OutlineOn(layout, 40.0 * kHectare);
    ASSERT_TRUE(outline.mIsFullRing);
    EXPECT_TRUE(outline.mLedOn.empty());
    for (std::size_t lane = mainStreets; lane < layout.mStreets.size(); ++lane) {
        SCOPED_TRACE(std::format("lane {}", lane - mainStreets));
        const CityGrammar::Detail::Path& line = layout.mStreets[lane].mCentreLine;
        EXPECT_TRUE(std::ranges::any_of(outline.mStreets, [&](const auto& street) {
            return !street.mIsMainStreet &&
                   std::ranges::find(street.mCentreLine, line.back()) != street.mCentreLine.end();
        }));
        for (const CityGrammar::Detail::Street& street : outline.mStreets) {
            for (std::size_t i = 0; i + 1 < street.mCentreLine.size(); ++i) {
                EXPECT_TRUE(CityGrammar::Detail::MeetWell(line[0], line[1], street.mCentreLine[i],
                                                          street.mCentreLine[i + 1]));
            }
        }
    }
}

TEST(PhaseOutline, LeadsNoLaneOnAcrossAnotherOlderStreet) {
    // Two lanes that end at the old edge. Another older street passes 4 m beyond the end of the
    // first, inside the border street, so leading that lane on would cross it (#306).
    Layout layout =
        CircleLayout(std::array<std::size_t, 4>{0, 6, 12, 18}, std::array<std::size_t, 2>{2, 10});
    const Direction way = DirectionRoundCircle(2);
    const PointM beyond = CityGrammar::Detail::Moved({}, way, 104.0);
    const Direction across = CityGrammar::Detail::LeftOf(way);
    layout.mStreets.push_back(
        {.mCentreLine =
             {CityGrammar::Detail::ToGrid(CityGrammar::Detail::Moved(beyond, across, -60.0)),
              CityGrammar::Detail::ToGrid(CityGrammar::Detail::Moved(beyond, across, 60.0))},
         .mHalfWidthGu = CityGrammar::Detail::MetresToGu(3.0),
         .mIsMainStreet = false});
    const PhaseOutline outline = OutlineOn(layout, 40.0 * kHectare);
    ASSERT_TRUE(outline.mIsFullRing);
    ASSERT_EQ(outline.mLedOn.size(), 1U);
    EXPECT_EQ(outline.mLedOn[0].mCentreLine.front(), layout.mStreets[5].mCentreLine.back());
}

TEST(PhaseOutline, TakesOneSideTwoSidesOrPartOfOneWhenAFullRingWouldBeTooThin) {
    const Layout four = CircleLayout(std::array<std::size_t, 4>{0, 6, 12, 18}, {});
    const PhaseOutline one = OutlineOn(four, 6.0 * kHectare);
    EXPECT_EQ(one.mSides.size(), 1U);
    EXPECT_FALSE(one.mPart.has_value());
    EXPECT_LE(one.mDepthM, kBlockOutline.mLargestDepthM);

    const PhaseOutline part = OutlineOn(four, 2.0 * kHectare);
    EXPECT_EQ(part.mSides.size(), 1U);
    ASSERT_TRUE(part.mPart.has_value());
    EXPECT_GT(*part.mPart, 0.0);
    EXPECT_LT(*part.mPart, 1.0);
    EXPECT_NEAR(part.mDepthM, CityGrammar::Detail::kPartDepth * kBlockOutline.mLeastDepthM, 1.0);

    const Layout eight = CircleLayout(std::array<std::size_t, 8>{0, 3, 6, 9, 12, 15, 18, 21}, {});
    const PhaseOutline two = OutlineOn(eight, 9.0 * kHectare);
    ASSERT_EQ(two.mSides.size(), 2U);
    EXPECT_LE(two.mDepthM, kBlockOutline.mLargestDepthM);
    // Next to each other.
    EXPECT_EQ(
        std::min((two.mSides[0] + 8 - two.mSides[1]) % 8, (two.mSides[1] + 8 - two.mSides[0]) % 8),
        1U);
}

TEST(PhaseOutline, SaysSoWhenNoSizeGivesTheLandAskedFor) {
    // Main Streets planned for a reach of 250 m run 1600 m out, and no size up to there gives
    // 2000 ha.
    const Layout four = CircleLayout(std::array<std::size_t, 4>{0, 6, 12, 18}, {});
    const auto tooMuch = CityGrammar::Detail::OutlinePhase(
        four, PlanOn(four, 250.0), {.mLandSquareM = 2000.0 * kHectare, .mSeed = 1, .mPhase = 1});
    ASSERT_FALSE(tooMuch.has_value());
    EXPECT_EQ(tooMuch.error().mCode, CityGrammar::ErrorCode::OutOfRange);
    EXPECT_NE(tooMuch.error().mMessage.find("No size"), std::string::npos);
    // Three tenths of a hectare, less than the least part of any side at half the least depth and
    // than a whole side at the least depth: the search ends at more than kLandWithin over it,
    // which is no size that gives it.
    const std::optional<Layout> village = LaterPhases::Grow(LaterPhases::kFirstPhases[0], 3);
    ASSERT_TRUE(village.has_value());
    const LaterPhases::Later jumps =
        LaterPhases::GrowLater(*village, 3, 0.3 * kHectare, kPlainRowsOutline);
    ASSERT_FALSE(jumps.mOutline.has_value());
    EXPECT_EQ(jumps.mOutline.error().mCode, CityGrammar::ErrorCode::OutOfRange);
    EXPECT_NE(jumps.mOutline.error().mMessage.find("instead of 3000 m²"), std::string::npos);
    // Asked for half a hectare, 2 ha or 10 ha, the same village gives it: half a hectare with the
    // least part of a side, less deep than a part (#302).
    for (const double hectares : {0.5, 2.0, 10.0}) {
        const LaterPhases::Later enough =
            LaterPhases::GrowLater(*village, 3, hectares * kHectare, kPlainRowsOutline);
        ASSERT_TRUE(enough.mOutline.has_value()) << enough.mOutline.error().mMessage;
        EXPECT_NEAR(enough.mOutline->mLandSquareM / (hectares * kHectare), 1.0,
                    CityGrammar::Detail::kLandWithin);
    }
}

TEST(PhaseOutline, BuildsAThinFullRingInABorough) {
    const Layout layout = CircleLayout(std::array<std::size_t, 4>{0, 6, 12, 18}, {});
    const PhaseOutline borough = OutlineOn(layout, 6.0 * kHectare, 1, true);
    EXPECT_TRUE(borough.mIsFullRing);
    EXPECT_LT(borough.mDepthM, kBlockOutline.mLeastDepthM);
    EXPECT_GE(borough.mDepthM, CityGrammar::Detail::kBoroughLeastDepthM);
    const PhaseOutline town = OutlineOn(layout, 6.0 * kHectare, 1, false);
    EXPECT_FALSE(town.mIsFullRing);
}

TEST(PhaseOutline, LetsTheLandBetweenAMainStreetAndItsForkWaitForASideNextToIt) {
    // A fork in the gap of 120 degrees between the Main Streets at 0 and 120 degrees, and the old
    // edge notched at 30 and 90 degrees: both sides there lie nearer the Centre than any other.
    const Layout layout = CircleLayout(std::array<std::size_t, 4>{0, 8, 12, 18}, {},
                                       std::array<std::size_t, 2>{2, 6});
    std::size_t checked = 0;
    std::size_t forkLands = 0;
    for (const double hectares : {3.0, 8.0}) {
        for (std::uint64_t seed = 1; seed <= 24; ++seed) {
            SCOPED_TRACE(std::format("{} ha, seed {}", hectares, seed));
            const LaterPhases::Later later =
                LaterPhases::GrowLater(layout, seed, hectares * kHectare, kBlockOutline);
            ASSERT_TRUE(later.mOutline.has_value()) << later.mOutline.error().mMessage;
            const std::vector<LaterMainStreet>& streets = later.mMainStreets.mStreets;
            const std::size_t count = streets.size();
            const auto isForkLand = [&](std::size_t side) {
                const std::size_t next = (side + 1) % count;
                return streets[side].mForkOf == next || streets[next].mForkOf == side;
            };
            if (later.mOutline->mIsFullRing) {
                ++checked;
                continue;
            }
            const std::size_t first = later.mOutline->mSides.front();
            EXPECT_FALSE(isForkLand(first));
            if (hectares == 3.0) {
                // The first side lies in a notch, as the fork's land beside it does.
                const Direction middle =
                    MiddleOf(streets[first].mAtReach, streets[(first + 1) % count].mAtReach);
                EXPECT_LT(CityGrammar::Detail::RayOutM({}, middle, later.mMainStreets.mOldEdge),
                          70.0);
            }
            // The fork's land is taken only after a side next to it, so that the Phase is never an
            // island.
            const std::vector<std::size_t>& sides = later.mOutline->mSides;
            for (std::size_t k = 0; k < sides.size(); ++k) {
                if (!isForkLand(sides[k])) {
                    continue;
                }
                ++forkLands;
                const auto takenBefore = [&](std::size_t side) {
                    return std::find(sides.begin(), sides.begin() + static_cast<std::ptrdiff_t>(k),
                                     side) != sides.begin() + static_cast<std::ptrdiff_t>(k);
                };
                EXPECT_TRUE(takenBefore((sides[k] + count - 1) % count) ||
                            takenBefore((sides[k] + 1) % count));
            }
            ++checked;
        }
    }
    EXPECT_EQ(checked, 48U);
    // The fork's land was taken in some of the cases, so the check ran.
    EXPECT_GE(forkLands, 1U);
}

TEST(PhaseOutline, TakesNoPartOfASideThatMeetsNoOlderStreet) {
    // The gap of 255 degrees between the Main Streets at 105 and 0 degrees gets three new roads,
    // and the old edge is notched in the middle of it, so that the side there lies nearest the
    // Centre. A small Phase took a part of that side before, beside a new road, whose streets met
    // no older one.
    const Layout layout = CircleLayout(std::array<std::size_t, 2>{0, 7}, {},
                                       std::array<std::size_t, 5>{12, 13, 14, 17, 18});
    const auto isNew = [](const LaterMainStreet& street) {
        return street.mStart == MainStreetStart::NewRoad;
    };
    std::size_t parts = 0;
    for (std::uint64_t seed = 1; seed <= 24; ++seed) {
        SCOPED_TRACE(std::format("seed {}", seed));
        const LaterPhases::Later later =
            LaterPhases::GrowLater(layout, seed, 1.5 * kHectare, kBlockOutline);
        ASSERT_TRUE(later.mOutline.has_value()) << later.mOutline.error().mMessage;
        const std::vector<LaterMainStreet>& streets = later.mMainStreets.mStreets;
        ASSERT_GE(std::ranges::count_if(streets, isNew), 2);
        bool meets = false;
        for (std::size_t i = 0; i < streets.size(); ++i) {
            meets = meets || (later.mOutline->mStreetOf[i].has_value() && !isNew(streets[i]));
        }
        EXPECT_TRUE(meets);
        parts += later.mOutline->mPart.has_value() ? 1U : 0U;
    }
    EXPECT_GE(parts, 12U);
}

// The cases below each broke a check before, with some of the seeds; OutlineOn asserts them all.
// They go through many seeds, so that a change to the random values doesn't leave them untested.

TEST(PhaseOutline, TakesAWholeSideLessDeepWhereNoPartOfOneGivesTheLand) {
    // On top of a first later Phase, with some seeds the least part of a side gives more than
    // kLandWithin over the land asked for, and the whole side at a depth under kPartDepth of the
    // least gives it.
    const Layout three = CircleLayout(std::array<std::size_t, 3>{0, 8, 16}, {});
    const Layout two = CircleLayout(std::array<std::size_t, 2>{0, 8}, {});
    for (const Layout* circle : {&three, &two}) {
        std::size_t wholeSides = 0;
        for (std::uint64_t seed = 1; seed <= kManyCircleSeeds; ++seed) {
            SCOPED_TRACE(std::format("{} Main Streets, seed {}", circle == &three ? 3 : 2, seed));
            const LaterPhases::Later first =
                LaterPhases::GrowLater(*circle, seed, 10.0 * kHectare, kPlainRowsOutline);
            if (!first.mOutline.has_value()) {
                continue;
            }
            const PhaseOutline outline = OutlineOn(LaterPhases::WithPhase(*circle, *first.mOutline),
                                                   2.0 * kHectare, seed, false, kPlainRowsOutline);
            if (outline.mSides.size() == 1 && !outline.mPart.has_value() &&
                outline.mDepthM < kPlainRowsOutline.mLeastDepthM) {
                ++wholeSides;
            }
        }
        EXPECT_GE(wholeSides, 1U);
    }
}

TEST(PhaseOutline, TakesNoWholeSideUnderHalfTheLeastDepth) {
    // How deep a whole side has to be for the land doesn't depend on the least depth. So the least
    // depth is set to just under and just over what makes that kWholeSideDepth of it: with some
    // seeds no part of the side gives the land there, and only the whole side is left.
    const Layout three = CircleLayout(std::array<std::size_t, 3>{0, 8, 16}, {});
    const Layout two = CircleLayout(std::array<std::size_t, 2>{0, 8}, {});
    const double squareM = 2.0 * kHectare;
    std::size_t checked = 0;
    for (const Layout* circle : {&three, &two}) {
        for (std::uint64_t seed = 1; seed <= kManyCircleSeeds; ++seed) {
            SCOPED_TRACE(std::format("{} Main Streets, seed {}", circle == &three ? 3 : 2, seed));
            const LaterPhases::Later first =
                LaterPhases::GrowLater(*circle, seed, 10.0 * kHectare, kPlainRowsOutline);
            if (!first.mOutline.has_value()) {
                continue;
            }
            const Layout second = LaterPhases::WithPhase(*circle, *first.mOutline);
            const auto withLeastDepth = [&](double leastDepthM) {
                OutlineValues values = kPlainRowsOutline;
                values.mLeastDepthM = leastDepthM;
                return LaterPhases::GrowLater(second, seed, squareM, values).mOutline;
            };
            const auto isWholeSide = [](const CityGrammar::Result<PhaseOutline>& outline) {
                return outline.has_value() && outline->mSides.size() == 1 &&
                       !outline->mPart.has_value();
            };
            // With a least depth this small, one whole side is deep enough.
            const auto side = withLeastDepth(20.0);
            if (!isWholeSide(side)) {
                continue;
            }
            const double edgeM = side->mDepthM / CityGrammar::Detail::kWholeSideDepth;
            const auto tooThin = withLeastDepth(edgeM + 0.1);
            if (tooThin.has_value()) {
                // A part of the side gives the land there, or the whole side at the depth of a
                // part gives hardly more than asked.
                continue;
            }
            EXPECT_EQ(tooThin.error().mCode, CityGrammar::ErrorCode::OutOfRange);
            // No size gives the land: the search ends past it, or at the whole side too thin.
            const std::string& message = tooThin.error().mMessage;
            EXPECT_NE(message.find("No size"), std::string::npos);
            EXPECT_TRUE(message.find("instead of 20000 m²") != std::string::npos ||
                        message.find("a whole side only") != std::string::npos)
                << message;
            const auto deepEnough = withLeastDepth(edgeM - 0.1);
            ASSERT_TRUE(isWholeSide(deepEnough));
            EXPECT_EQ(deepEnough->mDepthM, side->mDepthM);
            ++checked;
        }
    }
    EXPECT_GE(checked, 3U);
}

TEST(PhaseOutline, KeepsItsChecksWhereForksPartOnTheRoadsThroughTheFields) {
    // Forks that parted between the points of a road through the fields, or near the reach.
    const Layout three = CircleLayout(std::array<std::size_t, 3>{0, 8, 16}, {});
    const Layout turned = CircleLayout(std::array<std::size_t, 3>{0, 7, 15}, {});
    const Layout others = CircleLayout(std::array<std::size_t, 3>{2, 9, 17}, {});
    const Layout two = CircleLayout(std::array<std::size_t, 2>{0, 8}, {});
    for (const auto& [name, layout, hectares, values] :
         {std::tuple{"three", &three, 8.0, kBlockOutline},
          std::tuple{"turned", &turned, 5.0, kPlainRowsOutline},
          std::tuple{"others", &others, 5.0, kPlainRowsOutline},
          std::tuple{"two", &two, 5.0, kPlainRowsOutline}}) {
        for (std::uint64_t seed = 1; seed <= kCircleSeeds; ++seed) {
            SCOPED_TRACE(std::format("{}, seed {}, {} ha", name, seed, hectares));
            OutlineOn(*layout, hectares * kHectare, seed, false, values);
        }
    }
}

TEST(PhaseOutline, KeepsItsChecksOnAPhaseWithAFork) {
    // A later Phase on the circle with a fork, and the next one on top of it. With 2 ha the fork
    // of the next may be built without the Main Street it parts from, which is then built up to
    // the fork. With 40 ha an edge moved out where it crossed the border would have crossed its
    // own Main Street with some seeds, and an edge along a Main Street left out a point of it
    // between its ends.
    const Layout circle = CircleLayout(std::array<std::size_t, 3>{0, 8, 16}, {});
    std::size_t checked = 0;
    std::size_t checkedSmall = 0;
    for (std::uint64_t seed = 1; seed <= kCircleSeeds; ++seed) {
        for (const OutlineValues& values : {kPlainRowsOutline, kBlockOutline}) {
            const bool isRows = values.mBorderWidthM == kPlainRowsOutline.mBorderWidthM;
            SCOPED_TRACE(std::format("seed {}, {}", seed, isRows ? "plain_rows" : "blocks"));
            const LaterPhases::Later first =
                LaterPhases::GrowLater(circle, seed, 10.0 * kHectare, values);
            if (!first.mOutline.has_value()) {
                // With a few seeds no size of the first gives 10 ha.
                continue;
            }
            const Layout second = LaterPhases::WithPhase(circle, *first.mOutline);
            if (isRows) {
                // With a few seeds the whole side would be under kWholeSideDepth of the least.
                if (LaterPhases::GrowLater(second, seed, 2.0 * kHectare, values)
                        .mOutline.has_value()) {
                    OutlineOn(second, 2.0 * kHectare, seed, false, values);
                    ++checkedSmall;
                }
            }
            OutlineOn(second, 40.0 * kHectare, seed, false, values);
            ++checked;
        }
    }
    EXPECT_GE(checked, 2 * kCircleSeeds * 9 / 10);
    EXPECT_GE(checkedSmall, kCircleSeeds * 9 / 10);
}

TEST(PhaseOutline, RunsTheBorderRoundAnOlderStreetThatLeavesTheOldEdgeBeforeItsMainStreetStarts) {
    // The old edge notched between 45 and 60 degrees, and a Main Street that runs out through the
    // notch, back in and out again at 20 degrees, where its later Main Street starts. Its part in
    // the notch lies outside the old edge, and the land keeps off it.
    Layout layout =
        CircleLayout(std::array<std::size_t, 2>{8, 16}, {}, std::array<std::size_t, 2>{3, 4});
    const auto at = [](double degrees, double metres) {
        const double angle = degrees * std::numbers::pi / 180.0;
        return CityGrammar::Detail::ToGrid(
            PointM{metres * std::cos(angle), metres * std::sin(angle)});
    };
    layout.mStreets.push_back({.mCentreLine = {CityGrammar::Detail::GridPoint{}, at(52.5, 70.0),
                                               at(20.0, 80.0), at(20.0, 160.0), at(20.0, 300.0)},
                               .mHalfWidthGu = CityGrammar::Detail::MetresToGu(6.0),
                               .mIsMainStreet = true});
    for (const OutlineValues& values : {kBlockOutline, kPlainRowsOutline}) {
        for (const double hectares : {2.0, 10.0}) {
            SCOPED_TRACE(std::format("{} ha", hectares));
            OutlineOn(layout, hectares * kHectare, 1, false, values);
        }
    }
}

TEST(PhaseOutline, RunsTheBorderStraightThroughTheEndOfAnOlderStreetInFrontOfItsCorner) {
    // The old edge dented at 45 degrees, where the border street has a corner that points inwards,
    // and a lane that ends 2 m beyond that corner and 1 m beside it. The border street bends out
    // through the lane's end. Through the corner as well, it would turn back on the lane's land,
    // and the corner of the land of the streets there would reach over the old edge (#302).
    const std::array<std::size_t, 1> dent = {3};
    for (const bool isMainStreet : {false, true}) {
        SCOPED_TRACE(isMainStreet ? "a Main Street goes on from the lane" : "the lane ends there");
        // With gaps of 120 degrees, the lane in the middle of one runs on as a Main Street.
        Layout layout =
            isMainStreet ? CircleLayout(std::array<std::size_t, 3>{0, 8, 16}, {}, dent, 90.0)
                         : CircleLayout(std::array<std::size_t, 4>{0, 6, 12, 18}, {}, dent, 90.0);
        const Direction out = CityGrammar::Detail::DirectionRoundCircle(3);
        const Direction aside = CityGrammar::Detail::DirectionRoundCircle(9);
        const auto at = [&](double outM) {
            return CityGrammar::Detail::ToGrid(Moved(Moved({}, out, outM), aside, 1.0));
        };
        layout.mStreets.push_back({.mCentreLine = {at(50.0), at(97.0)},
                                   .mHalfWidthGu = CityGrammar::Detail::MetresToGu(4.0),
                                   .mIsMainStreet = false});
        const CityGrammar::Detail::GridPoint end = layout.mStreets.back().mCentreLine.back();
        const PhaseOutline outline =
            OutlineOn(layout, 40.0 * kHectare, 1, false, kPlainRowsOutline);
        // The points of the border street next to the lane's end.
        std::vector<PointM> beside;
        for (const LaterPhases::Street& street : outline.mStreets) {
            const CityGrammar::Detail::Path& line = street.mCentreLine;
            for (std::size_t i = 0; i < line.size() && !street.mIsMainStreet; ++i) {
                if (line[i] == end && i > 0) {
                    beside.push_back(ToMetres(line[i - 1]));
                }
                if (line[i] == end && i + 1 < line.size()) {
                    beside.push_back(ToMetres(line[i + 1]));
                }
            }
        }
        ASSERT_EQ(beside.size(), 2U);
        const PointM endM = ToMetres(end);
        EXPECT_LT(DistanceBetweenM(
                      endM, CityGrammar::Detail::NearestOnSegment(endM, beside[0], beside[1])),
                  0.01);
    }
}

namespace {

// `layout` with a lane of half the width `halfM` that runs from 50 m to `endM` from the Centre,
// `asideM` to the left of the way `out`.
void AddLane(Layout& layout, const Direction& out, double asideM, double endM, double halfM) {
    const Direction left = CityGrammar::Detail::LeftOf(out);
    const auto at = [&](double outM) {
        return CityGrammar::Detail::ToGrid(Moved(Moved({}, out, outM), left, asideM));
    };
    layout.mStreets.push_back({.mCentreLine = {at(50.0), at(endM)},
                               .mHalfWidthGu = CityGrammar::Detail::MetresToGu(halfM),
                               .mIsMainStreet = false});
}

} // namespace

TEST(PhaseOutline, LeavesNoCornerOfTheBorderJustBehindTheEndOfAnOlderStreetThatEndsBeyondIt) {
    // A lane that ends 2 m beyond a corner of the border street, about 108 m from the Centre due
    // north, and 1 m beside it. The border street bends out through its end, and no line from the
    // next corners through the end meets the edge beyond it, so the border street kept the corner
    // and ran on to the end and back: the land of the streets between that short bend and the
    // lane reached onto the older Block beside the lane (#365, random-29 of the list of 200).
    for (const double asideM : {-1.0, 1.0}) {
        SCOPED_TRACE(std::format("{} m to the left", asideM));
        Layout layout = CircleLayout(std::array<std::size_t, 3>{0, 8, 16}, {});
        AddLane(layout, DirectionRoundCircle(6), asideM, 110.0, 3.0);
        const CityGrammar::Detail::Street& lane = layout.mStreets.back();
        const CityGrammar::Detail::GridPoint end = lane.mCentreLine.back();
        const PhaseOutline outline = OutlineOn(layout, 40.0 * kHectare);
        ASSERT_TRUE(outline.mIsFullRing);
        std::size_t through = 0;
        for (const LaterPhases::Street& street : outline.mStreets) {
            const CityGrammar::Detail::Path& line = street.mCentreLine;
            const auto at = std::ranges::find(line, end);
            if (street.mIsMainStreet || at == line.end()) {
                continue;
            }
            ++through;
            // No other point of the border street lies within half the lane's width of its end.
            for (const CityGrammar::Detail::GridPoint& point : line) {
                EXPECT_TRUE(point == end || DistanceBetweenM(ToMetres(point), ToMetres(end)) >
                                                CityGrammar::Detail::GuToMetres(lane.mHalfWidthGu));
            }
        }
        EXPECT_GE(through, 1U);
    }
}

TEST(PhaseOutline, LeavesNoSharpNotchOfTheBorderTowardsTheOldLandNextToTheEndOfAnOlderStreet) {
    // The old edge dented to 55 m from the Centre, and a lane that ends 16 m beyond the edge on one
    // side of the dent, so that the border street bends out through its end. From there it ran
    // back to its corner in the dent and out again at a sharp angle, in a notch less deep than
    // half its width, and the mitre of its land there reached far onto the old land (#365,
    // Settlements of the list of 200). Now it runs from the end straight on.
    for (const auto& [first, share] :
         {std::pair{std::size_t{2}, 0.6}, std::pair{std::size_t{3}, 0.4}}) {
        SCOPED_TRACE(std::format("on the edge from step {}", first));
        constexpr double kDentM = 55.0;
        Layout layout = CircleLayout(std::array<std::size_t, 4>{0, 6, 12, 18}, {},
                                     std::array<std::size_t, 1>{3}, kDentM);
        const auto corner = [](std::size_t step) {
            return Moved({}, DirectionRoundCircle(step),
                         step == 3 ? kDentM : LaterPhases::kRadiusM);
        };
        const Direction left = CityGrammar::Detail::LeftOf(
            CityGrammar::Detail::DirectionFrom(corner(first), corner(first + 1)));
        const PointM on = CityGrammar::Detail::Between(corner(first), corner(first + 1), share);
        layout.mStreets.push_back(
            {.mCentreLine = {CityGrammar::Detail::ToGrid(Moved(on, left, 30.0)),
                             CityGrammar::Detail::ToGrid(Moved(on, left, -16.0))},
             .mHalfWidthGu = CityGrammar::Detail::MetresToGu(4.0),
             .mIsMainStreet = false});
        const PhaseOutline outline = OutlineOn(layout, 40.0 * kHectare);
        ASSERT_TRUE(outline.mIsFullRing);
        // The land of no border street covers more of the old land than a building may have on the
        // land of the streets; with the notch, one covered 7.9 m².
        const CityGrammar::Detail::Ring edge = CityGrammar::Detail::OldEdgeOf(layout);
        std::size_t border = 0;
        for (const CityGrammar::Detail::Street& street : outline.mStreets) {
            if (street.mIsMainStreet) {
                continue;
            }
            ++border;
            const std::optional<CityGrammar::Detail::Rings> land =
                CityGrammar::Detail::StreetLand(std::span(&street, 1));
            ASSERT_TRUE(land.has_value());
            const std::optional<CityGrammar::Detail::Int128> common =
                CityGrammar::Detail::TwiceSquareGuOnLand(edge, *land);
            ASSERT_TRUE(common.has_value());
            EXPECT_FALSE(CityGrammar::Detail::SquareMetresToTwiceArea(
                             CityGrammar::Detail::kMaxBuildingOnLandSquareM) < *common);
        }
        EXPECT_EQ(border, 4U);
    }
}

TEST(PhaseOutline, RunsTheBorderThroughTheEndsOfOlderStreetsBesideOneCornerInTheirOrder) {
    // The old edge dented at 45 degrees, where the border street has a corner that points inwards,
    // and three lanes that end 2 m beyond it: one 0.3 m beside the line through the corner, and
    // one 2 m to either side. The border street bends out through all three ends, and through
    // those of the outer lanes straight on, so the corner goes. The place along the border street
    // of the outer lane on the side of the middle one moved to the corner, past the place of the
    // middle lane's end, and the border street ran to the middle end and back across the outer
    // lane (#365, random-14 of the list of 200).
    const std::array<std::size_t, 1> dent = {3};
    for (const double middleM : {-0.3, 0.3}) {
        SCOPED_TRACE(std::format("the middle lane {} m to the left", middleM));
        Layout layout = CircleLayout(std::array<std::size_t, 4>{0, 6, 12, 18}, {}, dent, 90.0);
        AddLane(layout, DirectionRoundCircle(3), middleM, 97.0, 3.0);
        AddLane(layout, DirectionRoundCircle(3), -2.0, 97.0, 4.0);
        AddLane(layout, DirectionRoundCircle(3), 2.0, 97.0, 4.0);
        // OutlineOn fails when the centre lines meet other than at points both hold, or a ring of
        // a side isn't simple.
        const PhaseOutline outline =
            OutlineOn(layout, 40.0 * kHectare, 1, false, kPlainRowsOutline);
        EXPECT_TRUE(outline.mIsFullRing);
    }
}

TEST(PhaseOutline, LeadsNoOlderStreetsOnThatTogetherCoverAnOlderBuilding) {
    // Two lanes 8 m apart that end at the old edge, and an older building between them where they
    // are led on to the border street, which the land of each of them covers 0.75 m² of. Led on
    // together they cover more than 1 m² of it: so wide streets beside an older road were led on
    // over the corner of an older Block beside their ends (#365, random-32 of the list of 200).
    const Direction out = DirectionRoundCircle(2);
    const Direction left = CityGrammar::Detail::LeftOf(out);
    Layout layout = CircleLayout(std::array<std::size_t, 4>{0, 6, 12, 18}, {});
    AddLane(layout, out, 0.0, LaterPhases::kRadiusM, 3.0);
    AddLane(layout, out, 8.0, LaterPhases::kRadiusM, 3.0);
    const CityGrammar::Detail::GridPoint end = layout.mStreets.back().mCentreLine.back();
    const PhaseOutline without = OutlineOn(layout, 40.0 * kHectare);
    ASSERT_EQ(without.mLedOn.size(), 2U);
    const auto led = std::ranges::find_if(without.mLedOn, [&](const auto& street) {
        return street.mCentreLine.front() == layout.mStreets[4].mCentreLine.back();
    });
    ASSERT_NE(led, without.mLedOn.end());
    // The middle of the first lane's led-on street, and the building beside it, 3 m wide across
    // the gap between the lanes, 2.5 m to 5.5 m to the left, and 1.5 m deep.
    const PointM middle = CityGrammar::Detail::Between(ToMetres(led->mCentreLine.front()),
                                                       ToMetres(led->mCentreLine.back()), 0.5);
    const auto at = [&](double alongM, double asideM) {
        return CityGrammar::Detail::ToGrid(Moved(Moved(middle, out, alongM), left, asideM));
    };
    // A building from `fromM` to `toM` to the left, 1.5 m deep, its ring canonical.
    const auto building = [&](double fromM, double toM) {
        CityGrammar::Detail::Rings rings = {
            {at(-0.75, fromM), at(0.75, fromM), at(0.75, toM), at(-0.75, toM)}};
        CityGrammar::Detail::MakeCanonical(rings);
        return CityGrammar::Detail::Footprint{.mOutline = rings.front()};
    };
    layout.mFootprints.push_back(building(2.5, 5.5));
    const PhaseOutline with = OutlineOn(layout, 40.0 * kHectare);
    EXPECT_TRUE(with.mLedOn.empty());
    // With a building as wide, but beside one lane alone, the other lane is still led on.
    layout.mFootprints.back() = building(1.0, 4.0);
    const PhaseOutline beside = OutlineOn(layout, 40.0 * kHectare);
    ASSERT_EQ(beside.mLedOn.size(), 1U);
    EXPECT_EQ(beside.mLedOn.front().mCentreLine.front(), end);
}

TEST(PhaseOutline, LeadsNoOlderStreetOnAcrossAMainStreet) {
    // A lane in the middle of the gap between two Main Streets, which runs on as a Main Street,
    // and another lane that ends at the old edge 8 m beside it and heads towards it. Led on, the
    // other lane would cross the Main Street beyond the old edge, which no older street holds
    // (#365, example-4-seed-113 of the list of 200). Heading less steeply towards it, it is led
    // on.
    for (const auto& [sideShare, ledOn] : {std::pair{2.0, 0U}, std::pair{1.0, 1U}}) {
        SCOPED_TRACE(std::format("{} to the side", sideShare));
        Layout layout =
            CircleLayout(std::array<std::size_t, 2>{0, 12}, std::array<std::size_t, 1>{7});
        const PointM end = CityGrammar::Detail::Between(
            Moved({}, DirectionRoundCircle(7), LaterPhases::kRadiusM),
            Moved({}, DirectionRoundCircle(8), LaterPhases::kRadiusM), 0.3);
        const Direction out = DirectionRoundCircle(8);
        const PointM from =
            Moved(Moved(end, out, -40.0), CityGrammar::Detail::LeftOf(out), 40.0 * sideShare);
        layout.mStreets.push_back(
            {.mCentreLine = {CityGrammar::Detail::ToGrid(from), CityGrammar::Detail::ToGrid(end)},
             .mHalfWidthGu = CityGrammar::Detail::MetresToGu(3.0),
             .mIsMainStreet = false});
        const PhaseOutline outline = OutlineOn(layout, 40.0 * kHectare);
        // The lane in the middle of the gap runs on as a Main Street, so it isn't led on.
        ASSERT_EQ(outline.mLedOn.size(), ledOn);
        for (const CityGrammar::Detail::Street& led : outline.mLedOn) {
            EXPECT_EQ(led.mCentreLine.front(), layout.mStreets.back().mCentreLine.back());
        }
    }
}

// ---- The circles of #302

namespace {

// The land that the later Phases on the circles ask for, in hectares.
constexpr std::array<double, 6> kCircleHectares = {2.0, 3.0, 5.0, 8.0, 10.0, 40.0};

// The land of the first later Phases under a second one on the circles, in hectares: with both
// columns of values, and with plain rows only.
constexpr double kUnderHectares = 10.0;
constexpr double kUnderRowsHectares = 3.0;

// How many later Phases CircleMistakes checks for each seed: each land asked for, with blocks
// alone and on top of kUnderHectares, with plain rows alone and on top of both.
constexpr std::size_t kCircleCasesPerSeed = kCircleHectares.size() * 5;

// What is wrong with the later Phases on the circle with Main Streets at `mainSteps` of 15
// degrees, for `seed`, as MistakesOf in the section below does it; `checked` counts them.
std::vector<std::string> CircleMistakes(std::span<const std::size_t> mainSteps, std::uint64_t seed,
                                        std::size_t& checked) {
    const Layout circle = CircleLayout(mainSteps, {});
    std::vector<std::string> mistakes;
    for (const OutlineValues& values : {kBlockOutline, kPlainRowsOutline}) {
        const bool isRows = values.mBorderWidthM < 12.0;
        std::vector<double> unders = {0.0, kUnderHectares};
        if (isRows) {
            unders.push_back(kUnderRowsHectares);
        }
        for (const double under : unders) {
            std::optional<Layout> layout = circle;
            if (under > 0.0) {
                const LaterPhases::Later first =
                    LaterPhases::GrowLater(circle, seed, under * kHectare, values);
                layout = first.mOutline.has_value()
                             ? std::optional(LaterPhases::WithPhase(circle, *first.mOutline))
                             : std::nullopt;
            }
            for (const double hectares : kCircleHectares) {
                ++checked;
                const std::string name =
                    std::format("seed {} {} {} ha{}", seed, isRows ? "plain_rows" : "blocks",
                                hectares, under > 0.0 ? std::format(" on {} ha", under) : "");
                if (!layout.has_value()) {
                    mistakes.push_back(name + ": no size of the first later Phase gives its land");
                    continue;
                }
                const LaterPhases::Later later =
                    LaterPhases::GrowLater(*layout, seed, hectares * kHectare, values);
                if (!later.mOutline.has_value()) {
                    mistakes.push_back(
                        std::format("{}: {}", name, later.mOutline.error().mMessage));
                    continue;
                }
                for (const std::string& mistake :
                     LaterPhases::OutlineMistakes(*layout, later.mMainStreets, *later.mOutline,
                                                  hectares * kHectare, values)) {
                    mistakes.push_back(std::format("{}: {}", name, mistake));
                }
            }
        }
    }
    return mistakes;
}

// Checks every later Phase on the circle with Main Streets at `mainSteps` for seeds 1 to
// kManyCircleSeeds, on several threads.
void CheckCircle(std::span<const std::size_t> mainSteps) {
    std::vector<std::vector<std::string>> mistakes(kManyCircleSeeds);
    std::vector<std::size_t> checked(kManyCircleSeeds, 0);
    std::vector<std::thread> threads;
    constexpr std::uint64_t kThreads = 8;
    for (std::uint64_t task = 0; task < kThreads; ++task) {
        threads.emplace_back([&, task] {
            for (std::uint64_t seed = task; seed < kManyCircleSeeds; seed += kThreads) {
                mistakes[seed] = CircleMistakes(mainSteps, seed + 1, checked[seed]);
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    std::size_t all = 0;
    for (std::uint64_t seed = 0; seed < kManyCircleSeeds; ++seed) {
        all += checked[seed];
        for (const std::string& mistake : mistakes[seed]) {
            ADD_FAILURE() << mistake;
        }
    }
    EXPECT_EQ(all, kManyCircleSeeds * kCircleCasesPerSeed);
}

} // namespace

// The circles that #302 scanned. Before, some later Phases on them gave no size where the land
// jumped past what was asked for, or an outline in two pieces where the edge crossed the border
// street round an older Phase in front of the side.

TEST(PhaseOutline, KeepsItsChecksOnTheCircleWithThreeMainStreetsForManySeeds) {
    CheckCircle(std::array<std::size_t, 3>{0, 8, 16});
}

TEST(PhaseOutline, KeepsItsChecksOnTheCircleWithThreeMainStreetsTurned15DegreesForManySeeds) {
    CheckCircle(std::array<std::size_t, 3>{0, 7, 15});
}

TEST(PhaseOutline, KeepsItsChecksOnTheCircleWithThreeMainStreetsTurned30DegreesForManySeeds) {
    CheckCircle(std::array<std::size_t, 3>{2, 9, 17});
}

TEST(PhaseOutline, KeepsItsChecksOnTheCircleWithTwoMainStreetsForManySeeds) {
    CheckCircle(std::array<std::size_t, 2>{0, 8});
}

TEST(PhaseOutline, KeepsItsChecksOnTheCircleWithFourMainStreetsForManySeeds) {
    CheckCircle(std::array<std::size_t, 4>{0, 6, 12, 18});
}

namespace {

// Whether a fork beside a side of `later` turns past the direction of a point of that side's edge
// between the reach of the outline and the furthest that a tip lies for it.
bool AForkTurnsPastAnEdgePoint(const LaterPhases::Later& later) {
    const PhaseOutline& outline = *later.mOutline;
    const std::vector<LaterMainStreet>& streets = later.mMainStreets.mStreets;
    const PointM centre = ToMetres(later.mMainStreets.mCentre);
    const double furthestM = outline.mReachM * (1.0 + CityGrammar::Detail::kTipsFurther) *
                             (1.0 + CityGrammar::Detail::kEdgeMoves);
    // On which side of `direction` the way of `street` lies, `reachM` from the Centre.
    const auto sideOf = [&](const LaterMainStreet& street, const Direction& direction,
                            double reachM) {
        const PointM at = LaterPhases::PointAtReach(street.mWay, centre, reachM);
        return (direction.mEast * (at.mNorthM - centre.mNorthM)) -
                   (direction.mNorth * (at.mEastM - centre.mEastM)) >
               0.0;
    };
    return std::ranges::any_of(outline.mSides, [&](std::size_t side) {
        return std::ranges::any_of(
            std::array<std::size_t, 2>{side, (side + 1) % streets.size()}, [&](std::size_t at) {
                return streets[at].mStart == MainStreetStart::Fork &&
                       std::ranges::any_of(
                           outline.mEdgeDirections[side], [&](const Direction& direction) {
                               return sideOf(streets[at], direction, outline.mReachM) !=
                                      sideOf(streets[at], direction, furthestM);
                           });
            });
    });
}

} // namespace

TEST(PhaseOutline, KeepsItsChecksWhereAMainStreetHasTwoForksOnOneSide) {
    // With 250 ha the gaps between a Main Street and its fork are too wide as well. Filling them
    // may straighten a fork, or its Main Street further out, which mustn't lay one onto the other.
    const Layout three = CircleLayout(std::array<std::size_t, 3>{0, 8, 16}, {});
    const Layout turned = CircleLayout(std::array<std::size_t, 3>{0, 7, 15}, {});
    const Layout others = CircleLayout(std::array<std::size_t, 3>{2, 9, 17}, {});
    const Layout four = CircleLayout(std::array<std::size_t, 4>{0, 6, 12, 18}, {});
    for (const auto& [name, layout] : {std::pair{"three", &three}, std::pair{"turned", &turned},
                                       std::pair{"others", &others}, std::pair{"four", &four}}) {
        std::size_t twoForks = 0;
        for (std::uint64_t seed = 1; seed <= kCircleSeeds; ++seed) {
            SCOPED_TRACE(std::format("{}, seed {}", name, seed));
            OutlineOn(*layout, 250.0 * kHectare, seed, false, kPlainRowsOutline);
            const std::vector<LaterMainStreet> streets =
                LaterPhases::GrowLater(*layout, seed, 250.0 * kHectare, kPlainRowsOutline)
                    .mMainStreets.mStreets;
            for (std::size_t i = 0; i < streets.size(); ++i) {
                const LaterMainStreet& next = streets[(i + 1) % streets.size()];
                if (streets[i].mForkOf.has_value() && streets[i].mForkOf == next.mForkOf) {
                    ++twoForks;
                }
            }
        }
        EXPECT_GE(twoForks, 1U) << name;
    }
}

TEST(PhaseOutline, GivesTheLandBesideAForkThatTurnsAcrossItsSide) {
    // Cases of #302: 10 ha on the circle, beside a fork whose tip turned past a point of the edge
    // as the reach grew, so that the point dropped out and the land jumped by thousands of square
    // metres. The point now fades into the edge.
    struct Case {
        std::array<std::size_t, 3> mSteps;
        std::uint64_t mSeed;
        bool mIsRows;
    };
    for (const Case& one :
         {Case{{0, 8, 16}, 6, false}, Case{{0, 8, 16}, 39, false}, Case{{0, 8, 16}, 41, false},
          Case{{0, 8, 16}, 41, true}, Case{{0, 7, 15}, 24, false}, Case{{0, 7, 15}, 53, true},
          Case{{2, 9, 17}, 24, false}, Case{{2, 9, 17}, 38, false}, Case{{2, 9, 17}, 53, true}}) {
        SCOPED_TRACE(std::format("steps {}, seed {}", one.mSteps[0], one.mSeed));
        const Layout circle = CircleLayout(one.mSteps, {});
        const OutlineValues& values = one.mIsRows ? kPlainRowsOutline : kBlockOutline;
        OutlineOn(circle, 10.0 * kHectare, one.mSeed, false, values);
        // The case is still about such a fork.
        const LaterPhases::Later later =
            LaterPhases::GrowLater(circle, one.mSeed, 10.0 * kHectare, values);
        ASSERT_TRUE(later.mOutline.has_value());
        EXPECT_TRUE(AForkTurnsPastAnEdgePoint(later));
    }
}

TEST(LaterMainStreets, PartTwoForksWithAGapBetweenThemAtOnePointOrWellApart) {
    // Two Main Streets on a circle, planned so far out that gaps between a Main Street and its
    // fork get a fork too. Beyond the road through the fields, which ends at 300 m, two of them
    // could part a few metres apart; on it they part at a point of the road.
    const Layout layout = CircleLayout(std::array<std::size_t, 2>{0, 8}, {});
    std::size_t atOnePoint = 0;
    for (std::uint64_t seed = 1; seed <= kManyCircleSeeds; ++seed) {
        SCOPED_TRACE(std::format("seed {}", seed));
        const LaterMainStreets planned = PlanOn(layout, 900.0, seed);
        EXPECT_EQ(LaterPhases::GapMistake(planned), "");
        const std::vector<LaterMainStreet>& streets = planned.mStreets;
        for (std::size_t i = 0; i < streets.size(); ++i) {
            const LaterMainStreet& one = streets[i];
            const LaterMainStreet& next = streets[(i + 1) % streets.size()];
            if (!one.mForkOf.has_value() || one.mForkOf != next.mForkOf) {
                continue;
            }
            if (one.mWay.front() == next.mWay.front()) {
                ++atOnePoint;
                continue;
            }
            EXPECT_GE(DistanceBetweenM(ToMetres(one.mWay.front()), ToMetres(next.mWay.front())),
                      CityGrammar::Detail::kForksApartM);
        }
    }
    EXPECT_GE(atOnePoint, 1U);
}

TEST(LaterMainStreets, NeverRunTwoAlongTheSameRoad) {
    // Cases of #302: 150 ha on top of a first later Phase of a village of 150. A fork and its Main
    // Street were both straightened from the point where they part, and two forks of one Main
    // Street parted 2 cm apart, so that two ran along the same road, and the side between them
    // had no land.
    for (const std::uint64_t seed : {30U, 47U}) {
        for (const OutlineValues& values : {kBlockOutline, kPlainRowsOutline}) {
            SCOPED_TRACE(std::format("seed {}", seed));
            const std::optional<Layout> village =
                LaterPhases::Grow(LaterPhases::kFirstPhases[0], seed);
            ASSERT_TRUE(village.has_value());
            const LaterPhases::Later first =
                LaterPhases::GrowLater(*village, seed, 10.0 * kHectare, values);
            ASSERT_TRUE(first.mOutline.has_value());
            const Layout second = LaterPhases::WithPhase(*village, *first.mOutline);
            OutlineOn(second, 150.0 * kHectare, seed, false, values);
            const LaterMainStreets planned =
                LaterPhases::GrowLater(second, seed, 150.0 * kHectare, values).mMainStreets;
            EXPECT_FALSE(LaterPhases::WaysCross(planned));
            const std::vector<LaterMainStreet>& streets = planned.mStreets;
            // The case is still about crossings that are fixed beside a fork.
            EXPECT_TRUE(std::ranges::any_of(streets, [&](const LaterMainStreet& fork) {
                return fork.mForkOf.has_value() &&
                       (fork.mStraightOut || streets[*fork.mForkOf].mStraightOut);
            }));
            // At the reach too, each runs along a road of its own.
            for (const LaterMainStreet& fork : streets) {
                if (fork.mForkOf.has_value()) {
                    const PointM centre = ToMetres(planned.mCentre);
                    EXPECT_GT(DistanceBetweenM(
                                  LaterPhases::PointAtReach(fork.mWay, centre, planned.mReachM),
                                  LaterPhases::PointAtReach(streets[*fork.mForkOf].mWay, centre,
                                                            planned.mReachM)),
                              CityGrammar::Detail::kSameExitM);
                }
            }
            for (std::size_t i = 0; i < streets.size(); ++i) {
                for (std::size_t j = i + 1; j < streets.size(); ++j) {
                    const CityGrammar::Detail::Path& a = streets[i].mWay;
                    const CityGrammar::Detail::Path& b = streets[j].mWay;
                    for (std::size_t p = 0; p + 1 < a.size(); ++p) {
                        for (std::size_t q = 0; q + 1 < b.size(); ++q) {
                            EXPECT_FALSE(a[p] == b[q] && a[p + 1] == b[q + 1])
                                << "Main Streets " << i << " and " << j << " share a segment";
                        }
                    }
                }
            }
        }
    }
}

// ---- First Phases of Make a Settlement

namespace {

// How many seeds each first Phase is grown with.
constexpr std::uint64_t kSeeds = 100;

// The land the later Phases ask for, in hectares.
constexpr std::array<double, 4> kAskedHectares = {2.0, 10.0, 40.0, 150.0};

// The land of the first later Phase under a second one, in hectares.
constexpr double kFirstLaterHectares = 10.0;

// The land of the later Phases that are also asked for 1 % more, in hectares: on the first Phase,
// with kBlockOutline.
constexpr std::array<double, 2> kOnePercentMoreHectares = {10.0, 40.0};

// What one later Phase gave.
struct Outcome {
    std::vector<std::string> mMistakes = {};
    LaterPhases::Later mLater = {};
};

// How many later Phases were asked for 1 % more land, and how many of them kept their sides and
// the directions along their edge.
struct OnePercentMore {
    std::size_t mCases = 0;
    std::size_t mSame = 0;
};

Outcome Check(const Layout& layout, std::uint64_t seed, double squareM,
              const OutlineValues& values) {
    Outcome outcome{.mLater = LaterPhases::GrowLater(layout, seed, squareM, values)};
    const LaterPhases::Later& later = outcome.mLater;
    if (!later.mOutline.has_value()) {
        outcome.mMistakes.push_back(later.mOutline.error().mMessage);
        return outcome;
    }
    outcome.mMistakes =
        LaterPhases::OutlineMistakes(layout, later.mMainStreets, *later.mOutline, squareM, values);
    return outcome;
}

// Whether `later`, a Phase of `layout` that asked for `squareM` with kBlockOutline, keeps its sides
// and the directions along its edge when it is asked for 1 % more between the same Main Streets.
bool KeepsItsShapeForOnePercentMore(const Layout& layout, const LaterPhases::Later& later,
                                    std::uint64_t seed, double squareM) {
    const auto more = CityGrammar::Detail::OutlinePhase(
        layout, later.mMainStreets, {.mLandSquareM = squareM * 1.01, .mSeed = seed, .mPhase = 1});
    return later.mOutline.has_value() && more.has_value() &&
           later.mOutline->mSides.size() == more->mSides.size() &&
           std::ranges::equal(later.mOutline->mEdgeDirections, more->mEdgeDirections,
                              [](const auto& a, const auto& b) {
                                  return std::ranges::equal(
                                      a, b, [](const Direction& x, const Direction& y) {
                                          return x.mEast == y.mEast && x.mNorth == y.mNorth;
                                      });
                              });
}

// Every later Phase of one first Phase and seed: each land asked for, with both columns of
// values, alone and on top of a first later Phase of kFirstLaterHectares. Those of
// kOnePercentMoreHectares are also asked for 1 % more, so that no first Phase is grown twice.
std::vector<std::string> MistakesOf(const LaterPhases::FirstPhase& first, std::uint64_t seed,
                                    std::size_t& checked, OnePercentMore& onePercentMore) {
    std::vector<std::string> mistakes;
    const std::optional<Layout> layout = LaterPhases::Grow(first, seed);
    if (!layout.has_value()) {
        return {std::format("{} seed {}: no first Phase", first.mName, seed)};
    }
    for (const OutlineValues& values : {kBlockOutline, kPlainRowsOutline}) {
        const std::string column = values.mBorderWidthM < 12.0 ? "plain_rows" : "blocks";
        const LaterPhases::Later under =
            LaterPhases::GrowLater(*layout, seed, kFirstLaterHectares * kHectare, values);
        std::optional<Layout> second;
        if (under.mOutline.has_value()) {
            second = LaterPhases::WithPhase(*layout, *under.mOutline);
        }
        for (const double hectares : kAskedHectares) {
            for (const bool onTop : {false, true}) {
                if (onTop && !second.has_value()) {
                    // Without the first later Phase there is none on top of it either.
                    ++checked;
                    mistakes.push_back(std::format("{} seed {} {} {} ha on top: No size of the "
                                                   "first later Phase gives its land",
                                                   first.mName, seed, column, hectares));
                    continue;
                }
                const Outcome outcome =
                    Check(onTop ? *second : *layout, seed, hectares * kHectare, values);
                ++checked;
                if (!onTop && column == "blocks" &&
                    std::ranges::find(kOnePercentMoreHectares, hectares) !=
                        kOnePercentMoreHectares.end()) {
                    ++onePercentMore.mCases;
                    if (KeepsItsShapeForOnePercentMore(*layout, outcome.mLater, seed,
                                                       hectares * kHectare)) {
                        ++onePercentMore.mSame;
                    }
                }
                for (const std::string& mistake : outcome.mMistakes) {
                    mistakes.push_back(std::format("{} seed {} {} {} ha{}: {}", first.mName, seed,
                                                   column, hectares, onTop ? " on top" : "",
                                                   mistake));
                }
            }
        }
    }
    return mistakes;
}

} // namespace

// The checks of the ticket, by the words that start each mistake that OutlineMistakes gives. Every
// case keeps every one of them; how many don't is shown, so that a failure says which check.
struct CheckKind {
    std::string_view mName;
    std::string_view mStartsWith;
};

constexpr std::array<CheckKind, 8> kCheckKinds = {{
    {"no size or no Main Streets", "No size"},
    {"the land asked for, to 2 %", "land"},
    {"the depths of the table", "depth"},
    {"one connected area", "pieces"},
    {"meeting only at shared points", "meet"},
    {"no gap too wide", "gap"},
    {"simple rings", "simple"},
    {"edges where their streets run", "edges"},
}};

std::size_t KindOf(const std::string& mistake) {
    const auto has = [&](std::string_view words) {
        return mistake.find(words) != std::string::npos;
    };
    if (has("A later Phase needs") || has("No size")) {
        return 0;
    }
    if (has("m² of land for")) {
        return 1;
    }
    if (has(" m deep")) {
        return 2;
    }
    if (has("pieces") || has("overlaps") || has("doesn't touch")) {
        return 3;
    }
    if (has("meet other than")) {
        return 4;
    }
    if (has("gap after")) {
        return 5;
    }
    if (has("isn't simple")) {
        return 6;
    }
    return 7;
}

// It also checks that a Phase keeps the directions along its edge and its sides for 1 % more land.
// The mistakes that #300 brought to light, all of #302, are gone.
TEST(PhaseOutline, GivesTheLandAskedForAndKeepsItsChecksOnFirstPhasesOfMakeASettlement) {
    std::array<std::size_t, kCheckKinds.size()> counts{};
    std::size_t all = 0;
    OnePercentMore onePercentMore;
    for (const LaterPhases::FirstPhase& first : LaterPhases::kFirstPhases) {
        SCOPED_TRACE(first.mName);
        std::vector<std::vector<std::string>> mistakes(kSeeds);
        std::vector<std::size_t> checked(kSeeds, 0);
        std::vector<OnePercentMore> more(kSeeds);
        std::vector<std::thread> threads;
        constexpr std::uint64_t kThreads = 8;
        for (std::uint64_t task = 0; task < kThreads; ++task) {
            threads.emplace_back([&, task] {
                for (std::uint64_t seed = task; seed < kSeeds; seed += kThreads) {
                    mistakes[seed] = MistakesOf(first, seed + 1, checked[seed], more[seed]);
                }
            });
        }
        for (std::thread& thread : threads) {
            thread.join();
        }
        std::size_t here = 0;
        for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
            here += checked[seed];
            onePercentMore.mCases += more[seed].mCases;
            onePercentMore.mSame += more[seed].mSame;
            for (const std::string& mistake : mistakes[seed]) {
                ++counts[KindOf(mistake)];
                ADD_FAILURE() << mistake;
            }
        }
        EXPECT_EQ(here, kSeeds * 16);
        all += here;
    }
    std::printf("%zu later Phases checked:\n", all);
    for (std::size_t kind = 0; kind < kCheckKinds.size(); ++kind) {
        std::printf("  %-32s %zu cases don't keep it\n",
                    std::string(kCheckKinds[kind].mName).c_str(), counts[kind]);
    }
    std::printf("%zu of %zu outlines keep their directions and sides for 1 %% more land\n",
                onePercentMore.mSame, onePercentMore.mCases);
    EXPECT_EQ(onePercentMore.mCases, 3 * kSeeds * 2);
    EXPECT_GE(static_cast<double>(onePercentMore.mSame),
              0.95 * static_cast<double>(onePercentMore.mCases));
}

namespace {

// A hash of the Main Streets and the outline of a later Phase.
std::uint64_t HashOf(const LaterMainStreets& planned, const PhaseOutline& outline) {
    using CityGrammar::Detail::Hash;
    using CityGrammar::Detail::StreamId;
    std::uint64_t hash = 0;
    const auto point = [&](const CityGrammar::Detail::GridPoint& at) {
        hash = Hash(hash, StreamId::LaterPhase, at.mEast, at.mNorth);
    };
    for (const LaterMainStreet& street : planned.mStreets) {
        hash = Hash(hash, StreamId::LaterPhase, static_cast<std::uint32_t>(street.mStart),
                    street.mWay.size(), street.mTakenPoints);
        std::ranges::for_each(street.mWay, point);
    }
    for (const std::size_t side : outline.mSides) {
        hash = Hash(hash, StreamId::LaterPhase, side);
    }
    for (const CityGrammar::Detail::SideLand& land : outline.mLands) {
        std::ranges::for_each(land.mLand.mRing, point);
        for (const CityGrammar::Detail::LandEdge& edge : land.mLand.mEdges) {
            hash = Hash(hash, StreamId::LaterPhase, edge.mHalfWidthGu.value_or(0),
                        edge.mIsMainStreet ? 1U : 0U, edge.mIsBorder ? 1U : 0U);
        }
        for (const CityGrammar::Detail::OlderStreetEnd& older : land.mLand.mOlderStreets) {
            point(older.mPoint);
        }
    }
    for (const CityGrammar::Detail::Street& street : outline.mStreets) {
        hash =
            Hash(hash, StreamId::LaterPhase, street.mHalfWidthGu, street.mIsMainStreet ? 1U : 0U);
        std::ranges::for_each(street.mCentreLine, point);
    }
    for (const CityGrammar::Detail::Rings& area : outline.mOutline) {
        for (const CityGrammar::Detail::Ring& ring : area) {
            std::ranges::for_each(ring, point);
        }
    }
    return hash;
}

} // namespace

TEST(PhaseOutline, GivesTheSameOutlineOnEverySystem) {
    std::array<std::uint64_t, 3> hashes{};
    for (std::size_t i = 0; i < hashes.size(); ++i) {
        const std::optional<Layout> layout = LaterPhases::Grow(LaterPhases::kFirstPhases[i], 3);
        ASSERT_TRUE(layout.has_value());
        const OutlineValues& values = i == 0 ? kPlainRowsOutline : kBlockOutline;
        const LaterPhases::Later later =
            LaterPhases::GrowLater(*layout, 3, (i == 0 ? 8.0 : 40.0) * kHectare, values);
        ASSERT_TRUE(later.mOutline.has_value());
        hashes[i] = HashOf(later.mMainStreets, *later.mOutline);
        std::printf("%s: 0x%016llX\n", std::string(LaterPhases::kFirstPhases[i].mName).c_str(),
                    static_cast<unsigned long long>(hashes[i]));
    }
    // Pinned: Debug and Release, on Linux and Windows, give these.
    const std::array<std::uint64_t, 3> pinned = {0xC4DD8D2B5D351472ULL, 0x7949D4C712549382ULL,
                                                 0x12BCE4577752F4A2ULL};
    EXPECT_EQ(hashes, pinned);
}

TEST(PhaseOutline, SaysHowLongTheMainStreetsAndTheOutlineOf150HectaresTake) {
    for (const LaterPhases::FirstPhase& first : LaterPhases::kFirstPhases) {
        const std::optional<Layout> layout = LaterPhases::Grow(first, 1);
        ASSERT_TRUE(layout.has_value());
        const double squareM = 150.0 * kHectare;
        const auto start = std::chrono::steady_clock::now();
        const LaterMainStreets planned =
            PlanMainStreets(*layout, {.mSeed = 1,
                                      .mPhase = 1,
                                      .mWidthM = 16.0,
                                      .mReachM = LaterPhases::ReachOfM(*layout, squareM)});
        const auto planTook = std::chrono::steady_clock::now() - start;
        const auto outline = CityGrammar::Detail::OutlinePhase(
            *layout, planned, {.mLandSquareM = squareM, .mSeed = 1, .mPhase = 1});
        const auto outlineTook = std::chrono::steady_clock::now() - start - planTook;
        ASSERT_TRUE(outline.has_value());
        std::printf(
            "%s, 150 ha: Main Streets %.2f ms, outline %.2f ms, %zu Main Streets, %zu sides\n",
            std::string(first.mName).c_str(),
            std::chrono::duration<double, std::milli>(planTook).count(),
            std::chrono::duration<double, std::milli>(outlineTook).count(), planned.mStreets.size(),
            outline->mSides.size());
        EXPECT_GE(outline->mLandSquareM, squareM * 0.98);
    }
}

// ---- Plans

namespace {

void WritePlan(const Layout& layout, const std::string& name) {
    const CityGrammar::PlanImage image =
        CityGrammar::RasterisePlan(CityGrammar::Detail::DrawLayout(layout), 1400);
    const CityGrammar::Result<std::vector<std::uint8_t>> png = CityGrammar::EncodePng(image);
    ASSERT_TRUE(png.has_value());
    std::ofstream out(std::string(CITY_GRAMMAR_TEST_OUTPUT "/") + name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(png->data()),
              static_cast<std::streamsize>(png->size()));
    EXPECT_TRUE(out.good());
}

} // namespace

TEST(PhaseOutline, DrawsPlansOfTownsVillagesAndBoroughsWithTheirLaterPhases) {
    struct Drawn {
        std::string mName;
        std::size_t mFirst;
        std::vector<double> mHectares;
        OutlineValues mValues;
        bool mIsBorough;
    };
    const std::array<Drawn, 4> plans = {{
        {"town-10", 1, {10.0}, kBlockOutline, false},
        {"town-67", 1, {67.0}, kBlockOutline, false},
        {"village-8-8", 0, {8.0, 8.0}, kPlainRowsOutline, false},
        {"borough-10", 1, {10.0}, kBlockOutline, true},
    }};
    for (std::uint64_t seed = 1; seed <= 3; ++seed) {
        for (const Drawn& drawn : plans) {
            SCOPED_TRACE(std::format("{} seed {}", drawn.mName, seed));
            std::optional<Layout> layout =
                LaterPhases::Grow(LaterPhases::kFirstPhases[drawn.mFirst], seed);
            ASSERT_TRUE(layout.has_value());
            WritePlan(*layout, std::format("later-{}-{}-before.png", drawn.mName, seed));
            Layout shown = *layout;
            for (const double hectares : drawn.mHectares) {
                const LaterPhases::Later later = LaterPhases::GrowLater(
                    *layout, seed, hectares * kHectare, drawn.mValues, drawn.mIsBorough);
                ASSERT_TRUE(later.mOutline.has_value()) << later.mOutline.error().mMessage;
                shown = LaterPhases::DrawnWith(shown, *later.mOutline);
                layout = LaterPhases::WithPhase(*layout, *later.mOutline);
            }
            WritePlan(shown, std::format("later-{}-{}.png", drawn.mName, seed));
        }
    }
}
