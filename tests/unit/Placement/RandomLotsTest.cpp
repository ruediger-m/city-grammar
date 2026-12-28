#include "RandomLots.hpp"

#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using CityGrammar::Result;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::PlaceDistrict;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::RuleFile;
using RandomLots::IsStrictlyConvex;
using RandomLots::MakeRandomLot;
using RandomLots::PlacedKinds;
using RandomLots::RandomSettings;
using RuleFileChecks::ReadTestRules;

namespace {

constexpr std::uint64_t kSeed = 20'261'228;
constexpr std::uint64_t kLots = 1'000;

class RandomLotsOfEra : public testing::TestWithParam<std::string_view> {};

TEST(RandomLots, AreStrictlyConvexAndPassTheChecksOfALayout) {
    std::size_t whole = 0;
    for (std::uint64_t index = 0; index < kLots; ++index) {
        const Layout layout = MakeRandomLot(kSeed, index, "Test", "test");
        ASSERT_EQ(layout.mLots.size(), 1U);
        ASSERT_EQ(layout.mLots[0].mArea.size(), 1U);
        EXPECT_TRUE(IsStrictlyConvex(layout.mLots[0].mArea[0])) << index;
        EXPECT_TRUE(CheckLayout(layout).empty()) << index;
        if (layout.mBlocks[0].mArea == layout.mLots[0].mArea) {
            ++whole;
        }
    }
    // About a third are Blocks that stay whole.
    EXPECT_GT(whole, kLots / 4);
    EXPECT_LT(whole, kLots * 2 / 5);
}

TEST(RandomLots, AreTheSameForTheSameSeed) {
    EXPECT_EQ(MakeRandomLot(kSeed, 17, "Test", "test"), MakeRandomLot(kSeed, 17, "Test", "test"));
    EXPECT_NE(MakeRandomLot(kSeed, 17, "Test", "test"), MakeRandomLot(kSeed, 18, "Test", "test"));
}

// For each Era's Rule File, 1,000 random Lots and Blocks, each placed with one of its District
// Kinds in turn: no buildings overlap, none lies outside its Lot, and each has 3 to 12 corners.
TEST_P(RandomLotsOfEra, GiveBuildingsThatFitTheirLots) {
    const Result<RuleFile> read = ReadRuleFile(ReadTestRules(GetParam()));
    ASSERT_TRUE(read.has_value()) << read.error().mMessage;
    const RuleFile& file = read.value();
    const std::vector<std::string> kinds = PlacedKinds(file);
    ASSERT_FALSE(kinds.empty());

    std::size_t buildings = 0;
    std::size_t lotsWithBuildings = 0;
    for (std::uint64_t index = 0; index < kLots; ++index) {
        Layout layout = MakeRandomLot(kSeed, index, file.mEra, kinds[index % kinds.size()]);
        const Result<void> placed =
            PlaceDistrict(layout, 0, std::span(&file, 1), RandomSettings(kSeed, index), nullptr);
        ASSERT_TRUE(placed.has_value()) << index << ": " << placed.error().mMessage;
        for (const LayoutMistake& mistake : CheckLayout(layout)) {
            ADD_FAILURE() << "Lot " << index << " of " << kinds[index % kinds.size()] << ": "
                          << Describe(mistake);
        }
        for (const Footprint& footprint : layout.mFootprints) {
            EXPECT_GE(footprint.mOutline.size(), 3U) << index;
            EXPECT_LE(footprint.mOutline.size(), 12U) << index;
        }
        buildings += layout.mFootprints.size();
        if (!layout.mFootprints.empty()) {
            ++lotsWithBuildings;
        }
    }
    std::cout << GetParam() << ": " << buildings << " buildings checked on " << lotsWithBuildings
              << " of " << kLots << " Lots\n";
    // Lots that suit none of a District Kind's rules stay green, so not every Lot has buildings.
    EXPECT_GE(buildings, kLots / 2);
    EXPECT_GE(lotsWithBuildings, kLots * 2 / 5);
}

// On this Lot of an inner city, the land of a ring piece of `around` touched itself at a point
// once rounded to the grid, and the building that took its shape kept a loop of 1 square grid
// unit there, so its outline wasn't simple. The loop is cut off, and the building stays.
TEST(RandomLots, LoseALoopThatRoundingLeftOnABuildingThatTakesTheShapeOfItsLand) {
    const Result<RuleFile> read = ReadRuleFile(ReadTestRules("contemporary.toml"));
    ASSERT_TRUE(read.has_value()) << read.error().mMessage;
    const RuleFile& file = read.value();
    constexpr std::uint64_t kLot = 706;
    Layout layout = MakeRandomLot(kSeed, kLot, file.mEra, "inner_city");
    ASSERT_TRUE(PlaceDistrict(layout, 0, std::span(&file, 1), RandomSettings(kSeed, kLot), nullptr)
                    .has_value());
    EXPECT_TRUE(CheckLayout(layout).empty());
    ASSERT_EQ(layout.mFootprints.size(), 7U);
    EXPECT_EQ(layout.mFootprints[0].mOutline.size(), 4U);
}

INSTANTIATE_TEST_SUITE_P(EraRuleFiles, RandomLotsOfEra,
                         testing::Values("pre_industrial.toml", "gruenderzeit.toml",
                                         "contemporary.toml", "example.toml"),
                         [](const testing::TestParamInfo<std::string_view>& file) {
                             std::string name(file.param.substr(0, file.param.find('.')));
                             std::erase(name, '_');
                             return name;
                         });

} // namespace
