#include "Placement/JoinLand.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdlib>
#include <optional>
#include <vector>

using CityGrammar::Detail::FindDefect;
using CityGrammar::Detail::Int128;
using CityGrammar::Detail::JoinLand;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::TwiceSignedArea;

namespace {

// A rectangle from its south-west to its north-east corner, in grid units.
Ring Rectangle(std::int64_t west, std::int64_t south, std::int64_t east, std::int64_t north) {
    return {{.mEast = west, .mNorth = south},
            {.mEast = east, .mNorth = south},
            {.mEast = east, .mNorth = north},
            {.mEast = west, .mNorth = north}};
}

// The areas that `pieces` join to, each ring checked to be simple.
std::vector<Rings> Join(const Rings& pieces) {
    const std::optional<std::vector<Rings>> areas = JoinLand(pieces);
    if (!areas.has_value()) {
        ADD_FAILURE() << "Clipper2 failed";
        return {};
    }
    for (const Rings& area : *areas) {
        for (const Ring& ring : area) {
            EXPECT_FALSE(FindDefect(ring).has_value());
        }
    }
    return *areas;
}

TEST(JoinLand, JoinsPiecesThatShareAnEdgeExactly) {
    EXPECT_EQ(Join({Rectangle(0, 0, 100, 50), Rectangle(0, 50, 100, 90)}),
              (std::vector<Rings>{{Rectangle(0, 0, 100, 90)}}));
    EXPECT_TRUE(Join({}).empty());
}

TEST(JoinLand, ClosesAGapOfUpTo4GridUnits) {
    EXPECT_EQ(Join({Rectangle(0, 0, 100, 50), Rectangle(0, 54, 100, 90)}).size(), 1U);
    EXPECT_EQ(Join({Rectangle(0, 0, 100, 50), Rectangle(0, 55, 100, 90)}).size(), 2U);
}

TEST(JoinLand, LeavesOutAStripOfUpTo4GridUnits) {
    EXPECT_TRUE(Join({Rectangle(0, 0, 100, 4)}).empty());
    EXPECT_EQ(Join({Rectangle(0, 0, 100, 5)}), (std::vector<Rings>{{Rectangle(0, 0, 100, 5)}}));
}

TEST(JoinLand, KeepsAreasApartThatTouchAtAPoint) {
    EXPECT_EQ(Join({Rectangle(0, 0, 100, 100), Rectangle(100, 100, 200, 200)}),
              (std::vector<Rings>{{Rectangle(0, 0, 100, 100)}, {Rectangle(100, 100, 200, 200)}}));
}

TEST(JoinLand, SplitsAnAreaThatTouchesItselfIntoSimpleRings) {
    // Land of 300 x 300 around two buildings of 100 x 100 that touch at a corner, one of them in
    // the middle and the other at the corner of the land, so the land touches itself there.
    const std::vector<Rings> areas =
        Join({Rectangle(100, 0, 300, 100), Rectangle(0, 100, 100, 300),
              Rectangle(200, 100, 300, 200), Rectangle(100, 200, 300, 300)});
    ASSERT_EQ(areas.size(), 1U);
    Int128 twiceSquareGu = 0;
    for (const Ring& ring : areas[0]) {
        twiceSquareGu = twiceSquareGu + TwiceSignedArea(ring);
    }
    EXPECT_TRUE(twiceSquareGu == Int128(140'000));
}

TEST(JoinLand, KeepsAHoleWithTheAreaAroundIt) {
    const std::vector<Rings> areas =
        Join({Rectangle(0, 0, 300, 100), Rectangle(0, 200, 300, 300), Rectangle(0, 100, 100, 200),
              Rectangle(200, 100, 300, 200), Rectangle(400, 0, 500, 100)});
    ASSERT_EQ(areas.size(), 2U);
    ASSERT_EQ(areas[0].size(), 2U);
    EXPECT_EQ(areas[0][0], Rectangle(0, 0, 300, 300));
    EXPECT_TRUE(TwiceSignedArea(areas[0][1]) == Int128(-20'000));
    EXPECT_EQ(areas[1], Rings{Rectangle(400, 0, 500, 100)});
}

TEST(JoinLand, KeepsLandThatTouchesTheLandAroundItOnlyAtItsCorners) {
    // A board of 5 x 5 squares without the four beside the middle one, which touches the others
    // only at its corners. Clipper2 can take it for a hole when it joins them all at once.
    Rings squares;
    for (std::int64_t column = 0; column < 5; ++column) {
        for (std::int64_t row = 0; row < 5; ++row) {
            if (std::abs(column - 2) + std::abs(row - 2) != 1) {
                squares.push_back(
                    Rectangle(column * 100, row * 100, (column + 1) * 100, (row + 1) * 100));
            }
        }
    }
    const std::vector<Rings> areas = Join(squares);
    ASSERT_EQ(areas.size(), 2U);
    Int128 twiceSquareGu = 0;
    for (const Rings& area : areas) {
        twiceSquareGu = twiceSquareGu + TwiceSignedArea(area);
    }
    EXPECT_TRUE(twiceSquareGu == Int128(420'000));
    EXPECT_EQ(areas[1], Rings{Rectangle(200, 200, 300, 300)});
}

// The next two are a notch in the land whose tip is a grid unit across. Growing the land back
// closes the tip, and rounding then leaves the two long edges crossing there, with a loop of half a
// square grid unit beside them. The ring stayed that way, and the loop became an area of its own.

TEST(JoinLand, CutsOffTheLoopThatRoundingLeavesAtTheTipOfANotch) {
    const std::vector<Rings> areas = Join({{{.mEast = 0, .mNorth = 0},
                                            {.mEast = 4000, .mNorth = 0},
                                            {.mEast = 3000, .mNorth = 500},
                                            {.mEast = 1000, .mNorth = 1999},
                                            {.mEast = 1001, .mNorth = 2000},
                                            {.mEast = 1000, .mNorth = 2001},
                                            {.mEast = 3000, .mNorth = 4000},
                                            {.mEast = 0, .mNorth = 5000}}});
    ASSERT_EQ(areas.size(), 1U);
    ASSERT_EQ(areas[0].size(), 1U);
    // Twice the area of the land is 20,496,002, and its edges may lie a grid unit or two beside it.
    EXPECT_TRUE(TwiceSignedArea(areas[0]) > Int128(20'456'000));
    EXPECT_TRUE(TwiceSignedArea(areas[0]) < Int128(20'536'000));
}

TEST(JoinLand, CutsOffTheLoopThatRoundingLeavesAtTheTipOfAHole) {
    const std::vector<Rings> areas = Join({Rectangle(0, 0, 5000, 8000),
                                           {{.mEast = 1000, .mNorth = 3999},
                                            {.mEast = 1001, .mNorth = 4000},
                                            {.mEast = 1000, .mNorth = 4001},
                                            {.mEast = 1100, .mNorth = 4100},
                                            {.mEast = 1300, .mNorth = 3799}}});
    ASSERT_EQ(areas.size(), 1U);
    ASSERT_EQ(areas[0].size(), 2U);
    EXPECT_EQ(areas[0][0], Rectangle(0, 0, 5000, 8000));
    // Twice the area of the hole is 50,498.
    EXPECT_TRUE(TwiceSignedArea(areas[0][1]) > Int128(-52'500));
    EXPECT_TRUE(TwiceSignedArea(areas[0][1]) < Int128(-48'500));
}

} // namespace
