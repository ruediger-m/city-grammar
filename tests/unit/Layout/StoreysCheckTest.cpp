#include "ExampleLayout.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "StoreysTable.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

// CheckStoreys against the storeys table in tests/tables/storeys.toml: it finds Main Buildings
// with storeys outside their District's row and their Phase's column, and District Kinds or Ranks
// that the table lacks.

using CityGrammar::Detail::CheckStoreys;
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::StoreysRange;
using CityGrammar::Detail::StoreysTable;
using ExampleLayout::Example;

namespace {

using Lines = std::vector<std::string>;

// The storeys table in tests/tables/storeys.toml, or a failure of the test and an empty table when
// it can't be read.
StoreysTable ReadStoreysTable() {
    std::string error;
    const std::optional<StoreysTable> table = StoreysTableFile::ReadTestTable(error);
    EXPECT_TRUE(table.has_value()) << error;
    return table.value_or(StoreysTable{});
}

// What CheckStoreys finds against the table, as lines of text.
Lines Mistakes(const Layout& layout) {
    Lines lines;
    for (const LayoutMistake& mistake : CheckStoreys(layout, ReadStoreysTable())) {
        lines.push_back(Describe(mistake));
    }
    return lines;
}

// The example with District Kinds of the table. District 0 is a grown town and District 1 a
// planned town, so their Main Buildings may have 2 to 3 storeys: Phase 0 ends as a village and
// Phase 1 as a small town. Footprint 6, on lot 5 in District 1, has 3 storeys instead of 4.
Layout WithKindsOfTheTable() {
    Layout layout = Example();
    layout.mDistricts[0].mDistrictKind = "grown_town";
    layout.mDistricts[1].mDistrictKind = "planned_town";
    layout.mFootprints[6].mStoreys = 3;
    return layout;
}

// The reader of the table, which the list of 200 Settlements and the program beside the tests
// share, rejects a line it can't read, and says which.
TEST(StoreysCheck, TheTableReaderRejectsALineItCantRead) {
    std::string error;
    std::istringstream good("# storeys\n[village]\nvillage = [1, 2]\n");
    EXPECT_EQ(
        StoreysTableFile::Read(good, error),
        (StoreysTable{{"village", {{"village", StoreysRange{.mLowest = 1, .mHighest = 2}}}}}));
    for (const std::string text :
         {"[village]\nvillage = [1, two]\n", "village = [1, 2]\n", "[village]\nvillage = 1, 2\n"}) {
        SCOPED_TRACE(text);
        std::istringstream bad(text);
        EXPECT_EQ(StoreysTableFile::Read(bad, error), std::nullopt);
        EXPECT_TRUE(error.starts_with("a line of the storeys table that can't be read: ")) << error;
    }
}

} // namespace

TEST(StoreysCheck, ReadsTheTableOfTheSpec) {
    const std::map<std::string, StoreysRange, std::less<>> villages{
        {"village", {.mLowest = 1, .mHighest = 2}},
        {"small_town", {.mLowest = 1, .mHighest = 2}},
        {"middle_sized_town", {.mLowest = 2, .mHighest = 2}},
        {"big_city", {.mLowest = 2, .mHighest = 3}}};
    const std::map<std::string, StoreysRange, std::less<>> towns{
        {"village", {.mLowest = 2, .mHighest = 3}},
        {"small_town", {.mLowest = 2, .mHighest = 3}},
        {"middle_sized_town", {.mLowest = 2, .mHighest = 3}},
        {"big_city", {.mLowest = 3, .mHighest = 4}}};
    // The Gründerzeit's, with the column village as the spec's table has it (#274).
    const std::map<std::string, StoreysRange, std::less<>> tenements{
        {"village", {.mLowest = 2, .mHighest = 2}},
        {"small_town", {.mLowest = 2, .mHighest = 3}},
        {"middle_sized_town", {.mLowest = 3, .mHighest = 4}},
        {"big_city", {.mLowest = 4, .mHighest = 5}}};
    const std::map<std::string, StoreysRange, std::less<>> rows{
        {"village", {.mLowest = 2, .mHighest = 2}},
        {"small_town", {.mLowest = 2, .mHighest = 2}},
        {"middle_sized_town", {.mLowest = 2, .mHighest = 3}},
        {"big_city", {.mLowest = 3, .mHighest = 3}}};
    const std::map<std::string, StoreysRange, std::less<>> villas{
        {"village", {.mLowest = 2, .mHighest = 2}},
        {"small_town", {.mLowest = 2, .mHighest = 2}},
        {"middle_sized_town", {.mLowest = 2, .mHighest = 2}},
        {"big_city", {.mLowest = 2, .mHighest = 3}}};
    EXPECT_EQ(ReadStoreysTable(), (StoreysTable{{"village", villages},
                                                {"green_village", villages},
                                                {"grown_town", towns},
                                                {"planned_town", towns},
                                                {"tenements", tenements},
                                                {"rows", rows},
                                                {"villas", villas}}));
}

TEST(StoreysCheck, FindsNoMistakeInTheExampleWithKindsOfTheTable) {
    EXPECT_EQ(Mistakes(WithKindsOfTheTable()), Lines{});
}

TEST(StoreysCheck, LetsAMainBuildingHaveTheLowestAndTheHighestStoreysButNoOthers) {
    // Footprint 3 is a Main Building on lot 2, in District 0.
    const auto withStoreys = [](std::int32_t storeys) {
        Layout layout = WithKindsOfTheTable();
        layout.mFootprints[3].mStoreys = storeys;
        return Mistakes(layout);
    };
    const Lines outside{"Footprint 3 has storeys outside the table's range for District 0"};
    EXPECT_EQ(withStoreys(1), outside);
    EXPECT_EQ(withStoreys(2), Lines{});
    EXPECT_EQ(withStoreys(3), Lines{});
    EXPECT_EQ(withStoreys(4), outside);
}

TEST(StoreysCheck, TakesTheColumnOfThePhaseThatMadeTheDistrict) {
    // Both Districts are villages. Phase 0 ends as a village, which allows 1 storey, and Phase 1
    // as a middle-sized town, which doesn't.
    Layout layout = Example();
    layout.mDistricts[0].mDistrictKind = "village";
    layout.mDistricts[1].mDistrictKind = "village";
    layout.mPhases[1].mRank = "middle_sized_town";
    for (const std::size_t main : {0U, 1U, 4U}) {
        layout.mFootprints[main].mStoreys = 1;
    }
    layout.mFootprints[6].mStoreys = 2;
    EXPECT_EQ(Mistakes(layout), Lines{});
    // Footprint 5 is on lot 4, in District 1.
    layout.mFootprints[5].mStoreys = 1;
    EXPECT_EQ(Mistakes(layout),
              Lines{"Footprint 5 has storeys outside the table's range for District 1"});
}

TEST(StoreysCheck, LetsOtherPartsAndTheBuildingsOfAnAmenityHaveAnyStoreys) {
    Layout layout = WithKindsOfTheTable();
    // Footprint 7 is the church on lot 6, and footprint 9 a side wing of footprint 0.
    layout.mFootprints[7].mStoreys = 9;
    layout.mFootprints[9].mStoreys = 9;
    EXPECT_EQ(Mistakes(layout), Lines{});
}

TEST(StoreysCheck, FindsADistrictKindThatTheTableLacks) {
    Layout layout = WithKindsOfTheTable();
    layout.mDistricts[1].mDistrictKind = "Villas";
    layout.mFootprints[5].mStoreys = 9;
    // The District's buildings can't be checked.
    EXPECT_EQ(Mistakes(layout), Lines{"District 1 has a District Kind that the table lacks"});
}

TEST(StoreysCheck, FindsARankThatTheRowLacks) {
    Layout layout = WithKindsOfTheTable();
    StoreysTable table = ReadStoreysTable();
    table["planned_town"].erase("small_town");
    const std::vector<LayoutMistake> found = CheckStoreys(layout, table);
    ASSERT_EQ(found.size(), 1U);
    EXPECT_EQ(Describe(found[0]),
              "District 1 has a District Kind whose row in the table lacks the Rank of Phase 1");
}

TEST(StoreysCheck, ReportsTheMistakesInTheDataAlone) {
    Layout layout = WithKindsOfTheTable();
    layout.mDistricts[1].mDistrictKind = "Villas";
    layout.mFootprints[3].mLot = 20;
    EXPECT_EQ(Mistakes(layout), Lines{"Footprint 3 names Lot 20, which isn't in the Layout"});
}
