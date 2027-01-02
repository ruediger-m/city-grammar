#include "Geometry/Bounds.hpp"

#include "Geometry/Grid.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

using CityGrammar::Detail::BoundedRings;
using CityGrammar::Detail::Bounds;
using CityGrammar::Detail::BoundsOf;
using CityGrammar::Detail::BoundsOfRings;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Grown;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::Touch;
using CityGrammar::Detail::TouchingPairs;

TEST(Bounds, HoldsEveryPointAndGrowsOnEverySide) {
    const std::vector<GridPoint> points = {{.mEast = 3, .mNorth = -2}, {.mEast = -1, .mNorth = 5}};
    const Bounds bounds = BoundsOf(points);
    EXPECT_EQ(bounds.mWest, -1);
    EXPECT_EQ(bounds.mEast, 3);
    EXPECT_EQ(bounds.mSouth, -2);
    EXPECT_EQ(bounds.mNorth, 5);
    const Bounds grown = Grown(bounds, 2);
    EXPECT_EQ(grown.mWest, -3);
    EXPECT_EQ(grown.mEast, 5);
    EXPECT_EQ(grown.mSouth, -4);
    EXPECT_EQ(grown.mNorth, 7);
    // No points make a rectangle that touches nothing.
    EXPECT_FALSE(Touch(BoundsOf({}), bounds));
}

TEST(Bounds, HoldsEveryRingNotJustTheFirst) {
    const Rings rings = {
        {{.mEast = 0, .mNorth = 0}, {.mEast = 4, .mNorth = 0}, {.mEast = 0, .mNorth = 4}},
        {{.mEast = 10, .mNorth = -3}, {.mEast = 12, .mNorth = 9}}};
    const Bounds bounds = BoundsOfRings(rings);
    EXPECT_EQ(bounds.mWest, 0);
    EXPECT_EQ(bounds.mEast, 12);
    EXPECT_EQ(bounds.mSouth, -3);
    EXPECT_EQ(bounds.mNorth, 9);
    // No rings, and only empty ones, make a rectangle that touches nothing.
    EXPECT_FALSE(Touch(BoundsOfRings({}), bounds));
    EXPECT_FALSE(Touch(BoundsOfRings(Rings{{}}), bounds));
}

TEST(Bounds, FindsThePairsThatShareAPointTheirEdgesIncluded) {
    const std::array<Bounds, 4> bounds = {
        Bounds{.mWest = 0, .mSouth = 0, .mEast = 10, .mNorth = 10},
        Bounds{.mWest = 10, .mSouth = 10, .mEast = 20, .mNorth = 20},
        Bounds{.mWest = 11, .mSouth = 0, .mEast = 20, .mNorth = 9},
        Bounds{.mWest = -5, .mSouth = 2, .mEast = 1, .mNorth = 3}};
    EXPECT_EQ(TouchingPairs(bounds), (std::vector<std::array<std::size_t, 2>>{{0, 1}, {0, 3}}));
}

TEST(Bounds, PicksTheRingsWhoseRectanglesTouchInTheirOrder) {
    const auto square = [](std::int64_t west, std::int64_t south, std::int64_t side) {
        return std::vector<GridPoint>{{.mEast = west, .mNorth = south},
                                      {.mEast = west + side, .mNorth = south},
                                      {.mEast = west + side, .mNorth = south + side},
                                      {.mEast = west, .mNorth = south + side}};
    };
    const Rings rings = {square(0, 0, 100), square(200, 0, 10), square(20, 20, 10)};
    const BoundedRings bounded(rings);
    // Inside the big square only; across all three, to the west edge of the far one; beyond them.
    EXPECT_EQ(bounded.Near(Bounds{.mWest = 40, .mSouth = 40, .mEast = 50, .mNorth = 50}),
              (Rings{rings[0]}));
    EXPECT_EQ(bounded.Near(Bounds{.mWest = 25, .mSouth = 5, .mEast = 200, .mNorth = 26}),
              (Rings{rings[0], rings[1], rings[2]}));
    EXPECT_TRUE(
        bounded.Near(Bounds{.mWest = 300, .mSouth = 0, .mEast = 310, .mNorth = 10}).empty());
}
