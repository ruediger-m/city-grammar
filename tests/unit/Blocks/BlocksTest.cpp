#include "Blocks/Blocks.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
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
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Int128;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::OffsetJoin;
using CityGrammar::Detail::OffsetRings;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::StreetLand;
using CityGrammar::Detail::ToDouble;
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
    // The streets cover 1.5 m to 6.5 m and 9.5 m to 14.5 m north. Shrunk by 1 m on both sides,
    // nothing is left of the 1.5 m south of the first one, but something is of the 3 m between
    // them.
    const Layout layout =
        OneDistrict({RectangleM(0, 0, 100, 100)}, {StreetM({AtM(-10, 4), AtM(110, 4)}, 5.0),
                                                   StreetM({AtM(-10, 12), AtM(110, 12)}, 5.0)});
    const std::vector<Rings> blocks = BlocksOfDistrictZero(layout);
    ASSERT_EQ(blocks.size(), 2U);
    EXPECT_EQ(TwiceSignedArea(blocks[0]), TwiceSquareMetres(300));
    EXPECT_EQ(TwiceSignedArea(blocks[1]), TwiceSquareMetres(8'550));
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
