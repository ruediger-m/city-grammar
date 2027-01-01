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
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The list of 200 Settlements (SettlementList.hpp): the eight checks for each of them, part by
// part, the number of Main Buildings made against those asked for in each Phase, the measured
// values of each District Kind, the schools and squares of example 4, and the eight checks with
// the Sliders of the Pre-industrial Era and of the Gründerzeit at their ends.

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

// The Main Buildings that all Phases of `settings` ask for.
std::int64_t MainBuildingsAsked(const SettlementSettings& settings) {
    std::int64_t sum = 0;
    for (const CityGrammar::PhaseSettings& phase : settings.mPhases) {
        sum += phase.mMainBuildings;
    }
    return sum;
}

TEST(SettlementList, HoldsTwentyOfEachExampleTwentyOfTheGruenderzeitAloneAndSixtyAtRandom) {
    const std::vector<Listed>& list = SettlementList::TheList();
    ASSERT_EQ(list.size(), 200U);
    std::map<std::string, std::size_t> ofGroup;
    std::set<std::string> names;
    for (const Listed& listed : list) {
        ++ofGroup[listed.mGroup];
        EXPECT_TRUE(names.insert(listed.mName).second) << listed.mName;
        ASSERT_FALSE(listed.mSettings.mPhases.empty()) << listed.mName;
        EXPECT_LE(MainBuildingsAsked(listed.mSettings), SettlementList::kMostInAll);
    }
    EXPECT_EQ(ofGroup, (std::map<std::string, std::size_t>{{"example-1", 20},
                                                           {"village", 20},
                                                           {"grown_town", 20},
                                                           {"planned_town", 20},
                                                           {"example-3", 20},
                                                           {"example-4", 20},
                                                           {"gruenderzeit", 20},
                                                           {"random", 60}}));
    // The examples with other seeds than 1, theirs.
    for (std::size_t i = 0; i < 120; ++i) {
        EXPECT_NE(list[i].mSettings.mSeed, 1U) << list[i].mName;
    }
    // The examples of one Phase, a Pre-industrial one of their District Kind.
    for (std::size_t i = 0; i < 80; ++i) {
        ASSERT_EQ(list[i].mSettings.mPhases.size(), 1U);
        EXPECT_EQ(list[i].mSettings.mPhases.front().mEra, "Pre-industrial");
        EXPECT_TRUE(list[i].mSettings.mPhases.front().mDistrictKind.has_value());
    }
}

// Examples 3 and 4 with another seed ask for what the examples ask for: an old town centre of 130
// at Rank small town, then 900 of the Gründerzeit, or five Phases of 140.
TEST(SettlementList, ExamplesThreeAndFourKeepTheirPhasesWithEachSeed) {
    for (const Listed& listed : SettlementList::TheList()) {
        if (listed.mGroup != "example-3" && listed.mGroup != "example-4") {
            continue;
        }
        SCOPED_TRACE(listed.mName);
        const std::vector<CityGrammar::PhaseSettings>& phases = listed.mSettings.mPhases;
        ASSERT_EQ(phases.size(), listed.mGroup == "example-3" ? 2U : 6U);
        EXPECT_EQ(phases.front().mEra, "Pre-industrial");
        EXPECT_EQ(phases.front().mMainBuildings, 130);
        EXPECT_EQ(phases.front().mRank, std::optional(CityGrammar::Rank::SmallTown));
        EXPECT_EQ(phases.front().mDistrictKind,
                  std::optional<std::string>(listed.mGroup == "example-3" ? "grown_town"
                                                                          : "planned_town"));
        for (std::size_t p = 1; p < phases.size(); ++p) {
            EXPECT_EQ(phases[p].mEra, SettlementList::kGruenderzeit);
            EXPECT_EQ(phases[p].mMainBuildings, listed.mGroup == "example-3" ? 900 : 140);
            EXPECT_EQ(phases[p].mDistrictKind, std::nullopt);
        }
        EXPECT_FALSE(listed.mSettings.mBorough);
    }
}

// The Settlements of the Gründerzeit alone grow from 20 to 3,000 Main Buildings, in one Phase of
// the Gründerzeit, and every fourth is a Borough.
TEST(SettlementList, TheGruenderzeitAloneGrowsFromTwentyToThreeThousandEveryFourthABorough) {
    std::vector<std::int64_t> sizes;
    std::vector<bool> boroughs;
    for (const Listed& listed : SettlementList::TheList()) {
        if (listed.mGroup != SettlementList::kGruenderzeitGroup) {
            continue;
        }
        ASSERT_EQ(listed.mSettings.mPhases.size(), 1U) << listed.mName;
        EXPECT_EQ(listed.mSettings.mPhases.front().mEra, SettlementList::kGruenderzeit);
        EXPECT_EQ(listed.mSettings.mPhases.front().mDistrictKind, std::nullopt);
        sizes.push_back(listed.mSettings.mPhases.front().mMainBuildings);
        boroughs.push_back(listed.mSettings.mBorough);
    }
    ASSERT_EQ(sizes.size(), 20U);
    EXPECT_EQ(sizes.front(), 20);
    EXPECT_EQ(sizes.back(), 3'000);
    EXPECT_TRUE(std::ranges::is_sorted(sizes));
    EXPECT_TRUE(std::ranges::adjacent_find(sizes) == sizes.end());
    for (std::size_t i = 0; i < boroughs.size(); ++i) {
        EXPECT_EQ(boroughs[i], i % 4 == 3) << i;
    }
}

// The random settings start with a Pre-industrial Phase within the sizes of its District Kind, and
// every District Kind and Region comes up. Then come 0 to 3 Phases of the Gründerzeit of 20 to
// 1,500 each, and each of those numbers of Phases comes up.
TEST(SettlementList, TheRandomSettingsLieWithinTheirSizes) {
    std::set<std::string> kinds;
    std::set<CityGrammar::Region> regions;
    std::set<std::uint64_t> seeds;
    std::set<std::size_t> laterPhases;
    for (const Listed& listed : SettlementList::TheList()) {
        if (listed.mGroup != SettlementList::kRandomGroup) {
            continue;
        }
        const CityGrammar::PhaseSettings& phase = listed.mSettings.mPhases.front();
        EXPECT_EQ(phase.mEra, "Pre-industrial");
        ASSERT_TRUE(phase.mDistrictKind.has_value()) << listed.mName;
        const auto kind = std::ranges::find(SettlementList::kKindSizes, *phase.mDistrictKind,
                                            &SettlementList::KindSizes::mDistrictKind);
        ASSERT_NE(kind, SettlementList::kKindSizes.end()) << *phase.mDistrictKind;
        EXPECT_GE(phase.mMainBuildings, kind->mFewest) << listed.mName;
        EXPECT_LE(phase.mMainBuildings, kind->mMost) << listed.mName;
        for (std::size_t p = 1; p < listed.mSettings.mPhases.size(); ++p) {
            const CityGrammar::PhaseSettings& later = listed.mSettings.mPhases[p];
            EXPECT_EQ(later.mEra, SettlementList::kGruenderzeit);
            EXPECT_GE(later.mMainBuildings, 20) << listed.mName;
            EXPECT_LE(later.mMainBuildings, 1'500) << listed.mName;
        }
        laterPhases.insert(listed.mSettings.mPhases.size() - 1);
        kinds.insert(*phase.mDistrictKind);
        regions.insert(listed.mSettings.mRegion);
        seeds.insert(listed.mSettings.mSeed);
    }
    EXPECT_EQ(kinds.size(), SettlementList::kKindSizes.size());
    EXPECT_EQ(regions.size(), 2U);
    EXPECT_EQ(seeds.size(), SettlementList::kRandomSettlements);
    EXPECT_EQ(laterPhases, (std::set<std::size_t>{0, 1, 2, 3}));
}

// The random settings of the nightly program keep within the limits of the list as well.
TEST(SettlementList, TheRandomSettingsOfTheNightlyProgramLieWithinTheirSizes) {
    std::size_t boroughs = 0;
    for (std::uint64_t index = 0; index < 200; ++index) {
        const SettlementSettings alone =
            SettlementList::RandomGruenderzeitAlone(SettlementList::kSeedOfRandomSettings, index);
        ASSERT_EQ(alone.mPhases.size(), 1U);
        EXPECT_EQ(alone.mPhases.front().mEra, SettlementList::kGruenderzeit);
        EXPECT_GE(alone.mPhases.front().mMainBuildings, 20);
        EXPECT_LE(alone.mPhases.front().mMainBuildings, 3'000);
        boroughs += alone.mBorough ? 1U : 0U;
        const SettlementSettings random =
            SettlementList::RandomSettings(SettlementList::kSeedOfRandomSettings, index);
        EXPECT_LE(random.mPhases.size(), 4U);
        EXPECT_LE(MainBuildingsAsked(random), SettlementList::kMostInAll);
    }
    // About one in four, 50 of 200.
    EXPECT_GT(boroughs, 30U);
    EXPECT_LT(boroughs, 70U);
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

// A run of the program beside the tests fails when a Settlement fails one of the eight checks, not
// when its Main Buildings only stray too far.
TEST(SettlementList, TheTallyFailsForTheEightChecksButNotForAStray) {
    SettlementList::Tally tally;
    tally.Count(Checked{}, false);
    tally.Count(Checked{}, true);
    EXPECT_TRUE(tally.Passed());
    tally.Count(Checked{.mFailures = {"check 1: a mistake"}}, false);
    EXPECT_FALSE(tally.Passed());
    EXPECT_EQ(tally.mMade, 3U);
    EXPECT_EQ(tally.mFailed, 1U);
    EXPECT_EQ(tally.mStrayed, 1U);
}

// The nightly program prints each Phase that strays beyond its limit, not only the first, and
// none that keeps within it.
TEST(SettlementList, StraysTooFarNamesEachPhaseBeyondItsLimit) {
    Layout layout;
    layout.mPhases.push_back({.mMainBuildingsAsked = 130, .mMainBuildingsMade = 117});
    layout.mPhases.push_back({.mMainBuildingsAsked = 140, .mMainBuildingsMade = 80});
    layout.mPhases.push_back({.mMainBuildingsAsked = 900, .mMainBuildingsMade = 990});
    layout.mPhases.push_back({.mMainBuildingsAsked = 900, .mMainBuildingsMade = 991});
    EXPECT_EQ(SettlementList::StraysTooFar(layout),
              (std::vector<std::string>{
                  "Phase 2: Main Buildings: 80 made of 140 asked, -43 %, more than the 25 % "
                  "allowed",
                  "Phase 4: Main Buildings: 991 made of 900 asked, +10 %, more than the 10 % "
                  "allowed"}));
    layout.mPhases.resize(1);
    EXPECT_EQ(SettlementList::StraysTooFar(layout), std::vector<std::string>{});
}

// ---------- The eight checks, part by part ----------

// What the test over the list reports of `listed`, whose eight checks found `failures`: each of
// them with its name and settings, unless `known` names it; then one line when it passes again, so
// that its line goes.
std::vector<std::string> FailuresToReport(const Listed& listed,
                                          const std::vector<std::string>& failures,
                                          const SettlementList::KnownMistakes& known) {
    if (known.contains(listed.mName)) {
        if (failures.empty()) {
            return {listed.mName + " passes the eight checks again: take its line out of "
                                   "tests/settlements/known-mistakes.txt"};
        }
        return {};
    }
    std::vector<std::string> reported;
    for (const std::string& failure : failures) {
        reported.push_back(std::format("{} ({}): {}", listed.mName,
                                       SettlementList::Describe(listed.mSettings), failure));
    }
    return reported;
}

// A known mistake reports nothing while it fails, and a line when it passes again; any other
// Settlement reports each of its failures with its name and settings.
TEST(SettlementList, AKnownMistakeHasToFailAndAnyOtherHasToPass) {
    const Listed& listed = SettlementList::TheList().front();
    const SettlementList::KnownMistakes known = {{listed.mName, "250"}};
    const std::vector<std::string> failures = {"check 1: a mistake"};
    EXPECT_EQ(FailuresToReport(listed, failures, known), std::vector<std::string>{});
    const std::vector<std::string> again = FailuresToReport(listed, {}, known);
    ASSERT_EQ(again.size(), 1U);
    EXPECT_TRUE(again.front().starts_with(listed.mName + " passes the eight checks again"))
        << again.front();
    EXPECT_EQ(FailuresToReport(listed, failures, {}),
              std::vector<std::string>{std::format("{} ({}): check 1: a mistake", listed.mName,
                                                   SettlementList::Describe(listed.mSettings))});
    EXPECT_EQ(FailuresToReport(listed, {}, {}), std::vector<std::string>{});
}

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
        for (const std::string& failure : FailuresToReport(listed, result.mFailures, known)) {
            ADD_FAILURE() << failure;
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

// The names of the limits on the number of Main Buildings over the list.
constexpr std::string_view kShareOverLimit = "Phases under 500 over their limit, share";
constexpr std::string_view kFurthestStray = "Phases under 500, the furthest stray";
constexpr std::string_view kShareOverLimitFrom500 = "Phases of 500 or more over their limit, share";
constexpr std::string_view kSettlementsOverLimit =
    "Settlements of 500 or more in all over their limit, share";

// The name of the limit on the middle stray of all seeds of the example `group`, of the Main
// Buildings that all its Phases ask for.
std::string MiddleStrayName(std::string_view group, std::int64_t mainBuildings) {
    return std::format("{} of {}, the middle stray of all seeds", group, mainBuildings);
}

// The groups of the examples, of one Phase and of several, with the Main Buildings they ask for in
// all.
std::vector<std::pair<std::string, std::int64_t>> ExampleGroups() {
    std::vector<std::pair<std::string, std::int64_t>> groups;
    for (const SettlementList::Example& example : SettlementList::kExamples) {
        groups.emplace_back(example.mGroup, example.mMainBuildings);
    }
    for (const SettlementList::ExampleOfPhases& example : SettlementList::kExamplesOfPhases) {
        groups.emplace_back(example.mGroup,
                            MainBuildingsAsked(SettlementList::OfPhases(example, 1)));
    }
    return groups;
}

// The values over the list that miss their limits, after main_buildings_per_100_m was tuned for
// the middle of each example (#160), and Growth laid out the street front the Main Buildings ask
// for (#266). The owner decides on them.
// - The villages have fewer Main Buildings on a hectare than the prototype, the larger ones a
//   smaller built share, and the Blocks of every District Kind differ in size from the prototype's.
// - The middle Block of a village up to 45 is mostly the green of a village round it, which the
//   owner keeps at about 190 m long at 20 Main Buildings: of its four Blocks, the green, the
//   churchyard and the two long ones beside the streets, the middle is the green. Without the green
//   it would be about 27,300 m², above the limit, so leaving the green out wouldn't reach it.
// - The middle Block of a planned town grew by 1.6 % with rows up to kRowsLargestSize, which towns
//   of 175 or more need for their street front.
// - The list of #276 measures the Pre-industrial Districts of 20 seeds of each example, and of the
//   first Phases of examples 3 and 4 and of the random settings, where it measured 25 seeds of
//   Settlements of one Phase before, so their values moved a little.
// - The Gründerzeit (#276): its counts, main_buildings_per_100_m and main_buildings_per_hectare,
//   stay as they were. A count says how much street front or land Growth lays out for the Main
//   Buildings asked for, so it sets how many are made, not how densely: 5.9 per 100 m for
//   tenements, 13 for rows and 15 per hectare for villas made Phases 20 to 26 % short, with fewer
//   Main Buildings on a hectare than before. Small steps, such as 4.2, 9.9 and 10.5, brought
//   the strays of the Phases of 500 or more within 10 %, but moved the mistakes of Growth in later
//   Phases onto other seeds: with these three, a building of example 4 itself stands on the land of
//   a street, and two Blocks of a grown town of LaterPhaseSeeds overlap. So none of them could go
//   in without a change to Growth, which the ticket leaves out: #365 mends it, then tunes them.
// - So the Phases of 500 or more stray beyond 10 % in 3 of 97, 5 before the court found room in
//   more Settlements (#383), later Phases that make too few, one Settlement of 500 or more in all
//   strays with them, and example 3 makes 5.5 % too few in the middle.
// - The Districts of tenements and rows have fewer Main Buildings on a hectare than the ticket
//   asks for, and those of villas fewer on a Block. The counts can't reach them, as above: the
//   widths of the Lots and the sizes of the Blocks decide them, which the ticket doesn't tune. The
//   built share of the Blocks is within its limits for all three.
constexpr std::array<Miss, 13> kMisses = {
    Miss{.mWhat = "village up to 45, Main Buildings per hectare", .mMeasured = 3.2607},
    Miss{.mWhat = "village up to 45, middle Block size, m2", .mMeasured = 3168.3167},
    Miss{.mWhat = "village above 45, Main Buildings per hectare", .mMeasured = 7.0817},
    Miss{.mWhat = "village above 45, built share", .mMeasured = 0.0930},
    Miss{.mWhat = "village above 45, middle Block size, m2", .mMeasured = 6997.2347},
    Miss{.mWhat = "grown town, middle Block size, m2", .mMeasured = 4164.2425},
    Miss{.mWhat = "planned town, middle Block size, m2", .mMeasured = 2599.6731},
    Miss{.mWhat = "Phases of 500 or more over their limit, share", .mMeasured = 0.0309},
    Miss{.mWhat = "Settlements of 500 or more in all over their limit, share", .mMeasured = 0.0102},
    Miss{.mWhat = "example-3 of 1030, the middle stray of all seeds", .mMeasured = -0.0553},
    Miss{.mWhat = "tenements, Main Buildings per hectare", .mMeasured = 10.1361},
    Miss{.mWhat = "rows, Main Buildings per hectare", .mMeasured = 24.9243},
    Miss{.mWhat = "villas, Main Buildings per Block", .mMeasured = 11.0},
};

// The Settlements of the list, made once for all tests of this process, with their Measures.
struct Made {
    const Listed* mListed = nullptr;
    Layout mLayout = {};
    LayoutMeasures mMeasures = {};
};

const std::vector<Made>& AllMade() {
    static const std::vector<Made> all = [] {
        // One task makes one Settlement, on its thread alone: that takes far less time than making
        // one after the other on all threads, and check 7 holds that both give the same Layout.
        const std::vector<Listed>& list = SettlementList::TheList();
        const std::vector<std::string_view>& texts = SettlementList::BuiltInTexts();
        std::vector<std::optional<Made>> ofEach(list.size());
        std::vector<std::string> errors(list.size());
        CityGrammar::ThreadPool pool(SettlementList::kManyThreads);
        pool.Run(list.size(), [&](std::size_t i) {
            const CityGrammar::Result<CityGrammar::Settlement> settlement =
                CityGrammar::MakeSettlement(list[i].mSettings, texts, nullptr, nullptr);
            if (!settlement.has_value()) {
                errors[i] = settlement.error().mMessage;
                return;
            }
            const Layout& layout = CityGrammar::Detail::LayoutOf(*settlement);
            const std::optional<LayoutMeasures> measures =
                CityGrammar::Detail::MeasureLayout(layout);
            if (!measures.has_value()) {
                errors[i] = "it can't be measured";
                return;
            }
            ofEach[i] = Made{.mListed = &list[i], .mLayout = layout, .mMeasures = *measures};
        });
        std::vector<Made> made;
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (ofEach[i].has_value()) {
                made.push_back(std::move(*ofEach[i]));
            } else {
                ADD_FAILURE() << list[i].mName << ": " << errors[i];
            }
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

// What is wrong with one value over the list against its limit, from `lowest` to `highest`, or
// none: it passes within them unless `misses` names it, and outside them only when `misses` names
// it with this value, within kMissWithin.
std::optional<std::string> LimitFailure(std::string_view what, double value, double lowest,
                                        double highest, std::span<const Miss> misses) {
    const auto miss = std::ranges::find(misses, what, &Miss::mWhat);
    if (value >= lowest && value <= highest) {
        if (miss != misses.end()) {
            return std::format("{} now reaches its limit: take it out of kMisses", what);
        }
        return std::nullopt;
    }
    if (miss == misses.end()) {
        return std::format("{} is {:.4f}, outside {:.4f} to {:.4f}", what, value, lowest, highest);
    }
    if (std::abs(value - miss->mMeasured) > kMissWithin * std::abs(miss->mMeasured)) {
        return std::format("{} has changed from {:.4f} to {:.4f}: update it in kMisses", what,
                           miss->mMeasured, value);
    }
    return std::nullopt;
}

// Checks one value over the list against its limit with LimitFailure and kMisses, and adds a line
// for it to `table`.
void ExpectWithin(std::string_view what, double value, double lowest, double highest,
                  std::ostream& table) {
    const bool within = value >= lowest && value <= highest;
    table << std::format("{:<62} {:>10.3f}   {:>10.3f} to {:<10.3f} {}\n", what, value, lowest,
                         highest, within ? "" : "missed");
    if (const std::optional<std::string> failure =
            LimitFailure(what, value, lowest, highest, kMisses)) {
        ADD_FAILURE() << *failure;
    }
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
    do {                                                                                           \
        if (SettlementList::kSanitizers) {                                                         \
            GTEST_SKIP() << "Under the sanitizers only 20 Settlements of the list run";            \
        }                                                                                          \
    } while (false)

// The number of Main Buildings made, against those asked for, Phase by Phase: of the Phases under
// 500 at most 1 in 100 over their limit of AllowedStray and none by more than 40 %, every Phase of
// 500 or more and every Settlement of 500 or more in all within 10 %, and the middle of all seeds
// of each example, over all its Phases, within 5 %.
TEST(SettlementStatistics, MakeAboutAsManyMainBuildingsAsAsked) {
    CITY_GRAMMAR_SKIP_UNDER_SANITIZERS();
    std::ostringstream table;
    std::size_t under500 = 0;
    std::size_t overLimitUnder500 = 0;
    double furthestUnder500 = 0.0;
    std::size_t from500 = 0;
    std::size_t overLimitFrom500 = 0;
    std::size_t settlementsFrom500 = 0;
    std::size_t settlementsOverLimit = 0;
    std::map<std::string, std::vector<double>> ofExample;
    std::ostringstream overLimit;
    for (const Made& made : AllMade()) {
        std::int64_t asked = 0;
        std::int64_t madeThere = 0;
        for (std::size_t p = 0; p < made.mLayout.mPhases.size(); ++p) {
            const CityGrammar::Detail::Phase& phase = made.mLayout.mPhases[p];
            const double stray = StrayOf(phase);
            const bool over = SettlementList::StraysBeyondLimit(phase.mMainBuildingsAsked,
                                                                phase.mMainBuildingsMade);
            if (over) {
                overLimit << std::format(
                    "  {} ({}): Phase {}, {} of {}, {:+.1f} %\n", made.mListed->mName,
                    SettlementList::Describe(made.mListed->mSettings), p + 1,
                    phase.mMainBuildingsMade, phase.mMainBuildingsAsked, 100.0 * stray);
            }
            if (phase.mMainBuildingsAsked < 500) {
                ++under500;
                overLimitUnder500 += over ? 1U : 0U;
                furthestUnder500 = std::max(furthestUnder500, std::abs(stray));
            } else {
                ++from500;
                overLimitFrom500 += over ? 1U : 0U;
            }
            asked += phase.mMainBuildingsAsked;
            madeThere += phase.mMainBuildingsMade;
        }
        if (asked >= 500) {
            ++settlementsFrom500;
            if (SettlementList::StraysBeyondLimit(asked, madeThere)) {
                ++settlementsOverLimit;
                overLimit << std::format(
                    "  {} ({}): all Phases, {} of {}, {:+.1f} %\n", made.mListed->mName,
                    SettlementList::Describe(made.mListed->mSettings), madeThere, asked,
                    100.0 * SettlementList::Stray(asked, madeThere));
            }
        }
        const std::string& group = made.mListed->mGroup;
        if (group != SettlementList::kRandomGroup && group != SettlementList::kGruenderzeitGroup) {
            ofExample[group].push_back(SettlementList::Stray(asked, madeThere));
        }
    }
    ASSERT_EQ(AllMade().size(), SettlementList::kListSize);
    // Enough Phases of each size for a share to mean something.
    EXPECT_GE(under500, 300U);
    EXPECT_GE(from500, 50U);
    EXPECT_GE(settlementsFrom500, 80U);
    table << std::format("{} Phases under 500, {} of 500 or more, {} Settlements of 500 or more\n",
                         under500, from500, settlementsFrom500);
    ExpectWithin(kShareOverLimit,
                 static_cast<double>(overLimitUnder500) / static_cast<double>(under500), 0.0, 0.01,
                 table);
    ExpectWithin(kFurthestStray, furthestUnder500, 0.0, 0.40, table);
    ExpectWithin(kShareOverLimitFrom500,
                 static_cast<double>(overLimitFrom500) / static_cast<double>(from500), 0.0, 0.0,
                 table);
    ExpectWithin(kSettlementsOverLimit,
                 static_cast<double>(settlementsOverLimit) /
                     static_cast<double>(settlementsFrom500),
                 0.0, 0.0, table);
    table << "The Phases and Settlements over their limit:\n" << overLimit.str();
    const std::vector<std::pair<std::string, std::int64_t>> groups = ExampleGroups();
    ASSERT_EQ(ofExample.size(), groups.size());
    for (const auto& [group, mainBuildings] : groups) {
        const std::vector<double>& strays = ofExample[group];
        EXPECT_EQ(strays.size(), SettlementList::kSeedsOfEachExample);
        ExpectWithin(MiddleStrayName(group, mainBuildings), Middle(strays), -0.05, 0.05, table);
    }
    std::cout << table.str();
}

// A measured value of a District Kind: the ticket's range before the 15 % either way.
struct Target {
    double mLowest = 0.0;
    double mHighest = 0.0;
};

// What MeasureLayout gives of a District, which the middle of all seeds of a District Kind is
// checked for, in the order of KindTargets::mTargets.
constexpr std::array<std::string_view, 3> kMeasureNames = {"Main Buildings per hectare",
                                                           "built share", "middle Block size, m2"};

// What the middle of all seeds of a District Kind measures, from MeasureLayout, each value give
// or take 15 %. The middle size of a Block is the prototype's (prototype/river-railway-edge, the
// middle of the middle Block sizes of 20 seeds, as the pull request of #160 says how it was run).
struct KindTargets {
    std::string_view mName;
    // Main Buildings per hectare, built share and middle Block size in m², as kMeasureNames.
    std::array<Target, kMeasureNames.size()> mTargets;
};

constexpr KindTargets kVillageUpTo45 = {
    .mName = "village up to 45",
    .mTargets = {Target{.mLowest = 4.0, .mHighest = 4.0}, Target{.mLowest = 0.09, .mHighest = 0.13},
                 Target{.mLowest = 12'691.0, .mHighest = 12'691.0}}};
constexpr KindTargets kVillageAbove45 = {
    .mName = "village above 45",
    .mTargets = {Target{.mLowest = 11.0, .mHighest = 15.0},
                 Target{.mLowest = 0.13, .mHighest = 0.13},
                 Target{.mLowest = 9'205.0, .mHighest = 9'205.0}}};
constexpr KindTargets kGrownTown = {.mName = "grown town",
                                    .mTargets = {Target{.mLowest = 35.0, .mHighest = 39.0},
                                                 Target{.mLowest = 0.39, .mHighest = 0.45},
                                                 Target{.mLowest = 2'747.0, .mHighest = 2'747.0}}};
constexpr KindTargets kPlannedTown = {
    .mName = "planned town",
    .mTargets = {Target{.mLowest = 35.0, .mHighest = 46.0},
                 Target{.mLowest = 0.33, .mHighest = 0.45},
                 Target{.mLowest = 2'175.0, .mHighest = 2'175.0}}};

constexpr std::array<KindTargets, 4> kKindTargets = {kVillageUpTo45, kVillageAbove45, kGrownTown,
                                                     kPlannedTown};

// How far a measured value may lie beyond its range, as a share of it.
constexpr double kMeasureLeeway = 0.15;

// The range that a measured value of `target` may lie in: kMeasureLeeway beyond it either way.
Target AllowedRange(const Target& target) {
    return {.mLowest = target.mLowest * (1.0 - kMeasureLeeway),
            .mHighest = target.mHighest * (1.0 + kMeasureLeeway)};
}

// The name of the limit on measure `measure` of kMeasureNames of `kind`.
std::string MeasureName(const KindTargets& kind, std::size_t measure) {
    return std::format("{}, {}", kind.mName, kMeasureNames.at(measure));
}

// The name in kKindTargets of the Pre-industrial District Kind of `district` in `made`, or none
// for a District of another Era: a village round a green counts as a village, one of up to 45
// Main Buildings asked for as one up to 45.
std::optional<std::string_view> KindOf(const Made& made,
                                       const CityGrammar::Detail::District& district) {
    if (district.mEra != "Pre-industrial") {
        return std::nullopt;
    }
    if (district.mDistrictKind == "grown_town") {
        return kGrownTown.mName;
    }
    if (district.mDistrictKind == "planned_town") {
        return kPlannedTown.mName;
    }
    const CityGrammar::PhaseSettings& phase = made.mListed->mSettings.mPhases.front();
    return phase.mMainBuildings <= 45 ? kVillageUpTo45.mName : kVillageAbove45.mName;
}

// The measures of each District of the Pre-industrial Era, over all Districts of its kind.
TEST(SettlementStatistics, EachDistrictKindMeasuresWhatItShould) {
    CITY_GRAMMAR_SKIP_UNDER_SANITIZERS();
    std::ostringstream table;
    std::map<std::string_view, std::array<std::vector<double>, kMeasureNames.size()>> ofKind;
    for (const Made& made : AllMade()) {
        ASSERT_EQ(made.mMeasures.mDistricts.size(), made.mLayout.mDistricts.size());
        for (std::size_t d = 0; d < made.mLayout.mDistricts.size(); ++d) {
            const std::optional<std::string_view> kind = KindOf(made, made.mLayout.mDistricts[d]);
            if (!kind.has_value()) {
                continue;
            }
            const Measures& district = made.mMeasures.mDistricts[d];
            // A value that is missing fails, rather than count as 0 and pull the middle down.
            ASSERT_TRUE(district.mFootprints.mShare.has_value()) << made.mListed->mName;
            ASSERT_TRUE(district.mBlockSquareM.has_value()) << made.mListed->mName;
            std::array<std::vector<double>, kMeasureNames.size()>& values = ofKind[*kind];
            values[0].push_back(static_cast<double>(district.mMainBuildings) /
                                (district.mAreaSquareM / 10'000.0));
            values[1].push_back(*district.mFootprints.mShare);
            values[2].push_back(district.mBlockSquareM->mMiddle);
        }
    }
    for (const KindTargets& kind : kKindTargets) {
        const std::array<std::vector<double>, kMeasureNames.size()>& values = ofKind[kind.mName];
        EXPECT_GE(values[0].size(), 20U) << kind.mName;
        table << std::format("{}: {} Districts\n", kind.mName, values[0].size());
        for (std::size_t i = 0; i < kMeasureNames.size(); ++i) {
            const Target range = AllowedRange(kind.mTargets.at(i));
            ExpectWithin(MeasureName(kind, i), Middle(values.at(i)), range.mLowest, range.mHighest,
                         table);
        }
    }
    std::cout << table.str();
}

// What MeasureLayout gives of a District of the Gründerzeit, which the middle of all Districts of
// its District Kind is checked for, in the order of GruenderzeitTargets::mTargets.
constexpr std::array<std::string_view, 3> kGruenderzeitMeasureNames = {
    "Main Buildings per hectare", "Main Buildings per Block", "built share of the Blocks"};

// What the middle of all Districts of a District Kind of the Gründerzeit measures, each value give
// or take 15 %, as the ticket (#276) gives them.
struct GruenderzeitTargets {
    std::string_view mDistrictKind;
    // Main Buildings per hectare, per Block and the built share of the Blocks, as
    // kGruenderzeitMeasureNames.
    std::array<Target, kGruenderzeitMeasureNames.size()> mTargets;
};

constexpr std::array<GruenderzeitTargets, 3> kGruenderzeitTargets = {
    GruenderzeitTargets{.mDistrictKind = "tenements",
                        .mTargets = {Target{.mLowest = 13.5, .mHighest = 13.5},
                                     Target{.mLowest = 14.0, .mHighest = 18.0},
                                     Target{.mLowest = 0.50, .mHighest = 0.57}}},
    GruenderzeitTargets{.mDistrictKind = "rows",
                        .mTargets = {Target{.mLowest = 33.0, .mHighest = 33.0},
                                     Target{.mLowest = 30.0, .mHighest = 44.0},
                                     Target{.mLowest = 0.48, .mHighest = 0.53}}},
    GruenderzeitTargets{.mDistrictKind = "villas",
                        .mTargets = {Target{.mLowest = 8.0, .mHighest = 8.0},
                                     Target{.mLowest = 17.0, .mHighest = 20.0},
                                     Target{.mLowest = 0.20, .mHighest = 0.27}}},
};

// The name of the limit on measure `measure` of kGruenderzeitMeasureNames of `kind`.
std::string GruenderzeitMeasureName(const GruenderzeitTargets& kind, std::size_t measure) {
    return std::format("{}, {}", kind.mDistrictKind, kGruenderzeitMeasureNames.at(measure));
}

// The Main Buildings per hectare of its area, the middle Main Buildings of its Blocks of Lots and
// the share of its Blocks that its Footprints cover, of each District of the Gründerzeit, over all
// Districts of its District Kind in the list. The prototype that the ticket's values come from left
// its squares out of the Main Buildings per Block too.
TEST(SettlementStatistics, EachDistrictKindOfTheGruenderzeitMeasuresWhatItShould) {
    CITY_GRAMMAR_SKIP_UNDER_SANITIZERS();
    std::ostringstream table;
    std::map<std::string, std::array<std::vector<double>, kGruenderzeitMeasureNames.size()>> ofKind;
    std::size_t withoutBlocksOfLots = 0;
    for (const Made& made : AllMade()) {
        ASSERT_EQ(made.mMeasures.mDistricts.size(), made.mLayout.mDistricts.size());
        for (std::size_t d = 0; d < made.mLayout.mDistricts.size(); ++d) {
            const CityGrammar::Detail::District& district = made.mLayout.mDistricts[d];
            if (district.mEra != SettlementList::kGruenderzeit) {
                continue;
            }
            const Measures& measures = made.mMeasures.mDistricts[d];
            // A District without a Block of Lots, such as a sliver that its Phase gave no streets,
            // has nothing to measure, and would only pull the middle down.
            if (!measures.mMainBuildingsPerBlock.has_value()) {
                ++withoutBlocksOfLots;
                continue;
            }
            std::array<std::vector<double>, kGruenderzeitMeasureNames.size()>& values =
                ofKind[district.mDistrictKind];
            values[0].push_back(static_cast<double>(measures.mMainBuildings) /
                                (measures.mAreaSquareM / 10'000.0));
            values[1].push_back(static_cast<double>(measures.mMainBuildingsPerBlock->mMiddle));
            values[2].push_back(measures.mFootprints.mSquareM / measures.mBlocks.mSquareM);
        }
    }
    EXPECT_EQ(ofKind.size(), kGruenderzeitTargets.size());
    table << std::format("{} Districts of the Gründerzeit without a Block of Lots left out\n",
                         withoutBlocksOfLots);
    for (const GruenderzeitTargets& kind : kGruenderzeitTargets) {
        const std::array<std::vector<double>, kGruenderzeitMeasureNames.size()>& values =
            ofKind[std::string(kind.mDistrictKind)];
        EXPECT_GE(values[0].size(), 20U) << kind.mDistrictKind;
        table << std::format("{}: {} Districts\n", kind.mDistrictKind, values[0].size());
        for (std::size_t i = 0; i < kGruenderzeitMeasureNames.size(); ++i) {
            const Target range = AllowedRange(kind.mTargets.at(i));
            ExpectWithin(GruenderzeitMeasureName(kind, i), Middle(values.at(i)), range.mLowest,
                         range.mHighest, table);
        }
    }
    std::cout << table.str();
}

// The names of every limit that the tests over the list check with ExpectWithin.
std::vector<std::string> LimitNames() {
    std::vector<std::string> names = {std::string(kShareOverLimit), std::string(kFurthestStray),
                                      std::string(kShareOverLimitFrom500),
                                      std::string(kSettlementsOverLimit)};
    for (const auto& [group, mainBuildings] : ExampleGroups()) {
        names.push_back(MiddleStrayName(group, mainBuildings));
    }
    for (const KindTargets& kind : kKindTargets) {
        for (std::size_t i = 0; i < kMeasureNames.size(); ++i) {
            names.push_back(MeasureName(kind, i));
        }
    }
    for (const GruenderzeitTargets& kind : kGruenderzeitTargets) {
        for (std::size_t i = 0; i < kGruenderzeitMeasureNames.size(); ++i) {
            names.push_back(GruenderzeitMeasureName(kind, i));
        }
    }
    return names;
}

// Every value of kMisses names a limit that the tests check, so none of them is never looked at.
TEST(SettlementList, EveryMissNamesALimitThatIsChecked) {
    const std::vector<std::string> names = LimitNames();
    for (const Miss& miss : kMisses) {
        EXPECT_NE(std::ranges::find(names, miss.mWhat), names.end()) << miss.mWhat;
    }
}

// LimitFailure lets a value pass within its limit, and outside it only as a miss with the value
// recorded, within kMissWithin on both sides.
TEST(SettlementList, TheLimitCheckRejectsAValueOutsideItsLimitUnlessItIsAKnownMiss) {
    const std::array<Miss, 1> misses = {Miss{.mWhat = "missed", .mMeasured = 2.0}};
    EXPECT_EQ(LimitFailure("kept", 1.0, 1.0, 1.5, misses), std::nullopt);
    EXPECT_EQ(LimitFailure("kept", 1.5, 1.0, 1.5, misses), std::nullopt);
    EXPECT_NE(LimitFailure("kept", 0.99, 1.0, 1.5, misses), std::nullopt);
    EXPECT_NE(LimitFailure("kept", 1.51, 1.0, 1.5, misses), std::nullopt);
    EXPECT_NE(LimitFailure("missed", 1.2, 1.0, 1.5, misses), std::nullopt);
    EXPECT_EQ(LimitFailure("missed", 2.0, 1.0, 1.5, misses), std::nullopt);
    const double within = 2.0 * kMissWithin;
    EXPECT_EQ(LimitFailure("missed", 2.0 + (0.99 * within), 1.0, 1.5, misses), std::nullopt);
    EXPECT_NE(LimitFailure("missed", 2.0 + (1.01 * within), 1.0, 1.5, misses), std::nullopt);
    EXPECT_EQ(LimitFailure("missed", 2.0 - (0.99 * within), 1.0, 1.5, misses), std::nullopt);
    EXPECT_NE(LimitFailure("missed", 2.0 - (1.01 * within), 1.0, 1.5, misses), std::nullopt);
}

// A measured value may lie kMeasureLeeway beyond its range either way, and no further.
TEST(SettlementList, AMeasuredValueMayLieFifteenPercentBeyondItsRange) {
    const Target range = AllowedRange(Target{.mLowest = 4.0, .mHighest = 5.0});
    EXPECT_DOUBLE_EQ(range.mLowest, 3.4);
    EXPECT_DOUBLE_EQ(range.mHighest, 5.75);
    const std::array<Miss, 0> none = {};
    EXPECT_EQ(LimitFailure("x", 3.41, range.mLowest, range.mHighest, none), std::nullopt);
    EXPECT_NE(LimitFailure("x", 3.39, range.mLowest, range.mHighest, none), std::nullopt);
    EXPECT_EQ(LimitFailure("x", 5.74, range.mLowest, range.mHighest, none), std::nullopt);
    EXPECT_NE(LimitFailure("x", 5.76, range.mLowest, range.mHighest, none), std::nullopt);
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

// Checks that the Slider `slider` of the Rule File `moved` stands at `value`, and that `value` is
// one of its ends.
void ExpectAtAnEnd(std::string_view moved, std::string_view slider, double value) {
    const CityGrammar::Result<CityGrammar::Detail::RuleFile> file =
        CityGrammar::Detail::ReadRuleFile(moved);
    ASSERT_TRUE(file.has_value()) << file.error().mMessage;
    const auto found =
        std::ranges::find(file->mSliders, slider, &CityGrammar::Detail::SliderDefinition::mName);
    ASSERT_NE(found, file->mSliders.end());
    EXPECT_EQ(found->mValue, value);
    EXPECT_TRUE(found->mValue == found->mMin || found->mValue == found->mMax);
}

// With `checker`, of the Rule Files with a Slider moved, the eight checks pass for the Settlements
// settingsOf(seed) of the seeds 1 to kSeedsOfEachEnd, or 2 under the sanitizers, each of them is
// made, and the Slider changes at least one of them from what the built-in Rule Files make.
template <typename SettingsOf>
void ExpectTheEightChecksPassAndTheSliderChanges(Checker& checker, SettingsOf settingsOf) {
    CityGrammar::ThreadPool pool(SettlementList::kManyThreads);
    std::size_t checked = 0;
    bool changed = false;
    const std::uint64_t seeds = SettlementList::kSanitizers ? 2 : kSeedsOfEachEnd;
    for (std::uint64_t seed = 1; seed <= seeds; ++seed) {
        const SettlementSettings settings = settingsOf(seed);
        const Checked result = checker.Check(settings);
        for (const std::string& failure : result.mFailures) {
            ADD_FAILURE() << SettlementList::Describe(settings) << ": " << failure;
        }
        if (!result.mLayout.has_value()) {
            continue;
        }
        ++checked;
        // One change is enough, and making the Settlement again for every seed would take long.
        if (changed) {
            continue;
        }
        const CityGrammar::Result<CityGrammar::Settlement> before =
            CityGrammar::MakeSettlement(settings, SettlementList::BuiltInTexts(), &pool, nullptr);
        ASSERT_TRUE(before.has_value()) << before.error().mMessage;
        changed = CityGrammar::Detail::HashLayout(CityGrammar::Detail::LayoutOf(*before)) !=
                  CityGrammar::Detail::HashLayout(*result.mLayout);
    }
    EXPECT_EQ(checked, seeds);
    EXPECT_TRUE(changed);
}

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
    ExpectAtAnEnd(*moved, end.mSlider, end.mValue);

    Checker checker(SettlementList::WithPreIndustrial(*moved));
    ASSERT_TRUE(checker.Ready()) << checker.Error();
    ExpectTheEightChecksPassAndTheSliderChanges(checker, [&end](std::uint64_t seed) {
        return SettlementList::PreIndustrial(seed, end.mDistrictKind, end.mMainBuildings);
    });
}

INSTANTIATE_TEST_SUITE_P(End, SliderAtItsEnd, testing::Range(std::size_t{0}, kSliderEnds.size()));

// ---------- Example 4's schools and squares ----------

// The places of the Amenity `kind` in `layout`, over all Phases: a Block of it, the Blocks that one
// Amenity takes together (Block::mPartOf) counting once, and a Lot of it on a Block of another
// kind, as MissingAmenities counts them.
std::size_t PlacesOf(const Layout& layout, CityGrammar::Detail::AmenityKind kind) {
    std::size_t places = 0;
    for (const CityGrammar::Detail::Block& block : layout.mBlocks) {
        places += block.mAmenity == kind && !block.mPartOf.has_value() ? 1U : 0U;
    }
    for (const CityGrammar::Detail::Lot& lot : layout.mLots) {
        places += lot.mAmenity == kind && layout.mBlocks[lot.mBlock].mAmenity != kind ? 1U : 0U;
    }
    return places;
}

// Of 20 seeds of example 4, at least 18 get two schools and two squares, counted over all Phases.
TEST(SettlementList, ExampleFourGetsTwoSchoolsAndTwoSquaresWithNearlyEverySeed) {
    CityGrammar::ThreadPool pool(SettlementList::kManyThreads);
    const std::uint64_t seeds = SettlementList::kSanitizers ? 2 : 20;
    std::size_t withBoth = 0;
    std::ostringstream counts;
    for (std::uint64_t seed = 1; seed <= seeds; ++seed) {
        const CityGrammar::Result<CityGrammar::Settlement> made = CityGrammar::MakeSettlement(
            SettlementList::OfPhases(SettlementList::kExamplesOfPhases[1], seed),
            SettlementList::BuiltInTexts(), &pool, nullptr);
        ASSERT_TRUE(made.has_value()) << made.error().mMessage;
        const Layout& layout = CityGrammar::Detail::LayoutOf(*made);
        const std::size_t schools = PlacesOf(layout, CityGrammar::Detail::AmenityKind::School);
        const std::size_t squares = PlacesOf(layout, CityGrammar::Detail::AmenityKind::Square);
        counts << std::format("seed {}: {} schools, {} squares\n", seed, schools, squares);
        withBoth += schools == 2 && squares == 2 ? 1U : 0U;
    }
    EXPECT_GE(withBoth, seeds - (seeds / 10)) << counts.str();
    std::cout << counts.str();
}

// PlacesOf counts a Block of an Amenity once, whether it has a Lot of it or takes other Blocks
// with it, and a Lot of an Amenity on an ordinary Block.
TEST(SettlementList, PlacesOfCountsEachAmenityOnce) {
    using CityGrammar::Detail::AmenityKind;
    Layout layout;
    layout.mBlocks.push_back({.mAmenity = AmenityKind::Square});
    layout.mBlocks.push_back({.mAmenity = AmenityKind::Square, .mPartOf = 0U});
    layout.mBlocks.push_back({});
    layout.mBlocks.push_back({.mAmenity = AmenityKind::School});
    layout.mLots.push_back({.mBlock = 2, .mAmenity = AmenityKind::School});
    layout.mLots.push_back({.mBlock = 3, .mAmenity = AmenityKind::School});
    layout.mLots.push_back({.mBlock = 2});
    EXPECT_EQ(PlacesOf(layout, AmenityKind::Square), 1U);
    EXPECT_EQ(PlacesOf(layout, AmenityKind::School), 2U);
    EXPECT_EQ(PlacesOf(layout, AmenityKind::Park), 0U);
}

// ---------- The Sliders of the Gründerzeit at their ends ----------

// The Rule Files with the Slider `slider` of the Gründerzeit at `value`, or a failure of the test.
std::optional<std::string> GruenderzeitWithSlider(std::string_view slider, double value) {
    const std::optional<std::size_t> at = SettlementList::TextOfEra(SettlementList::kGruenderzeit);
    EXPECT_TRUE(at.has_value());
    if (!at.has_value()) {
        return std::nullopt;
    }
    CityGrammar::Result<std::string> moved =
        CityGrammar::Detail::MoveSlider(SettlementList::BuiltInTexts()[*at], slider, value);
    EXPECT_TRUE(moved.has_value()) << moved.error().mMessage;
    if (!moved.has_value()) {
        return std::nullopt;
    }
    return std::move(moved).value();
}

// The width of a Lot of tenements changes only the Lots: example 3 with `tenement_width` at 12 m
// and at 30 m has the same Districts, streets and Blocks.
TEST(SettlementList, TheWidthOfATenementLeavesTheDistrictsStreetsAndBlocksAlone) {
    const SettlementSettings settings =
        SettlementList::OfPhases(SettlementList::kExamplesOfPhases[0], 1);
    CityGrammar::ThreadPool pool(SettlementList::kManyThreads);
    std::vector<Layout> layouts;
    for (const double width : {12.0, 30.0}) {
        const std::optional<std::string> text = GruenderzeitWithSlider("tenement_width", width);
        ASSERT_TRUE(text.has_value());
        const CityGrammar::Result<CityGrammar::Settlement> made = CityGrammar::MakeSettlement(
            settings, SettlementList::WithText(SettlementList::kGruenderzeit, *text), &pool,
            nullptr);
        ASSERT_TRUE(made.has_value()) << made.error().mMessage;
        layouts.push_back(CityGrammar::Detail::LayoutOf(*made));
    }
    ASSERT_EQ(layouts.size(), 2U);
    EXPECT_FALSE(layouts[0].mBlocks.empty());
    EXPECT_TRUE(layouts[0].mDistricts == layouts[1].mDistricts);
    EXPECT_TRUE(layouts[0].mStreets == layouts[1].mStreets);
    EXPECT_TRUE(layouts[0].mBlocks == layouts[1].mBlocks);
    // The Slider does change the Lots.
    EXPECT_FALSE(layouts[0].mLots == layouts[1].mLots);
}

// One end of a Slider of the Gründerzeit.
struct GruenderzeitSliderEnd {
    std::string_view mSlider;
    double mValue = 0.0;
};

// The five Sliders of rules/gruenderzeit.toml, each at its lowest and at its highest value.
constexpr std::array<GruenderzeitSliderEnd, 10> kGruenderzeitSliderEnds = {
    GruenderzeitSliderEnd{.mSlider = "tenement_width", .mValue = 12.0},
    GruenderzeitSliderEnd{.mSlider = "tenement_width", .mValue = 30.0},
    GruenderzeitSliderEnd{.mSlider = "tenement_block", .mValue = 80.0},
    GruenderzeitSliderEnd{.mSlider = "tenement_block", .mValue = 220.0},
    GruenderzeitSliderEnd{.mSlider = "rear_share", .mValue = 0.0},
    GruenderzeitSliderEnd{.mSlider = "rear_share", .mValue = 100.0},
    GruenderzeitSliderEnd{.mSlider = "row_width", .mValue = 5.5},
    GruenderzeitSliderEnd{.mSlider = "row_width", .mValue = 12.0},
    GruenderzeitSliderEnd{.mSlider = "villa_width", .mValue = 16.0},
    GruenderzeitSliderEnd{.mSlider = "villa_width", .mValue = 34.0},
};

class GruenderzeitSliderAtItsEnd : public testing::TestWithParam<std::size_t> {};

// With the Slider at this end, the eight checks pass for 20 seeds of example 3, and the Slider
// changes the Settlements.
TEST_P(GruenderzeitSliderAtItsEnd, PassesTheEightChecksForExampleThree) {
    const GruenderzeitSliderEnd& end = kGruenderzeitSliderEnds.at(GetParam());
    SCOPED_TRACE(std::format("{} at {}", end.mSlider, end.mValue));
    const std::optional<std::string> moved = GruenderzeitWithSlider(end.mSlider, end.mValue);
    ASSERT_TRUE(moved.has_value());
    ExpectAtAnEnd(*moved, end.mSlider, end.mValue);

    Checker checker(SettlementList::WithText(SettlementList::kGruenderzeit, *moved));
    ASSERT_TRUE(checker.Ready()) << checker.Error();
    ExpectTheEightChecksPassAndTheSliderChanges(checker, [](std::uint64_t seed) {
        return SettlementList::OfPhases(SettlementList::kExamplesOfPhases[0], seed);
    });
}

INSTANTIATE_TEST_SUITE_P(End, GruenderzeitSliderAtItsEnd,
                         testing::Range(std::size_t{0}, kGruenderzeitSliderEnds.size()));

// The ends above are those of the Rule File, and every Slider of the Gründerzeit has both.
TEST(SettlementList, TheEndsOfTheSlidersOfTheGruenderzeitAreThoseOfTheRuleFile) {
    const std::optional<std::size_t> at = SettlementList::TextOfEra(SettlementList::kGruenderzeit);
    ASSERT_TRUE(at.has_value());
    const CityGrammar::Result<CityGrammar::Detail::RuleFile> file =
        CityGrammar::Detail::ReadRuleFile(SettlementList::BuiltInTexts()[*at]);
    ASSERT_TRUE(file.has_value()) << file.error().mMessage;
    std::set<std::pair<std::string, double>> ofFile;
    for (const CityGrammar::Detail::SliderDefinition& slider : file->mSliders) {
        ofFile.emplace(slider.mName, slider.mMin);
        ofFile.emplace(slider.mName, slider.mMax);
    }
    std::set<std::pair<std::string, double>> tested;
    for (const GruenderzeitSliderEnd& end : kGruenderzeitSliderEnds) {
        tested.emplace(end.mSlider, end.mValue);
    }
    EXPECT_EQ(tested, ofFile);
}

} // namespace
