#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "unit/Settlement/SettlementList.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

// Later Phases of the Gründerzeit, made by MakeSettlement: a village of 150 and a grown town of
// 130, each with one Phase of 60, 120 or 250 that names no District Kind, for the seeds 1 to 60.
// CheckLayout and CheckOlderPhasesKept find nothing in any of these 360 Settlements. The tests
// make them in parts that ctest runs side by side. Under the sanitizers each part makes only one.

using CityGrammar::PhaseSettings;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::SettlementSettings;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;

namespace {

// A first Phase of the Pre-industrial Era.
struct FirstPhase {
    std::string_view mKind;
    std::int64_t mMainBuildings = 0;
};

constexpr std::array<FirstPhase, 2> kFirstPhases = {{
    {.mKind = "village", .mMainBuildings = 150},
    {.mKind = "grown_town", .mMainBuildings = 130},
}};

// The Main Buildings of the later Phase.
constexpr std::array<std::int64_t, 3> kLaterMainBuildings = {60, 120, 250};

// The parts of the seeds 1 to 60 of each first Phase.
constexpr std::size_t kParts = 12;
constexpr std::size_t kSeedsOfEachPart = 5;

// The Layout of `first`, with a later Phase of `later` Main Buildings if given, for `seed`.
std::optional<Layout> MakeLayout(const FirstPhase& first, std::uint64_t seed,
                                 std::optional<std::int64_t> later,
                                 CityGrammar::Executor& executor) {
    std::vector<std::string_view> texts;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }
    SettlementSettings settings{.mSeed = seed};
    settings.mPhases.push_back(PhaseSettings{.mEra = "Pre-industrial",
                                             .mMainBuildings = first.mMainBuildings,
                                             .mDistrictKind = std::string(first.mKind)});
    if (later.has_value()) {
        settings.mPhases.push_back(PhaseSettings{.mEra = "Gründerzeit", .mMainBuildings = *later});
    }
    const Result<Settlement> settlement =
        CityGrammar::MakeSettlement(settings, texts, &executor, nullptr);
    if (!settlement.has_value()) {
        ADD_FAILURE() << settlement.error().mMessage;
        return std::nullopt;
    }
    return CityGrammar::Detail::LayoutOf(settlement.value());
}

void ExpectNone(const std::vector<LayoutMistake>& mistakes) {
    for (const LayoutMistake& mistake : mistakes) {
        ADD_FAILURE() << CityGrammar::Detail::Describe(mistake);
    }
}

// Names a part after its first Phase and its seeds.
std::string NameOf(const testing::TestParamInfo<std::tuple<std::size_t, std::size_t>>& param) {
    const auto [firstIndex, part] = param.param;
    const std::size_t firstSeed = 1 + (part * kSeedsOfEachPart);
    return std::format("{}_{}_to_{}", kFirstPhases[firstIndex].mKind, firstSeed,
                       firstSeed + kSeedsOfEachPart - 1);
}

// The index of a first Phase and that of a part of its seeds.
class GruenderzeitPhases : public testing::TestWithParam<std::tuple<std::size_t, std::size_t>> {};

} // namespace

TEST_P(GruenderzeitPhases, KeepTheChecks) {
    const auto [firstIndex, part] = GetParam();
    const FirstPhase& first = kFirstPhases[firstIndex];
    CityGrammar::ThreadPool pool;
    std::size_t checked = 0;
    for (std::size_t s = 0; s < (SettlementList::kSanitizers ? 1 : kSeedsOfEachPart); ++s) {
        const std::uint64_t seed = 1 + (part * kSeedsOfEachPart) + s;
        const std::optional<Layout> before = MakeLayout(first, seed, std::nullopt, pool);
        ASSERT_TRUE(before.has_value());
        for (std::size_t i = 0; i < kLaterMainBuildings.size(); ++i) {
            if (SettlementList::kSanitizers && i != part % kLaterMainBuildings.size()) {
                continue;
            }
            SCOPED_TRACE(std::format("{} of {}, seed {}, then {}", first.mKind,
                                     first.mMainBuildings, seed, kLaterMainBuildings[i]));
            const std::optional<Layout> layout =
                MakeLayout(first, seed, kLaterMainBuildings[i], pool);
            if (!layout.has_value()) {
                continue;
            }
            EXPECT_EQ(layout->mPhases.size(), 2U);
            ExpectNone(CityGrammar::Detail::CheckLayout(*layout));
            ExpectNone(CityGrammar::Detail::CheckOlderPhasesKept(*before, *layout));
            ++checked;
        }
    }
    EXPECT_EQ(checked, SettlementList::kSanitizers ? std::size_t{1}
                                                   : kSeedsOfEachPart * kLaterMainBuildings.size());
}

INSTANTIATE_TEST_SUITE_P(Seeds, GruenderzeitPhases,
                         testing::Combine(testing::Range(std::size_t{0}, kFirstPhases.size()),
                                          testing::Range(std::size_t{0}, kParts)),
                         NameOf);
