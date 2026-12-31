#include "Objects/LineBeside.hpp"

#include "Geometry/Grid.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdlib>

// A line beside another one: where it leaves out short edges and where it counts a turn as none.

namespace {

using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::kLeastTurn;
using CityGrammar::Detail::kShortEdgeM;
using CityGrammar::Detail::LineBeside;
using CityGrammar::Detail::LineEnds;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Path;

// Whether `a` and `b` are at most one grid unit apart, east and north.
bool Near(const GridPoint& a, const GridPoint& b) {
    return std::abs(a.mEast - b.mEast) <= 1 && std::abs(a.mNorth - b.mNorth) <= 1;
}

// A line east for 100 m, a step north of `stepGu`, and on east for 100 m.
Path StepNorth(std::int64_t stepGu) {
    const std::int64_t hundred = MetresToGu(100.0);
    return {{.mEast = 0, .mNorth = 0},
            {.mEast = hundred, .mNorth = 0},
            {.mEast = hundred, .mNorth = stepGu},
            {.mEast = 2 * hundred, .mNorth = stepGu}};
}

TEST(LineBeside, LeavesOutEdgesShorterThanTheLeastLength) {
    // kShortEdgeM is 51.2 grid units.
    ASSERT_EQ(MetresToGu(kShortEdgeM), 51);
    const std::int64_t hundred = MetresToGu(100.0);
    const std::int64_t metre = MetresToGu(1.0);

    // The step is left out: both its points lie where the two long edges meet, half way up it.
    const Path without = LineBeside(StepNorth(51), LineEnds::Open, 1.0);
    ASSERT_EQ(without.size(), 4U);
    EXPECT_EQ(without[1], without[2]);
    EXPECT_TRUE(Near(without[1], {.mEast = hundred, .mNorth = 25 - metre}));

    // The step is kept: the line beside it has a mitred corner at each end of it.
    const Path with = LineBeside(StepNorth(52), LineEnds::Open, 1.0);
    ASSERT_EQ(with.size(), 4U);
    EXPECT_TRUE(Near(with[1], {.mEast = hundred + metre, .mNorth = -metre}));
    EXPECT_TRUE(Near(with[2], {.mEast = hundred + metre, .mNorth = 52 - metre}));
}

// A line east for `lengthGu`, and back west to one grid unit north of its start.
Path TurnBack(std::int64_t lengthGu) {
    return {{.mEast = 0, .mNorth = 0}, {.mEast = lengthGu, .mNorth = 0}, {.mEast = 0, .mNorth = 1}};
}

TEST(LineBeside, CountsATurnBackAsNoneBelowTheLeastTurn) {
    // The sine of the turn is 1 / sqrt(lengthGu² + 1): just below kLeastTurn for 10^6 grid units,
    // and just above it one grid unit shorter.
    ASSERT_EQ(kLeastTurn, 1e-6);
    const std::int64_t metre = MetresToGu(1.0);

    // Counted as parallel: the corner lies between the ends of the two edges beside the line, on
    // the line itself.
    constexpr std::int64_t kBelowGu = 1'000'000;
    const Path below = LineBeside(TurnBack(kBelowGu), LineEnds::Open, 1.0);
    ASSERT_EQ(below.size(), 3U);
    EXPECT_TRUE(Near(below[1], {.mEast = kBelowGu, .mNorth = 0}));

    // A mitred corner, which the line beside stops at twice its distance beyond the corner.
    constexpr std::int64_t kAboveGu = 999'999;
    const Path above = LineBeside(TurnBack(kAboveGu), LineEnds::Open, 1.0);
    ASSERT_EQ(above.size(), 3U);
    EXPECT_TRUE(Near(above[1], {.mEast = kAboveGu + (2 * metre), .mNorth = 0}));
}

TEST(LineBeside, JoinsTheLastPointOfALoopToItsFirst) {
    const std::int64_t ten = MetresToGu(10.0);
    const std::int64_t metre = MetresToGu(1.0);
    // Counter-clockwise, so the right is outside.
    const Path square{{.mEast = 0, .mNorth = 0},
                      {.mEast = ten, .mNorth = 0},
                      {.mEast = ten, .mNorth = ten},
                      {.mEast = 0, .mNorth = ten}};
    const Path outside = LineBeside(square, LineEnds::Loop, 1.0);
    ASSERT_EQ(outside.size(), 4U);
    EXPECT_TRUE(Near(outside[0], {.mEast = -metre, .mNorth = -metre}));
    EXPECT_TRUE(Near(outside[2], {.mEast = ten + metre, .mNorth = ten + metre}));
}

} // namespace
