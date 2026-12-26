#include "Layout/LayoutMeasures.hpp"

#include "ExampleLayout.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMeasures;
using CityGrammar::Detail::MeasureLayout;
using CityGrammar::Detail::Measures;
using CityGrammar::Detail::MeasuresTable;
using CityGrammar::Detail::Spread;
using ExampleLayout::RectangleM;

namespace {

// The measures of `layout`, which has to pass CheckLayout first.
LayoutMeasures MeasureChecked(const Layout& layout) {
    EXPECT_TRUE(CheckLayout(layout).empty());
    const std::optional<LayoutMeasures> measures = MeasureLayout(layout);
    EXPECT_TRUE(measures.has_value());
    return measures.value_or(LayoutMeasures{});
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

// Checks that all four sizes of `measures` are missing.
void ExpectNoSizes(const Measures& measures) {
    EXPECT_FALSE(measures.mBlockSquareM.has_value());
    EXPECT_FALSE(measures.mLotSquareM.has_value());
    EXPECT_FALSE(measures.mLotBuiltShare.has_value());
    EXPECT_FALSE(measures.mMainBuildingStoreys.has_value());
}

// The example with Block 4 added in District 1, north of the older District, as one Lot of
// 66 m by 66 m without Footprints.
Layout ExampleWithEmptyLot() {
    Layout layout = ExampleLayout::Example();
    layout.mBlocks.push_back({.mDistrict = 1, .mArea = {RectangleM(6, 104, 72, 170)}});
    layout.mLots.push_back({.mBlock = 4, .mArea = {RectangleM(6, 104, 72, 170)}});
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
    ExpectLand(measures.mDistricts[0], 10000.0, 1900.0, 8100.0, 1608.0);
}

TEST(LayoutMeasures, MeasuresTheLandOfTheDistrictAroundIt) {
    const LayoutMeasures measures = MeasureExample();
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    ExpectLand(measures.mDistricts[1], 57600.0, 5700.0, 14032.0, 1600.0);
}

TEST(LayoutMeasures, SumsTheDistrictsForTheSettlement) {
    ExpectLand(MeasureExample().mSettlement, 67600.0, 7600.0, 22132.0, 3208.0);
}

TEST(LayoutMeasures, CountsMainBuildingsAndOtherBuildings) {
    const LayoutMeasures measures = MeasureExample();
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    EXPECT_EQ(measures.mDistricts[0].mMainBuildings, 4U);
    EXPECT_EQ(measures.mDistricts[0].mOtherBuildings, 1U);
    EXPECT_EQ(measures.mDistricts[1].mMainBuildings, 4U);
    EXPECT_EQ(measures.mDistricts[1].mOtherBuildings, 0U);
    EXPECT_EQ(measures.mSettlement.mMainBuildings, 8U);
    EXPECT_EQ(measures.mSettlement.mOtherBuildings, 1U);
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
    // The Blocks, Lots and Footprints of the example in reverse order, their indices changed to
    // match: Block 0 is now in District 1, and the first Lots and Footprints belong to District 1.
    const Layout example = ExampleLayout::Example();
    Layout reversed = example;
    reversed.mBlocks.assign(example.mBlocks.rbegin(), example.mBlocks.rend());
    reversed.mLots.assign(example.mLots.rbegin(), example.mLots.rend());
    for (CityGrammar::Detail::Lot& lot : reversed.mLots) {
        lot.mBlock = Reversed(lot.mBlock, example.mBlocks.size());
    }
    reversed.mFootprints.assign(example.mFootprints.rbegin(), example.mFootprints.rend());
    for (CityGrammar::Detail::Footprint& footprint : reversed.mFootprints) {
        footprint.mLot = Reversed(footprint.mLot, example.mLots.size());
    }
    ASSERT_EQ(reversed.mBlocks[0].mDistrict, 1U);
    ASSERT_EQ(reversed.mLots[0].mBlock, 0U);
    ASSERT_TRUE(CheckLayout(reversed).empty());

    const std::optional<LayoutMeasures> measures = MeasureLayout(reversed);
    ASSERT_TRUE(measures.has_value());
    EXPECT_EQ(*measures, MeasureExample());
    ASSERT_EQ(measures->mDistricts.size(), 2U);
    EXPECT_EQ(measures->mDistricts[0].mOtherBuildings, 1U);
    EXPECT_EQ(measures->mDistricts[0].mFootprints.mSquareM, 1608.0);
}

TEST(LayoutMeasures, CountsAFootprintForItsBlocksDistrictNotWhereItLies) {
    // Block 0 says it is in District 1, though it lies in District 0: the index decides.
    Layout layout = ExampleLayout::Example();
    layout.mBlocks[0].mDistrict = 1;
    const LayoutMeasures measures = MeasureChecked(layout);
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    EXPECT_EQ(measures.mDistricts[0].mMainBuildings, 0U);
    EXPECT_EQ(measures.mDistricts[0].mFootprints.mSquareM, 0.0);
    EXPECT_EQ(measures.mDistricts[0].mBlocks.mSquareM, 0.0);
    EXPECT_EQ(measures.mDistricts[1].mMainBuildings, 8U);
    EXPECT_EQ(measures.mDistricts[1].mOtherBuildings, 1U);
    EXPECT_EQ(measures.mDistricts[1].mFootprints.mSquareM, 3208.0);
    EXPECT_EQ(measures.mDistricts[1].mBlocks.mSquareM, 22132.0);
}

TEST(LayoutMeasures, GivesTheSizesOfTheOlderDistrict) {
    const LayoutMeasures measures = MeasureExample();
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    const Measures& district = measures.mDistricts[0];
    ExpectSpread(district.mBlockSquareM, 8100.0, 8100.0, 8100.0);
    ExpectSpread(district.mLotSquareM, 1020.0, 1020.0, 5040.0);
    ExpectSpread(district.mLotBuiltShare, 480.0 / 5040.0, 264.0 / 1020.0, 504.0 / 1020.0);
    ExpectSpread<std::int32_t>(district.mMainBuildingStoreys, 2, 2, 3);
}

TEST(LayoutMeasures, GivesTheSizesOfTheDistrictAroundIt) {
    const LayoutMeasures measures = MeasureExample();
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    const Measures& district = measures.mDistricts[1];
    ExpectSpread(district.mBlockSquareM, 3996.0, 4096.0, 5940.0);
    ExpectSpread(district.mLotSquareM, 2904.0, 3036.0, 4096.0);
    ExpectSpread(district.mLotBuiltShare, 400.0 / 4096.0, 400.0 / 3996.0, 400.0 / 2904.0);
    ExpectSpread<std::int32_t>(district.mMainBuildingStoreys, 2, 2, 4);
}

TEST(LayoutMeasures, TakesTheSizesOfAllDistrictsTogetherForTheSettlement) {
    // Lot m² 2904 and share 400/3036 are the middle of all eight Lots, and no District's middle.
    const Measures settlement = MeasureExample().mSettlement;
    ExpectSpread(settlement.mBlockSquareM, 3996.0, 4096.0, 8100.0);
    ExpectSpread(settlement.mLotSquareM, 1020.0, 2904.0, 5040.0);
    ExpectSpread(settlement.mLotBuiltShare, 480.0 / 5040.0, 400.0 / 3036.0, 504.0 / 1020.0);
    ExpectSpread<std::int32_t>(settlement.mMainBuildingStoreys, 2, 2, 4);
}

TEST(LayoutMeasures, GivesALotWithoutFootprintsTheBuiltShareZero) {
    const LayoutMeasures measures = MeasureChecked(ExampleWithEmptyLot());
    ASSERT_EQ(measures.mDistricts.size(), 2U);
    ExpectSpread(measures.mDistricts[1].mLotBuiltShare, 0.0, 400.0 / 3996.0, 400.0 / 2904.0);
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
    // Only the rear building, Footprint 2, stays.
    Layout layout = ExampleLayout::Example();
    const CityGrammar::Detail::Footprint rear = layout.mFootprints[2];
    ASSERT_FALSE(rear.mIsMainBuilding);
    layout.mFootprints = {rear};
    const LayoutMeasures measures = MeasureChecked(layout);
    EXPECT_FALSE(measures.mSettlement.mMainBuildingStoreys.has_value());
    ExpectSpread(measures.mSettlement.mLotBuiltShare, 0.0, 0.0, 144.0 / 1020.0);
}

TEST(LayoutMeasures, WritesTheMeasuresOfTheExampleAsATable) {
    // Each line is split in three, after the columns `Blocks m2` and `Other`.
    const std::string expected = "            Area m2  Streets m2  Streets %  Blocks m2"
                                 "  Blocks %  Footprints m2  Footprints %  Main  Other"
                                 "  Block sizes m2    Lot sizes m2    Lot built %  Storeys\n"
                                 "District 0    10000        1900       19.0       8100"
                                 "      81.0           1608          16.1     4      1"
                                 "  8100/8100/8100  1020/1020/5040  9.5/25.9/49.4    2/2/3\n"
                                 "District 1    57600        5700        9.9      14032"
                                 "      24.4           1600           2.8     4      0"
                                 "  3996/4096/5940  2904/3036/4096  9.8/10.0/13.8    2/2/4\n"
                                 "Settlement    67600        7600       11.2      22132"
                                 "      32.7           3208           4.7     8      1"
                                 "  3996/4096/8100  1020/2904/5040  9.5/13.2/49.4    2/2/4\n";
    EXPECT_EQ(MeasuresTable(MeasureExample()), expected);
}

TEST(LayoutMeasures, WritesOnlyTheHeaderAndTheSettlementForAnEmptyLayout) {
    const std::optional<LayoutMeasures> measures = MeasureLayout(Layout{});
    ASSERT_TRUE(measures.has_value());
    // Each line is split in three, after the columns `Blocks m2` and `Other`.
    const std::string expected = "            Area m2  Streets m2  Streets %  Blocks m2"
                                 "  Blocks %  Footprints m2  Footprints %  Main  Other"
                                 "  Block sizes m2  Lot sizes m2  Lot built %  Storeys\n"
                                 "Settlement        0           0          -          0"
                                 "         -              0             -     0      0"
                                 "               -             -            -        -\n";
    EXPECT_EQ(MeasuresTable(*measures), expected);
}
