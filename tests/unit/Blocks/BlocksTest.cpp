#include "Blocks/Blocks.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"
#include "Rules/Facts.hpp"
#include "unit/Blocks/BentNet.hpp"
#include "unit/Layout/ExampleLayout.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

using CityGrammar::Detail::AddBlocks;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::Boolean;
using CityGrammar::Detail::BooleanAreas;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::FindDefect;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Int128;
using CityGrammar::Detail::kRoundingGu;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::OffsetJoin;
using CityGrammar::Detail::OffsetRings;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::StreetLand;
using CityGrammar::Detail::ToDouble;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using ExampleLayout::AtM;
using ExampleLayout::RectangleHoleM;
using ExampleLayout::RectangleM;

namespace {

// A straight or bent street through points in whole metres, `widthM` wide.
Street StreetM(std::vector<GridPoint> centreLine, double widthM) {
    return {.mCentreLine = std::move(centreLine), .mHalfWidthGu = MetresToGu(widthM / 2.0)};
}

// A Layout of one District with this outline and these streets, and nothing else.
Layout OneDistrict(Rings outline, std::vector<Street> streets) {
    Layout layout;
    layout.mPhases.push_back(CityGrammar::Detail::Phase{.mEra = "Gründerzeit"});
    layout.mDistricts.push_back(
        {.mOutline = std::move(outline), .mEra = "Gründerzeit", .mDistrictKind = "Tenements"});
    layout.mStreets = std::move(streets);
    return layout;
}

// The areas of the Blocks of `layout`.
std::vector<Rings> BlockAreas(const Layout& layout) {
    std::vector<Rings> areas;
    for (const Block& block : layout.mBlocks) {
        areas.push_back(block.mArea);
    }
    return areas;
}

// The Blocks a Layout's District 0 gets.
std::vector<Rings> BlocksOfDistrictZero(Layout layout) {
    AddBlocks(layout, 0);
    return BlockAreas(layout);
}

// The area of `area`, in square metres.
double AreaSquareM(const Rings& area) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(area));
}

// Twice an area of whole square metres in square grid units, as TwiceSignedArea gives it.
Int128 TwiceSquareMetres(std::int64_t squareMetres) {
    const std::int64_t metreGu = MetresToGu(1.0);
    return Int128(2 * squareMetres * metreGu * metreGu);
}

} // namespace

TEST(Blocks, ADistrictWithStreetsAlongItsOutlineAndAcrossItsMiddleGetsTwoSquareBlocks) {
    const Layout layout = OneDistrict({RectangleM(0, 0, 200, 100)},
                                      {StreetM({AtM(0, 0), AtM(100, 0), AtM(200, 0)}, 10.0),
                                       StreetM({AtM(0, 100), AtM(100, 100), AtM(200, 100)}, 10.0),
                                       StreetM({AtM(0, 0), AtM(0, 100)}, 10.0),
                                       StreetM({AtM(200, 0), AtM(200, 100)}, 10.0),
                                       StreetM({AtM(100, 0), AtM(100, 100)}, 10.0)});
    const std::vector<Rings> expected{{RectangleM(5, 5, 95, 95)}, {RectangleM(105, 5, 195, 95)}};
    EXPECT_EQ(BlocksOfDistrictZero(layout), expected);
}

TEST(Blocks, ADistrictWithoutStreetsIsOneBlock) {
    Layout layout = OneDistrict({RectangleM(0, 0, 120, 80)}, {});
    AddBlocks(layout, 0);
    ASSERT_EQ(layout.mBlocks.size(), 1U);
    EXPECT_EQ(layout.mBlocks[0].mDistrict, 0U);
    EXPECT_EQ(layout.mBlocks[0].mArea, Rings{RectangleM(0, 0, 120, 80)});
}

TEST(Blocks, AStreetThatEndsInsideABlockDoesNotDivideIt) {
    const Layout layout =
        OneDistrict({RectangleM(0, 0, 100, 100)}, {StreetM({AtM(50, 0), AtM(50, 60)}, 10.0)});
    const std::vector<Rings> blocks = BlocksOfDistrictZero(layout);
    ASSERT_EQ(blocks.size(), 1U);
    // The street takes 10 m × 60 m of the District.
    EXPECT_EQ(TwiceSignedArea(blocks[0]), TwiceSquareMetres(10'000 - 600));
}

TEST(Blocks, ARingOfStreetsGivesTwoBlocksAndTheOuterOneHasAHole) {
    // Two bent streets that meet at two corners make the ring, so every corner is filled.
    const Layout layout = OneDistrict({RectangleM(0, 0, 200, 200)},
                                      {StreetM({AtM(50, 50), AtM(150, 50), AtM(150, 150)}, 10.0),
                                       StreetM({AtM(150, 150), AtM(50, 150), AtM(50, 50)}, 10.0)});
    const std::vector<Rings> expected{
        {RectangleM(0, 0, 200, 200), RectangleHoleM(45, 45, 155, 155)},
        {RectangleM(55, 55, 145, 145)},
    };
    EXPECT_EQ(BlocksOfDistrictZero(layout), expected);
}

TEST(Blocks, LeaveOutTheLandThatBlocksOfTheDistrictAlreadyTake) {
    // A churchyard in the middle of the land south of the street, and a green with a hole that
    // reaches to the street north of it: the rest of the land becomes Blocks.
    Layout layout =
        OneDistrict({RectangleM(0, 0, 200, 100)}, {StreetM({AtM(0, 50), AtM(200, 50)}, 10.0)});
    layout.mBlocks.push_back(
        {.mDistrict = 0, .mArea = {RectangleM(80, 10, 120, 40)}, .mAmenity = AmenityKind::Church});
    layout.mBlocks.push_back(
        {.mDistrict = 0,
         .mArea = {RectangleM(50, 55, 150, 100), RectangleHoleM(90, 70, 110, 90)},
         .mAmenity = AmenityKind::Green});
    const std::vector<Rings> blocks = BlocksOfDistrictZero(layout);
    ASSERT_EQ(blocks.size(), 6U);
    // The two that were there stay as they were, first.
    EXPECT_EQ(blocks[0], layout.mBlocks[0].mArea);
    EXPECT_EQ(blocks[1], layout.mBlocks[1].mArea);
    // South of the street, one Block round the churchyard, with it as a hole.
    const std::vector<Rings> expected{
        {RectangleM(0, 0, 200, 45), RectangleHoleM(80, 10, 120, 40)},
        {RectangleM(0, 55, 50, 100)},
        {RectangleM(150, 55, 200, 100)},
        {RectangleM(90, 70, 110, 90)},
    };
    EXPECT_EQ(std::vector<Rings>(blocks.begin() + 2, blocks.end()), expected);
}

TEST(Blocks, AGreenThatFillsTheCornerBetweenTwoStreetsGetsNoBlockOnTopOfIt) {
    // The green of a later Phase, taken from one of #306 with only the two streets beside it: it
    // fills the corner between them to within rounding, so its points are grid units. The union of
    // the streets' land and the green held the two as rings of their own that touch along both
    // sides, and Clipper2 left the green in the difference with them: a Block on top of it.
    const std::vector<Street> streets = {
        {.mCentreLine = {{25770, -420454}, {62347, -559800}}, .mHalfWidthGu = MetresToGu(12.0)},
        {.mCentreLine = {{17054, -405624}, {-16250, -540375}}, .mHalfWidthGu = MetresToGu(7.5)}};
    Rings green = {{{48761, -556442}, {17307, -436610}, {-8793, -542217}}};
    CityGrammar::Detail::MakeCanonicalArea(green);
    Layout layout =
        OneDistrict({{{62347, -559800}, {430080, -286720}, {-222464, -489408}}}, streets);
    layout.mBlocks.push_back({.mDistrict = 0, .mArea = green, .mAmenity = AmenityKind::Green});
    AddBlocks(layout, 0);
    // The green, and a Block on the far side of each street.
    ASSERT_EQ(layout.mBlocks.size(), 3U);
    EXPECT_EQ(layout.mBlocks[0].mArea, green);
    for (std::size_t i = 1; i < layout.mBlocks.size(); ++i) {
        const std::optional<Rings> common =
            Boolean(BooleanOperation::Intersection, green, layout.mBlocks[i].mArea);
        ASSERT_TRUE(common.has_value());
        EXPECT_LT(TwiceAreaToSquareMetres(TwiceSignedArea(*common)), 1.0);
    }
}

TEST(Blocks, AHairBetweenAStreetAndAnAmenityJoinsNoBlocks) {
    // The churchyard reaches from the street to the edge of the District and parts the land north
    // of the street. Rounding moved the points of its south side a grid unit, as where Growth cuts
    // it along a slanted street: up, which leaves a hair, or some up and some down, which crosses.
    const std::int64_t southGu = MetresToGu(55.0);
    const std::vector<std::vector<std::int64_t>> sides = {
        {1, 1, 1, 1}, {1, -1, -1, 1}, {1, -1, 1, 1}};
    for (const std::vector<std::int64_t>& offGu : sides) {
        Layout layout =
            OneDistrict({RectangleM(0, 0, 200, 100)}, {StreetM({AtM(0, 50), AtM(200, 50)}, 10.0)});
        Ring churchyard;
        for (std::size_t i = 0; i < offGu.size(); ++i) {
            churchyard.push_back({.mEast = MetresToGu(80.0 + (static_cast<double>(i) * 10.0)),
                                  .mNorth = southGu + offGu[i]});
        }
        churchyard.push_back(AtM(110, 100));
        churchyard.push_back(AtM(80, 100));
        layout.mBlocks.push_back(
            {.mDistrict = 0, .mArea = {churchyard}, .mAmenity = AmenityKind::Church});
        AddBlocks(layout, 0);
        // The churchyard, then the land south of the street, west and east of the churchyard.
        ASSERT_EQ(layout.mBlocks.size(), 4U);
        EXPECT_EQ(layout.mBlocks[0].mArea, Rings{churchyard});
        for (const Block& block : layout.mBlocks) {
            for (const Ring& ring : block.mArea) {
                EXPECT_FALSE(FindDefect(ring).has_value());
            }
        }
        // A hair that joins nothing may stay: a grid unit along the 30 m of the south side.
        EXPECT_NEAR(AreaSquareM(layout.mBlocks[1].mArea), 200.0 * 45.0, 0.03);
        EXPECT_NEAR(AreaSquareM(layout.mBlocks[2].mArea), 80.0 * 45.0, 0.03);
        EXPECT_NEAR(AreaSquareM(layout.mBlocks[3].mArea), 90.0 * 45.0, 0.03);
    }
}

TEST(Blocks, AGapWiderThanRoundingStillJoinsABlock) {
    // The churchyard lies 5 grid units off the street, more than kRoundingGu from both sides fills.
    Layout layout =
        OneDistrict({RectangleM(0, 0, 200, 100)}, {StreetM({AtM(0, 50), AtM(200, 50)}, 10.0)});
    const std::int64_t southGu = MetresToGu(55.0) + (2 * kRoundingGu) + 1;
    layout.mBlocks.push_back({.mDistrict = 0,
                              .mArea = {{{.mEast = MetresToGu(80.0), .mNorth = southGu},
                                         {.mEast = MetresToGu(110.0), .mNorth = southGu},
                                         AtM(110, 100),
                                         AtM(80, 100)}},
                              .mAmenity = AmenityKind::Church});
    AddBlocks(layout, 0);
    EXPECT_EQ(layout.mBlocks.size(), 3U);
}

TEST(Blocks, ADistrictAroundAnotherGetsNoBlockInsideItAndLeavesItsBlocksAsTheyWere) {
    Layout layout = ExampleLayout::Example();
    layout.mBlocks.clear();
    layout.mLots.clear();
    layout.mFootprints.clear();
    AddBlocks(layout, 0);
    const Layout before = layout;
    ASSERT_EQ(layout.mBlocks.size(), 1U);
    EXPECT_EQ(layout.mBlocks[0].mArea, Rings{RectangleM(6, 6, 96, 96)});

    AddBlocks(layout, 1);
    ASSERT_GT(layout.mBlocks.size(), before.mBlocks.size());
    EXPECT_TRUE(std::equal(before.mBlocks.begin(), before.mBlocks.end(), layout.mBlocks.begin()));
    EXPECT_EQ(layout.mDistricts, before.mDistricts);
    EXPECT_EQ(layout.mStreets, before.mStreets);
    // One Block in each part the Main Streets cut the District into, the north-east one around the
    // older District.
    EXPECT_EQ(layout.mBlocks.size(), 5U);
    const Rings innerOutline = layout.mDistricts[0].mOutline;
    for (std::size_t i = 1; i < layout.mBlocks.size(); ++i) {
        SCOPED_TRACE(i);
        EXPECT_EQ(layout.mBlocks[i].mDistrict, 1U);
        EXPECT_EQ(Boolean(BooleanOperation::Intersection, layout.mBlocks[i].mArea, innerOutline),
                  Rings{});
    }
}

TEST(Blocks, APieceTooThinToUseGivesNoBlock) {
    // The streets cover 1.5 m to 6.5 m and 11.5 m to 16.5 m north. Shrunk by 2 m on both sides,
    // nothing is left of the 1.5 m south of the first one, but something is of the 5 m between
    // them.
    const Layout layout =
        OneDistrict({RectangleM(0, 0, 100, 100)}, {StreetM({AtM(-10, 4), AtM(110, 4)}, 5.0),
                                                   StreetM({AtM(-10, 14), AtM(110, 14)}, 5.0)});
    const std::vector<Rings> blocks = BlocksOfDistrictZero(layout);
    ASSERT_EQ(blocks.size(), 2U);
    EXPECT_EQ(TwiceSignedArea(blocks[0]), TwiceSquareMetres(500));
    EXPECT_EQ(TwiceSignedArea(blocks[1]), TwiceSquareMetres(8'350));
}

// A long strip is a Block only when it is wider than twice kThinBlockShrinkM, however large it is:
// the strip between the old edge and the border street of a later Phase, up to 230 m long and about
// 2 m wide, got Lots that reached no street (#274).
TEST(Blocks, AStripTooNarrowForALotGivesNoBlockHoweverLongItIs) {
    ASSERT_EQ(CityGrammar::Detail::kThinBlockShrinkM, 2.0);
    // The street covers 4 m to 8 m east, or 5 m to 9 m, so a strip 4 m or 5 m wide lies west of it.
    const auto blocksOf = [](std::int64_t streetM) {
        return BlocksOfDistrictZero(OneDistrict(
            {RectangleM(0, 0, 100, 300)}, {StreetM({AtM(streetM, -10), AtM(streetM, 310)}, 4.0)}));
    };
    const std::vector<Rings> narrow = blocksOf(6);
    ASSERT_EQ(narrow.size(), 1U);
    EXPECT_EQ(TwiceSignedArea(narrow[0]), TwiceSquareMetres(27'600));
    const std::vector<Rings> wide = blocksOf(7);
    ASSERT_EQ(wide.size(), 2U);
    EXPECT_EQ(TwiceSignedArea(wide[0]), TwiceSquareMetres(1'500));
    EXPECT_EQ(TwiceSignedArea(wide[1]), TwiceSquareMetres(27'300));
}

TEST(Blocks, ASliverThatRoundingLeavesWhereAStreetCrossesTheOutlineIsNoPartOfABlock) {
    // Streets that cross a slanted side of the District and turn square to it there. Rounding to
    // the grid leaves a sliver a few grid units wide beside the street, which joins the Block at
    // one point, or makes the ring of the Block cross itself, as in the last of them.
    struct Crossing {
        Ring mOutline = {};
        std::vector<GridPoint> mCentreLine = {};
    };
    const std::vector<Crossing> crossings = {
        {{{-748'668, 256'271}, {-742'628, -279'375}, {-660'000, -279'375}, {-660'000, 256'271}},
         {{-649'932, 198'152}, {-748'000, 197'046}, {-756'703, 196'948}}},
        {{{690'000, -250'849}, {777'027, -250'849}, {771'593, 18'429}, {690'000, 18'429}},
         {{677'584, -86'676}, {773'675, -84'736}, {782'377, -84'561}}},
        {{{-855'286, 164'599}, {-539'949, -597'133}, {-480'000, -597'133}, {-795'286, 164'599}},
         {{-712'887, 43'660}, {-791'712, 11'029}, {-799'754, 7'700}}}};
    for (std::size_t i = 0; i < crossings.size(); ++i) {
        SCOPED_TRACE(i);
        Layout layout = OneDistrict(
            {crossings[i].mOutline},
            {Street{.mCentreLine = crossings[i].mCentreLine, .mHalfWidthGu = MetresToGu(7.5)}});
        CityGrammar::Detail::MakeCanonicalArea(layout.mDistricts[0].mOutline);
        AddBlocks(layout, 0);
        EXPECT_EQ(layout.mBlocks.size(), 2U);
        for (const Block& block : layout.mBlocks) {
            for (const Ring& ring : block.mArea) {
                EXPECT_FALSE(FindDefect(ring).has_value());
            }
        }
        for (const LayoutMistake& mistake : CheckLayout(layout)) {
            ADD_FAILURE() << Describe(mistake);
        }
    }
}

TEST(Blocks, DoNotDependOnTheOrderOfTheStreets) {
    for (Layout layout : {ExampleLayout::Example(), BentNet::Make(7)}) {
        layout.mBlocks.clear();
        const std::vector<Rings> blocks = BlocksOfDistrictZero(layout);
        std::ranges::reverse(layout.mStreets);
        EXPECT_EQ(BlocksOfDistrictZero(layout), blocks);
        std::ranges::rotate(layout.mStreets, layout.mStreets.begin() + 1);
        EXPECT_EQ(BlocksOfDistrictZero(layout), blocks);
    }
}

TEST(Blocks, OfBentNetsLeaveTheStreetsFreeAndFillTheRestOfTheDistrict) {
    constexpr std::uint64_t kSeeds = 300;
    // 0.01 m², doubled as TwiceSignedArea gives it.
    const auto toleranceGu2 = static_cast<double>(2 * MetresToGu(1.0) * MetresToGu(1.0)) / 100.0;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        SCOPED_TRACE(seed);
        Layout layout = BentNet::Make(seed);
        AddBlocks(layout, 0);
        EXPECT_EQ(layout.mBlocks.size(), 36U);
        const std::optional<Rings> land = StreetLand(layout.mStreets);
        ASSERT_TRUE(land.has_value());
        const Rings& outline = layout.mDistricts[0].mOutline;

        // An overlap with the streets' land is rounding when nothing is left of it after
        // shrinking it by 2 grid units.
        Int128 blockArea;
        for (const Block& block : layout.mBlocks) {
            const std::optional<Rings> overlap =
                Boolean(BooleanOperation::Intersection, block.mArea, *land);
            ASSERT_TRUE(overlap.has_value());
            EXPECT_EQ(OffsetRings(*overlap, -2, OffsetJoin::Mitre), Rings{});
            blockArea = blockArea + TwiceSignedArea(block.mArea);
        }

        // Where no piece was too thin, the Blocks and the streets' land fill the District. A bent
        // net makes no piece too thin, so the check holds for every seed and none is skipped.
        const std::optional<std::vector<Rings>> pieces =
            BooleanAreas(BooleanOperation::Difference, outline, *land);
        ASSERT_TRUE(pieces.has_value());
        ASSERT_EQ(pieces->size(), layout.mBlocks.size());
        const std::optional<Rings> landInside =
            Boolean(BooleanOperation::Intersection, *land, outline);
        ASSERT_TRUE(landInside.has_value());
        const Int128 difference =
            TwiceSignedArea(outline) - TwiceSignedArea(*landInside) - blockArea;
        EXPECT_LE(std::abs(ToDouble(difference)), toleranceGu2);
    }
}
