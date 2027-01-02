#include "NightlyList.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// The 2,000 Settlements of the nightly run (NightlyList.hpp): which they are, what makes one again,
// and what the run says about them. None of them is made here.

using SettlementList::AskedAndMade;
using SettlementList::KnownMistakes;
using SettlementList::Nightly;
using SettlementList::NightlyResult;
using SettlementList::StrayLine;
using SettlementList::Verdict;

namespace {

// A result of the Settlement called `name` of `group`, with `failures` and `phases`.
NightlyResult ResultOf(std::string_view name, std::string_view group,
                       std::vector<std::string> failures, std::vector<AskedAndMade> phases = {}) {
    return {.mNightly = {.mListed = {.mName = std::string(name),
                                     .mGroup = std::string(group),
                                     .mSettings = SettlementList::PreIndustrial(7, "village", 20)}},
            .mFailures = std::move(failures),
            .mPhases = std::move(phases)};
}

// The groups of the list have the same shares among the 2,000, and no name or Settlement comes
// twice, neither in two sets nor in the list of 200.
TEST(NightlyList, HoldsTwoThousandOtherSettlementsWithTheSharesOfTheList) {
    std::map<std::string, std::size_t> inList;
    std::set<std::string> names;
    std::set<std::string> settlements;
    for (const SettlementList::Listed& listed : SettlementList::TheList()) {
        ++inList[listed.mGroup];
        names.insert(listed.mName);
        settlements.insert(SettlementList::Describe(listed.mSettings));
    }
    for (const std::size_t set : {std::size_t{0}, std::size_t{1}}) {
        const std::vector<Nightly> list = SettlementList::NightlyList(set);
        ASSERT_EQ(list.size(), 2'000U);
        std::map<std::string, std::size_t> inNight;
        for (const Nightly& nightly : list) {
            ++inNight[nightly.mListed.mGroup];
            EXPECT_TRUE(names.insert(nightly.mListed.mName).second) << nightly.mListed.mName;
            EXPECT_TRUE(
                settlements.insert(SettlementList::Describe(nightly.mListed.mSettings)).second)
                << nightly.mListed.mName;
        }
        ASSERT_EQ(inNight.size(), inList.size());
        for (const auto& [group, count] : inList) {
            EXPECT_EQ(inNight[group] * SettlementList::kListSize, count * 2'000U) << group;
        }
    }
}

// A quarter of the Settlements have their Sliders moved, each in its own way; the others have the
// built-in Rule Files.
TEST(NightlyList, AQuarterHaveRandomSliderPositionsOfTheirOwn) {
    std::size_t withSliders = 0;
    std::set<std::vector<std::string>> moved;
    for (const Nightly& nightly : SettlementList::NightlyList(0)) {
        withSliders += nightly.mSliders ? 1U : 0U;
        // Moving Sliders takes time, so only some of the Rule Files are made.
        if (nightly.mSliders && moved.size() == 10) {
            continue;
        }
        const auto files = SettlementList::RuleFilesOf(nightly);
        ASSERT_TRUE(files.has_value()) << files.error().mMessage;
        const std::vector<std::string_view> texts(files->begin(), files->end());
        if (nightly.mSliders) {
            EXPECT_NE(texts, SettlementList::BuiltInTexts());
            EXPECT_TRUE(moved.insert(*files).second) << nightly.mListed.mName;
        } else {
            EXPECT_EQ(texts, SettlementList::BuiltInTexts());
        }
    }
    EXPECT_EQ(withSliders, 500U);
    EXPECT_EQ(moved.size(), 10U);
}

// The command has each Phase with its District Kind and Rank, and says when it is a Borough.
TEST(NightlyList, TheCommandMakesASettlementAgain) {
    const std::vector<Nightly> list = SettlementList::NightlyList(0);
    const auto example = std::ranges::find(list, std::string("example-3-seed-1001"),
                                           [](const Nightly& n) { return n.mListed.mName; });
    ASSERT_NE(example, list.end());
    EXPECT_EQ(SettlementList::CommandOf(example->mListed.mSettings),
              "city-grammar generate --seed 1001 --phase Pre-industrial:130:grown_town:small_town "
              "--phase Gründerzeit:900");
    EXPECT_EQ(SettlementList::CommandOf(SettlementList::GruenderzeitAlone(5, 40, true)),
              "city-grammar generate --seed 5 --phase Gründerzeit:40 --borough");
}

// Every line of nightly-known-mistakes.txt names a Settlement of the nightly run, so that none
// stays there unseen.
TEST(NightlyList, EveryKnownMistakeNamesASettlementOfTheNightlyRun) {
    std::ifstream file(CITY_GRAMMAR_TEST_SETTLEMENTS "/nightly-known-mistakes.txt",
                       std::ios::binary);
    ASSERT_TRUE(file.good());
    std::string error;
    const std::optional<KnownMistakes> known = SettlementList::ReadKnownMistakes(file, error);
    ASSERT_TRUE(known.has_value()) << error;
    std::set<std::string> names;
    for (const Nightly& nightly : SettlementList::NightlyList(0)) {
        names.insert(nightly.mListed.mName);
    }
    for (const auto& [name, ticket] : *known) {
        EXPECT_TRUE(names.contains(name)) << name << " #" << ticket;
    }
}

// Only a failure that isn't known is new. A known mistake that passes is named, and no failure.
TEST(NightlyList, TellsNewMistakesFromKnownOnesAndNamesThoseThatPassAgain) {
    const std::vector<NightlyResult> results = {
        ResultOf("good", "village", {}), ResultOf("new", "village", {"a", "b", "c", "d"}),
        ResultOf("known", "village", {"check 1: old"}), ResultOf("mended", "village", {})};
    const KnownMistakes known = {{"known", "1"}, {"mended", "2"}};
    const Verdict verdict = SettlementList::Judge(results, known);
    EXPECT_EQ(verdict.mPassed, 2U);
    EXPECT_EQ(verdict.mNew, std::vector<const NightlyResult*>{&results[1]});
    EXPECT_EQ(verdict.mKnown, std::vector<const NightlyResult*>{&results[2]});
    EXPECT_EQ(verdict.mPassAgain, std::vector<const NightlyResult*>{&results[3]});

    const std::string summary = SettlementList::SummaryOf(results, known);
    EXPECT_TRUE(summary.starts_with("## The eight checks: 1 with new mistakes\n")) << summary;
    EXPECT_NE(summary.find("- **new**: `city-grammar generate --seed 7 --phase "
                           "Pre-industrial:20:village`\n  - a\n  - b\n  - c\n  - and 1 more\n"),
              std::string::npos)
        << summary;
    EXPECT_NE(summary.find("- mended #2\n"), std::string::npos) << summary;
    EXPECT_EQ(summary.find("check 1: old"), std::string::npos) << summary;
}

// The limits on the number of Main Buildings count every Phase and Settlement of the examples and
// the others, but none with random Slider positions. Each limit is held up to its edge.
TEST(NightlyList, MeasuresTheLimitsOnTheNumberOfMainBuildings) {
    std::vector<NightlyResult> results = {
        ResultOf("a", "village", {}, {{.mAsked = 100, .mMade = 95}}),
        ResultOf("b", "village", {}, {{.mAsked = 100, .mMade = 60}}),
        ResultOf("c", "village", {}, {{.mAsked = 100, .mMade = 106}}),
        ResultOf("d", "random", {}, {{.mAsked = 400, .mMade = 400}, {.mAsked = 500, .mMade = 449}}),
        ResultOf("e", "random", {}, {{.mAsked = 1'000, .mMade = 899}}),
        ResultOf("f", "random", {"not made"}),
        ResultOf("g", "village", {}, {{.mAsked = 100, .mMade = 1}})};
    results.back().mNightly.mSliders = true;
    const std::vector<StrayLine> lines = SettlementList::StrayLines(results);
    ASSERT_EQ(lines.size(), 5U);
    EXPECT_EQ(lines[0].mMeasured, "1 of 4, 25.0 %");
    EXPECT_FALSE(lines[0].mWithin);
    EXPECT_EQ(lines[1].mMeasured, "40.0 %");
    EXPECT_TRUE(lines[1].mWithin);
    EXPECT_EQ(lines[2].mMeasured, "2 of 2, 100.0 %");
    EXPECT_FALSE(lines[2].mWithin);
    EXPECT_EQ(lines[3].mMeasured, "1 of 2, 50.0 %");
    EXPECT_FALSE(lines[3].mWithin);
    EXPECT_EQ(lines[4].mWhat, "Middle stray of village");
    EXPECT_EQ(lines[4].mMeasured, "-5.0 %");
    EXPECT_TRUE(lines[4].mWithin);
}

} // namespace
