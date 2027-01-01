#include "Settlements.hpp"

#include "Edits.hpp"

#include <CityGrammar/Presets.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <span>
#include <string_view>

namespace CityGrammar::Bench {
namespace {

// The Settlement of kSettlements called `name`, or null without one.
const BenchSettlement* Find(std::string_view name) {
    const auto found = std::ranges::find(kSettlements, name, &BenchSettlement::mName);
    return found == kSettlements.end() ? nullptr : &*found;
}

// The sum of the Main Buildings of the Settlement called `name`, or none without one.
std::optional<std::int64_t> MainBuildingsOf(std::string_view name) {
    const BenchSettlement* const settlement = Find(name);
    if (settlement == nullptr) {
        return std::nullopt;
    }
    std::int64_t sum = 0;
    for (const BenchPhase& phase : settlement->mPhases) {
        sum += phase.mMainBuildings;
    }
    return sum;
}

// Whether two Phases ask for the same.
bool SamePhase(const BenchPhase& first, const BenchPhase& second) {
    return first.mEra == second.mEra && first.mMainBuildings == second.mMainBuildings &&
           first.mDistrictKind == second.mDistrictKind && first.mRank == second.mRank;
}

TEST(BenchSettlements, NameEachOnceWithLowerCaseLettersDigitsAndUnderscores) {
    std::set<std::string_view> names;
    for (const BenchSettlement& settlement : kSettlements) {
        EXPECT_FALSE(settlement.mName.empty());
        EXPECT_TRUE(names.insert(settlement.mName).second) << settlement.mName;
        for (const char letter : settlement.mName) {
            const bool allowed = (letter >= 'a' && letter <= 'z') ||
                                 (letter >= '0' && letter <= '9') || letter == '_';
            EXPECT_TRUE(allowed) << settlement.mName;
        }
    }
    EXPECT_EQ(names.size(), kSettlements.size());
}

TEST(BenchSettlements, HaveAtLeastOnePhaseEach) {
    for (const BenchSettlement& settlement : kSettlements) {
        EXPECT_FALSE(settlement.mPhases.empty()) << settlement.mName;
        for (const BenchPhase& phase : settlement.mPhases) {
            EXPECT_FALSE(phase.mEra.empty()) << settlement.mName;
            EXPECT_GE(phase.mMainBuildings, 20) << settlement.mName;
        }
    }
}

TEST(BenchSettlements, AddUpToTheMainBuildingsOfTheirNames) {
    EXPECT_EQ(MainBuildingsOf("town_1030"), 1030);
    EXPECT_EQ(MainBuildingsOf("town_5000"), 5000);
    EXPECT_EQ(MainBuildingsOf("town_10000"), 10000);
    EXPECT_EQ(MainBuildingsOf("large_town_5000"), 5000);
}

TEST(BenchSettlements, MarkOnlyThoseOfThousandsAsLarge) {
    std::set<std::string_view> large;
    for (const BenchSettlement& settlement : kSettlements) {
        if (settlement.mLarge) {
            large.insert(settlement.mName);
        }
    }
    EXPECT_EQ(large, (std::set<std::string_view>{"town_5000", "town_10000", "large_town_5000"}));
}

// So that the JSON files of runs before the towns came still compare.
TEST(BenchSettlements, KeepTheFirstFiveAsTheyWere) {
    struct Before {
        std::string_view mName;
        std::string_view mDistrictKind;
        std::int64_t mMainBuildings;
    };
    constexpr std::array kBefore = {
        Before{.mName = "green_village_20", .mDistrictKind = "green_village", .mMainBuildings = 20},
        Before{.mName = "village_150", .mDistrictKind = "village", .mMainBuildings = 150},
        Before{.mName = "village_350", .mDistrictKind = "village", .mMainBuildings = 350},
        Before{.mName = "grown_town_130", .mDistrictKind = "grown_town", .mMainBuildings = 130},
        Before{.mName = "planned_town_130", .mDistrictKind = "planned_town", .mMainBuildings = 130},
    };
    ASSERT_GE(kSettlements.size(), kBefore.size());
    for (std::size_t index = 0; index < kBefore.size(); ++index) {
        const BenchSettlement& settlement = kSettlements.at(index);
        EXPECT_EQ(settlement.mName, kBefore.at(index).mName);
        EXPECT_FALSE(settlement.mLarge);
        ASSERT_EQ(settlement.mPhases.size(), 1U) << settlement.mName;
        const BenchPhase& phase = settlement.mPhases.front();
        EXPECT_EQ(phase.mEra, "Pre-industrial");
        EXPECT_EQ(phase.mDistrictKind, kBefore.at(index).mDistrictKind);
        EXPECT_EQ(phase.mMainBuildings, kBefore.at(index).mMainBuildings);
        EXPECT_EQ(phase.mRank, std::nullopt);
    }
}

TEST(BenchSettlements, GrowTheTownsFromTheFirstPhaseOfExample3) {
    for (const std::string_view name : {"town_1030", "town_5000", "town_10000"}) {
        const BenchSettlement* const found = Find(name);
        ASSERT_NE(found, nullptr) << name;
        ASSERT_GE(found->mPhases.size(), 2U) << name;
        const BenchPhase& first = found->mPhases.front();
        EXPECT_EQ(first.mEra, "Pre-industrial");
        EXPECT_EQ(first.mMainBuildings, 130);
        EXPECT_EQ(first.mDistrictKind, "grown_town");
        EXPECT_EQ(first.mRank, Rank::SmallTown);
        for (const BenchPhase& later : found->mPhases.subspan(1)) {
            EXPECT_EQ(later.mEra, "Gründerzeit") << name;
            EXPECT_TRUE(later.mDistrictKind.empty()) << name;
            EXPECT_EQ(later.mRank, std::nullopt) << name;
        }
    }
}

TEST(BenchSettlements, GrowTheLargestFromThePhasesOfTheNextLargest) {
    const BenchSettlement* const town5000 = Find("town_5000");
    const BenchSettlement* const town10000 = Find("town_10000");
    ASSERT_NE(town5000, nullptr);
    ASSERT_NE(town10000, nullptr);
    ASSERT_EQ(town10000->mPhases.size(), town5000->mPhases.size() + 1);
    EXPECT_TRUE(std::ranges::equal(town5000->mPhases,
                                   town10000->mPhases.first(town5000->mPhases.size()), SamePhase));
    EXPECT_EQ(town10000->mPhases.back().mMainBuildings, 5000);
}

// Example 6 is the Preset "Large town", made with the seeds of the program: its settings, as the
// program makes them with the Preset's seed, are those of the Preset.
TEST(BenchSettlements, MakeExample6FromThePhasesOfItsPreset) {
    const BenchSettlement* const found = Find("large_town_5000");
    ASSERT_NE(found, nullptr);
    EXPECT_EQ(found, &kSettlements.back());
    const Result<std::span<const Preset>> presets = Presets();
    ASSERT_TRUE(presets) << presets.error().mMessage;
    const auto preset = std::ranges::find(presets.value(), "Large town", &Preset::mTitle);
    ASSERT_NE(preset, presets.value().end());
    const SettlementSettings made = SettingsOf(*found, preset->mSettings.mSeed);
    // Names every field of SettlementSettings and PhaseSettings, so that this doesn't compile when
    // one gets a new one, which BenchSettlement or BenchPhase may then need too. The program
    // measures no river and no railway, so the Preset has none.
    const auto& [seed, borough, region, river, railway, phases] = preset->mSettings;
    EXPECT_EQ(made.mSeed, seed);
    EXPECT_EQ(made.mBorough, borough);
    EXPECT_EQ(made.mRegion, region);
    EXPECT_FALSE(river.has_value());
    EXPECT_FALSE(made.mRiver.has_value());
    EXPECT_FALSE(railway.has_value());
    EXPECT_FALSE(made.mRailway.has_value());
    ASSERT_EQ(made.mPhases.size(), phases.size());
    for (std::size_t index = 0; index < phases.size(); ++index) {
        const auto& [era, mainBuildings, districtKind, rank] = phases.at(index);
        const PhaseSettings& phase = made.mPhases.at(index);
        EXPECT_EQ(phase.mEra, era) << index;
        EXPECT_EQ(phase.mMainBuildings, mainBuildings) << index;
        EXPECT_EQ(phase.mDistrictKind, districtKind) << index;
        EXPECT_EQ(phase.mRank, rank) << index;
    }
}

} // namespace
} // namespace CityGrammar::Bench
