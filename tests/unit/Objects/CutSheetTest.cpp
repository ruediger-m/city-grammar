#include "Objects/CutSheet.hpp"

#include "Geometry/Grid.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <vector>

// Cutting a sheet of triangles along rings, and the sides where a part of it ends.

namespace {

using CityGrammar::Detail::CutAlong;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::kOnCutM;
using CityGrammar::Detail::LiesIn;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Sheet;
using CityGrammar::Detail::SheetSide;
using CityGrammar::Detail::SidesOf;

constexpr GridPoint kZero{.mEast = 0, .mNorth = 0};

// A rectangle east of the line 10 m east of the zero point, from 10 to 20 m east.
std::vector<Ring> EastOfTen() {
    const std::int64_t ten = MetresToGu(10.0);
    const std::int64_t fifty = MetresToGu(50.0);
    return {{{.mEast = ten, .mNorth = -fifty},
             {.mEast = 2 * ten, .mNorth = -fifty},
             {.mEast = 2 * ten, .mNorth = fifty},
             {.mEast = ten, .mNorth = fifty}}};
}

// One triangle whose tip lies `beyondM` east of the line 10 m east of the zero point.
Sheet TipEastOfTen(double beyondM) {
    return {.mPoints = {{.mEast = 0.0, .mNorth = -5.0},
                        {.mEast = 10.0 + beyondM, .mNorth = 0.0},
                        {.mEast = 0.0, .mNorth = 5.0}},
            .mTriangles = {{.mCorners = {0, 1, 2}}}};
}

TEST(CutSheet, CountsAPointWithinTheToleranceOfALineAsOnIt) {
    ASSERT_EQ(kOnCutM, 0.003);
    const std::vector<Ring> rings = EastOfTen();

    // On the line: the triangle stays as it is.
    Sheet on = TipEastOfTen(0.0029);
    CutAlong(on, rings, kZero);
    EXPECT_EQ(on.mTriangles.size(), 1U);
    EXPECT_EQ(on.mPoints.size(), 3U);

    // Beyond it: the tip is cut off, and the rest is cut into two triangles.
    Sheet beyond = TipEastOfTen(0.0031);
    CutAlong(beyond, rings, kZero);
    ASSERT_EQ(beyond.mTriangles.size(), 3U);
    EXPECT_EQ(beyond.mPoints.size(), 5U);
    std::size_t inside = 0;
    for (const auto& triangle : beyond.mTriangles) {
        inside += LiesIn(beyond, triangle, rings, kZero) ? 1U : 0U;
    }
    EXPECT_EQ(inside, 1U);
}

TEST(CutSheet, GivesEachSideWhereAPartEnds) {
    // A square of two triangles that share their diagonal.
    const Sheet sheet{.mPoints = {{.mEast = 0.0, .mNorth = 0.0},
                                  {.mEast = 1.0, .mNorth = 0.0},
                                  {.mEast = 1.0, .mNorth = 1.0},
                                  {.mEast = 0.0, .mNorth = 1.0}},
                      .mTriangles = {{.mCorners = {0, 1, 2}}, {.mCorners = {0, 2, 3}}}};

    // One triangle: its three sides, the diagonal with the other triangle beyond it.
    const std::vector<SheetSide> one = SidesOf(sheet, {true, false});
    ASSERT_EQ(one.size(), 3U);
    EXPECT_EQ(one[0].mFrom, 0U);
    EXPECT_EQ(one[0].mTo, 1U);
    EXPECT_FALSE(one[0].mBeyond.has_value());
    EXPECT_FALSE(one[1].mBeyond.has_value());
    EXPECT_EQ(one[2].mFrom, 2U);
    EXPECT_EQ(one[2].mTo, 0U);
    EXPECT_EQ(one[2].mBeyond, 1U);

    // Both: the four sides of the square, with nothing beyond them.
    const std::vector<SheetSide> both = SidesOf(sheet, {true, true});
    ASSERT_EQ(both.size(), 4U);
    for (const SheetSide& side : both) {
        EXPECT_FALSE(side.mBeyond.has_value());
    }
}

} // namespace
