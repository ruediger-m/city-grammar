#include "Growth/StreetNet.hpp"

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Joint;
using CityGrammar::Detail::MeetWell;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::SegmentMeetsStreets;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::StreetNet;
using CityGrammar::Detail::Way;

namespace {

GridPoint AtM(double eastM, double northM) {
    return {.mEast = MetresToGu(eastM), .mNorth = MetresToGu(northM)};
}

// A Way along `line`, `halfWidthM` wide on each side, built all along.
Way WayAlong(Path line, double halfWidthM = 4.0) {
    const std::size_t segments = line.size() - 1;
    return {.mLine = std::move(line),
            .mHalfWidthGuOfEachSegment =
                std::vector<std::int64_t>(segments, MetresToGu(halfWidthM)),
            .mBuiltSegments = segments};
}

// A net of one street from west to east, 0 to 100 m.
StreetNet OneStreet() {
    StreetNet net;
    net.AddChecked(WayAlong({AtM(0, 0), AtM(100, 0)}));
    return net;
}

} // namespace

TEST(StreetNet, LetsSegmentsMeetOnlyAtAPointThatBothHoldAsAnEnd) {
    EXPECT_TRUE(MeetWell(AtM(0, 0), AtM(10, 0), AtM(10, 0), AtM(10, 10)));
    EXPECT_TRUE(MeetWell(AtM(0, 0), AtM(10, 0), AtM(0, 5), AtM(10, 5)));
    // A crossing, an end on the other's side, and segments along each other.
    EXPECT_FALSE(MeetWell(AtM(0, 0), AtM(10, 0), AtM(5, -5), AtM(5, 5)));
    EXPECT_FALSE(MeetWell(AtM(0, 0), AtM(10, 0), AtM(5, 0), AtM(5, 5)));
    EXPECT_FALSE(MeetWell(AtM(0, 0), AtM(10, 0), AtM(5, 0), AtM(20, 0)));
}

TEST(StreetNet, TellsWhetherASegmentMeetsAStreetButItsOwnTouchesIncluded) {
    const std::vector<Street> streets = {
        {.mCentreLine = {AtM(0, 0), AtM(100, 0)}, .mHalfWidthGu = MetresToGu(4.0)},
        {.mCentreLine = {AtM(0, 50), AtM(100, 50)}, .mHalfWidthGu = MetresToGu(4.0)}};
    EXPECT_TRUE(SegmentMeetsStreets(AtM(50, -10), AtM(50, 10), streets, nullptr));
    EXPECT_TRUE(SegmentMeetsStreets(AtM(50, 0), AtM(50, 10), streets, nullptr));
    EXPECT_FALSE(SegmentMeetsStreets(AtM(50, 1), AtM(50, 10), streets, nullptr));
    EXPECT_FALSE(SegmentMeetsStreets(AtM(50, -10), AtM(50, 10), streets, streets.data()));
    EXPECT_TRUE(SegmentMeetsStreets(AtM(50, -10), AtM(50, 60), streets, streets.data()));
}

TEST(StreetNet, AddsALaneThatEndsAtAJointAndPutsThePointIntoTheStreet) {
    StreetNet net = OneStreet();
    const std::array<Joint, 1> joints = {Joint{.mWay = 0, .mSegment = 0, .mPoint = AtM(40, 0)}};
    ASSERT_TRUE(net.TryAdd(WayAlong({AtM(40, 0), AtM(40, 50)}), joints));
    ASSERT_EQ(net.Ways().size(), 2U);
    EXPECT_EQ(net.Ways()[0].mLine, (Path{AtM(0, 0), AtM(40, 0), AtM(100, 0)}));
    EXPECT_EQ(net.Ways()[0].mBuiltSegments, 2U);
    EXPECT_EQ(net.Ways()[0].mHalfWidthGuOfEachSegment.size(), 2U);
    EXPECT_TRUE(net.MeetOnlyAtSharedPoints());
}

TEST(StreetNet, RefusesALaneThatEndsOnAStreetWithoutAJointOrCrossesOne) {
    StreetNet net = OneStreet();
    EXPECT_FALSE(net.TryAdd(WayAlong({AtM(40, 0), AtM(40, 50)}), {}));
    EXPECT_FALSE(net.TryAdd(WayAlong({AtM(40, -50), AtM(40, 50)}), {}));
    // One that meets itself.
    EXPECT_FALSE(
        net.TryAdd(WayAlong({AtM(0, 10), AtM(50, 10), AtM(50, 40), AtM(20, 40), AtM(20, 5)}), {}));
    EXPECT_EQ(net.Ways().size(), 1U);
    EXPECT_EQ(net.Ways()[0].mLine, (Path{AtM(0, 0), AtM(100, 0)}));
}

TEST(StreetNet, RefusesALaneWhoseJointBendsTheStreetAcrossAnother) {
    StreetNet net = OneStreet();
    // A street 1 m north of the first one, which a joint 2 m north of its middle bends the first
    // one across.
    ASSERT_TRUE(net.TryAdd(WayAlong({AtM(20, 1), AtM(30, 1)}), {}));
    const std::array<Joint, 1> joints = {Joint{.mWay = 0, .mSegment = 0, .mPoint = AtM(50, 2)}};
    EXPECT_FALSE(net.TryAdd(WayAlong({AtM(50, 2), AtM(50, 50)}), joints));
    EXPECT_EQ(net.Ways()[0].mLine, (Path{AtM(0, 0), AtM(100, 0)}));
}

TEST(StreetNet, MakesOneStreetOfEachRunOfTheSameWidth) {
    StreetNet net;
    Way way = WayAlong({AtM(0, 0), AtM(10, 0), AtM(20, 0), AtM(30, 0)});
    way.mHalfWidthGuOfEachSegment = {MetresToGu(3.0), MetresToGu(3.0), MetresToGu(4.0)};
    way.mIsMainStreet = true;
    net.AddChecked(std::move(way));
    const std::vector<Street> streets = net.Streets();
    ASSERT_EQ(streets.size(), 2U);
    EXPECT_EQ(streets[0].mCentreLine, (Path{AtM(0, 0), AtM(10, 0), AtM(20, 0)}));
    EXPECT_EQ(streets[0].mHalfWidthGu, MetresToGu(3.0));
    EXPECT_EQ(streets[1].mCentreLine, (Path{AtM(20, 0), AtM(30, 0)}));
    EXPECT_EQ(streets[1].mHalfWidthGu, MetresToGu(4.0));
    EXPECT_TRUE(streets[0].mIsMainStreet && streets[1].mIsMainStreet);
}

TEST(StreetNet, CountsTheFrontOfTheBuiltPartOnItsSides) {
    StreetNet net;
    Way main = WayAlong({AtM(0, 0), AtM(30, 0), AtM(30, 40), AtM(30, 500)});
    main.mBuiltSegments = 2;
    net.AddChecked(std::move(main));
    Way round = WayAlong({AtM(0, 0), AtM(-20, 0)});
    round.mFrontSides = 1;
    net.AddChecked(std::move(round));
    EXPECT_DOUBLE_EQ(net.FrontM(), (2.0 * 70.0) + 20.0);
}
