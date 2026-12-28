#include "ExampleLayout.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"

#include <gtest/gtest.h>

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <system_error>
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

// A whole number of `text`, or a failure of the test and 0 when it is none.
std::int32_t Number(std::string_view text) {
    std::int32_t number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (error != std::errc{} || end != text.data() + text.size()) {
        ADD_FAILURE() << "not a whole number: " << text;
    }
    return number;
}

// The storeys table in tests/tables/storeys.toml. It reads only what that file uses, comments,
// tables named by a District Kind and lines of the form `rank = [lowest, highest]`, so the tests
// need no library for TOML, and fails the test at any other line.
StoreysTable ReadStoreysTable() {
    std::ifstream file(CITY_GRAMMAR_TEST_TABLES "/storeys.toml", std::ios::binary);
    EXPECT_TRUE(file.good());
    StoreysTable table;
    std::string districtKind;
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        if (line.front() == '[' && line.back() == ']') {
            districtKind = line.substr(1, line.size() - 2);
            table[districtKind];
            continue;
        }
        const std::size_t equals = line.find(" = [");
        const std::size_t comma = line.find(", ", equals);
        if (districtKind.empty() || equals == std::string::npos || comma == std::string::npos ||
            line.back() != ']') {
            ADD_FAILURE() << "a line the test can't read: " << line;
            continue;
        }
        const std::string_view text = line;
        const std::size_t lowestAt = equals + 4;
        const std::size_t highestAt = comma + 2;
        table[districtKind][line.substr(0, equals)] = {
            .mLowest = Number(text.substr(lowestAt, comma - lowestAt)),
            .mHighest = Number(text.substr(highestAt, line.size() - 1 - highestAt))};
    }
    return table;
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
    EXPECT_EQ(ReadStoreysTable(), (StoreysTable{{"village", villages},
                                                {"green_village", villages},
                                                {"grown_town", towns},
                                                {"planned_town", towns}}));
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
