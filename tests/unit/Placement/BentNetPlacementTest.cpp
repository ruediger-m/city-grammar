#include "Blocks/Blocks.hpp"
#include "HandMadeLots.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/LayoutHash.hpp"
#include "Lots/Lots.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Placement/Placement.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Blocks/BentNet.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Old Districts from the street net to their buildings: the bent nets of BentNet, cut into Lots by
// `nearest_front`, whose Lots are seldom rectangles, and placed with both Rule Files of the
// Pre-industrial Era, the one that ships and the one of the tests.

using CityGrammar::Executor;
using CityGrammar::Result;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::AddBlocks;
using CityGrammar::Detail::AddLots;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::HashLayout;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::PhaseFacts;
using CityGrammar::Detail::PlaceDistrict;
using CityGrammar::Detail::PlacementSettings;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::RuleFile;
using HandMadeLots::AtM;
using RuleFileChecks::ReadBuiltInOfEra;
using RuleFileChecks::ReadTestRules;

namespace {

constexpr std::string_view kEra = "Pre-industrial";
constexpr std::uint64_t kSeed = 11;
constexpr std::uint64_t kNets = 10;

// Which Rule File.
enum class File : std::uint8_t { Shipped, Tested };

std::optional<RuleFile> Read(File file) {
    if (file == File::Shipped) {
        return ReadBuiltInOfEra(std::string(kEra));
    }
    const Result<RuleFile> read = ReadRuleFile(ReadTestRules("pre_industrial.toml"));
    return read.has_value() ? std::optional(read.value()) : std::nullopt;
}

// Bent net `net` as a District of `kind`, with its Blocks, Lots and buildings.
Layout Built(const std::string& kind, std::uint64_t net, const RuleFile& file, Executor* executor) {
    Layout layout = BentNet::Make(net);
    layout.mPhases[0].mEra = std::string(kEra);
    layout.mDistricts[0].mEra = std::string(kEra);
    layout.mDistricts[0].mDistrictKind = kind;
    layout.mCentre = AtM(180.0, 180.0);
    AddBlocks(layout, 0);
    const PhaseFacts facts{.mRank = "small_town", .mRegion = "north", .mMainBuildings = 400.0};
    const Result<void> cut = AddLots(layout, 0, file, kSeed, facts, executor);
    EXPECT_TRUE(cut.has_value());
    const PlacementSettings settings{
        .mSeed = kSeed, .mPhase = 0, .mPhaseFacts = facts, .mCentre = AtM(180.0, 180.0)};
    const Result<void> placed = PlaceDistrict(layout, 0, std::span(&file, 1), settings, executor);
    EXPECT_TRUE(placed.has_value());
    return layout;
}

// How many Lots of `layout` have no Footprint.
std::size_t EmptyLots(const Layout& layout) {
    std::vector<bool> built(layout.mLots.size(), false);
    for (const Footprint& footprint : layout.mFootprints) {
        built[footprint.mLot] = true;
    }
    return static_cast<std::size_t>(std::ranges::count(built, false));
}

// Builds nets 1 to 10 as a District of `kind` with the Rule File `which`. CheckLayout finds no
// mistake on any, such as two buildings that overlap, and on nets 5 to 7 at most
// `mostEmptyPercent` of the Lots have no building. In the towns, the rules leave 9 % of the Lots
// that aren't at a corner open on purpose.
void CheckNets(const std::string& kind, File which, std::size_t mostEmptyPercent) {
    const std::optional<RuleFile> file = Read(which);
    ASSERT_TRUE(file.has_value());
    ThreadPool pool(4);
    std::size_t empty = 0;
    std::size_t lots = 0;
    for (std::uint64_t net = 1; net <= kNets; ++net) {
        const Layout layout = Built(kind, net, *file, &pool);
        for (const LayoutMistake& mistake : CheckLayout(layout)) {
            ADD_FAILURE() << "net " << net << ": " << Describe(mistake);
        }
        if (net >= 5 && net <= 7) {
            empty += EmptyLots(layout);
            lots += layout.mLots.size();
        }
    }
    EXPECT_GT(lots, 1000U);
    EXPECT_LE(100 * empty, mostEmptyPercent * lots) << empty << " of " << lots;
}

} // namespace

TEST(BentNetPlacement, FillsVillagesWithTheShippedFile) {
    CheckNets("village", File::Shipped, 55);
}

TEST(BentNetPlacement, FillsVillagesWithTheTestFile) {
    CheckNets("village", File::Tested, 55);
}

TEST(BentNetPlacement, FillsGrownTownsWithTheShippedFile) {
    CheckNets("grown_town", File::Shipped, 20);
}

TEST(BentNetPlacement, FillsGrownTownsWithTheTestFile) {
    CheckNets("grown_town", File::Tested, 20);
}

TEST(BentNetPlacement, FillsPlannedTownsWithTheShippedFile) {
    CheckNets("planned_town", File::Shipped, 25);
}

TEST(BentNetPlacement, FillsPlannedTownsWithTheTestFile) {
    CheckNets("planned_town", File::Tested, 25);
}

TEST(BentNetPlacement, GivesTheSameLayoutWithOneAndEightThreads) {
    const std::optional<RuleFile> file = Read(File::Tested);
    ASSERT_TRUE(file.has_value());
    ThreadPool one(1);
    ThreadPool eight(8);
    for (const std::string kind : {"village", "grown_town", "planned_town"}) {
        EXPECT_EQ(HashLayout(Built(kind, 7, *file, &one)),
                  HashLayout(Built(kind, 7, *file, &eight)))
            << kind;
    }
}
