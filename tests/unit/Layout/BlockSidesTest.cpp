#include "Layout/BlockSides.hpp"

#include "Basics/Hash.hpp"
#include "ExampleLayout.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"
#include "Settlement/SettlementAccess.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

// What each side of a Block faces (#345): Layouts made by hand for each rule, and Settlements made
// with MakeSettlement, a town with a park and places on a river.

using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::BlockSide;
using CityGrammar::Detail::CornerLandKind;
using CityGrammar::Detail::FindBlockSides;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::kStreetReachGu;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::MiddleOnLand;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::Railway;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::River;
using CityGrammar::Detail::SideFaces;
using CityGrammar::Detail::SidesOfBlock;
using CityGrammar::Detail::Street;
using ExampleLayout::AtM;
using ExampleLayout::RectangleHoleM;
using ExampleLayout::RectangleM;

namespace {

// The edges of a rectangle made by RectangleM, by index.
constexpr std::size_t kSouth = 0;
constexpr std::size_t kEast = 1;
constexpr std::size_t kNorth = 2;
constexpr std::size_t kWest = 3;

// A street through points in whole metres, `widthM` wide.
Street StreetM(Path centreLine, double widthM) {
    return {.mCentreLine = std::move(centreLine), .mHalfWidthGu = MetresToGu(widthM / 2.0)};
}

// A Block of Lots with the area `area`.
Block BlockOf(Rings area) {
    return {.mDistrict = 0, .mArea = std::move(area)};
}

// A park Block with the area `area`, which is part of the park of Block `partOf`, if given.
Block ParkOf(Rings area, std::optional<std::uint32_t> partOf = std::nullopt) {
    return {
        .mDistrict = 0, .mArea = std::move(area), .mAmenity = AmenityKind::Park, .mPartOf = partOf};
}

// A Layout with one street from west to east along north 0, 12 m wide, and a Block south of it,
// from 0 to 100 m east and from 50 m to 6 m south: its north side lies at the street.
Layout StreetWithBlock() {
    Layout layout;
    layout.mStreets.push_back(StreetM({AtM(-100, 0), AtM(200, 0)}, 12.0));
    layout.mBlocks.push_back(BlockOf({RectangleM(0, -50, 100, -6)}));
    return layout;
}

// The sides of `layout`'s Blocks, which must be found.
std::vector<SidesOfBlock> SidesOf(const Layout& layout) {
    std::optional<std::vector<SidesOfBlock>> sides = FindBlockSides(layout);
    EXPECT_TRUE(sides.has_value());
    return sides.value_or(std::vector<SidesOfBlock>{});
}

// The side `edge` of the outer ring of Block `block`.
BlockSide SideOf(const std::vector<SidesOfBlock>& sides, std::size_t block, std::size_t edge) {
    return sides.at(block).mRings.at(0).at(edge);
}

// A point `east` and `north` grid units from (`eastM`, `northM`).
GridPoint AtMGu(std::int64_t eastM, std::int64_t northM, std::int64_t east, std::int64_t north) {
    const GridPoint at = AtM(eastM, northM);
    return {.mEast = at.mEast + east, .mNorth = at.mNorth + north};
}

// The region within `halfWidthM` of `line`, with mitred corners and flat ends.
Rings Widened(const Path& line, double halfWidthM) {
    const std::optional<Rings> widened = CityGrammar::Detail::WidenPaths(
        std::span<const Path>(&line, 1), MetresToGu(halfWidthM),
        CityGrammar::Detail::OffsetJoin::Mitre, CityGrammar::Detail::PathCap::Butt);
    EXPECT_TRUE(widened.has_value());
    return widened.value_or(Rings{});
}

TEST(FindBlockSides, GivesEachEdgeItsLengthAndNothingWithoutAnythingNear) {
    Layout layout;
    layout.mBlocks.push_back(BlockOf({RectangleM(0, 0, 100, 60), RectangleHoleM(20, 20, 40, 40)}));
    const std::vector<SidesOfBlock> sides = SidesOf(layout);
    ASSERT_EQ(sides.size(), 1U);
    ASSERT_EQ(sides[0].mRings.size(), 2U);
    ASSERT_EQ(sides[0].mRings[0].size(), 4U);
    ASSERT_EQ(sides[0].mRings[1].size(), 4U);
    EXPECT_FALSE(sides[0].mAtPark);
    EXPECT_EQ(sides[0].mRings[0][kSouth],
              (BlockSide{.mFaces = SideFaces::Nothing, .mLengthM = 100.0}));
    EXPECT_EQ(sides[0].mRings[0][kEast].mLengthM, 60.0);
    for (const std::vector<BlockSide>& ring : sides[0].mRings) {
        for (const BlockSide& side : ring) {
            EXPECT_EQ(side.mFaces, SideFaces::Nothing);
            EXPECT_EQ(side.mStreet, std::nullopt);
        }
    }
    EXPECT_EQ(sides[0].mRings[1][0].mLengthM, 20.0);
    // No Blocks, no sides.
    EXPECT_TRUE(SidesOf(Layout{}).empty());
}

TEST(FindBlockSides, FindsTheStreetAtASide) {
    const Layout layout = StreetWithBlock();
    const std::vector<SidesOfBlock> sides = SidesOf(layout);
    EXPECT_EQ(SideOf(sides, 0, kNorth),
              (BlockSide{.mFaces = SideFaces::Street, .mStreet = 0, .mLengthM = 100.0}));
    EXPECT_EQ(SideOf(sides, 0, kSouth).mFaces, SideFaces::Nothing);
    EXPECT_EQ(SideOf(sides, 0, kEast).mFaces, SideFaces::Nothing);
    EXPECT_FALSE(sides[0].mAtPark);
}

TEST(FindBlockSides, FindsAParkAcrossAStreet) {
    Layout layout = StreetWithBlock();
    layout.mBlocks.push_back(ParkOf({RectangleM(0, 6, 100, 50)}));
    const std::vector<SidesOfBlock> sides = SidesOf(layout);
    EXPECT_EQ(SideOf(sides, 0, kNorth),
              (BlockSide{.mFaces = SideFaces::Park, .mStreet = 0, .mLengthM = 100.0}));
    EXPECT_TRUE(sides[0].mAtPark);
    // The park faces the street, and the Block of Lots across it is no park.
    EXPECT_EQ(SideOf(sides, 1, kSouth).mFaces, SideFaces::Street);
    EXPECT_FALSE(sides[1].mAtPark);
}

TEST(FindBlockSides, FindsAParkRightBesideWithoutAStreet) {
    Layout layout = StreetWithBlock();
    layout.mBlocks.push_back(ParkOf({RectangleM(100, -50, 150, -6)}));
    const std::vector<SidesOfBlock> sides = SidesOf(layout);
    EXPECT_EQ(SideOf(sides, 0, kEast), (BlockSide{.mFaces = SideFaces::Park, .mLengthM = 44.0}));
    EXPECT_EQ(SideOf(sides, 0, kNorth).mFaces, SideFaces::Street);
    EXPECT_TRUE(sides[0].mAtPark);
    EXPECT_EQ(SideOf(sides, 1, kWest).mFaces, SideFaces::Nothing);
}

// A park behind the Block across the street lies farther than the street is wide.
TEST(FindBlockSides, LeavesOutAParkBehindAnotherBlock) {
    Layout layout = StreetWithBlock();
    layout.mBlocks.push_back(BlockOf({RectangleM(0, 6, 100, 20)}));
    layout.mBlocks.push_back(ParkOf({RectangleM(0, 20, 100, 60)}));
    const std::vector<SidesOfBlock> sides = SidesOf(layout);
    EXPECT_EQ(SideOf(sides, 0, kNorth).mFaces, SideFaces::Street);
    EXPECT_FALSE(sides[0].mAtPark);
    // The Block in front of the park lies right beside it.
    EXPECT_EQ(SideOf(sides, 1, kNorth).mFaces, SideFaces::Park);
}

// Two streets cross at the origin, and a park lies in the north-east quarter: the Blocks in the
// quarters beside it face it across a street, and the one in the south-west quarter doesn't.
TEST(FindBlockSides, LeavesOutAParkRoundACorner) {
    Layout layout;
    layout.mStreets.push_back(StreetM({AtM(-100, 0), AtM(0, 0), AtM(100, 0)}, 12.0));
    layout.mStreets.push_back(StreetM({AtM(0, -100), AtM(0, 0), AtM(0, 100)}, 12.0));
    layout.mBlocks.push_back(BlockOf({RectangleM(-80, -80, -6, -6)}));
    layout.mBlocks.push_back(ParkOf({RectangleM(6, 6, 80, 80)}));
    layout.mBlocks.push_back(BlockOf({RectangleM(-80, 6, -6, 80)}));
    layout.mBlocks.push_back(BlockOf({RectangleM(6, -80, 80, -6)}));
    const std::vector<SidesOfBlock> sides = SidesOf(layout);
    EXPECT_EQ(SideOf(sides, 0, kNorth),
              (BlockSide{.mFaces = SideFaces::Street, .mStreet = 0, .mLengthM = 74.0}));
    EXPECT_EQ(SideOf(sides, 0, kEast),
              (BlockSide{.mFaces = SideFaces::Street, .mStreet = 1, .mLengthM = 74.0}));
    EXPECT_FALSE(sides[0].mAtPark);
    EXPECT_EQ(SideOf(sides, 2, kEast),
              (BlockSide{.mFaces = SideFaces::Park, .mStreet = 1, .mLengthM = 74.0}));
    EXPECT_EQ(SideOf(sides, 3, kNorth),
              (BlockSide{.mFaces = SideFaces::Park, .mStreet = 0, .mLengthM = 74.0}));
}

// A park across the street along a share of the side's 100 m, in grid units beyond 50 m: the
// park's land is grown by kStreetReachGu at its end, as every land is to find what lies at it.
SideFaces FacingParkAlong(std::int64_t beyondHalfGu) {
    Layout layout = StreetWithBlock();
    layout.mBlocks.push_back(ParkOf(
        {{AtM(0, 6), AtMGu(50, 6, beyondHalfGu, 0), AtMGu(50, 50, beyondHalfGu, 0), AtM(0, 50)}}));
    return SideOf(SidesOf(layout), 0, kNorth).mFaces;
}

TEST(FindBlockSides, CountsAParkAcrossOnlyForMoreThanHalfTheSide) {
    EXPECT_EQ(FacingParkAlong(64 - kStreetReachGu), SideFaces::Park);
    EXPECT_EQ(FacingParkAlong(1 - kStreetReachGu), SideFaces::Park);
    EXPECT_EQ(FacingParkAlong(-kStreetReachGu), SideFaces::Street);
    EXPECT_EQ(FacingParkAlong(-64 - kStreetReachGu), SideFaces::Street);
}

// Two pieces of one park side by side across the street: together they take the whole side, and
// they don't make each other face a park. Two parks side by side do.
TEST(FindBlockSides, CountsTheBlocksOfOneParkTogetherButNotAgainstEachOther) {
    Layout layout = StreetWithBlock();
    layout.mBlocks.push_back(ParkOf({RectangleM(0, 6, 40, 50)}));
    layout.mBlocks.push_back(ParkOf({RectangleM(40, 6, 100, 50)}, 1));
    std::vector<SidesOfBlock> sides = SidesOf(layout);
    EXPECT_EQ(SideOf(sides, 0, kNorth).mFaces, SideFaces::Park);
    EXPECT_EQ(SideOf(sides, 1, kEast).mFaces, SideFaces::Nothing);
    EXPECT_EQ(SideOf(sides, 2, kWest).mFaces, SideFaces::Nothing);
    EXPECT_FALSE(sides[1].mAtPark);
    EXPECT_FALSE(sides[2].mAtPark);

    layout.mBlocks[2].mPartOf = std::nullopt;
    sides = SidesOf(layout);
    EXPECT_EQ(SideOf(sides, 0, kNorth).mFaces, SideFaces::Park);
    EXPECT_EQ(SideOf(sides, 1, kEast).mFaces, SideFaces::Park);
    EXPECT_EQ(SideOf(sides, 2, kWest).mFaces, SideFaces::Park);
    EXPECT_TRUE(sides[1].mAtPark);
}

// A Block round a square of two streets, with a park in the middle: the sides of its hole face the
// park across the streets, away from the Block, which lies outside the hole.
TEST(FindBlockSides, LooksAwayFromTheBlockFromTheSidesOfAHole) {
    Layout layout;
    layout.mStreets.push_back(StreetM({AtM(-24, -24), AtM(24, -24), AtM(24, 24)}, 12.0));
    layout.mStreets.push_back(StreetM({AtM(24, 24), AtM(-24, 24), AtM(-24, -24)}, 12.0));
    layout.mBlocks.push_back(
        BlockOf({RectangleM(-80, -80, 80, 80), RectangleHoleM(-30, -30, 30, 30)}));
    layout.mBlocks.push_back(ParkOf({RectangleM(-18, -18, 18, 18)}));
    const std::vector<SidesOfBlock> sides = SidesOf(layout);
    ASSERT_EQ(sides.at(0).mRings.size(), 2U);
    for (const BlockSide& side : sides[0].mRings[0]) {
        EXPECT_EQ(side.mFaces, SideFaces::Nothing);
    }
    // The hole runs clockwise from its south-west corner: west, north, east and south.
    const std::vector<BlockSide>& hole = sides[0].mRings[1];
    ASSERT_EQ(hole.size(), 4U);
    EXPECT_EQ(hole[0], (BlockSide{.mFaces = SideFaces::Park, .mStreet = 1, .mLengthM = 60.0}));
    EXPECT_EQ(hole[1], (BlockSide{.mFaces = SideFaces::Park, .mStreet = 1, .mLengthM = 60.0}));
    EXPECT_EQ(hole[2], (BlockSide{.mFaces = SideFaces::Park, .mStreet = 0, .mLengthM = 60.0}));
    EXPECT_EQ(hole[3], (BlockSide{.mFaces = SideFaces::Park, .mStreet = 0, .mLengthM = 60.0}));
    EXPECT_TRUE(sides[0].mAtPark);
    // The park's own sides face the streets.
    for (const BlockSide& side : sides[1].mRings[0]) {
        EXPECT_EQ(side.mFaces, SideFaces::Street);
    }
}

// Where two streets meet on a line, the side's street is the one whose centre line lies nearest
// the middle of the side, and on a tie the one with the lower index.
TEST(FindBlockSides, TakesTheNearestStreetAtAJunctionThenTheLowerIndex) {
    Layout layout;
    layout.mStreets.push_back(StreetM({AtM(-100, 0), AtM(0, 0)}, 12.0));
    layout.mStreets.push_back(StreetM({AtM(0, 0), AtM(100, 0)}, 12.0));
    layout.mBlocks.push_back(BlockOf({RectangleM(-20, -50, 20, -6)}));
    layout.mBlocks.push_back(BlockOf({RectangleM(-18, -100, 20, -56)}));
    layout.mBlocks.push_back(BlockOf({RectangleM(-18, 6, 20, 50)}));
    const std::vector<SidesOfBlock> sides = SidesOf(layout);
    EXPECT_EQ(SideOf(sides, 0, kNorth).mStreet, 0U);
    EXPECT_EQ(SideOf(sides, 2, kSouth).mStreet, 1U);
    EXPECT_EQ(SideOf(sides, 1, kNorth).mFaces, SideFaces::Nothing);
    EXPECT_EQ(SideOf(sides, 1, kNorth).mStreet, std::nullopt);
}

// A side right opposite a street that ends at another one gets the street it lies at, though the
// centre line of the one that ends there is as near and has the lower index: its own land ends flat
// at the other's centre line. That holds whether or not the other street has a point there.
TEST(FindBlockSides, GivesASideOppositeTheEndOfAStreetTheOneThatRunsOn) {
    for (const Path& through :
         {Path{AtM(-100, 0), AtM(100, 0)}, Path{AtM(-100, 0), AtM(0, 0), AtM(100, 0)}}) {
        SCOPED_TRACE(std::format("{} points", through.size()));
        for (const double widthM : {8.0, 12.0, 20.0}) {
            SCOPED_TRACE(std::format("the street that ends is {} m wide", widthM));
            Layout layout;
            layout.mStreets.push_back(StreetM({AtM(0, 100), AtM(0, 0)}, widthM));
            layout.mStreets.push_back(StreetM(through, 12.0));
            layout.mBlocks.push_back(BlockOf({RectangleM(-20, -50, 20, -6)}));
            const BlockSide side = SideOf(SidesOf(layout), 0, kNorth);
            EXPECT_EQ(side.mFaces, SideFaces::Street);
            EXPECT_EQ(side.mStreet, 1U);
        }
    }
}

// In the corner that StreetLand fills where two streets share a point, no street's own land lies:
// the nearest street counts there, then the lower index. A lane that ends at the same point is as
// near, but too narrow to reach there, so it doesn't count.
TEST(FindBlockSides, TakesTheNearestStreetThatReachesIntoAFilledCorner) {
    Layout layout;
    layout.mStreets.push_back(StreetM({AtM(-100, -50), AtM(0, 0)}, 4.0));
    layout.mStreets.push_back(StreetM({AtM(-100, 0), AtM(0, 0)}, 12.0));
    layout.mStreets.push_back(StreetM({AtM(0, 0), AtM(0, -100)}, 12.0));
    // The middle of its south side is 3 m east and 6 m north of the point they share.
    layout.mBlocks.push_back(BlockOf({RectangleM(1, 6, 5, 50)}));
    const BlockSide side = SideOf(SidesOf(layout), 0, kSouth);
    EXPECT_EQ(side.mFaces, SideFaces::Street);
    EXPECT_EQ(side.mStreet, 1U);
}

// A Block whose corner at a crossing is cut off straight faces the Corner land there: a street,
// the nearest, though the land of neither street lies at the middle of that side.
TEST(FindBlockSides, CountsTheCornerLandAsAStreet) {
    Layout layout;
    layout.mStreets.push_back(StreetM({AtM(-100, 0), AtM(0, 0), AtM(100, 0)}, 12.0));
    layout.mStreets.push_back(StreetM({AtM(0, -100), AtM(0, 0), AtM(0, 100)}, 12.0));
    layout.mCornerLand.push_back(
        {.mKind = CornerLandKind::CutOff, .mArea = {{AtM(-16, -6), AtM(-6, -6), AtM(-6, -16)}}});
    layout.mBlocks.push_back(
        BlockOf({{AtM(-80, -80), AtM(-6, -80), AtM(-6, -16), AtM(-16, -6), AtM(-80, -6)}}));
    const std::vector<SidesOfBlock> sides = SidesOf(layout);
    // The middle of the cut lies 11 m from both centre lines.
    EXPECT_EQ(SideOf(sides, 0, 2).mFaces, SideFaces::Street);
    EXPECT_EQ(SideOf(sides, 0, 2).mStreet, 0U);
    EXPECT_EQ(SideOf(sides, 0, 1).mStreet, 1U);
    EXPECT_EQ(SideOf(sides, 0, 3).mStreet, 0U);
    // Without the Corner land, the cut faces nothing.
    layout.mCornerLand.clear();
    EXPECT_EQ(SideOf(SidesOf(layout), 0, 2).mFaces, SideFaces::Nothing);
}

// A river from south to north along 200 m east, with 20 m of water and 34 m of Bank on each
// side, so its land reaches from 156 to 244 m east.
River RiverAt200() {
    const Path line = {AtM(200, -300), AtM(200, 300)};
    return {.mCentreLine = line,
            .mWaterWidthGu = MetresToGu(20.0),
            .mWater = Widened(line, 10.0),
            .mLand = Widened(line, 44.0)};
}

// A railway from south to north along 200 m west, whose land reaches 16 m on each side.
Railway RailwayAtMinus200() {
    const Path line = {AtM(-200, -300), AtM(-200, 300)};
    return {.mCentreLine = line, .mLand = Widened(line, 16.0)};
}

TEST(FindBlockSides, FindsTheBankAndTheRailwayRightBeside) {
    Layout layout;
    layout.mRiver = RiverAt200();
    layout.mRailway = RailwayAtMinus200();
    layout.mBlocks.push_back(BlockOf({RectangleM(100, -50, 156, 50)}));
    layout.mBlocks.push_back(BlockOf({RectangleM(-184, -50, -120, 50)}));
    const std::vector<SidesOfBlock> sides = SidesOf(layout);
    EXPECT_EQ(SideOf(sides, 0, kEast), (BlockSide{.mFaces = SideFaces::Bank, .mLengthM = 100.0}));
    EXPECT_EQ(SideOf(sides, 0, kWest).mFaces, SideFaces::Nothing);
    EXPECT_EQ(SideOf(sides, 1, kWest),
              (BlockSide{.mFaces = SideFaces::Railway, .mLengthM = 100.0}));
    EXPECT_EQ(SideOf(sides, 1, kEast).mFaces, SideFaces::Nothing);
}

// A street on the Bank belongs to the Bank: the side at it faces the street, with the Bank behind
// it. So does a side at a street in front of the river's land, and one at a street along the
// railway has the railway behind it. A street in front of another Block has nothing behind it.
TEST(FindBlockSides, FindsTheBankOrTheRailwayBehindAStreet) {
    Layout layout;
    layout.mRiver = RiverAt200();
    layout.mRailway = RailwayAtMinus200();
    // On the Bank, 2 m into the river's land.
    layout.mStreets.push_back(StreetM({AtM(164, -300), AtM(164, 300)}, 12.0));
    // In front of the railway's land.
    layout.mStreets.push_back(StreetM({AtM(-178, -300), AtM(-178, 300)}, 12.0));
    // In front of the river's land, further north.
    layout.mStreets.push_back(StreetM({AtM(150, 100), AtM(150, 300)}, 12.0));
    layout.mBlocks.push_back(BlockOf({RectangleM(100, -50, 158, 50)}));
    layout.mBlocks.push_back(BlockOf({RectangleM(-172, -50, -120, 50)}));
    layout.mBlocks.push_back(BlockOf({RectangleM(80, 120, 144, 200)}));
    // A Block with a street in front of another one, away from the lines.
    layout.mStreets.push_back(StreetM({AtM(0, -300), AtM(0, 300)}, 12.0));
    layout.mBlocks.push_back(BlockOf({RectangleM(-60, -50, -6, 50)}));
    layout.mBlocks.push_back(BlockOf({RectangleM(6, -50, 60, 50)}));
    const std::vector<SidesOfBlock> sides = SidesOf(layout);
    EXPECT_EQ(
        SideOf(sides, 0, kEast),
        (BlockSide{
            .mFaces = SideFaces::Street, .mStreet = 0, .mLengthM = 100.0, .mBankBehind = true}));
    EXPECT_EQ(
        SideOf(sides, 1, kWest),
        (BlockSide{
            .mFaces = SideFaces::Street, .mStreet = 1, .mLengthM = 100.0, .mRailwayBehind = true}));
    EXPECT_EQ(
        SideOf(sides, 2, kEast),
        (BlockSide{
            .mFaces = SideFaces::Street, .mStreet = 2, .mLengthM = 80.0, .mBankBehind = true}));
    EXPECT_EQ(SideOf(sides, 3, kEast),
              (BlockSide{.mFaces = SideFaces::Street, .mStreet = 3, .mLengthM = 100.0}));
}

// ---------- Settlements made with MakeSettlement ----------

const std::vector<std::string_view>& BuiltInTexts() {
    static const std::vector<std::string_view> texts = [] {
        std::vector<std::string_view> all;
        for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
            all.push_back(file.mText);
        }
        return all;
    }();
    return texts;
}

// The seeds of the Settlements made here.
constexpr std::array<std::uint64_t, 3> kSeeds = {1, 2, 3};

// A grown town of 130 and then 900 of the Gründerzeit, which makes one park due: 1,030 Main
// Buildings and one park for each 1,000 of them.
CityGrammar::SettlementSettings TownWithPark(std::uint64_t seed) {
    return {.mSeed = seed,
            .mPhases = {{.mEra = "Pre-industrial",
                         .mMainBuildings = 130,
                         .mDistrictKind = "grown_town",
                         .mRank = CityGrammar::Rank::SmallTown},
                        {.mEra = "Gründerzeit", .mMainBuildings = 900}}};
}

// Checks that `sides` has one side for each edge of each Block of `layout`, and that each street
// it names exists.
void ExpectOneSideForEachEdge(const Layout& layout, const std::vector<SidesOfBlock>& sides) {
    ASSERT_EQ(sides.size(), layout.mBlocks.size());
    for (std::size_t block = 0; block < sides.size(); ++block) {
        const Rings& area = layout.mBlocks[block].mArea;
        ASSERT_EQ(sides[block].mRings.size(), area.size());
        bool atPark = false;
        for (std::size_t ring = 0; ring < area.size(); ++ring) {
            ASSERT_EQ(sides[block].mRings[ring].size(), area[ring].size());
            for (const BlockSide& side : sides[block].mRings[ring]) {
                atPark = atPark || side.mFaces == SideFaces::Park;
                if (side.mFaces == SideFaces::Street) {
                    ASSERT_TRUE(side.mStreet.has_value());
                }
                if (side.mStreet.has_value()) {
                    EXPECT_LT(*side.mStreet, layout.mStreets.size());
                }
                EXPECT_GT(side.mLengthM, 0.0);
            }
        }
        EXPECT_EQ(sides[block].mAtPark, atPark);
    }
}

// Whether `point` lies on `rings`, its edges included.
bool OnLand(std::span<const Ring> rings, const GridPoint& point) {
    return MiddleOnLand(rings, point, point);
}

// A point on the side from `from` to `to` at `share` of its length, moved `awayM` to its right,
// away from the Block.
GridPoint AwayFrom(const GridPoint& from, const GridPoint& to, double share, double awayM) {
    const auto east = static_cast<double>(to.mEast - from.mEast);
    const auto north = static_cast<double>(to.mNorth - from.mNorth);
    const double length = std::sqrt((east * east) + (north * north));
    const double awayGu = static_cast<double>(MetresToGu(awayM));
    return {.mEast = from.mEast + static_cast<std::int64_t>(
                                      std::llround((east * share) + (north * awayGu / length))),
            .mNorth = from.mNorth + static_cast<std::int64_t>(
                                        std::llround((north * share) - (east * awayGu / length)))};
}

// Whether a park other than `except` holds `point`.
bool InPark(const Layout& layout, const GridPoint& point, std::optional<std::uint32_t> except) {
    for (std::size_t block = 0; block < layout.mBlocks.size(); ++block) {
        const Block& each = layout.mBlocks[block];
        const std::uint32_t park = each.mPartOf.value_or(static_cast<std::uint32_t>(block));
        if (each.mAmenity == AmenityKind::Park && park != except && OnLand(each.mArea, point)) {
            return true;
        }
    }
    return false;
}

// A fingerprint of `sides`, which every build on every system must give the same.
std::uint64_t Fingerprint(const std::vector<SidesOfBlock>& sides) {
    std::uint64_t print = 0;
    const auto add = [&](std::uint64_t value) {
        print = CityGrammar::Detail::MixBits(print ^ (value + CityGrammar::Detail::kGoldenGamma));
    };
    for (const SidesOfBlock& block : sides) {
        add(block.mAtPark ? 1 : 0);
        for (const std::vector<BlockSide>& ring : block.mRings) {
            for (const BlockSide& side : ring) {
                add(static_cast<std::uint64_t>(side.mFaces));
                add(side.mStreet.value_or(0xFFFFFFFFU));
                add(std::bit_cast<std::uint64_t>(side.mLengthM));
                add((side.mBankBehind ? 1U : 0U) + (side.mRailwayBehind ? 2U : 0U));
            }
        }
    }
    return print;
}

// In a town with a park, every Block of Lots that faces a park straight across a street says so:
// the middle of each of its sides that lies at a street, and the points at a quarter and three
// quarters of it, have the street straight across, and a park just beyond it.
TEST(FindBlockSides, FindsTheBlocksAtTheParkOfATown) {
    CityGrammar::ThreadPool pool(8);
    std::size_t parks = 0;
    std::size_t acrossFromPark = 0;
    std::size_t atPark = 0;
    std::vector<std::uint64_t> prints;
    for (const std::uint64_t seed : kSeeds) {
        SCOPED_TRACE(std::format("seed {}", seed));
        const CityGrammar::Result<CityGrammar::Settlement> made =
            CityGrammar::MakeSettlement(TownWithPark(seed), BuiltInTexts(), &pool, nullptr);
        ASSERT_TRUE(made.has_value()) << made.error().mMessage;
        const Layout& layout = CityGrammar::Detail::LayoutOf(*made);
        const auto start = std::chrono::steady_clock::now();
        const std::optional<std::vector<SidesOfBlock>> found = FindBlockSides(layout);
        const std::chrono::duration<double> took = std::chrono::steady_clock::now() - start;
        ASSERT_TRUE(found.has_value());
        std::size_t edges = 0;
        for (const Block& block : layout.mBlocks) {
            for (const Ring& ring : block.mArea) {
                edges += ring.size();
            }
        }
        std::printf("Seed %llu: %u Main Buildings, %zu Blocks, %zu sides, %zu streets: %.3f s.\n",
                    static_cast<unsigned long long>(seed),
                    layout.mPhases.front().mMainBuildingsMade +
                        layout.mPhases.back().mMainBuildingsMade,
                    layout.mBlocks.size(), edges, layout.mStreets.size(), took.count());
        ASSERT_NO_FATAL_FAILURE(ExpectOneSideForEachEdge(layout, *found));
        prints.push_back(Fingerprint(*found));

        const std::optional<Rings> streetLand = CityGrammar::Detail::StreetLandOf(layout);
        ASSERT_TRUE(streetLand.has_value());
        for (std::size_t index = 0; index < layout.mBlocks.size(); ++index) {
            const Block& block = layout.mBlocks[index];
            if (block.mAmenity == AmenityKind::Park) {
                parks += block.mPartOf.has_value() ? 0U : 1U;
                continue;
            }
            atPark += (*found)[index].mAtPark ? 1U : 0U;
            bool facesPark = false;
            for (std::size_t r = 0; r < block.mArea.size(); ++r) {
                const Ring& ring = block.mArea[r];
                for (std::size_t i = 0; i < ring.size(); ++i) {
                    const BlockSide& side = (*found)[index].mRings[r][i];
                    if (!side.mStreet.has_value()) {
                        continue;
                    }
                    const double widthM = CityGrammar::Detail::GuToMetres(
                        2 * layout.mStreets[*side.mStreet].mHalfWidthGu);
                    const GridPoint& from = ring[i];
                    const GridPoint& to = ring[(i + 1) % ring.size()];
                    bool all = true;
                    for (const double share : {0.25, 0.5, 0.75}) {
                        all = all && OnLand(*streetLand, AwayFrom(from, to, share, widthM / 2.0)) &&
                              InPark(layout, AwayFrom(from, to, share, widthM + 0.5), std::nullopt);
                    }
                    facesPark = facesPark || all;
                }
            }
            if (facesPark) {
                ++acrossFromPark;
                EXPECT_TRUE((*found)[index].mAtPark) << std::format("Block {}", index);
            }
        }
    }
    ASSERT_GT(parks, 0U) << "none of the Settlements has a park, so nothing was checked";
    EXPECT_GT(acrossFromPark, 0U);
    EXPECT_GE(atPark, acrossFromPark);
    std::printf("%zu parks, %zu Blocks across a street from one, %zu at one.\n", parks,
                acrossFromPark, atPark);
    // The same Layout gives the same sides in every build, on every system. A change that changes
    // these Layouts changes the prints too.
    EXPECT_EQ(prints, (std::vector<std::uint64_t>{16113236599411749533U, 13545794746225760505U,
                                                  11657865799977893352U}));
}

// Whether the side from `from` to `to` touches the land of `street`: comes within its half width
// and kStreetReachGu of its centre line, exactly.
bool TouchesStreet(const Street& street, const GridPoint& from, const GridPoint& to) {
    for (std::size_t i = 0; i + 1 < street.mCentreLine.size(); ++i) {
        if (CityGrammar::Detail::SegmentsNearer(from, to, street.mCentreLine[i],
                                                street.mCentreLine[i + 1],
                                                street.mHalfWidthGu + kStreetReachGu + 1)) {
            return true;
        }
    }
    return false;
}

// In old towns on a river, no side faces a street that it doesn't touch. None of their sides lies
// at the Bank, because Growth keeps the Blocks of an old place short of the river's land, so only
// the Layouts made by hand above show a side that faces one.
TEST(FindBlockSides, FacesOnlyStreetsItTouchesInATownOnARiver) {
    CityGrammar::ThreadPool pool(8);
    std::size_t withStreet = 0;
    for (const std::uint64_t seed : kSeeds) {
        SCOPED_TRACE(std::format("seed {}", seed));
        const CityGrammar::SettlementSettings settings{
            .mSeed = seed,
            .mRiver = CityGrammar::RiverSettings{.mDistanceM = 150.0},
            .mPhases = {
                {.mEra = "Pre-industrial", .mMainBuildings = 130, .mDistrictKind = "grown_town"}}};
        const CityGrammar::Result<CityGrammar::Settlement> made =
            CityGrammar::MakeSettlement(settings, BuiltInTexts(), &pool, nullptr);
        ASSERT_TRUE(made.has_value()) << made.error().mMessage;
        const Layout& layout = CityGrammar::Detail::LayoutOf(*made);
        ASSERT_TRUE(layout.mRiver.has_value());
        const std::optional<std::vector<SidesOfBlock>> found = FindBlockSides(layout);
        ASSERT_TRUE(found.has_value());
        ASSERT_NO_FATAL_FAILURE(ExpectOneSideForEachEdge(layout, *found));
        for (std::size_t block = 0; block < layout.mBlocks.size(); ++block) {
            const Rings& area = layout.mBlocks[block].mArea;
            for (std::size_t ring = 0; ring < area.size(); ++ring) {
                for (std::size_t i = 0; i < area[ring].size(); ++i) {
                    SCOPED_TRACE(std::format("Block {}, ring {}, side {}", block, ring, i));
                    const BlockSide& side = (*found)[block].mRings[ring][i];
                    if (side.mStreet.has_value()) {
                        ++withStreet;
                        EXPECT_TRUE(TouchesStreet(layout.mStreets[*side.mStreet], area[ring][i],
                                                  area[ring][(i + 1) % area[ring].size()]));
                    }
                }
            }
        }
    }
    EXPECT_GT(withStreet, 0U);
}

} // namespace
