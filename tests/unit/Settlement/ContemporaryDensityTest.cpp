#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "unit/Settlement/SettlementList.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Contemporary Phases of `apartments` and `inner_city` make the Main Buildings they are asked for,
// and build their Districts densely (#394): a grown town of 130 of the Rank small town with 400
// and 2,000 of `apartments`, the same of `inner_city`, and 900 of the kinds the rules choose, and
// Settlements that start with 600 of `apartments` or of `inner_city`, each for 20 seeds.

using CityGrammar::PhaseSettings;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::SettlementSettings;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::Layout;

namespace {

// How many seeds each Settlement is made for, and, under the sanitizers, every how many-th of them.
constexpr std::uint64_t kSeeds = 20;
constexpr std::uint64_t kSanitizerEvery = 5;

// The Main Buildings per hectare of an `inner_city` District, the middle over the Districts, that
// the spec of the Contemporary Era (#93) asks for, and how far the middle may lie from it, as a
// share. It asks for 10 in `apartments`, which these rules don't reach yet (#394).
constexpr double kInnerCityLeastPerHectare = 13.0;
constexpr double kInnerCityMostPerHectare = 14.0;
constexpr double kPerHectareWithin = 0.15;

// The ordinary Blocks, without an Amenity, larger than this, in square metres, of which at most
// one in kEmptyBlocksOneIn may have no Main Building.
constexpr double kLargeBlockSquareM = 900.0;
constexpr std::size_t kEmptyBlocksOneIn = 50;

// How near two buildings of a shared courtyard may stand at least, unless they touch, in metres.
constexpr double kCourtyardGapM = 5.8;

// A Settlement of the ticket: a grown town of 130 then a Contemporary Phase, or a Contemporary
// first Phase alone.
struct Example {
    std::string_view mName;
    // Its name in the names of the tests.
    std::string_view mTestName;
    // Whether it starts with the grown town.
    bool mGrownTown = true;
    std::int64_t mMainBuildings = 0;
    // Empty for the kinds that the rules choose.
    std::string_view mKind;
};

constexpr std::array<Example, 7> kExamples = {{
    {.mName = "400 apartments",
     .mTestName = "Apartments400",
     .mGrownTown = true,
     .mMainBuildings = 400,
     .mKind = "apartments"},
    {.mName = "2000 apartments",
     .mTestName = "Apartments2000",
     .mGrownTown = true,
     .mMainBuildings = 2'000,
     .mKind = "apartments"},
    {.mName = "400 inner_city",
     .mTestName = "InnerCity400",
     .mGrownTown = true,
     .mMainBuildings = 400,
     .mKind = "inner_city"},
    {.mName = "2000 inner_city",
     .mTestName = "InnerCity2000",
     .mGrownTown = true,
     .mMainBuildings = 2'000,
     .mKind = "inner_city"},
    {.mName = "900 of the kinds the rules choose",
     .mTestName = "TheRulesChoose900",
     .mGrownTown = true,
     .mMainBuildings = 900,
     .mKind = ""},
    {.mName = "600 apartments first",
     .mTestName = "Apartments600First",
     .mGrownTown = false,
     .mMainBuildings = 600,
     .mKind = "apartments"},
    {.mName = "600 inner_city first",
     .mTestName = "InnerCity600First",
     .mGrownTown = false,
     .mMainBuildings = 600,
     .mKind = "inner_city"},
}};

// The settings of `example` for `seed`, with its last Phase when `withLast` is set.
SettlementSettings SettingsOf(const Example& example, std::uint64_t seed, bool withLast = true) {
    SettlementSettings settings{.mSeed = seed};
    if (example.mGrownTown) {
        settings.mPhases.push_back(PhaseSettings{.mEra = "Pre-industrial",
                                                 .mMainBuildings = 130,
                                                 .mDistrictKind = "grown_town",
                                                 .mRank = CityGrammar::Rank::SmallTown});
    }
    if (withLast) {
        PhaseSettings phase{.mEra = "Contemporary", .mMainBuildings = example.mMainBuildings};
        if (!example.mKind.empty()) {
            phase.mDistrictKind = std::string(example.mKind);
        }
        if (!example.mGrownTown) {
            phase.mRank = CityGrammar::Rank::SmallTown;
        }
        settings.mPhases.push_back(std::move(phase));
    }
    return settings;
}

// What the Districts of one kind hold.
struct KindCounts {
    // Main Buildings per hectare of each District.
    std::vector<double> mPerHectareOfEach;
    // Ordinary Blocks larger than kLargeBlockSquareM, and those of them without a Main Building.
    std::size_t mLargeBlocks = 0;
    std::size_t mEmptyBlocks = 0;
};

// The middle of `values`, index (n - 1) / 2 of them sorted, as a Spread has it
// (Layout/LayoutMeasures.hpp).
double MiddleOf(std::vector<double> values) {
    std::ranges::sort(values);
    return values[(values.size() - 1) / 2];
}

// Counts the Districts and Blocks of `kind` that the last Phase of `layout` made into `counts`.
void CountKind(const Layout& layout, std::string_view kind, KindCounts& counts) {
    const std::size_t last = layout.mPhases.size() - 1;
    std::vector<std::size_t> mainOfBlock(layout.mBlocks.size(), 0);
    std::vector<bool> amenityOnBlock(layout.mBlocks.size(), false);
    for (const CityGrammar::Detail::Lot& lot : layout.mLots) {
        amenityOnBlock[lot.mBlock] = amenityOnBlock[lot.mBlock] || lot.mAmenity.has_value();
    }
    for (const Footprint& footprint : layout.mFootprints) {
        if (footprint.mPart == BuildingPart::MainBuilding) {
            ++mainOfBlock[layout.mLots[footprint.mLot].mBlock];
        }
    }
    for (std::uint32_t d = 0; d < layout.mDistricts.size(); ++d) {
        const CityGrammar::Detail::District& district = layout.mDistricts[d];
        if (district.mPhase != last || district.mDistrictKind != kind) {
            continue;
        }
        std::size_t main = 0;
        bool ordinary = false;
        for (std::size_t b = 0; b < layout.mBlocks.size(); ++b) {
            const Block& block = layout.mBlocks[b];
            if (block.mDistrict != d) {
                continue;
            }
            main += mainOfBlock[b];
            if (block.mAmenity.has_value() || amenityOnBlock[b]) {
                continue;
            }
            ordinary = true;
            if (!(CityGrammar::Detail::SignedSquareMetres(block.mArea) > kLargeBlockSquareM)) {
                continue;
            }
            ++counts.mLargeBlocks;
            if (mainOfBlock[b] == 0) {
                ++counts.mEmptyBlocks;
            }
        }
        // The District of the square at the Centre of a first Phase has no Block of buildings.
        if (!ordinary) {
            continue;
        }
        const double hectares =
            CityGrammar::Detail::SignedSquareMetres(district.mOutline) / 10'000.0;
        counts.mPerHectareOfEach.push_back(static_cast<double>(main) / hectares);
    }
}

// The distance between `a` and `b` in whole grid units, below `limitGu`, or `limitGu`.
std::int64_t DistanceGu(const CityGrammar::Detail::Ring& a, const CityGrammar::Detail::Ring& b,
                        std::int64_t limitGu) {
    std::int64_t lowGu = 0;
    std::int64_t highGu = limitGu;
    while (highGu - lowGu > 1) {
        const std::int64_t middleGu = (lowGu + highGu) / 2;
        (CityGrammar::Detail::RingsNearer(a, b, middleGu) ? highGu : lowGu) = middleGu;
    }
    return lowGu;
}

// No two buildings of a shared courtyard, a Lot of the last Phase of `layout` in `apartments` or
// `inner_city`, stand closer than kCourtyardGapM, unless they touch, as Placement tells it
// (KeptBySpacing): at most kRoundingGu apart, or both touching a third building, as at the corner
// of a row. Returns how many pairs nearer than kCourtyardGapM it saw.
std::size_t CheckCourtyardGaps(const Layout& layout) {
    const std::size_t last = layout.mPhases.size() - 1;
    std::vector<std::vector<const Footprint*>> ofLot(layout.mLots.size());
    for (const Footprint& footprint : layout.mFootprints) {
        ofLot[footprint.mLot].push_back(&footprint);
    }
    const std::int64_t gapGu = CityGrammar::Detail::MetresToGu(kCourtyardGapM);
    const auto touch = [](const Footprint* a, const Footprint* b) {
        return CityGrammar::Detail::RingsNearer(a->mOutline, b->mOutline,
                                                CityGrammar::Detail::kRoundingGu + 1);
    };
    std::size_t near = 0;
    for (std::size_t lot = 0; lot < layout.mLots.size(); ++lot) {
        const CityGrammar::Detail::District& district =
            layout.mDistricts[layout.mBlocks[layout.mLots[lot].mBlock].mDistrict];
        if (district.mPhase != last ||
            (district.mDistrictKind != "apartments" && district.mDistrictKind != "inner_city")) {
            continue;
        }
        const std::vector<const Footprint*>& footprints = ofLot[lot];
        for (std::size_t i = 0; i < footprints.size(); ++i) {
            for (std::size_t j = i + 1; j < footprints.size(); ++j) {
                const Footprint* a = footprints[i];
                const Footprint* b = footprints[j];
                if (!CityGrammar::Detail::RingsNearer(a->mOutline, b->mOutline, gapGu) ||
                    touch(a, b)) {
                    continue;
                }
                ++near;
                const bool oneRow = std::ranges::any_of(footprints, [&](const Footprint* third) {
                    return third != a && third != b && touch(third, a) && touch(third, b);
                });
                EXPECT_TRUE(oneRow)
                    << "two buildings of Lot " << lot << " stand "
                    << CityGrammar::Detail::GuToMetres(DistanceGu(a->mOutline, b->mOutline, gapGu))
                    << " m apart: " << a->mPlacedBy.mName << " and " << b->mPlacedBy.mName;
            }
        }
    }
    return near;
}

// The seeds that the tests make: 1 to kSeeds, under the sanitizers every kSanitizerEvery-th.
std::vector<std::uint64_t> Seeds() {
    std::vector<std::uint64_t> seeds;
    for (std::uint64_t seed = 1; seed <= kSeeds; ++seed) {
        if (!SettlementList::kSanitizers || seed % kSanitizerEvery == 1) {
            seeds.push_back(seed);
        }
    }
    return seeds;
}

// What the Settlements of an Example made and counted.
struct ExampleCounts {
    std::int64_t mAsked = 0;
    std::int64_t mMade = 0;
    std::size_t mNearPairs = 0;
    KindCounts mApartments;
    KindCounts mInnerCity;
};

// Makes the Settlements of `example` for Seeds() and checks each: CheckLayout and
// CheckOlderPhasesKept find no mistake, the Main Buildings of its last Phase miss the number asked
// for by no more than the Settlement list allows, and its shared courtyards keep their gaps. Counts
// what its last Phase made into `counts`.
void MakeExample(const Example& example, ExampleCounts& counts) {
    const std::vector<std::string_view>& texts = SettlementList::BuiltInTexts();
    CityGrammar::ThreadPool pool;
    for (const std::uint64_t seed : Seeds()) {
        SCOPED_TRACE(std::format("{}, seed {}", example.mName, seed));
        std::optional<Layout> before;
        if (example.mGrownTown) {
            const Result<Settlement> first = CityGrammar::MakeSettlement(
                SettingsOf(example, seed, false), texts, &pool, nullptr);
            ASSERT_TRUE(first.has_value()) << first.error().mMessage;
            before = CityGrammar::Detail::LayoutOf(first.value());
        }
        const Result<Settlement> settlement =
            CityGrammar::MakeSettlement(SettingsOf(example, seed), texts, &pool, nullptr);
        ASSERT_TRUE(settlement.has_value()) << settlement.error().mMessage;
        const Layout& layout = CityGrammar::Detail::LayoutOf(settlement.value());
        for (const CityGrammar::Detail::LayoutMistake& mistake :
             CityGrammar::Detail::CheckLayout(layout)) {
            ADD_FAILURE() << CityGrammar::Detail::Describe(mistake);
        }
        if (before.has_value()) {
            for (const CityGrammar::Detail::LayoutMistake& mistake :
                 CityGrammar::Detail::CheckOlderPhasesKept(*before, layout)) {
                ADD_FAILURE() << CityGrammar::Detail::Describe(mistake);
            }
        }
        counts.mNearPairs += CheckCourtyardGaps(layout);
        const CityGrammar::Detail::Phase& phase = layout.mPhases.back();
        EXPECT_FALSE(
            SettlementList::StraysBeyondLimit(phase.mMainBuildingsAsked, phase.mMainBuildingsMade))
            << phase.mMainBuildingsMade << " of " << phase.mMainBuildingsAsked << " made";
        counts.mAsked += phase.mMainBuildingsAsked;
        counts.mMade += phase.mMainBuildingsMade;
        CountKind(layout, "apartments", counts.mApartments);
        CountKind(layout, "inner_city", counts.mInnerCity);
    }
}

// Prints what the Districts of `kind` of an Example hold.
void PrintKind(std::string_view kind, const KindCounts& counts) {
    if (counts.mPerHectareOfEach.empty()) {
        return;
    }
    std::printf("  %s: %zu Districts, the middle %.1f Main Buildings per hectare; %zu of %zu "
                "ordinary Blocks over %.0f m2 without a Main Building\n",
                std::string(kind).c_str(), counts.mPerHectareOfEach.size(),
                MiddleOf(counts.mPerHectareOfEach), counts.mEmptyBlocks, counts.mLargeBlocks,
                kLargeBlockSquareM);
}

// Names a test after its Example.
std::string NameOf(const testing::TestParamInfo<std::size_t>& param) {
    return std::string(kExamples[param.param].mTestName);
}

// The index of an Example of kExamples.
class ContemporaryDensity : public testing::TestWithParam<std::size_t> {};

} // namespace

// Each Settlement of the Example keeps the checks and makes the Main Buildings asked for, and at
// most one in kEmptyBlocksOneIn of the large ordinary Blocks of all its seeds has no Main Building.
// That share says little of the few seeds that run under the sanitizers, so there it isn't checked.
TEST_P(ContemporaryDensity, MakesTheMainBuildingsAskedFor) {
    const Example& example = kExamples[GetParam()];
    ExampleCounts counts;
    ASSERT_NO_FATAL_FAILURE(MakeExample(example, counts));
    std::printf("%s, %zu seeds: %lld of %lld Main Buildings made, %zu pairs of buildings nearer "
                "than %.1f m in one row\n",
                std::string(example.mName).c_str(), Seeds().size(),
                static_cast<long long>(counts.mMade), static_cast<long long>(counts.mAsked),
                counts.mNearPairs, kCourtyardGapM);
    PrintKind("apartments", counts.mApartments);
    PrintKind("inner_city", counts.mInnerCity);
    EXPECT_EQ(counts.mAsked, example.mMainBuildings * static_cast<std::int64_t>(Seeds().size()));
    if (!SettlementList::kSanitizers) {
        for (const auto& [name, kind] :
             {std::pair{std::string_view("apartments"), &counts.mApartments},
              std::pair{std::string_view("inner_city"), &counts.mInnerCity}}) {
            // Each kind of the Example has large ordinary Blocks, so that the share was checked.
            if (example.mKind.empty() || example.mKind == name) {
                EXPECT_GT(kind->mLargeBlocks, 0U) << name;
            }
            EXPECT_LE(kind->mEmptyBlocks * kEmptyBlocksOneIn, kind->mLargeBlocks) << name;
        }
    }
}

INSTANTIATE_TEST_SUITE_P(Examples, ContemporaryDensity,
                         testing::Range(std::size_t{0}, kExamples.size()), NameOf);

// The middle over the `inner_city` Districts of all Examples with the inner city, 20 seeds each,
// lies within kPerHectareWithin of 13 to 14 Main Buildings per hectare. The middle of a few seeds
// says little, so under the sanitizers it doesn't run.
TEST(ContemporaryDensityOfTheInnerCity, IsThirteenToFourteenMainBuildingsPerHectare) {
    if (SettlementList::kSanitizers) {
        GTEST_SKIP() << "the middle over 20 seeds runs without the sanitizers";
    }
    const std::vector<std::string_view>& texts = SettlementList::BuiltInTexts();
    CityGrammar::ThreadPool pool;
    KindCounts counts;
    for (const Example& example : kExamples) {
        if (example.mKind == "apartments") {
            continue;
        }
        for (const std::uint64_t seed : Seeds()) {
            const Result<Settlement> settlement =
                CityGrammar::MakeSettlement(SettingsOf(example, seed), texts, &pool, nullptr);
            ASSERT_TRUE(settlement.has_value()) << settlement.error().mMessage;
            CountKind(CityGrammar::Detail::LayoutOf(settlement.value()), "inner_city", counts);
        }
    }
    ASSERT_FALSE(counts.mPerHectareOfEach.empty());
    const double middle = MiddleOf(counts.mPerHectareOfEach);
    std::printf("inner_city: the middle of %zu Districts holds %.2f Main Buildings per hectare\n",
                counts.mPerHectareOfEach.size(), middle);
    EXPECT_GE(middle, kInnerCityLeastPerHectare * (1.0 - kPerHectareWithin));
    EXPECT_LE(middle, kInnerCityMostPerHectare * (1.0 + kPerHectareWithin));
}

// A Block that stays whole as one Lot keeps its corners, so that its buildings stand in one ring
// round it (#394); the Blocks of a Phase of the Gründerzeit still lose theirs.
TEST(BlocksThatStayWhole, KeepTheirCornersWhereBlocksOfTheGruenderzeitLoseThem) {
    const std::vector<std::string_view>& texts = SettlementList::BuiltInTexts();
    CityGrammar::ThreadPool pool;
    for (const bool contemporary : {true, false}) {
        SCOPED_TRACE(contemporary ? "Contemporary" : "Gründerzeit");
        SettlementSettings settings = SettingsOf(kExamples[0], 1);
        if (!contemporary) {
            settings.mPhases.back().mEra = "Gründerzeit";
            settings.mPhases.back().mDistrictKind.reset();
        }
        const Result<Settlement> settlement =
            CityGrammar::MakeSettlement(settings, texts, &pool, nullptr);
        ASSERT_TRUE(settlement.has_value()) << settlement.error().mMessage;
        const Layout& layout = CityGrammar::Detail::LayoutOf(settlement.value());
        EXPECT_EQ(layout.mCornerLand.empty(), contemporary);
    }
}
