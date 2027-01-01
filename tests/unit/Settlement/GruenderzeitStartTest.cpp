#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutHash.hpp"
#include "Placement/Amenities.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "SettlementList.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <vector>

// A Settlement that starts in the Gründerzeit (#275): a first Phase whose District Kinds lay out
// grids, round a square with a church at the Centre, or an ordinary junction in a Borough, grown
// as a later Phase grows. It passes the eight checks of SettlementList.hpp at every size.

using CityGrammar::PhaseSettings;
using CityGrammar::SettlementSettings;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::DueAmenities;
using CityGrammar::Detail::DueAmenity;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutDifferences;
using CityGrammar::Detail::Locate;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::RingSide;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::Street;
using SettlementList::Checked;
using SettlementList::Checker;

namespace {

// One Phase of the Gründerzeit that asks for `mainBuildings`, without a District Kind named.
SettlementSettings Start(std::uint64_t seed, std::int64_t mainBuildings, bool borough = false) {
    return {.mSeed = seed,
            .mBorough = borough,
            .mPhases = {PhaseSettings{.mEra = "Gründerzeit", .mMainBuildings = mainBuildings}}};
}

// Runs the eight checks on `settings`, fails for each of their failures and for Main Buildings
// that stray beyond the limit, and returns the Layout, if it was made.
std::optional<Layout> ExpectEightChecks(const SettlementSettings& settings) {
    Checker checker(SettlementList::BuiltInTexts());
    EXPECT_TRUE(checker.Ready()) << checker.Error();
    if (!checker.Ready()) {
        return std::nullopt;
    }
    const Checked checked = checker.Check(settings);
    for (const std::string& failure : checked.mFailures) {
        ADD_FAILURE() << SettlementList::Describe(settings) << ": " << failure;
    }
    if (checked.mLayout.has_value()) {
        const auto& phase = checked.mLayout->mPhases.front();
        EXPECT_FALSE(
            SettlementList::StraysBeyondLimit(phase.mMainBuildingsAsked, phase.mMainBuildingsMade))
            << std::format("{} of {} Main Buildings", phase.mMainBuildingsMade,
                           phase.mMainBuildingsAsked);
    }
    return checked.mLayout;
}

// The Layout of `settings`, made on `threads` threads, or a failure of the test and none.
std::optional<Layout> Made(const SettlementSettings& settings, std::size_t threads = 8) {
    ThreadPool pool(threads);
    CityGrammar::Result<CityGrammar::Settlement> made =
        CityGrammar::MakeSettlement(settings, SettlementList::BuiltInTexts(), &pool, nullptr);
    EXPECT_TRUE(made.has_value()) << (made.has_value() ? "" : made.error().mMessage);
    if (!made.has_value()) {
        return std::nullopt;
    }
    return CityGrammar::Detail::LayoutOf(*made);
}

// The indices of the Blocks with an Amenity that hold the Centre.
std::vector<std::size_t> AmenityBlocksAtCentre(const Layout& layout) {
    std::vector<std::size_t> blocks;
    for (std::size_t i = 0; i < layout.mBlocks.size(); ++i) {
        const Block& block = layout.mBlocks[i];
        if (block.mAmenity.has_value() && !block.mArea.empty() &&
            Locate(block.mArea.front(), layout.mCentre) != RingSide::Outside) {
            blocks.push_back(i);
        }
    }
    return blocks;
}

// How many churches Phase 1 of `layout` is due.
std::int64_t DueChurches(const Layout& layout, const std::vector<RuleFile>& files,
                         const SettlementSettings& settings) {
    std::int64_t count = 0;
    for (const DueAmenity& due : DueAmenities(layout, files, settings)) {
        if (due.mPhase == 0 && due.mDefinition->mKind == AmenityKind::Church) {
            count += due.mCount;
        }
    }
    return count;
}

} // namespace

TEST(GruenderzeitStart, Of20MainBuildingsPassesTheEightChecks) {
    EXPECT_TRUE(ExpectEightChecks(Start(1, 20)).has_value());
}

TEST(GruenderzeitStart, Of150MainBuildingsPassesTheEightChecks) {
    EXPECT_TRUE(ExpectEightChecks(Start(1, 150)).has_value());
}

TEST(GruenderzeitStart, Of900MainBuildingsPassesTheEightChecks) {
    EXPECT_TRUE(ExpectEightChecks(Start(1, 900)).has_value());
}

TEST(GruenderzeitStart, Of5000MainBuildingsPassesTheEightChecks) {
    EXPECT_TRUE(ExpectEightChecks(Start(1, 5000)).has_value());
}

TEST(GruenderzeitStart, ABoroughOf900MainBuildingsPassesTheEightChecks) {
    EXPECT_TRUE(ExpectEightChecks(Start(1, 900, true)).has_value());
}

TEST(GruenderzeitStart, OneThreadAndSeveralMakeTheSameLayout) {
    const std::optional<Layout> one = Made(Start(3, 900), 1);
    const std::optional<Layout> eight = Made(Start(3, 900), 8);
    ASSERT_TRUE(one.has_value() && eight.has_value());
    EXPECT_EQ(LayoutDifferences(*one, *eight), std::vector<std::string>{});
}

TEST(GruenderzeitStart, TheCentreHasASquareWithItsChurch) {
    const std::optional<Layout> layout = Made(Start(1, 150));
    ASSERT_TRUE(layout.has_value());
    const std::vector<std::size_t> atCentre = AmenityBlocksAtCentre(*layout);
    ASSERT_EQ(atCentre.size(), 1U);
    const auto square = static_cast<std::uint32_t>(atCentre.front());
    const Block& block = layout->mBlocks[square];
    EXPECT_EQ(block.mAmenity, AmenityKind::Square);
    // In the first District, of the Phase's first District Kind.
    EXPECT_EQ(block.mDistrict, 0U);
    EXPECT_EQ(layout->mDistricts[0].mPhase, 0U);
    EXPECT_EQ(layout->mDistricts[0].mDistrictKind, "tenements");
    // The church: a Lot with all of the Block, and a Main Building on it.
    std::optional<std::uint32_t> church;
    for (std::size_t i = 0; i < layout->mLots.size(); ++i) {
        const Lot& lot = layout->mLots[i];
        if (lot.mBlock == square) {
            EXPECT_FALSE(church.has_value()) << "a second Lot on the square";
            EXPECT_EQ(lot.mAmenity, AmenityKind::Church);
            EXPECT_EQ(lot.mArea, block.mArea);
            church = static_cast<std::uint32_t>(i);
        }
    }
    ASSERT_TRUE(church.has_value());
    EXPECT_TRUE(std::ranges::any_of(layout->mFootprints, [&](const auto& footprint) {
        return footprint.mLot == *church && footprint.mPart == BuildingPart::MainBuilding;
    }));
    // Open land of the kind square, and trees along its edges.
    EXPECT_TRUE(std::ranges::any_of(layout->mOpenLand, [&](const auto& land) {
        return land.mBlock == square && land.mKind == OpenLandKind::Square;
    }));
    const auto trees = std::ranges::count_if(layout->mTrees, [&](const auto& tree) {
        return Locate(block.mArea.front(), tree.mPlace) == RingSide::Inside;
    });
    EXPECT_GT(trees, 10);
    // The Main Streets start at the street round the square: none reaches the Centre.
    EXPECT_FALSE(std::ranges::any_of(layout->mStreets, [&](const Street& street) {
        return std::ranges::find(street.mCentreLine, layout->mCentre) != street.mCentreLine.end();
    }));
}

TEST(GruenderzeitStart, InABoroughTheCentreIsAnOrdinaryJunction) {
    const std::optional<Layout> layout = Made(Start(1, 900, true));
    ASSERT_TRUE(layout.has_value());
    EXPECT_EQ(AmenityBlocksAtCentre(*layout), std::vector<std::size_t>{});
    // Four or five Main Streets meet at the Centre.
    const auto meeting = std::ranges::count_if(layout->mStreets, [&](const Street& street) {
        return street.mIsMainStreet && street.mCentreLine.front() == layout->mCentre;
    });
    EXPECT_GE(meeting, 4);
    EXPECT_LE(meeting, 5);
    // They cut the land round the Centre into Blocks of the first District Kind, with Lots.
    std::size_t blocks = 0;
    for (std::size_t i = 0; i < layout->mBlocks.size(); ++i) {
        const Block& block = layout->mBlocks[i];
        if (block.mDistrict != 0) {
            continue;
        }
        ++blocks;
        EXPECT_FALSE(block.mAmenity.has_value()) << "Block " << i;
    }
    EXPECT_GE(blocks, 4U);
    EXPECT_TRUE(std::ranges::any_of(
        layout->mLots, [&](const Lot& lot) { return layout->mBlocks[lot.mBlock].mDistrict == 0; }));
}

TEST(GruenderzeitStart, CountsTheSquareAndTheChurchOfTheCentreAsAlreadyThere) {
    const SettlementSettings settings = Start(1, 900);
    std::optional<Layout> layout = Made(settings);
    ASSERT_TRUE(layout.has_value());
    std::vector<RuleFile> files;
    for (const std::string_view text : SettlementList::BuiltInTexts()) {
        CityGrammar::Result<RuleFile> file = CityGrammar::Detail::ReadRuleFile(text);
        ASSERT_TRUE(file.has_value());
        files.push_back(std::move(file).value());
    }
    const std::int64_t withChurch = DueChurches(*layout, files, settings);
    // Without the church of the Centre, one more is due.
    for (Lot& lot : layout->mLots) {
        if (lot.mBlock == AmenityBlocksAtCentre(*layout).front()) {
            lot.mAmenity = std::nullopt;
        }
    }
    EXPECT_EQ(DueChurches(*layout, files, settings), withChurch + 1);
}
