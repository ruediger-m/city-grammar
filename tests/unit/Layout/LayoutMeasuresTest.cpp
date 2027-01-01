#include "Layout/LayoutMeasures.hpp"

#include "ExampleLayout.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::Land;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMeasures;
using CityGrammar::Detail::MeasureLayout;
using CityGrammar::Detail::Measures;
using CityGrammar::Detail::MeasuresTable;
using CityGrammar::Detail::Spread;
using ExampleLayout::AtM;
using ExampleLayout::RectangleM;

namespace {

// The measures of `layout`, which has to pass CheckLayout first.
LayoutMeasures MeasureChecked(const Layout& layout) {
    EXPECT_TRUE(CheckLayout(layout).empty());
    const std::optional<LayoutMeasures> measures = MeasureLayout(layout);
    EXPECT_TRUE(measures.has_value());
    return measures.value_or(LayoutMeasures{});
}

// Lets Phase 0 make District 1 and Phase 1 District 0, so that the buildings of a Block moved to
// District 1, which lie in District 0, don't stand on older land.
void SwapPhases(Layout& layout) {
    std::swap(layout.mDistricts[0].mPhase, layout.mDistricts[1].mPhase);
    std::swap(layout.mDistricts[0].mEra, layout.mDistricts[1].mEra);
}

// The measures of the example Layout.
LayoutMeasures MeasureExample() {
    return MeasureChecked(ExampleLayout::Example());
}

// Checks the land of the streets, the Blocks and the Footprints, in square metres and as shares of
// `areaSquareM`.
void ExpectLand(const Measures& measures, double areaSquareM, double streetsSquareM,
                double blocksSquareM, double footprintsSquareM) {
    EXPECT_EQ(measures.mAreaSquareM, areaSquareM);
    EXPECT_EQ(measures.mStreets.mSquareM, streetsSquareM);
    EXPECT_EQ(measures.mStreets.mShare, streetsSquareM / areaSquareM);
    EXPECT_EQ(measures.mBlocks.mSquareM, blocksSquareM);
    EXPECT_EQ(measures.mBlocks.mShare, blocksSquareM / areaSquareM);
    EXPECT_EQ(measures.mFootprints.mSquareM, footprintsSquareM);
    EXPECT_EQ(measures.mFootprints.mShare, footprintsSquareM / areaSquareM);
}

// Checks that `spread` is there and holds these three values.
template <typename T>
void ExpectSpread(const std::optional<Spread<T>>& spread, T smallest, T middle, T largest) {
    ASSERT_TRUE(spread.has_value());
    EXPECT_EQ(spread->mSmallest, smallest);
    EXPECT_EQ(spread->mMiddle, middle);
    EXPECT_EQ(spread->mLargest, largest);
}

// Checks that all five sizes of `measures` are missing.
void ExpectNoSizes(const Measures& measures) {
    EXPECT_FALSE(measures.mBlockSquareM.has_value());
    EXPECT_FALSE(measures.mMainBuildingsPerBlock.has_value());
    EXPECT_FALSE(measures.mLotSquareM.has_value());
    EXPECT_FALSE(measures.mLotBuiltShare.has_value());
    EXPECT_FALSE(measures.mMainBuildingStoreys.has_value());
}

// The example with Block 5 added in District 1, north of the older District, as one Lot of
// 66 m by 66 m without Footprints.
Layout ExampleWithEmptyLot() {
    Layout layout = ExampleLayout::Example();
    layout.mBlocks.push_back({.mDistrict = 1, .mArea = {RectangleM(6, 104, 72, 170)}});
    layout.mLots.push_back({.mBlock = 5, .mArea = {RectangleM(6, 104, 72, 170)}});
    return layout;
}

// Index i of a list of `count`, once the list is reversed.
std::uint32_t Reversed(std::uint32_t i, std::size_t count) {
    return static_cast<std::uint32_t>(count - 1 - i);
}

} // namespace

TEST(LayoutMeasures, GivesOneEntryForEachDistrict) {
    EXPECT_EQ(MeasureExample().mDistricts.size(), 2U);
}

TEST(LayoutMeasures, MeasuresTheLandOfTheOlderDistrict) {
    const LayoutMeasures measures = MeasureExample();
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    ExpectLand(measures.mDistricts[0], 10000.0, 1900.0, 8100.0, 1728.0);
}

TEST(LayoutMeasures, MeasuresTheLandOfTheDistrictAroundIt) {
    const LayoutMeasures measures = MeasureExample();
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    // The green of Block 4 counts as the land of a Block, 66 m by 54 m.
    ExpectLand(measures.mDistricts[1], 57600.0, 5700.0, 17596.0, 1616.0);
}

TEST(LayoutMeasures, CountsCornerLandAsLandOfTheStreets) {
    Layout layout = ExampleLayout::Example();
    // The north-east corner of Block 0 cut off, 3 m along each side: 4.5 m².
    layout.mBlocks[0].mArea = {{AtM(6, 6), AtM(96, 6), AtM(96, 93), AtM(93, 96), AtM(6, 96)}};
    layout.mCornerLand.push_back({.mKind = CityGrammar::Detail::CornerLandKind::CutOff,
                                  .mArea = {{AtM(96, 93), AtM(96, 96), AtM(93, 96)}}});
    const std::optional<LayoutMeasures> measures = MeasureLayout(layout);
    ASSERT_TRUE(measures.has_value());
    ASSERT_EQ(measures->mDistricts.size(), 2U);
    ExpectLand(measures->mDistricts[0], 10000.0, 1904.5, 8095.5, 1728.0);
}

TEST(LayoutMeasures, SumsTheDistrictsForTheSettlement) {
    ExpectLand(MeasureExample().mSettlement, 67600.0, 7600.0, 25696.0, 3344.0);
}

TEST(LayoutMeasures, MeasuresTheOpenLandOfEachKind) {
    // The green and the courtyard lie in the older District, the playground, the garden and the
    // square in the one around it.
    const LayoutMeasures measures = MeasureExample();
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    const Measures& older = measures.mDistricts[0];
    EXPECT_EQ(older.mGreen, (Land{.mSquareM = 1800.0, .mShare = 1800.0 / 10000.0}));
    EXPECT_EQ(older.mCourtyards, (Land{.mSquareM = 528.0, .mShare = 528.0 / 10000.0}));
    EXPECT_EQ(older.mPlaygrounds, (Land{.mSquareM = 0.0, .mShare = 0.0}));
    EXPECT_EQ(older.mGardens, (Land{.mSquareM = 0.0, .mShare = 0.0}));
    EXPECT_EQ(older.mSquares, (Land{.mSquareM = 0.0, .mShare = 0.0}));
    const Measures& around = measures.mDistricts[1];
    EXPECT_EQ(around.mGreen, (Land{.mSquareM = 0.0, .mShare = 0.0}));
    EXPECT_EQ(around.mCourtyards, (Land{.mSquareM = 0.0, .mShare = 0.0}));
    EXPECT_EQ(around.mPlaygrounds, (Land{.mSquareM = 320.0, .mShare = 320.0 / 57600.0}));
    EXPECT_EQ(around.mGardens, (Land{.mSquareM = 400.0, .mShare = 400.0 / 57600.0}));
    EXPECT_EQ(around.mSquares, (Land{.mSquareM = 1020.0, .mShare = 1020.0 / 57600.0}));
    const Measures& settlement = measures.mSettlement;
    EXPECT_EQ(settlement.mGreen, (Land{.mSquareM = 1800.0, .mShare = 1800.0 / 67600.0}));
    EXPECT_EQ(settlement.mCourtyards, (Land{.mSquareM = 528.0, .mShare = 528.0 / 67600.0}));
    EXPECT_EQ(settlement.mPlaygrounds, (Land{.mSquareM = 320.0, .mShare = 320.0 / 67600.0}));
    EXPECT_EQ(settlement.mGardens, (Land{.mSquareM = 400.0, .mShare = 400.0 / 67600.0}));
    EXPECT_EQ(settlement.mSquares, (Land{.mSquareM = 1020.0, .mShare = 1020.0 / 67600.0}));
}

TEST(LayoutMeasures, CountsOpenLandForTheDistrictOfItsBlockAndSumsEachKind) {
    // A second green, on Block 2 in the District around the older one, and the first moved to
    // Block 1 by its index, though it lies in the older District.
    Layout layout = ExampleLayout::Example();
    layout.mOpenLand[1].mBlock = 1;
    layout.mOpenLand[1].mLot.reset();
    layout.mOpenLand.push_back({.mKind = CityGrammar::Detail::OpenLandKind::Green,
                                .mBlock = 2,
                                .mLot = 5,
                                .mArea = {RectangleM(140, 10, 160, 20)}});
    const LayoutMeasures measures = MeasureChecked(layout);
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    EXPECT_EQ(measures.mDistricts[0].mGreen.mSquareM, 0.0);
    EXPECT_EQ(measures.mDistricts[1].mGreen.mSquareM, 2000.0);
    EXPECT_EQ(measures.mSettlement.mGreen.mSquareM, 2000.0);
}

TEST(LayoutMeasures, CountsASquareForTheDistrictOfItsBlockAsLandOfItsOwn) {
    // A second square, of the Block in the older District and on no Lot, adds to that District's
    // squares and to nothing else of its land.
    Layout layout = ExampleLayout::Example();
    layout.mOpenLand.push_back({.mKind = CityGrammar::Detail::OpenLandKind::Square,
                                .mBlock = 0,
                                .mLot = std::nullopt,
                                .mArea = {RectangleM(40, 44, 60, 54)}});
    const LayoutMeasures measures = MeasureChecked(layout);
    const LayoutMeasures example = MeasureExample();
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    EXPECT_EQ(measures.mDistricts[0].mSquares, (Land{.mSquareM = 200.0, .mShare = 0.02}));
    EXPECT_EQ(measures.mDistricts[0].mGreen, example.mDistricts[0].mGreen);
    EXPECT_EQ(measures.mDistricts[0].mBlocks, example.mDistricts[0].mBlocks);
    EXPECT_EQ(measures.mDistricts[1], example.mDistricts[1]);
    EXPECT_EQ(measures.mSettlement.mSquares.mSquareM, 1220.0);
}

TEST(LayoutMeasures, CountsAGreenOrAMarketSquareFromTheOpenLandOnItsBlockNeverFromItsAmenity) {
    // Blocks of the Amenities green and market square, with the open land they had before: the
    // Amenity adds nothing, so that no land counts twice. Only the Main Buildings per Block change,
    // which leave out a Block that an Amenity takes whole.
    Layout layout = ExampleLayout::Example();
    layout.mBlocks[0].mAmenity = CityGrammar::Detail::AmenityKind::Green;
    layout.mBlocks[1].mAmenity = CityGrammar::Detail::AmenityKind::MarketSquare;
    LayoutMeasures measures = MeasureChecked(layout);
    const LayoutMeasures example = MeasureExample();
    ASSERT_EQ(measures.mDistricts.size(), example.mDistricts.size());
    for (std::size_t d = 0; d < example.mDistricts.size(); ++d) {
        measures.mDistricts[d].mMainBuildingsPerBlock =
            example.mDistricts[d].mMainBuildingsPerBlock;
    }
    measures.mSettlement.mMainBuildingsPerBlock = example.mSettlement.mMainBuildingsPerBlock;
    EXPECT_EQ(measures, example);
}

TEST(LayoutMeasures, CountsMainBuildingsAndOtherBuildings) {
    const LayoutMeasures measures = MeasureExample();
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    EXPECT_EQ(measures.mDistricts[0].mMainBuildings, 4U);
    // The rear building, the side wing, the garage and the bay.
    EXPECT_EQ(measures.mDistricts[0].mOtherBuildings, 4U);
    EXPECT_EQ(measures.mDistricts[1].mMainBuildings, 4U);
    // The shed.
    EXPECT_EQ(measures.mDistricts[1].mOtherBuildings, 1U);
    EXPECT_EQ(measures.mSettlement.mMainBuildings, 8U);
    EXPECT_EQ(measures.mSettlement.mOtherBuildings, 5U);
}

TEST(LayoutMeasures, GivesNoDistrictsAndOnlyZerosForAnEmptyLayout) {
    const std::optional<LayoutMeasures> measures = MeasureLayout(Layout{});
    ASSERT_TRUE(measures.has_value());
    EXPECT_TRUE(measures->mDistricts.empty());
    const Measures& settlement = measures->mSettlement;
    EXPECT_EQ(settlement.mMainBuildings, 0U);
    EXPECT_EQ(settlement.mOtherBuildings, 0U);
    EXPECT_EQ(settlement.mAreaSquareM, 0.0);
    EXPECT_EQ(settlement.mStreets.mSquareM, 0.0);
    EXPECT_EQ(settlement.mBlocks.mSquareM, 0.0);
    EXPECT_EQ(settlement.mFootprints.mSquareM, 0.0);
    EXPECT_FALSE(settlement.mStreets.mShare.has_value());
    EXPECT_FALSE(settlement.mBlocks.mShare.has_value());
    EXPECT_FALSE(settlement.mFootprints.mShare.has_value());
}

TEST(LayoutMeasures, CountsLotsAndFootprintsForTheDistrictOfTheirBlockWhateverTheOrder) {
    // The Blocks, Lots and Footprints of the example in reverse order, their indices and those of
    // the open land and walls changed to match: Block 0 is now in District 1, and the first Lots
    // and Footprints belong to District 1.
    const Layout example = ExampleLayout::Example();
    Layout reversed = example;
    reversed.mBlocks.assign(example.mBlocks.rbegin(), example.mBlocks.rend());
    reversed.mLots.assign(example.mLots.rbegin(), example.mLots.rend());
    for (CityGrammar::Detail::Lot& lot : reversed.mLots) {
        lot.mBlock = Reversed(lot.mBlock, example.mBlocks.size());
    }
    for (CityGrammar::Detail::Lot& lot : reversed.mLots) {
        if (lot.mPartner.has_value()) {
            lot.mPartner = Reversed(*lot.mPartner, example.mLots.size());
        }
    }
    reversed.mFootprints.assign(example.mFootprints.rbegin(), example.mFootprints.rend());
    for (CityGrammar::Detail::Footprint& footprint : reversed.mFootprints) {
        footprint.mLot = Reversed(footprint.mLot, example.mLots.size());
        if (footprint.mMainBuilding.has_value()) {
            footprint.mMainBuilding =
                Reversed(*footprint.mMainBuilding, example.mFootprints.size());
        }
    }
    for (CityGrammar::Detail::OpenLand& land : reversed.mOpenLand) {
        land.mBlock = Reversed(land.mBlock, example.mBlocks.size());
        ASSERT_TRUE(land.mLot.has_value());
        land.mLot = Reversed(*land.mLot, example.mLots.size());
    }
    for (CityGrammar::Detail::WallLine& wall : reversed.mWalls) {
        wall.mBlock = Reversed(wall.mBlock, example.mBlocks.size());
        ASSERT_TRUE(wall.mLot.has_value());
        wall.mLot = Reversed(*wall.mLot, example.mLots.size());
    }
    ASSERT_EQ(reversed.mBlocks[0].mDistrict, 1U);
    // Block 4, now 0, has no Lots, so the last Lot is on Block 3, now 1.
    ASSERT_EQ(reversed.mLots[0].mBlock, 1U);
    ASSERT_TRUE(CheckLayout(reversed).empty());

    const std::optional<LayoutMeasures> measures = MeasureLayout(reversed);
    ASSERT_TRUE(measures.has_value());
    EXPECT_EQ(*measures, MeasureExample());
    ASSERT_EQ(measures->mDistricts.size(), 2U);
    EXPECT_EQ(measures->mDistricts[0].mOtherBuildings, 4U);
    EXPECT_EQ(measures->mDistricts[0].mFootprints.mSquareM, 1728.0);
    EXPECT_EQ(measures->mDistricts[0].mGreen.mSquareM, 1800.0);
}

TEST(LayoutMeasures, CountsAFootprintForItsBlocksDistrictNotWhereItLies) {
    // Block 0 says it is in District 1, though it lies in District 0: the index decides.
    Layout layout = ExampleLayout::Example();
    layout.mBlocks[0].mDistrict = 1;
    SwapPhases(layout);
    const LayoutMeasures measures = MeasureChecked(layout);
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    EXPECT_EQ(measures.mDistricts[0].mMainBuildings, 0U);
    EXPECT_EQ(measures.mDistricts[0].mFootprints.mSquareM, 0.0);
    EXPECT_EQ(measures.mDistricts[0].mBlocks.mSquareM, 0.0);
    EXPECT_EQ(measures.mDistricts[1].mMainBuildings, 8U);
    EXPECT_EQ(measures.mDistricts[1].mOtherBuildings, 5U);
    EXPECT_EQ(measures.mDistricts[1].mFootprints.mSquareM, 3344.0);
    EXPECT_EQ(measures.mDistricts[1].mBlocks.mSquareM, 25696.0);
}

TEST(LayoutMeasures, GivesTheSizesOfTheOlderDistrict) {
    const LayoutMeasures measures = MeasureExample();
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    const Measures& district = measures.mDistricts[0];
    ExpectSpread(district.mBlockSquareM, 8100.0, 8100.0, 8100.0);
    ExpectSpread(district.mLotSquareM, 1020.0, 1020.0, 5040.0);
    ExpectSpread(district.mLotBuiltShare, 480.0 / 5040.0, 312.0 / 1020.0, 504.0 / 1020.0);
    ExpectSpread<std::int32_t>(district.mMainBuildingStoreys, 2, 2, 3);
}

TEST(LayoutMeasures, GivesTheSizesOfTheDistrictAroundIt) {
    const LayoutMeasures measures = MeasureExample();
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    const Measures& district = measures.mDistricts[1];
    ExpectSpread(district.mBlockSquareM, 3564.0, 3996.0, 5940.0);
    ExpectSpread(district.mLotSquareM, 2904.0, 3036.0, 4096.0);
    ExpectSpread(district.mLotBuiltShare, 400.0 / 4096.0, 416.0 / 3996.0, 400.0 / 2904.0);
    ExpectSpread<std::int32_t>(district.mMainBuildingStoreys, 2, 2, 4);
}

TEST(LayoutMeasures, TakesTheSizesOfAllDistrictsTogetherForTheSettlement) {
    // Lot m² 2904 and share 400/3036 are the middle of all eight Lots, and no District's middle.
    const Measures settlement = MeasureExample().mSettlement;
    ExpectSpread(settlement.mBlockSquareM, 3564.0, 4096.0, 8100.0);
    ExpectSpread(settlement.mLotSquareM, 1020.0, 2904.0, 5040.0);
    ExpectSpread(settlement.mLotBuiltShare, 480.0 / 5040.0, 400.0 / 3036.0, 504.0 / 1020.0);
    ExpectSpread<std::int32_t>(settlement.mMainBuildingStoreys, 2, 2, 4);
}

// Block 0 holds four Main Buildings, Blocks 1 and 3 one each, and Block 2 two, the church on a Lot
// of it among them; the rear building and the side wing don't count. Block 4, a green, is no Block
// of Lots, so it is left out rather than counted as 0.
TEST(LayoutMeasures, CountsTheMainBuildingsOnEachBlockOfLots) {
    const LayoutMeasures measures = MeasureExample();
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    ExpectSpread<std::uint32_t>(measures.mDistricts[0].mMainBuildingsPerBlock, 4, 4, 4);
    ExpectSpread<std::uint32_t>(measures.mDistricts[1].mMainBuildingsPerBlock, 1, 1, 2);
    ExpectSpread<std::uint32_t>(measures.mSettlement.mMainBuildingsPerBlock, 1, 1, 4);
}

// Block 5, of one Lot without Footprints, counts as 0.
TEST(LayoutMeasures, CountsABlockOfLotsWithoutMainBuildingsAsZero) {
    const LayoutMeasures measures = MeasureChecked(ExampleWithEmptyLot());
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    ExpectSpread<std::uint32_t>(measures.mDistricts[1].mMainBuildingsPerBlock, 0, 1, 2);
}

// With Block 0, the only one of the older District, taken whole by an Amenity, that District has no
// Block of Lots, though it still has a Block.
TEST(LayoutMeasures, GivesNoMainBuildingsPerBlockWhereAmenitiesTakeEveryBlock) {
    Layout layout = ExampleLayout::Example();
    layout.mBlocks[0].mAmenity = CityGrammar::Detail::AmenityKind::School;
    const LayoutMeasures measures = MeasureChecked(layout);
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    EXPECT_TRUE(measures.mDistricts[0].mBlockSquareM.has_value());
    EXPECT_FALSE(measures.mDistricts[0].mMainBuildingsPerBlock.has_value());
    ExpectSpread<std::uint32_t>(measures.mSettlement.mMainBuildingsPerBlock, 1, 1, 2);
}

TEST(LayoutMeasures, GivesALotWithoutFootprintsTheBuiltShareZero) {
    const LayoutMeasures measures = MeasureChecked(ExampleWithEmptyLot());
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    ExpectSpread(measures.mDistricts[1].mLotBuiltShare, 0.0, 416.0 / 3996.0, 400.0 / 2904.0);
    ExpectSpread(measures.mSettlement.mLotBuiltShare, 0.0, 400.0 / 3036.0, 504.0 / 1020.0);
}

TEST(LayoutMeasures, TakesTheMiddleValueOfAnOddNumber) {
    // District 1 now has five Lots: 2904, 3036, 3996, 4096 and 4356 m². The middle one is the
    // third, where with four Lots it was the second, 3036 m².
    const LayoutMeasures measures = MeasureChecked(ExampleWithEmptyLot());
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    ExpectSpread(measures.mDistricts[1].mLotSquareM, 2904.0, 3996.0, 4356.0);
}

TEST(LayoutMeasures, LeavesOutTheSizesOfADistrictWithNothingToMeasure) {
    // Block 0 moves to District 1, which leaves District 0 without Blocks, Lots or Main Buildings.
    Layout layout = ExampleLayout::Example();
    layout.mBlocks[0].mDistrict = 1;
    SwapPhases(layout);
    const LayoutMeasures measures = MeasureChecked(layout);
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    ExpectNoSizes(measures.mDistricts[0]);
    ExpectSpread<std::int32_t>(measures.mDistricts[1].mMainBuildingStoreys, 2, 2, 4);
}

TEST(LayoutMeasures, LeavesOutEverySizeOfTheSettlementForAnEmptyLayout) {
    const std::optional<LayoutMeasures> measures = MeasureLayout(Layout{});
    ASSERT_TRUE(measures.has_value());
    ExpectNoSizes(measures->mSettlement);
}

TEST(LayoutMeasures, LeavesOutTheStoreysWhereThereIsNoMainBuilding) {
    // Only the rear building, Footprint 2, stays, without the Main Building it belongs to.
    Layout layout = ExampleLayout::Example();
    CityGrammar::Detail::Footprint rear = layout.mFootprints[2];
    ASSERT_EQ(rear.mPart, CityGrammar::Detail::BuildingPart::RearBuilding);
    rear.mMainBuilding.reset();
    layout.mFootprints = {rear};
    const LayoutMeasures measures = MeasureChecked(layout);
    EXPECT_FALSE(measures.mSettlement.mMainBuildingStoreys.has_value());
    ExpectSpread(measures.mSettlement.mLotBuiltShare, 0.0, 0.0, 144.0 / 1020.0);
}

TEST(LayoutMeasures, WritesTheMeasuresOfTheExampleAsATable) {
    // Each line is split in seven, after the columns `Blocks m2`, `Footprints %`, `Courtyards %`,
    // `Gardens %`, `Squares %` and `Other`.
    const std::string expected = "            Area m2  Streets m2  Streets %  Blocks m2"
                                 "  Blocks %  Footprints m2  Footprints %"
                                 "  Green m2  Green %  Courtyards m2  Courtyards %"
                                 "  Playgrounds m2  Playgrounds %  Gardens m2  Gardens %"
                                 "  Squares m2  Squares %"
                                 "  Main  Other"
                                 "  Block sizes m2    Lot sizes m2    Lot built %  Storeys\n"
                                 "District 0    10000        1900       19.0       8100"
                                 "      81.0           1728          17.3"
                                 "      1800     18.0            528           5.3"
                                 "               0            0.0           0        0.0"
                                 "           0        0.0"
                                 "     4      4"
                                 "  8100/8100/8100  1020/1020/5040  9.5/30.6/49.4    2/2/3\n"
                                 "District 1    57600        5700        9.9      17596"
                                 "      30.5           1616           2.8"
                                 "         0      0.0              0           0.0"
                                 "             320            0.6         400        0.7"
                                 "        1020        1.8"
                                 "     4      1"
                                 "  3564/3996/5940  2904/3036/4096  9.8/10.4/13.8    2/2/4\n"
                                 "Settlement    67600        7600       11.2      25696"
                                 "      38.0           3344           4.9"
                                 "      1800      2.7            528           0.8"
                                 "             320            0.5         400        0.6"
                                 "        1020        1.5"
                                 "     8      5"
                                 "  3564/4096/8100  1020/2904/5040  9.5/13.2/49.4    2/2/4\n";
    EXPECT_EQ(MeasuresTable(MeasureExample()), expected);
}

TEST(LayoutMeasures, WritesOnlyTheHeaderAndTheSettlementForAnEmptyLayout) {
    const std::optional<LayoutMeasures> measures = MeasureLayout(Layout{});
    ASSERT_TRUE(measures.has_value());
    // Each line is split in seven, after the columns `Blocks m2`, `Footprints %`, `Courtyards %`,
    // `Gardens %`, `Squares %` and `Other`.
    const std::string expected = "            Area m2  Streets m2  Streets %  Blocks m2"
                                 "  Blocks %  Footprints m2  Footprints %"
                                 "  Green m2  Green %  Courtyards m2  Courtyards %"
                                 "  Playgrounds m2  Playgrounds %  Gardens m2  Gardens %"
                                 "  Squares m2  Squares %"
                                 "  Main  Other"
                                 "  Block sizes m2  Lot sizes m2  Lot built %  Storeys\n"
                                 "Settlement        0           0          -          0"
                                 "         -              0             -"
                                 "         0        -              0             -"
                                 "               0              -           0          -"
                                 "           0          -"
                                 "     0      0"
                                 "               -             -            -        -\n";
    EXPECT_EQ(MeasuresTable(*measures), expected);
}
