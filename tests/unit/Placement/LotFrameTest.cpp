#include "Placement/LotFrame.hpp"

#include "Geometry/Grid.hpp"
#include "HandMadeLots.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

using CityGrammar::Detail::CornerEdges;
using CityGrammar::Detail::FrameOfLot;
using CityGrammar::Detail::MiddleInsideLand;
using CityGrammar::Detail::MiddleOnLand;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::StreetEdges;
using CityGrammar::Detail::StreetFront;
using HandMadeLots::AtM;
using HandMadeLots::RectangleM;

TEST(LotFrame, FindsACornerWhereTheStreetFrontTurnsByMoreThan45Degrees) {
    // Edge 0 runs east, edge 1 north-east, edge 2 north.
    const auto corner = [](double eastM, double northM) {
        const Ring outline{AtM(0, 0), AtM(10, 0), AtM(10 + eastM, northM), AtM(10 + eastM, 30),
                           AtM(0, 30)};
        return CornerEdges(outline, std::vector<std::size_t>{0, 1}).has_value();
    };
    EXPECT_FALSE(corner(10, 10));
    EXPECT_TRUE(corner(10, 11));
    EXPECT_FALSE(corner(10, 9));
    const Ring square = RectangleM(0, 0, 10, 10);
    EXPECT_EQ(CornerEdges(square, std::vector<std::size_t>{0, 1}),
              (std::pair<std::size_t, std::size_t>{0, 1}));
    EXPECT_FALSE(CornerEdges(square, std::vector<std::size_t>{1}).has_value());
}

TEST(LotFrame, FindsACornerOnlyWhereOneStreetFrontTurns) {
    using Edges = std::vector<std::size_t>;
    using Pair = std::pair<std::size_t, std::size_t>;
    const Ring square = RectangleM(0, 0, 10, 10);
    // Streets at two opposite sides are two street fronts, and neither turns.
    EXPECT_FALSE(CornerEdges(square, Edges{0, 2}).has_value());
    EXPECT_FALSE(CornerEdges(square, Edges{1, 3}).has_value());
    // The front also runs on past the end of the ring, and the corner lies at the end of the first
    // edge and the start of the second.
    EXPECT_EQ(CornerEdges(square, Edges{0, 3}), (Pair{3, 0}));
    // On three sides, two edges that meet make the corner, never the two opposite ones.
    EXPECT_EQ(CornerEdges(square, Edges{0, 1, 2}), (Pair{0, 1}));
    EXPECT_EQ(CornerEdges(square, Edges{0, 2, 3}), (Pair{2, 3}));
    EXPECT_EQ(CornerEdges(square, Edges{0, 1, 2, 3}), (Pair{0, 1}));
    // Streets that meet at a sharp corner turn by more than 90 degrees.
    const Ring sharp{AtM(0, 0), AtM(14, 0), AtM(38, 32), AtM(24, 32)};
    EXPECT_EQ(CornerEdges(sharp, Edges{0, 3}), (Pair{3, 0}));
    // A corner cut off at 45 degrees turns over two edges, and the one between is at the street
    // too.
    const Ring cutOff{AtM(0, 0), AtM(10, 0), AtM(13, 3), AtM(13, 20), AtM(0, 20)};
    EXPECT_EQ(CornerEdges(cutOff, Edges{0, 1, 2}), (Pair{0, 2}));
    // Of a front that turns a little and then a lot, the edges nearest the turn make the corner.
    const Ring bent{AtM(0, 0), AtM(10, 0), AtM(20, 1), AtM(20, 20), AtM(0, 20)};
    EXPECT_EQ(CornerEdges(bent, Edges{0, 1, 2}), (Pair{1, 2}));
}

TEST(LotFrame, FindsTheStreetFrontThatHoldsAnEdge) {
    using Edges = std::vector<std::size_t>;
    const Ring square = RectangleM(0, 0, 10, 10);
    EXPECT_EQ(StreetFront(square, Edges{0, 1}, 0), (Edges{0, 1}));
    // The front runs on past the end of the ring.
    EXPECT_EQ(StreetFront(square, Edges{0, 2, 3}, 0), (Edges{2, 3, 0}));
    EXPECT_EQ(StreetFront(square, Edges{0, 2}, 2), (Edges{2}));
    EXPECT_EQ(StreetFront(square, Edges{0, 1, 2, 3}, 2), (Edges{0, 1, 2, 3}));
    // Edge 3 of a Lot with a notch in its back isn't at the street, so edge 2 is a front of its
    // own.
    const Ring notched{AtM(0, 0), AtM(18, 0), AtM(18, 40), AtM(10, 40), AtM(10, 36), AtM(0, 36)};
    EXPECT_EQ(StreetFront(notched, Edges{0, 2, 5}, 5), (Edges{5, 0}));
}

TEST(LotFrame, FindsTheEdgesAtAStreetInRingOrderAndTakesTheLongestAsTheFront) {
    // A Lot 18 x 40 m with streets along its south and west sides, which cover the middles of
    // edges 0 and 3 only.
    const Ring outline = RectangleM(0, 0, 18, 40);
    const std::vector<Ring> reach{RectangleM(-8, -8, 30, 0), RectangleM(-8, -8, 0, 50)};
    const std::vector<std::size_t> edges = StreetEdges(outline, reach);
    EXPECT_EQ(edges, (std::vector<std::size_t>{0, 3}));
    const auto frame = FrameOfLot(outline, edges);
    ASSERT_TRUE(frame.has_value());
    EXPECT_EQ(frame->mFrontEdge, 3U);
    EXPECT_FALSE(FrameOfLot(outline, std::vector<std::size_t>{}).has_value());
    EXPECT_TRUE(StreetEdges(outline, std::vector<Ring>{}).empty());
}

TEST(LotFrame, TellsAMiddleOnLandWithItsEdgesFromOneInsideIt) {
    // A square of 10 m with a hole of 4 m, the hole clockwise, and an island of 2 m in the hole.
    Ring hole = RectangleM(3, 3, 7, 7);
    std::ranges::reverse(hole);
    const Rings land = {RectangleM(0, 0, 10, 10), hole, RectangleM(4, 4, 6, 6)};
    // Inside the land, on its outer edge, on the hole's edge, in the hole, on the island and on its
    // edge, and outside.
    const std::vector<std::pair<Ring, std::pair<bool, bool>>> cases = {
        {{AtM(1, 1), AtM(2, 1)}, {true, true}},     {{AtM(1, 0), AtM(2, 0)}, {true, false}},
        {{AtM(3, 4), AtM(3, 5)}, {true, false}},    {{AtM(3.5, 4), AtM(3.5, 5)}, {false, false}},
        {{AtM(5, 5), AtM(5, 5)}, {true, true}},     {{AtM(4, 5), AtM(4, 5)}, {true, false}},
        {{AtM(11, 1), AtM(12, 1)}, {false, false}},
    };
    for (std::size_t i = 0; i < cases.size(); ++i) {
        const auto& [edge, expected] = cases[i];
        EXPECT_EQ(MiddleOnLand(land, edge[0], edge[1]), expected.first) << "case " << i;
        EXPECT_EQ(MiddleInsideLand(land, edge[0], edge[1]), expected.second) << "case " << i;
    }
}
