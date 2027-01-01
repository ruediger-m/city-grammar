#include "Blocks/Blocks.hpp"
#include "Growth/LaterPhase.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Placement/PhaseEstimate.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/SettlementAccess.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// GrowLaterPhase for the seeds and sizes of #306: second Phases of seeds 1 to 10, with and without
// a Borough, and third Phases of seeds 1 and 2, onto a grown town and a planned town of 130 and a
// village of 60, and the five later Phases of example 4 of #274. Each later Phase is of the
// Gründerzeit and names no District Kind. CheckLayout and CheckOlderPhasesKept find nothing after
// any of them.

using CityGrammar::PhaseSettings;
using CityGrammar::Result;
using CityGrammar::SettlementSettings;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::CheckOlderPhasesKept;
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::ResolvedPhase;
using CityGrammar::Detail::RuleFile;

namespace {

// A first Phase as MakeSettlement makes it.
struct FirstPhase {
    std::string_view mKind;
    std::int64_t mMainBuildings = 0;
};

constexpr std::array<FirstPhase, 3> kFirstPhases = {{
    {.mKind = "grown_town", .mMainBuildings = 130},
    {.mKind = "planned_town", .mMainBuildings = 130},
    {.mKind = "village", .mMainBuildings = 60},
}};

// The seeds of the second Phases, 1 to kSecondSeeds, and of the third, 1 to kThirdSeeds.
constexpr std::uint64_t kSecondSeeds = 10;
constexpr std::uint64_t kThirdSeeds = 2;

// The Main Buildings of each second Phase, and of each second and third Phase.
constexpr std::array<std::int64_t, 6> kSecondMainBuildings = {60, 140, 300, 500, 900, 2000};

constexpr std::array<std::pair<std::int64_t, std::int64_t>, 3> kThirdMainBuildings = {{
    {140, 140},
    {400, 900},
    {60, 300},
}};

std::vector<RuleFile> Files() {
    std::vector<RuleFile> files;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        Result<RuleFile> read = CityGrammar::Detail::ReadRuleFile(file.mText);
        if (read.has_value()) {
            files.push_back(std::move(read).value());
        }
    }
    return files;
}

// Makes the first Phase of `settings`, then grows a Gründerzeit Phase of each of `later` onto it
// with the Blocks of its Districts. `mistakes` gets, for each later Phase, what CheckLayout and
// CheckOlderPhasesKept find after it.
void GrowPhases(SettlementSettings settings, const std::vector<std::int64_t>& later,
                std::vector<std::vector<LayoutMistake>>& mistakes) {
    const std::vector<RuleFile> files = Files();
    std::vector<std::string_view> texts;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }
    Result<CityGrammar::Settlement> made =
        CityGrammar::MakeSettlement(settings, texts, nullptr, nullptr);
    ASSERT_TRUE(made.has_value()) << made.error().mMessage;
    Layout layout = CityGrammar::Detail::SettlementAccess::LayoutOf(made.value());
    for (const std::int64_t mainBuildings : later) {
        SCOPED_TRACE(std::format("Phase {} of {}", mistakes.size() + 2, mainBuildings));
        settings.mPhases.push_back(
            PhaseSettings{.mEra = "Gründerzeit", .mMainBuildings = mainBuildings});
        const Result<std::vector<ResolvedPhase>> phases =
            CityGrammar::Detail::ResolvePhases(settings, files);
        ASSERT_TRUE(phases.has_value()) << phases.error().mMessage;
        const Layout before = layout;
        const auto choice =
            CityGrammar::Detail::GrowLaterPhase(layout, phases->back(), files, settings,
                                                &CityGrammar::Detail::EstimatePhaseMainBuildings);
        ASSERT_TRUE(choice.has_value()) << choice.error().mMessage;
        for (std::size_t d = before.mDistricts.size(); d < layout.mDistricts.size(); ++d) {
            CityGrammar::Detail::AddBlocks(layout, static_cast<std::uint32_t>(d));
        }
        std::vector<LayoutMistake> found = CheckLayout(layout);
        const std::vector<LayoutMistake> kept = CheckOlderPhasesKept(before, layout);
        found.insert(found.end(), kept.begin(), kept.end());
        mistakes.push_back(std::move(found));
    }
}

// Grows the Phases as GrowPhases does and adds a failure for each mistake. Whether every later
// Phase grew and keeps the checks.
bool GrowAndCheck(const SettlementSettings& settings, const std::vector<std::int64_t>& later) {
    std::vector<std::vector<LayoutMistake>> mistakes;
    GrowPhases(settings, later, mistakes);
    bool kept = mistakes.size() == later.size();
    for (std::size_t p = 0; p < mistakes.size(); ++p) {
        for (const LayoutMistake& mistake : mistakes[p]) {
            ADD_FAILURE() << std::format("Phase {}: ", p + 2) << Describe(mistake);
            kept = false;
        }
    }
    return kept;
}

SettlementSettings SettingsOf(const FirstPhase& first, std::uint64_t seed, bool borough) {
    SettlementSettings settings{.mSeed = seed, .mBorough = borough};
    settings.mPhases.push_back(PhaseSettings{.mEra = "Pre-industrial",
                                             .mMainBuildings = first.mMainBuildings,
                                             .mDistrictKind = std::string(first.mKind)});
    return settings;
}

// The second Phases onto `first`, which all keep the checks.
void GrowSecondPhases(const FirstPhase& first) {
    std::size_t checked = 0;
    for (std::uint64_t seed = 1; seed <= kSecondSeeds; ++seed) {
        for (const bool borough : {false, true}) {
            for (const std::int64_t mainBuildings : kSecondMainBuildings) {
                SCOPED_TRACE(std::format("seed {}, {}, {}", seed,
                                         borough ? "a Borough" : "no Borough", mainBuildings));
                checked +=
                    GrowAndCheck(SettingsOf(first, seed, borough), {mainBuildings}) ? 1U : 0U;
            }
        }
    }
    EXPECT_EQ(checked, kSecondSeeds * 2 * kSecondMainBuildings.size());
}

} // namespace

TEST(LaterPhaseSeeds, SecondPhasesOntoAGrownTownKeepTheChecks) {
    GrowSecondPhases(kFirstPhases[0]);
}

TEST(LaterPhaseSeeds, SecondPhasesOntoAPlannedTownKeepTheChecks) {
    GrowSecondPhases(kFirstPhases[1]);
}

TEST(LaterPhaseSeeds, SecondPhasesOntoAVillageKeepTheChecks) {
    GrowSecondPhases(kFirstPhases[2]);
}

TEST(LaterPhaseSeeds, ThirdPhasesKeepTheChecks) {
    // The village of seed 2, a Borough, then 140 and 140, is a known mistake of #365: since the
    // court finds room in more Settlements (#383), the estimate of its second Phase picks another
    // try, and in the third FillLand gives a street a point of the land's edge that doesn't lie on
    // that edge, so two streets meet without a shared point. It still has to fail, so that it is
    // checked again once #365 mends it.
    std::size_t checked = 0;
    std::size_t known = 0;
    for (const FirstPhase& first : kFirstPhases) {
        for (std::uint64_t seed = 1; seed <= kThirdSeeds; ++seed) {
            for (const bool borough : {false, true}) {
                for (const auto& [second, third] : kThirdMainBuildings) {
                    SCOPED_TRACE(std::format("{}, seed {}, {}, {} and {}", first.mKind, seed,
                                             borough ? "a Borough" : "no Borough", second, third));
                    const SettlementSettings settings = SettingsOf(first, seed, borough);
                    if (first.mKind == "village" && seed == 2 && borough && second == 140 &&
                        third == 140) {
                        std::vector<std::vector<LayoutMistake>> mistakes;
                        GrowPhases(settings, {second, third}, mistakes);
                        ASSERT_EQ(mistakes.size(), 2U);
                        EXPECT_FALSE(mistakes.back().empty())
                            << "The known mistake of #365 passes again: check it like the others.";
                        ++known;
                        continue;
                    }
                    checked += GrowAndCheck(settings, {second, third}) ? 1U : 0U;
                }
            }
        }
    }
    EXPECT_EQ(known, 1U);
    EXPECT_EQ(checked + known, kFirstPhases.size() * kThirdSeeds * 2 * kThirdMainBuildings.size());
}

TEST(LaterPhaseSeeds, ExampleFourOfFiveLaterPhasesKeepsTheChecks) {
    // A planned town of 130 at Rank small town, then five Gründerzeit Phases of 140 (#274).
    SettlementSettings settings = SettingsOf(kFirstPhases[1], 1, false);
    settings.mPhases.front().mRank = CityGrammar::Rank::SmallTown;
    EXPECT_TRUE(GrowAndCheck(settings, {140, 140, 140, 140, 140}));
}
