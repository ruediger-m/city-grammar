#include "Layout/LayoutMeasures.hpp"

#include "ExampleLayout.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMeasures;
using CityGrammar::Detail::MeasureLayout;
using CityGrammar::Detail::Measures;

namespace {

// The measures of the example Layout, which has to pass CheckLayout first.
LayoutMeasures MeasureExample() {
    const Layout layout = ExampleLayout::Example();
    EXPECT_TRUE(CheckLayout(layout).empty());
    const std::optional<LayoutMeasures> measures = MeasureLayout(layout);
    EXPECT_TRUE(measures.has_value());
    return measures.value_or(LayoutMeasures{});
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

// Index i of a list of `count`, once the list is reversed.
std::uint32_t Reversed(std::uint32_t i, std::size_t count) {
    return static_cast<std::uint32_t>(count - 1 - i);
}

} // namespace

TEST(LayoutMeasures, GivesOneEntryForEachDistrict) {
    EXPECT_EQ(MeasureExample().mDistricts.size(), 2U);
}

TEST(LayoutMeasures, MeasuresTheLandOfTheOldCentre) {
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
    ASSERT_TRUE(CheckLayout(layout).empty());
    const std::optional<LayoutMeasures> measures = MeasureLayout(layout);
    ASSERT_TRUE(measures.has_value());
    ASSERT_EQ(measures->mDistricts.size(), 2U);
    EXPECT_EQ(measures->mDistricts[0].mMainBuildings, 0U);
    EXPECT_EQ(measures->mDistricts[0].mFootprints.mSquareM, 0.0);
    EXPECT_EQ(measures->mDistricts[0].mBlocks.mSquareM, 0.0);
    EXPECT_EQ(measures->mDistricts[1].mMainBuildings, 8U);
    EXPECT_EQ(measures->mDistricts[1].mOtherBuildings, 1U);
    EXPECT_EQ(measures->mDistricts[1].mFootprints.mSquareM, 3208.0);
    EXPECT_EQ(measures->mDistricts[1].mBlocks.mSquareM, 22132.0);
}
