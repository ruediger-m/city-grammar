#include "Geometry/Bounds.hpp"

#include "Geometry/Grid.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <vector>

using CityGrammar::Detail::Bounds;
using CityGrammar::Detail::BoundsOf;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Grown;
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

TEST(Bounds, FindsThePairsThatShareAPointTheirEdgesIncluded) {
    const std::array<Bounds, 4> bounds = {
        Bounds{.mWest = 0, .mSouth = 0, .mEast = 10, .mNorth = 10},
        Bounds{.mWest = 10, .mSouth = 10, .mEast = 20, .mNorth = 20},
        Bounds{.mWest = 11, .mSouth = 0, .mEast = 20, .mNorth = 9},
        Bounds{.mWest = -5, .mSouth = 2, .mEast = 1, .mNorth = 3}};
    EXPECT_EQ(TouchingPairs(bounds), (std::vector<std::array<std::size_t, 2>>{{0, 1}, {0, 3}}));
}
