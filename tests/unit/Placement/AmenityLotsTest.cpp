#include "Placement/AmenityLots.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "HandMadeLots.hpp"
#include "Layout/Layout.hpp"
#include "Placement/LotFrame.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <optional>

// What the Amenities of the Centre and those of later Phases lay out alike: open land on a Block,
// and a Lot at an edge with a street.

using CityGrammar::Detail::AddOpenLand;
using CityGrammar::Detail::FrameOfEdge;
using CityGrammar::Detail::kLotBeyondEdgeM;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LotAtEdge;
using CityGrammar::Detail::LotFrame;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using HandMadeLots::AtM;
using HandMadeLots::RectangleM;

namespace {

double SquareMetresOf(const Rings& area) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(area));
}

// A square of 40 m by 40 m, and the frame of its south edge.
const Rings kSquare = {RectangleM(0.0, 0.0, 40.0, 40.0)};

LotFrame SouthFrame() {
    return FrameOfEdge(kSquare.front(), 0);
}

} // namespace

// ---- Open land on a Block

TEST(AddOpenLand, AddsEachPieceTidiedAndLeavesOutEmptyOnes) {
    Layout layout;
    layout.mOpenLand.push_back({.mKind = OpenLandKind::Square, .mBlock = 9});
    // A ring with a point twice and one along the edge, and one with no area.
    const Ring untidy = {AtM(0.0, 0.0),   AtM(5.0, 0.0),   AtM(10.0, 0.0),
                         AtM(10.0, 10.0), AtM(10.0, 10.0), AtM(0.0, 10.0)};
    const Ring flat = {AtM(20.0, 0.0), AtM(30.0, 0.0), AtM(25.0, 0.0)};
    AddOpenLand(layout, 3, OpenLandKind::Green,
                {Rings{untidy}, Rings{flat}, Rings{RectangleM(40.0, 0.0, 50.0, 5.0)}});

    ASSERT_EQ(layout.mOpenLand.size(), 3U);
    EXPECT_EQ(layout.mOpenLand[0].mBlock, 9U);
    for (std::size_t i = 1; i < layout.mOpenLand.size(); ++i) {
        EXPECT_EQ(layout.mOpenLand[i].mKind, OpenLandKind::Green);
        EXPECT_EQ(layout.mOpenLand[i].mBlock, 3U);
        EXPECT_EQ(layout.mOpenLand[i].mLot, std::nullopt);
    }
    EXPECT_EQ(layout.mOpenLand[1].mArea, (Rings{RectangleM(0.0, 0.0, 10.0, 10.0)}));
    EXPECT_EQ(layout.mOpenLand[2].mArea, (Rings{RectangleM(40.0, 0.0, 50.0, 5.0)}));
}

// ---- A Lot at an edge with a street

TEST(LotAtEdge, CutsTheRectangleBehindTheEdgeToTheLand) {
    // The rectangle reaches kLotBeyondEdgeM before the edge, but the cut gives that side.
    ASSERT_GT(kLotBeyondEdgeM, 0.0);
    const std::optional<Rings> lot = LotAtEdge(kSquare, SouthFrame(), 14.0, 26.0, 12.0, 144.0);
    ASSERT_TRUE(lot.has_value());
    EXPECT_EQ(*lot, (Rings{RectangleM(14.0, 0.0, 26.0, 12.0)}));
}

TEST(LotAtEdge, TakesTheLargestPieceAndGivesNoneBelowTheLeastArea) {
    // Half of the rectangle lies west of the land: 6 m by 10 m are left.
    const std::optional<Rings> half = LotAtEdge(kSquare, SouthFrame(), -6.0, 6.0, 10.0, 60.0);
    ASSERT_TRUE(half.has_value());
    EXPECT_EQ(*half, (Rings{RectangleM(0.0, 0.0, 6.0, 10.0)}));
    EXPECT_EQ(SquareMetresOf(*half), 60.0);

    // Just above that, none.
    const std::optional<Rings> tooSmall = LotAtEdge(kSquare, SouthFrame(), -6.0, 6.0, 10.0, 60.001);
    ASSERT_TRUE(tooSmall.has_value());
    EXPECT_TRUE(tooSmall->empty());

    // Wholly outside the land, none.
    const std::optional<Rings> outside = LotAtEdge(kSquare, SouthFrame(), 50.0, 60.0, 10.0, 0.0);
    ASSERT_TRUE(outside.has_value());
    EXPECT_TRUE(outside->empty());
}

TEST(LotAtEdge, StandsAtTheEdgeOfItsFrame) {
    // The north edge of the square, run from east to west, with `back` to the south.
    const Ring& outline = kSquare.front();
    const auto north =
        static_cast<std::size_t>(std::ranges::find(outline, AtM(40.0, 40.0)) - outline.begin());
    const LotFrame frame = FrameOfEdge(outline, north);
    const std::optional<Rings> lot = LotAtEdge(kSquare, frame, 0.0, 10.0, 15.0, 150.0);
    ASSERT_TRUE(lot.has_value());
    EXPECT_EQ(*lot, (Rings{RectangleM(30.0, 25.0, 40.0, 40.0)}));
}
