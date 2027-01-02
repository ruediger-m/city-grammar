#include "Layout/LotFrame.hpp"

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "unit/Placement/HandMadeLots.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

using CityGrammar::Detail::AcrossSpan;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::CornerEdges;
using CityGrammar::Detail::DepthAtM;
using CityGrammar::Detail::DrawKind;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::FrameOfEdge;
using CityGrammar::Detail::FrameOfLot;
using CityGrammar::Detail::FrontAcrossM;
using CityGrammar::Detail::FrontOfLot;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::LooksAtStreet;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::LotDraw;
using CityGrammar::Detail::LotFrame;
using CityGrammar::Detail::LotFront;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RulesAcrossM;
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

TEST(LotFrame, TakesNoEdgeShorterThan25CentimetresForACorner) {
    using Edges = std::vector<std::size_t>;
    using Pair = std::pair<std::size_t, std::size_t>;
    // A front that runs east, jogs north by `jogGu`, and runs on east.
    const auto corner = [](std::int64_t jogGu) {
        const auto at = [&](double eastM, bool afterJog) {
            GridPoint point = AtM(eastM, 0);
            point.mNorth += afterJog ? jogGu : 0;
            return point;
        };
        const Ring outline{at(0, false), at(10, false), at(10, true),
                           at(20, true), AtM(20, 30),   AtM(0, 30)};
        return CornerEdges(outline, Edges{0, 1, 2});
    };
    EXPECT_FALSE(corner(1).has_value());
    EXPECT_FALSE(corner(255).has_value());
    EXPECT_EQ(corner(256), (Pair{0, 1}));
    // A corner cut off by less than that is still one, between the two long edges.
    const Ring cutOff{AtM(0, 0), AtM(10, 0), AtM(10.125, 0.125), AtM(10.125, 20), AtM(0, 20)};
    EXPECT_EQ(CornerEdges(cutOff, Edges{0, 1, 2}), (Pair{0, 2}));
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

TEST(LotFrame, TakesTheLongestEdgeThatFacesTheWayItWasCutFor) {
    // The Lot at the end of a row, 18 m along the street of its row in the south and 28 m along a
    // side street in the west: edge 0 runs east, edge 3 south.
    const Ring outline = RectangleM(0, 0, 18, 28);
    const std::vector<std::size_t> edges{0, 3};
    const auto frontEdge = [&](std::optional<GridPoint> facing) {
        const auto frame = FrameOfLot(outline, edges, facing);
        return frame.has_value() ? std::optional(frame->mFrontEdge) : std::nullopt;
    };
    EXPECT_EQ(frontEdge(std::nullopt), 3U);
    EXPECT_EQ(frontEdge(GridPoint{.mEast = 1, .mNorth = 0}), 0U);
    // Up to 45 degrees off still faces that way, and more doesn't.
    EXPECT_EQ(frontEdge(GridPoint{.mEast = 1000, .mNorth = 1000}), 0U);
    EXPECT_EQ(frontEdge(GridPoint{.mEast = 1000, .mNorth = 1001}), 3U);
    EXPECT_EQ(frontEdge(GridPoint{.mEast = 0, .mNorth = -1}), 3U);
    // When no edge faces that way, such as backwards, the longest counts.
    EXPECT_EQ(frontEdge(GridPoint{.mEast = -1, .mNorth = 0}), 3U);
    EXPECT_EQ(frontEdge(GridPoint{.mEast = 0, .mNorth = 1}), 3U);
    EXPECT_FALSE(FrameOfLot(outline, std::vector<std::size_t>{}, GridPoint{.mEast = 1, .mNorth = 0})
                     .has_value());
}

TEST(LotFrame, TakesTheFrontOfALotCutByDrawsByTheWayItFaces) {
    const Block block{.mArea = {RectangleM(0, 0, 125, 56)}};
    const std::vector<Ring> reach{RectangleM(-8, -8, 133, 0), RectangleM(-8, -8, 0, 64)};
    Lot lot{.mArea = {RectangleM(0, 0, 18, 28)}};
    const LotFront longest = FrontOfLot(lot, block, reach);
    ASSERT_TRUE(longest.mFrame.has_value());
    EXPECT_EQ(longest.mFrame->mFrontEdge, 3U);
    lot.mDraw = LotDraw{.mCutFor = DrawKind::SingleHouse, .mFacing = AtM(5, 0)};
    const LotFront faced = FrontOfLot(lot, block, reach);
    ASSERT_TRUE(faced.mFrame.has_value());
    EXPECT_EQ(faced.mFrame->mFrontEdge, 0U);
    EXPECT_DOUBLE_EQ(faced.mFrame->WidthM(), 18.0);
    // Its back is behind the front it faces, so it is no Corner Lot, though a street passes its
    // side too (#360).
    EXPECT_FALSE(faced.mCorner.has_value());
    EXPECT_TRUE(longest.mCorner.has_value());
}

TEST(LotFrame, MeasuresAWholeBlockFromItsLongestSideAndOneWithoutAStreetOnlyForAnAmenity) {
    // A Block 18 x 40 m, whose first longest side is edge 1, and a street along its south side.
    const Block block{.mArea = {RectangleM(0, 0, 18, 40)}};
    const std::vector<Ring> south{RectangleM(-8, -8, 30, 0)};
    const std::vector<Ring> none;
    Lot whole{.mArea = block.mArea};
    const LotFront atStreet = FrontOfLot(whole, block, south);
    EXPECT_TRUE(atStreet.mWholeBlock);
    EXPECT_EQ(atStreet.mStreets, (std::vector<std::size_t>{0}));
    ASSERT_TRUE(atStreet.mFrame.has_value());
    EXPECT_EQ(atStreet.mFrame->mFrontEdge, 1U);
    EXPECT_FALSE(FrontOfLot(whole, block, none).mFrame.has_value());
    // A churchyard on the green.
    whole.mAmenity = AmenityKind::Church;
    const LotFront churchyard = FrontOfLot(whole, block, none);
    ASSERT_TRUE(churchyard.mFrame.has_value());
    EXPECT_EQ(churchyard.mFrame->mFrontEdge, 1U);

    // A Lot that is a part of the Block has its front at the street, and none without one, also for
    // an Amenity.
    const Lot part{.mArea = {RectangleM(0, 0, 18, 30)}, .mAmenity = AmenityKind::TownHall};
    const LotFront townHall = FrontOfLot(part, block, south);
    EXPECT_FALSE(townHall.mWholeBlock);
    ASSERT_TRUE(townHall.mFrame.has_value());
    EXPECT_EQ(townHall.mFrame->mFrontEdge, 0U);
    EXPECT_FALSE(FrontOfLot(part, block, none).mFrame.has_value());
}

// The front of a Lot 20 m along its street, edge 0, whose east side leans out by `outM` to its
// back 30 m behind. The frame reaches that far beyond the front on the right: up to 2 m
// (kBeyondFrontM), the rules keep the frame's side, and beyond that they end with the front.
TEST(LotFrame, CutsTheRulesOfALotOverItsFrontWhereTheFrameReachesMoreThan2MetresBeyondIt) {
    const auto across = [](double outM) {
        const Ring outline{AtM(0, 0), AtM(20, 0), AtM(20 + outM, 30), AtM(0, 30)};
        const LotFrame frame = FrameOfEdge(outline, 0);
        EXPECT_NEAR(frame.mRightM, 20 + outM, 0.001);
        return FrontAcrossM(outline, frame, std::vector<std::size_t>{0});
    };
    const AcrossSpan within = across(1.9);
    EXPECT_EQ(within.mLeftM, 0.0);
    EXPECT_NEAR(within.mRightM, 21.9, 0.001);
    const AcrossSpan beyond = across(2.1);
    EXPECT_EQ(beyond.mLeftM, 0.0);
    EXPECT_NEAR(beyond.mRightM, 20.0, 0.001);
    const AcrossSpan far = across(80.0);
    EXPECT_NEAR(far.mRightM, 20.0, 0.001);
}

// The front holds every edge at a street that turns by 45 degrees or less from the front edge, not
// one round a corner nor one at the back, and is the whole frame where none faces that way.
TEST(LotFrame, TakesTheEdgesAtTheStreetThatFaceTheWayOfTheFrontEdge) {
    // Edges 0 and 1 run along the street, bending by about 11 degrees; edge 2 leans out to 30 m
    // across, turning by about 74 degrees; edge 3 is the back, along another street.
    const Ring outline{AtM(0, 0), AtM(12, 0), AtM(22, 2), AtM(30, 30), AtM(0, 30)};
    const LotFrame frame = FrameOfEdge(outline, 0);
    const auto [leftM, rightM] = FrontAcrossM(outline, frame, std::vector<std::size_t>{0, 1, 3});
    EXPECT_NEAR(leftM, 0.0, 0.001);
    EXPECT_NEAR(rightM, 22.0, 0.001);
    // Round a corner, edge 2 is at a street too, but faces another way.
    const auto [cornerLeftM, cornerRightM] =
        FrontAcrossM(outline, frame, std::vector<std::size_t>{0, 1, 2});
    EXPECT_NEAR(cornerLeftM, 0.0, 0.001);
    EXPECT_NEAR(cornerRightM, 22.0, 0.001);
    // A frame from another edge than those at a street keeps its sides.
    const LotFrame back = FrameOfEdge(outline, 3);
    const auto [backLeftM, backRightM] = FrontAcrossM(outline, back, std::vector<std::size_t>{0});
    EXPECT_EQ(backLeftM, back.mLeftM);
    EXPECT_EQ(backRightM, back.mRightM);
}

// The rules of a Lot cut by draws, 27 m along its street but 100 m wide behind, as at the slanted
// end of a Block, cut only its front, and so `lot.width` is 27 m, also where a street passes its
// side, as a Lot cut by draws is no Corner Lot (#360). Any other Lot keeps its whole frame: one
// not cut by draws and a whole Block (#299).
TEST(LotFrame, CutsTheRulesOnlyOverTheFrontOfALotCutByDrawsThatIsNoWholeBlock) {
    const Block block{.mArea = {RectangleM(0, 0, 200, 60)}};
    const std::vector<Ring> south{RectangleM(-8, -8, 208, 0)};
    const std::vector<Ring> southAndWest{RectangleM(-8, -8, 208, 0), RectangleM(-8, -8, 0, 68)};
    const LotDraw draw{.mCutFor = DrawKind::SingleHouse, .mFacing = AtM(1, 0)};
    const Lot slanted{.mArea = {{AtM(0, 0), AtM(27, 0), AtM(100, 28), AtM(0, 28)}}, .mDraw = draw};
    const auto across = [](const Lot& lot, const Block& itsBlock, const std::vector<Ring>& reach) {
        const LotFront front = FrontOfLot(lot, itsBlock, reach);
        EXPECT_TRUE(front.mFrame.has_value());
        return front.mFrame.has_value() ? RulesAcrossM(lot, front) : AcrossSpan{};
    };
    const AcrossSpan drawn = across(slanted, block, south);
    EXPECT_NEAR(drawn.mLeftM, 0.0, 0.001);
    EXPECT_NEAR(drawn.mRightM, 27.0, 0.001);
    EXPECT_NEAR(drawn.WidthM(), 27.0, 0.001);
    EXPECT_NEAR(drawn.MiddleM(), 13.5, 0.001);

    Lot notDrawn = slanted;
    notDrawn.mDraw.reset();
    EXPECT_NEAR(across(notDrawn, block, south).WidthM(), 100.0, 0.001);
    const LotFront beside = FrontOfLot(slanted, block, southAndWest);
    EXPECT_FALSE(beside.mCorner.has_value());
    EXPECT_NEAR(across(slanted, block, southAndWest).WidthM(), 27.0, 0.001);
    const Block itself{.mArea = slanted.mArea};
    EXPECT_NEAR(across(slanted, itself, south).WidthM(), 100.0, 0.001);
}

// The depth of a Lot at a place along its front: from where the line along `back` there enters it
// to where it leaves, and 0 beside it.
TEST(LotFrame, MeasuresTheDepthOfALotAtAPlaceAlongItsFront) {
    const Ring outline{AtM(0, 0), AtM(20, 0), AtM(20, 10), AtM(10, 30), AtM(0, 30)};
    const LotFrame frame = FrameOfEdge(outline, 0);
    EXPECT_NEAR(DepthAtM(frame, outline, 5.0), 30.0, 0.001);
    EXPECT_NEAR(DepthAtM(frame, outline, 15.0), 20.0, 0.001);
    EXPECT_NEAR(DepthAtM(frame, outline, 20.0), 10.0, 0.001);
    EXPECT_EQ(DepthAtM(frame, outline, 25.0), 0.0);
}

TEST(LotFrame, SeesTheStreetFromAWallAcrossNothingButOpenLandOfItsLot) {
    // A Lot of 20 by 40 m with its street along the south side. A house stands 5 m behind it, a
    // shed in front of the west half of a barn, which stands behind the house and reaches beyond
    // the house's east side.
    const Rings lot = {RectangleM(0, 0, 20, 40)};
    const Rings reach = {RectangleM(-50, -10, 70, 0)};
    const Ring house = RectangleM(2, 5, 12, 15);
    const Ring barn = RectangleM(6, 25, 18, 35);
    const auto sees = [&](const Ring& outline, std::size_t edge, const std::vector<Ring>& others) {
        std::vector<Footprint> buildings = {Footprint{.mOutline = outline}};
        for (const Ring& other : others) {
            buildings.push_back(Footprint{.mOutline = other});
        }
        return LooksAtStreet(outline[edge], outline[(edge + 1) % outline.size()], lot, buildings,
                             reach);
    };
    // The front, 5 m from the street, but neither the sides nor the back.
    EXPECT_TRUE(sees(house, 0, {barn}));
    EXPECT_FALSE(sees(house, 1, {barn}));
    EXPECT_FALSE(sees(house, 2, {barn}));
    EXPECT_FALSE(sees(house, 3, {barn}));
    // The barn's middle, at east 12, looks past the house, whose corner the line only just meets,
    // or against it when the house is a little wider.
    EXPECT_TRUE(sees(barn, 0, {RectangleM(2, 5, 11.9, 15)}));
    EXPECT_FALSE(sees(barn, 0, {RectangleM(2, 5, 12.1, 15)}));
    // A Bay on the front hides nothing: the front goes on beside it.
    const std::vector<Footprint> withBay = {
        Footprint{.mOutline = house},
        Footprint{.mOutline = RectangleM(5, 3, 9, 5), .mPart = BuildingPart::Bay}};
    EXPECT_TRUE(LooksAtStreet(house[0], house[1], lot, withBay, reach));
    // A building beyond the street or behind the wall is in nobody's way.
    EXPECT_TRUE(sees(house, 0, {RectangleM(2, -30, 12, -20)}));
}

TEST(LotFrame, SeesNoStreetPastAnotherWingOfTheSameBuildingOrThroughAHoleInTheLot) {
    const Rings reach = {RectangleM(-50, -10, 70, 0)};
    // A building round three sides of a yard that opens to the east. Edge 5, the south side of its
    // north wing, looks at its south wing.
    const Ring wings{AtM(2, 5),  AtM(18, 5),  AtM(18, 9),  AtM(6, 9),
                     AtM(6, 20), AtM(18, 20), AtM(18, 24), AtM(2, 24)};
    const std::vector<Footprint> buildings = {Footprint{.mOutline = wings}};
    const Rings whole = {RectangleM(0, 0, 20, 40)};
    EXPECT_TRUE(LooksAtStreet(wings[0], wings[1], whole, buildings, reach));
    EXPECT_FALSE(LooksAtStreet(wings[4], wings[5], whole, buildings, reach));
    // Without that wing it would see the street, but not across a hole, which is no land of the
    // Lot.
    const Ring north = RectangleM(2, 20, 18, 24);
    const std::vector<Footprint> alone = {Footprint{.mOutline = north}};
    EXPECT_TRUE(LooksAtStreet(north[0], north[1], whole, alone, reach));
    Ring hole = RectangleM(4, 8, 16, 12);
    std::ranges::reverse(hole);
    EXPECT_FALSE(LooksAtStreet(north[0], north[1], Rings{whole[0], hole}, alone, reach));
}

TEST(LotFrame, SeesTheStreetFromASlantedWallAndThroughACornerOfTheLot) {
    // The street runs along both sides of a corner of the Lot, and a wall at 45 degrees looks
    // exactly at that corner: one of the two edges counts, and both are at the street.
    const Ring corner = RectangleM(0, 0, 30, 30);
    const Rings reach = {
        {AtM(-10, -10), AtM(40, -10), AtM(40, 0), AtM(0, 0), AtM(0, 40), AtM(-10, 40)}};
    const Ring slanted{AtM(10, 6), AtM(20, 16), AtM(16, 20), AtM(6, 10)};
    const std::vector<Footprint> buildings = {Footprint{.mOutline = slanted}};
    const Rings lot = {corner};
    EXPECT_TRUE(LooksAtStreet(slanted[3], slanted[0], lot, buildings, reach));
    // The opposite wall looks at the Lot's far corner, where there is no street.
    EXPECT_FALSE(LooksAtStreet(slanted[1], slanted[2], lot, buildings, reach));
}
