#include "SettlementList.hpp"

#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutHash.hpp"
#include "Layout/LayoutMeasures.hpp"
#include "Rules/RuleFile.hpp"
#include "Rules/Sliders.hpp"
#include "Settlement/SettlementAccess.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

// The list of 200 Settlements (SettlementList.hpp): the eight checks for each of them, part by
// part, the number of Main Buildings made against those asked for, the measured values of each
// District Kind, and the eight checks with the Sliders `junctions` and `town_lot` at their ends.

using CityGrammar::SettlementSettings;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMeasures;
using CityGrammar::Detail::Measures;
using SettlementList::Checked;
using SettlementList::Checker;
using SettlementList::Listed;

namespace {

// The known mistakes, or a failure of the test and none when the file can't be read.
SettlementList::KnownMistakes KnownMistakes() {
    std::string error;
    const std::optional<SettlementList::KnownMistakes> known =
        SettlementList::ReadKnownMistakesFile(error);
    EXPECT_TRUE(known.has_value()) << error;
    return known.value_or(SettlementList::KnownMistakes{});
}

// ---------- The list ----------

TEST(SettlementList, HoldsTwentyFiveOfEachExampleAndAHundredWithRandomSettings) {
    const std::vector<Listed>& list = SettlementList::TheList();
    ASSERT_EQ(list.size(), 200U);
    std::map<std::string, std::size_t> ofGroup;
    std::set<std::string> names;
    for (const Listed& listed : list) {
        ++ofGroup[listed.mGroup];
        EXPECT_TRUE(names.insert(listed.mName).second) << listed.mName;
        ASSERT_EQ(listed.mSettings.mPhases.size(), 1U);
        EXPECT_EQ(listed.mSettings.mPhases.front().mEra, "Pre-industrial");
        ASSERT_TRUE(listed.mSettings.mPhases.front().mDistrictKind.has_value());
    }
    EXPECT_EQ(ofGroup, (std::map<std::string, std::size_t>{{"example-1", 25},
                                                           {"village", 25},
                                                           {"grown_town", 25},
                                                           {"planned_town", 25},
                                                           {"random", 100}}));
    // The examples with other seeds than 1, theirs.
    for (std::size_t i = 0; i < 100; ++i) {
        EXPECT_NE(list[i].mSettings.mSeed, 1U) << list[i].mName;
    }
}

// The random settings lie within the sizes of their District Kind, and every District Kind and
// Region comes up.
TEST(SettlementList, TheRandomSettingsLieWithinTheSizesOfTheirDistrictKind) {
    std::set<std::string> kinds;
    std::set<CityGrammar::Region> regions;
    std::set<std::uint64_t> seeds;
    for (const Listed& listed : SettlementList::TheList()) {
        if (listed.mGroup != SettlementList::kRandomGroup) {
            continue;
        }
        const CityGrammar::PhaseSettings& phase = listed.mSettings.mPhases.front();
        const auto kind = std::ranges::find(SettlementList::kKindSizes, *phase.mDistrictKind,
                                            &SettlementList::KindSizes::mDistrictKind);
        ASSERT_NE(kind, SettlementList::kKindSizes.end()) << *phase.mDistrictKind;
        EXPECT_GE(phase.mMainBuildings, kind->mFewest) << listed.mName;
        EXPECT_LE(phase.mMainBuildings, kind->mMost) << listed.mName;
        kinds.insert(*phase.mDistrictKind);
        regions.insert(listed.mSettings.mRegion);
        seeds.insert(listed.mSettings.mSeed);
    }
    EXPECT_EQ(kinds.size(), SettlementList::kKindSizes.size());
    EXPECT_EQ(regions.size(), 2U);
    EXPECT_EQ(seeds.size(), SettlementList::kRandomSettlements);
}

// The sizes that the list draws from are those that the settings allow: the fewest and the most
// Main Buildings of each District Kind are made, one fewer or one more is a mistake.
TEST(SettlementList, TheSizesOfEachDistrictKindAreThoseTheSettingsAllow) {
    std::vector<CityGrammar::Detail::RuleFile> files;
    for (const std::string_view text : SettlementList::BuiltInTexts()) {
        CityGrammar::Result<CityGrammar::Detail::RuleFile> file =
            CityGrammar::Detail::ReadRuleFile(text);
        ASSERT_TRUE(file.has_value()) << file.error().mMessage;
        files.push_back(std::move(file).value());
    }
    for (const SettlementList::KindSizes& kind : SettlementList::kKindSizes) {
        SCOPED_TRACE(kind.mDistrictKind);
        const auto resolves = [&](std::int64_t mainBuildings) {
            return CityGrammar::Detail::ResolvePhases(
                       SettlementList::PreIndustrial(1, kind.mDistrictKind, mainBuildings), files)
                .has_value();
        };
        EXPECT_TRUE(resolves(kind.mFewest));
        EXPECT_TRUE(resolves(kind.mMost));
        EXPECT_FALSE(resolves(kind.mFewest - 1));
        EXPECT_FALSE(resolves(kind.mMost + 1));
    }
}

// Every part of the list holds Settlements, together each of them once, and under the sanitizers
// 20.
TEST(SettlementList, ThePartsHoldEverySettlementOnce) {
    std::vector<std::size_t> all;
    for (std::size_t part = 0; part < SettlementList::kParts; ++part) {
        const std::vector<std::size_t> indices = SettlementList::IndicesOfPart(part);
        EXPECT_FALSE(indices.empty()) << part;
        all.insert(all.end(), indices.begin(), indices.end());
    }
    std::ranges::sort(all);
    EXPECT_TRUE(std::ranges::adjacent_find(all) == all.end());
    EXPECT_EQ(all.size(), SettlementList::kSanitizers ? 20U : 200U);
}

TEST(SettlementList, ReadsTheKnownMistakesAndRejectsALineItCantRead) {
    std::string error;
    std::istringstream good("# a comment\n\nrandom-7 #250\nvillage-seed-101 #9\n");
    EXPECT_EQ(SettlementList::ReadKnownMistakes(good, error),
              (SettlementList::KnownMistakes{{"random-7", "250"}, {"village-seed-101", "9"}}));
    for (const std::string text : {"random-7\n", "random-7 #\n", "random 7 #250\n",
                                   "random-7 #25a\n", "random-7 #250\nrandom-7 #251\n"}) {
        SCOPED_TRACE(text);
        std::istringstream bad(text);
        EXPECT_EQ(SettlementList::ReadKnownMistakes(bad, error), std::nullopt);
        EXPECT_TRUE(error.starts_with("a line of the known mistakes that can't be read: "))
            << error;
    }
}

// Every known mistake names a Settlement of the list.
TEST(SettlementList, EveryKnownMistakeNamesASettlementOfTheList) {
    for (const auto& [name, ticket] : KnownMistakes()) {
        EXPECT_TRUE(std::ranges::any_of(SettlementList::TheList(),
                                        [&](const Listed& listed) { return listed.mName == name; }))
            << name << " #" << ticket;
    }
}

// A Settlement made well passes the eight checks, each mistake of CheckLayout counts under the
// number of its check, and check 6 sees a Centre that has moved.
TEST(SettlementList, TheChecksPassAGoodSettlementAndCheckSixSeesAMovedCentre) {
    Checker checker(SettlementList::BuiltInTexts());
    ASSERT_TRUE(checker.Ready()) << checker.Error();
    const Checked checked = checker.Check(SettlementList::TheList().front().mSettings);
    EXPECT_EQ(checked.mFailures, std::vector<std::string>{});
    ASSERT_TRUE(checked.mLayout.has_value());
    EXPECT_EQ(Checker::NumberOfCheck(CityGrammar::Detail::LayoutMistake::Kind::BuildingsOverlap),
              1);
    EXPECT_EQ(Checker::NumberOfCheck(CityGrammar::Detail::LayoutMistake::Kind::LotsOverlap), 2);
    EXPECT_EQ(Checker::NumberOfCheck(CityGrammar::Detail::LayoutMistake::Kind::DistrictApart), 3);
    EXPECT_EQ(Checker::NumberOfCheck(CityGrammar::Detail::LayoutMistake::Kind::BlockTooLarge), 5);
    EXPECT_TRUE(CityGrammar::Detail::CheckOlderPhasesKept(
                    SettlementList::OlderPhasesOfOne(*checked.mLayout), *checked.mLayout)
                    .empty());
    Layout moved = *checked.mLayout;
    moved.mCentre.mEast += 1;
    EXPECT_FALSE(CityGrammar::Detail::CheckOlderPhasesKept(
                     SettlementList::OlderPhasesOfOne(*checked.mLayout), moved)
                     .empty());
}

// ---------- The eight checks, part by part ----------

class TheListOfTwoHundred : public testing::TestWithParam<std::size_t> {};

// Each Settlement of this part passes the eight checks, unless it is a known mistake. A known
// mistake still has to fail, or its line has to go.
TEST_P(TheListOfTwoHundred, PassesTheEightChecks) {
    const SettlementList::KnownMistakes known = KnownMistakes();
    Checker checker(SettlementList::BuiltInTexts());
    ASSERT_TRUE(checker.Ready()) << checker.Error();
    std::size_t checked = 0;
    for (const std::size_t index : SettlementList::IndicesOfPart(GetParam())) {
        const Listed& listed = SettlementList::TheList()[index];
        const Checked result = checker.Check(listed.mSettings);
        const auto knownMistake = known.find(listed.mName);
        if (knownMistake != known.end()) {
            EXPECT_FALSE(result.mFailures.empty())
                << listed.mName << " passes the eight checks again: take its line out of "
                << "tests/settlements/known-mistakes.txt";
        } else {
            for (const std::string& failure : result.mFailures) {
                ADD_FAILURE() << listed.mName << " (" << SettlementList::Describe(listed.mSettings)
                              << "): " << failure;
            }
        }
        ++checked;
    }
    EXPECT_GT(checked, 0U);
}

INSTANTIATE_TEST_SUITE_P(Part, TheListOfTwoHundred,
                         testing::Range(std::size_t{0}, SettlementList::kParts));

// ---------- What the list makes, over all seeds ----------

// A value measured over the list that misses the ticket's limit, and the value it has, which the
// owner decides on. The test fails when the value changes, so that the change is seen, and when it
// reaches its limit, so that its line goes.
struct Miss {
    std::string_view mWhat;
    double mMeasured = 0.0;
};

// How near a missed value has to stay to the one recorded: the list is fixed, so only a change of
// the generation moves it.
constexpr double kMissWithin = 0.005;

// The values over the list that miss their limits, after main_buildings_per_100_m was tuned for
// the middle of each example (#160). The owner decides on them.
// - 13 of the 200 Phases stray beyond their limit, all with too few Main Buildings: villages round
//   a green of 36 to 44 and villages of 328 to 336. Growth can't lay out the street front they ask
//   for, because its largest size factor, kLargestSize, already falls short (Growth/Growth.hpp).
// - The villages have fewer Main Buildings on a hectare than the prototype, the larger ones a
//   smaller built share, and the Blocks of every District Kind differ in size from the prototype's.
constexpr std::array<Miss, 9> kMisses = {
    Miss{.mWhat = "Phases under 500 over their limit, share", .mMeasured = 0.065},
    Miss{.mWhat = "Phases under 500, the furthest stray", .mMeasured = 0.4665},
    Miss{.mWhat = "village up to 45, Main Buildings per hectare", .mMeasured = 2.8023},
    Miss{.mWhat = "village up to 45, middle Block size, m2", .mMeasured = 7646.8423},
    Miss{.mWhat = "village above 45, Main Buildings per hectare", .mMeasured = 7.1558},
    Miss{.mWhat = "village above 45, built share", .mMeasured = 0.0959},
    Miss{.mWhat = "village above 45, middle Block size, m2", .mMeasured = 6782.0645},
    Miss{.mWhat = "grown town, middle Block size, m2", .mMeasured = 4425.9464},
    Miss{.mWhat = "planned town, middle Block size, m2", .mMeasured = 2557.6210},
};

// The Settlements of the list, made once for all tests of this process, with their Measures.
struct Made {
    const Listed* mListed = nullptr;
    Layout mLayout = {};
    LayoutMeasures mMeasures = {};
};

const std::vector<Made>& AllMade() {
    static const std::vector<Made> all = [] {
        std::vector<Made> made;
        CityGrammar::ThreadPool pool(SettlementList::kManyThreads);
        for (const Listed& listed : SettlementList::TheList()) {
            CityGrammar::Result<CityGrammar::Settlement> settlement = CityGrammar::MakeSettlement(
                listed.mSettings, SettlementList::BuiltInTexts(), &pool, nullptr);
            if (!settlement.has_value()) {
                ADD_FAILURE() << listed.mName << ": " << settlement.error().mMessage;
                continue;
            }
            const Layout& layout = CityGrammar::Detail::LayoutOf(*settlement);
            std::optional<LayoutMeasures> measures = CityGrammar::Detail::MeasureLayout(layout);
            if (!measures.has_value()) {
                ADD_FAILURE() << listed.mName << " can't be measured";
                continue;
            }
            made.push_back({.mListed = &listed, .mLayout = layout, .mMeasures = *measures});
        }
        return made;
    }();
    return all;
}

// The middle of `values`: index (n - 1) / 2 of them sorted, as Spread takes it; 0 for none.
double Middle(std::vector<double> values) {
    if (values.empty()) {
        return 0.0;
    }
    std::ranges::sort(values);
    return values[(values.size() - 1) / 2];
}

// Checks one value over the list against its limit, from `lowest` to `highest`: it passes within
// them unless kMisses names it, and outside them only when kMisses names it with this value.
void ExpectWithin(std::string_view what, double value, double lowest, double highest,
                  std::ostream& table) {
    const auto miss = std::ranges::find(kMisses, what, &Miss::mWhat);
    const bool within = value >= lowest && value <= highest;
    table << std::format("{:<62} {:>10.3f}   {:>10.3f} to {:<10.3f} {}\n", what, value, lowest,
                         highest, within ? "" : "missed");
    if (within) {
        EXPECT_EQ(miss, kMisses.end()) << what << " now reaches its limit: take it out of kMisses";
        return;
    }
    if (miss == kMisses.end()) {
        ADD_FAILURE() << std::format("{} is {:.4f}, outside {:.4f} to {:.4f}", what, value, lowest,
                                     highest);
        return;
    }
    EXPECT_NEAR(value, miss->mMeasured, kMissWithin * std::abs(miss->mMeasured))
        << what << " has changed: update it in kMisses";
}

// The share by which the Main Buildings of `phase` stray from those asked for: negative when it
// made fewer.
double StrayOf(const CityGrammar::Detail::Phase& phase) {
    return SettlementList::Stray(phase.mMainBuildingsAsked, phase.mMainBuildingsMade);
}

// The limits of AllowedStray change at 100 and 500 Main Buildings asked for, and a stray of exactly
// the limit is still within it.
TEST(SettlementList, TheLimitOfTheStrayHoldsUpToItsEdges) {
    EXPECT_EQ(SettlementList::AllowedStray(99), 0.30);
    EXPECT_EQ(SettlementList::AllowedStray(100), 0.25);
    EXPECT_EQ(SettlementList::AllowedStray(499), 0.25);
    EXPECT_EQ(SettlementList::AllowedStray(500), 0.10);
    EXPECT_FALSE(SettlementList::StraysBeyondLimit(50, 65));
    EXPECT_TRUE(SettlementList::StraysBeyondLimit(50, 66));
    EXPECT_FALSE(SettlementList::StraysBeyondLimit(50, 35));
    EXPECT_TRUE(SettlementList::StraysBeyondLimit(50, 34));
    EXPECT_FALSE(SettlementList::StraysBeyondLimit(100, 125));
    EXPECT_TRUE(SettlementList::StraysBeyondLimit(100, 126));
    EXPECT_FALSE(SettlementList::StraysBeyondLimit(100, 75));
    EXPECT_TRUE(SettlementList::StraysBeyondLimit(100, 74));
    EXPECT_FALSE(SettlementList::StraysBeyondLimit(500, 550));
    EXPECT_TRUE(SettlementList::StraysBeyondLimit(500, 551));
    EXPECT_FALSE(SettlementList::StraysBeyondLimit(500, 450));
    EXPECT_TRUE(SettlementList::StraysBeyondLimit(500, 449));
    EXPECT_DOUBLE_EQ(SettlementList::Stray(130, 117), -0.1);
}

// The test that needs all 200 at once doesn't run under the sanitizers, where only 20 run.
#define CITY_GRAMMAR_SKIP_UNDER_SANITIZERS()                                                       \
    if (SettlementList::kSanitizers) {                                                             \
        GTEST_SKIP() << "Under the sanitizers only 20 Settlements of the list run";                \
    }

// The number of Main Buildings made, against those asked for: each Phase within AllowedStray, of
// the Phases under 500 at most 1 in 100 over it and none by more than 40 %, a whole Settlement of
// 500 or more within 10 %, and the middle of all seeds of each example within 5 %.
TEST(SettlementStatistics, MakeAboutAsManyMainBuildingsAsAsked) {
    CITY_GRAMMAR_SKIP_UNDER_SANITIZERS();
    std::ostringstream table;
    std::size_t under500 = 0;
    std::size_t overLimitUnder500 = 0;
    double furthestUnder500 = 0.0;
    std::size_t phasesFrom500 = 0;
    std::size_t overLimitFrom500 = 0;
    std::map<std::string, std::vector<double>> ofExample;
    std::ostringstream overLimit;
    for (const Made& made : AllMade()) {
        std::int64_t asked = 0;
        std::int64_t madeThere = 0;
        for (const CityGrammar::Detail::Phase& phase : made.mLayout.mPhases) {
            const double stray = StrayOf(phase);
            const bool over = SettlementList::StraysBeyondLimit(phase.mMainBuildingsAsked,
                                                                phase.mMainBuildingsMade);
            if (phase.mMainBuildingsAsked < 500) {
                ++under500;
                overLimitUnder500 += over ? 1U : 0U;
                if (over) {
                    overLimit << std::format(
                        "  {} ({}): {} of {}, {:+.1f} %\n", made.mListed->mName,
                        SettlementList::Describe(made.mListed->mSettings), phase.mMainBuildingsMade,
                        phase.mMainBuildingsAsked, 100.0 * stray);
                }
                furthestUnder500 = std::max(furthestUnder500, std::abs(stray));
            } else {
                ++phasesFrom500;
                overLimitFrom500 += over ? 1U : 0U;
            }
            asked += phase.mMainBuildingsAsked;
            madeThere += phase.mMainBuildingsMade;
        }
        if (asked >= 500) {
            overLimitFrom500 += SettlementList::StraysBeyondLimit(asked, madeThere) ? 1U : 0U;
        }
        if (made.mListed->mGroup != SettlementList::kRandomGroup) {
            ofExample[made.mListed->mGroup].push_back(StrayOf(made.mLayout.mPhases.front()));
        }
    }
    ASSERT_EQ(AllMade().size(), SettlementList::kListSize);
    ASSERT_EQ(under500, SettlementList::kListSize);
    EXPECT_EQ(overLimitFrom500, 0U);
    table << std::format("{} Phases under 500, {} of 500 or more\n", under500, phasesFrom500);
    ExpectWithin("Phases under 500 over their limit, share",
                 static_cast<double>(overLimitUnder500) / static_cast<double>(under500), 0.0, 0.01,
                 table);
    ExpectWithin("Phases under 500, the furthest stray", furthestUnder500, 0.0, 0.40, table);
    table << "The Phases over their limit:\n" << overLimit.str();
    ASSERT_EQ(ofExample.size(), SettlementList::kExamples.size());
    for (const SettlementList::Example& example : SettlementList::kExamples) {
        const std::vector<double>& strays = ofExample[std::string(example.mGroup)];
        EXPECT_EQ(strays.size(), SettlementList::kSeedsOfEachExample);
        ExpectWithin(std::format("{} of {}, the middle stray of all seeds", example.mGroup,
                                 example.mMainBuildings),
                     Middle(strays), -0.05, 0.05, table);
    }
    std::cout << table.str();
}

// A measured value of a District Kind: the ticket's range before the 15 % either way.
struct Target {
    double mLowest = 0.0;
    double mHighest = 0.0;
};

// What the middle of all seeds of a District Kind measures, from MeasureLayout, each value give
// or take 15 %. The middle size of a Block is the prototype's (prototype/river-railway-edge, the
// middle of the middle Block sizes of 20 seeds, as the pull request of #160 says how it was run).
struct KindTargets {
    std::string_view mName;
    Target mMainBuildingsPerHectare;
    Target mBuiltShare;
    Target mBlockSquareM;
};

constexpr std::array<KindTargets, 4> kKindTargets = {
    KindTargets{.mName = "village up to 45",
                .mMainBuildingsPerHectare = {.mLowest = 4.0, .mHighest = 4.0},
                .mBuiltShare = {.mLowest = 0.09, .mHighest = 0.13},
                .mBlockSquareM = {.mLowest = 12'691.0, .mHighest = 12'691.0}},
    KindTargets{.mName = "village above 45",
                .mMainBuildingsPerHectare = {.mLowest = 11.0, .mHighest = 15.0},
                .mBuiltShare = {.mLowest = 0.13, .mHighest = 0.13},
                .mBlockSquareM = {.mLowest = 9'205.0, .mHighest = 9'205.0}},
    KindTargets{.mName = "grown town",
                .mMainBuildingsPerHectare = {.mLowest = 35.0, .mHighest = 39.0},
                .mBuiltShare = {.mLowest = 0.39, .mHighest = 0.45},
                .mBlockSquareM = {.mLowest = 2'747.0, .mHighest = 2'747.0}},
    KindTargets{.mName = "planned town",
                .mMainBuildingsPerHectare = {.mLowest = 35.0, .mHighest = 46.0},
                .mBuiltShare = {.mLowest = 0.33, .mHighest = 0.45},
                .mBlockSquareM = {.mLowest = 2'175.0, .mHighest = 2'175.0}},
};

// How far a measured value may lie beyond its range, as a share of it.
constexpr double kMeasureLeeway = 0.15;

// The name in kKindTargets of the District Kind that `made` measures: a village round a green
// counts as a village.
std::string_view KindOf(const Made& made) {
    const CityGrammar::PhaseSettings& phase = made.mListed->mSettings.mPhases.front();
    const std::string& kind = made.mLayout.mDistricts.front().mDistrictKind;
    if (kind == "grown_town") {
        return kKindTargets[2].mName;
    }
    if (kind == "planned_town") {
        return kKindTargets[3].mName;
    }
    return phase.mMainBuildings <= 45 ? kKindTargets[0].mName : kKindTargets[1].mName;
}

TEST(SettlementStatistics, EachDistrictKindMeasuresWhatItShould) {
    CITY_GRAMMAR_SKIP_UNDER_SANITIZERS();
    std::ostringstream table;
    std::map<std::string_view, std::array<std::vector<double>, 3>> ofKind;
    for (const Made& made : AllMade()) {
        ASSERT_EQ(made.mMeasures.mDistricts.size(), 1U) << made.mListed->mName;
        const Measures& district = made.mMeasures.mDistricts.front();
        std::array<std::vector<double>, 3>& values = ofKind[KindOf(made)];
        values[0].push_back(static_cast<double>(district.mMainBuildings) /
                            (district.mAreaSquareM / 10'000.0));
        values[1].push_back(district.mFootprints.mShare.value_or(0.0));
        values[2].push_back(district.mBlockSquareM.has_value() ? district.mBlockSquareM->mMiddle
                                                               : 0.0);
    }
    for (const KindTargets& kind : kKindTargets) {
        const std::array<std::vector<double>, 3>& values = ofKind[kind.mName];
        EXPECT_GE(values[0].size(), 25U) << kind.mName;
        table << std::format("{}: {} Settlements\n", kind.mName, values[0].size());
        const std::array<std::pair<std::string_view, Target>, 3> targets = {
            std::pair{std::string_view("Main Buildings per hectare"),
                      kind.mMainBuildingsPerHectare},
            std::pair{std::string_view("built share"), kind.mBuiltShare},
            std::pair{std::string_view("middle Block size, m2"), kind.mBlockSquareM}};
        for (std::size_t i = 0; i < targets.size(); ++i) {
            ExpectWithin(std::format("{}, {}", kind.mName, targets[i].first), Middle(values[i]),
                         targets[i].second.mLowest * (1.0 - kMeasureLeeway),
                         targets[i].second.mHighest * (1.0 + kMeasureLeeway), table);
        }
    }
    std::cout << table.str();
}

// ---------- The Sliders `junctions` and `town_lot` at their ends ----------

// One end of a Slider, and the Settlements whose District Kind uses it.
struct SliderEnd {
    std::string_view mSlider;
    double mValue = 0.0;
    std::string_view mDistrictKind;
    std::int64_t mMainBuildings = 0;
};

constexpr std::array<SliderEnd, 4> kSliderEnds = {
    SliderEnd{
        .mSlider = "junctions", .mValue = 40.0, .mDistrictKind = "village", .mMainBuildings = 150},
    SliderEnd{
        .mSlider = "junctions", .mValue = 90.0, .mDistrictKind = "village", .mMainBuildings = 150},
    SliderEnd{
        .mSlider = "town_lot", .mValue = 6.0, .mDistrictKind = "grown_town", .mMainBuildings = 130},
    SliderEnd{.mSlider = "town_lot",
              .mValue = 14.0,
              .mDistrictKind = "grown_town",
              .mMainBuildings = 130},
};

// How many seeds each end is checked with.
constexpr std::uint64_t kSeedsOfEachEnd = 20;

class SliderAtItsEnd : public testing::TestWithParam<std::size_t> {};

// With the Slider at this end, the eight checks pass for 20 seeds, and the Slider changes the
// Settlements.
TEST_P(SliderAtItsEnd, PassesTheEightChecks) {
    const SliderEnd& end = kSliderEnds[GetParam()];
    SCOPED_TRACE(std::format("{} at {}", end.mSlider, end.mValue));
    const std::optional<std::size_t> preIndustrial = SettlementList::PreIndustrialText();
    ASSERT_TRUE(preIndustrial.has_value());
    const std::string_view text = SettlementList::BuiltInTexts()[*preIndustrial];
    const CityGrammar::Result<std::string> moved =
        CityGrammar::Detail::MoveSlider(text, end.mSlider, end.mValue);
    ASSERT_TRUE(moved.has_value()) << moved.error().mMessage;
    ASSERT_NE(*moved, text);
    const CityGrammar::Result<CityGrammar::Detail::RuleFile> file =
        CityGrammar::Detail::ReadRuleFile(*moved);
    ASSERT_TRUE(file.has_value()) << file.error().mMessage;
    const auto slider = std::ranges::find(file->mSliders, end.mSlider,
                                          &CityGrammar::Detail::SliderDefinition::mName);
    ASSERT_NE(slider, file->mSliders.end());
    EXPECT_EQ(slider->mValue, end.mValue);
    EXPECT_TRUE(slider->mValue == slider->mMin || slider->mValue == slider->mMax);

    Checker checker(SettlementList::WithPreIndustrial(*moved));
    ASSERT_TRUE(checker.Ready()) << checker.Error();
    CityGrammar::ThreadPool pool(SettlementList::kManyThreads);
    std::size_t checked = 0;
    std::size_t changed = 0;
    const std::uint64_t seeds = SettlementList::kSanitizers ? 2 : kSeedsOfEachEnd;
    for (std::uint64_t seed = 1; seed <= seeds; ++seed) {
        const SettlementSettings settings =
            SettlementList::PreIndustrial(seed, end.mDistrictKind, end.mMainBuildings);
        const Checked result = checker.Check(settings);
        for (const std::string& failure : result.mFailures) {
            ADD_FAILURE() << SettlementList::Describe(settings) << ": " << failure;
        }
        if (!result.mLayout.has_value()) {
            continue;
        }
        const CityGrammar::Result<CityGrammar::Settlement> before =
            CityGrammar::MakeSettlement(settings, SettlementList::BuiltInTexts(), &pool, nullptr);
        ASSERT_TRUE(before.has_value()) << before.error().mMessage;
        changed += CityGrammar::Detail::HashLayout(CityGrammar::Detail::LayoutOf(*before)) !=
                           CityGrammar::Detail::HashLayout(*result.mLayout)
                       ? 1U
                       : 0U;
        ++checked;
    }
    EXPECT_EQ(checked, seeds);
    EXPECT_GT(changed, 0U);
}

INSTANTIATE_TEST_SUITE_P(End, SliderAtItsEnd, testing::Range(std::size_t{0}, kSliderEnds.size()));

} // namespace
