#include "Rules/RuleFile.hpp"
#include "Settlement/TrialSettings.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFileTrial.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Trying a Rule File out on six Settlements (#353): which Settlements TryRuleFile makes, and what
// the checks find in them.

using CityGrammar::BuiltInRuleFile;
using CityGrammar::ErrorCode;
using CityGrammar::PhaseSettings;
using CityGrammar::Rank;
using CityGrammar::Result;
using CityGrammar::RuleFileTrial;
using CityGrammar::SettlementSettings;
using CityGrammar::ThreadPool;
using CityGrammar::TrialSettlement;
using CityGrammar::TryRuleFile;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::TrialSettings;
using CityGrammar::Detail::TrialSettingsOf;
using RuleFileChecks::ReadTestRules;
using RuleFileChecks::ReplaceOnce;

namespace {

// The text of the Rule File that ships for `era`; empty, after a failure, when none does.
std::string_view BuiltInText(std::string_view era) {
    for (const BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        if (file.mEra == era) {
            return file.mText;
        }
    }
    ADD_FAILURE() << "no built-in Rule File of the Era " << era;
    return {};
}

// `text`, read. Fails the test when it has a mistake.
std::optional<RuleFile> Read(std::string_view text) {
    Result<RuleFile> file = CityGrammar::Detail::ReadRuleFile(text);
    if (!file.has_value()) {
        ADD_FAILURE() << file.error().mMessage;
        return std::nullopt;
    }
    return std::move(file).value();
}

// A Phase of the settings, to compare.
PhaseSettings Phase(std::string era, std::int64_t mainBuildings, std::string districtKind,
                    std::optional<Rank> rank = std::nullopt) {
    return {.mEra = std::move(era),
            .mMainBuildings = mainBuildings,
            .mDistrictKind = std::move(districtKind),
            .mRank = rank};
}

// The first Phase that a District Kind grows after.
PhaseSettings FirstPhase() {
    return Phase("Pre-industrial", 130, "grown_town", Rank::SmallTown);
}

// `phase` as a line, to compare.
std::string Describe(const PhaseSettings& phase) {
    return std::format("{}:{}:{}:{}", phase.mEra, phase.mMainBuildings,
                       phase.mDistrictKind.value_or("none"),
                       phase.mRank.has_value() ? static_cast<int>(*phase.mRank) : -1);
}

// The settings of `trial` at `index` have the seed index + 1, the District Kind `kind`, and the
// Phases `phases`.
void ExpectSettings(const std::vector<TrialSettings>& trial, std::size_t index,
                    std::string_view kind, const std::vector<PhaseSettings>& phases) {
    ASSERT_LT(index, trial.size());
    const SettlementSettings& settings = trial[index].mSettings;
    EXPECT_EQ(trial[index].mDistrictKind, kind) << index;
    EXPECT_EQ(settings.mSeed, index + 1);
    EXPECT_FALSE(settings.mBorough);
    EXPECT_FALSE(settings.mRiver.has_value());
    EXPECT_FALSE(settings.mRailway.has_value());
    ASSERT_EQ(settings.mPhases.size(), phases.size()) << index;
    for (std::size_t i = 0; i < phases.size(); ++i) {
        EXPECT_EQ(Describe(settings.mPhases[i]), Describe(phases[i])) << index;
    }
}

// What the test prints of a Settlement that it didn't expect: its District Kind, its error and its
// mistakes.
std::string Report(const TrialSettlement& settlement) {
    std::string text =
        std::format("seed {}, {}:", settlement.mSettings.mSeed, settlement.mDistrictKind);
    if (settlement.mError.has_value()) {
        text += " not made: " + settlement.mError->mMessage;
    }
    for (const std::string& mistake : settlement.mMistakes) {
        text += " " + mistake;
    }
    return text;
}

// Tries `text` out on a pool of threads and fails the test when the Rule File is refused.
std::optional<RuleFileTrial> Try(std::string_view text) {
    ThreadPool pool;
    Result<RuleFileTrial> trial = TryRuleFile(text, &pool, nullptr);
    if (!trial.has_value()) {
        ADD_FAILURE() << trial.error().mMessage;
        return std::nullopt;
    }
    EXPECT_EQ(trial->mSettlements.size(), CityGrammar::kTrialSettlements);
    return std::move(trial).value();
}

// The made-up Rule File of the Era "1950s" with one District Kind, with `from` replaced by `to`.
std::string Fifties(std::string_view from = {}, std::string_view to = {}) {
    std::string text = ReadTestRules("fifties_grid.toml");
    if (!from.empty()) {
        ReplaceOnce(text, from, to);
    }
    return text;
}

} // namespace

TEST(TrialSettings, GiveEachDistrictKindItsTurnInFileOrderWithTheNearestSizeItAllows) {
    const std::optional<RuleFile> file = Read(BuiltInText("Pre-industrial"));
    ASSERT_TRUE(file.has_value());
    const std::vector<TrialSettings> trial = TrialSettingsOf(*file);
    ASSERT_EQ(trial.size(), CityGrammar::kTrialSettlements);
    // Only the first Phase builds them, so each starts its Settlement: green_village has 20 to 45,
    // and an old town centre 80 to 200.
    ExpectSettings(trial, 0, "village", {Phase("Pre-industrial", 100, "village")});
    ExpectSettings(trial, 1, "grown_town", {Phase("Pre-industrial", 100, "grown_town")});
    ExpectSettings(trial, 2, "planned_town", {Phase("Pre-industrial", 100, "planned_town")});
    ExpectSettings(trial, 3, "green_village", {Phase("Pre-industrial", 45, "green_village")});
    ExpectSettings(trial, 4, "village", {Phase("Pre-industrial", 300, "village")});
    ExpectSettings(trial, 5, "grown_town", {Phase("Pre-industrial", 200, "grown_town")});
    EXPECT_TRUE(CityGrammar::Detail::LeftOutOfTrial(*file).empty());
}

TEST(TrialSettings, LetADistrictKindThatCanStartASettlementDoSoEverySecondTurn) {
    const std::optional<RuleFile> file = Read(Fifties());
    ASSERT_TRUE(file.has_value());
    const std::vector<TrialSettings> trial = TrialSettingsOf(*file);
    ExpectSettings(trial, 0, "housing", {Phase("1950s", 100, "housing")});
    ExpectSettings(trial, 1, "housing", {FirstPhase(), Phase("1950s", 300, "housing")});
    ExpectSettings(trial, 2, "housing", {Phase("1950s", 30, "housing")});
    ExpectSettings(trial, 3, "housing", {FirstPhase(), Phase("1950s", 600, "housing")});
    ExpectSettings(trial, 4, "housing", {Phase("1950s", 50, "housing")});
    ExpectSettings(trial, 5, "housing", {FirstPhase(), Phase("1950s", 1'000, "housing")});
}

TEST(TrialSettings, GrowADistrictKindThatCanOnlyGrowAsASecondPhase) {
    const std::optional<RuleFile> file = Read(BuiltInText("Contemporary"));
    ASSERT_TRUE(file.has_value());
    const std::vector<TrialSettings> trial = TrialSettingsOf(*file);
    ExpectSettings(trial, 0, "apartments", {Phase("Contemporary", 100, "apartments")});
    ExpectSettings(trial, 1, "inner_city", {Phase("Contemporary", 100, "inner_city")});
    // plain_rows can't start a Settlement, so village_edge grows the first time too.
    ExpectSettings(trial, 2, "village_edge",
                   {FirstPhase(), Phase("Contemporary", 100, "village_edge")});
    ExpectSettings(trial, 3, "apartments",
                   {FirstPhase(), Phase("Contemporary", 300, "apartments")});
    ExpectSettings(trial, 4, "inner_city",
                   {FirstPhase(), Phase("Contemporary", 300, "inner_city")});
    ExpectSettings(trial, 5, "village_edge",
                   {FirstPhase(), Phase("Contemporary", 300, "village_edge")});
}

TEST(TrialSettings, LeaveOutTheDistrictKindsAfterTheSixth) {
    // Seven copies of the one District Kind of the 1950s, each under a name of its own.
    const std::string one = Fifties();
    const std::size_t kinds = one.find("[housing]");
    ASSERT_NE(kinds, std::string::npos);
    std::string text = one.substr(0, kinds);
    for (int i = 1; i <= 7; ++i) {
        std::string kind = one.substr(kinds);
        for (std::size_t at = kind.find("[housing"); at != std::string::npos;
             at = kind.find("[housing", at)) {
            kind.replace(at, 8, std::format("[kind_{}", i));
        }
        text += kind + "\n";
    }
    const std::optional<RuleFile> file = Read(text);
    ASSERT_TRUE(file.has_value());
    const std::vector<TrialSettings> trial = TrialSettingsOf(*file);
    ASSERT_EQ(trial.size(), CityGrammar::kTrialSettlements);
    for (std::size_t i = 0; i < trial.size(); ++i) {
        EXPECT_EQ(trial[i].mDistrictKind, std::format("kind_{}", i + 1));
        // The first turn of each: it starts the Settlement with 100.
        ExpectSettings(trial, i, trial[i].mDistrictKind,
                       {Phase("1950s", 100, trial[i].mDistrictKind)});
    }
    EXPECT_EQ(CityGrammar::Detail::LeftOutOfTrial(*file), std::vector<std::string>{"kind_7"});

    const std::optional<RuleFileTrial> tried = Try(text);
    ASSERT_TRUE(tried.has_value());
    EXPECT_EQ(tried->mLeftOut, std::vector<std::string>{"kind_7"});
    EXPECT_EQ(tried->mDistrictKinds.size(), 7U);
}

TEST(TrialSettings, AllowMainBuildingsToStrayByAShareThatFallsWithTheirNumber) {
    using CityGrammar::Detail::AllowedMainBuildingsStray;
    using CityGrammar::Detail::StrayHint;
    EXPECT_EQ(AllowedMainBuildingsStray(99), 0.30);
    EXPECT_EQ(AllowedMainBuildingsStray(100), 0.25);
    EXPECT_EQ(AllowedMainBuildingsStray(499), 0.25);
    EXPECT_EQ(AllowedMainBuildingsStray(500), 0.10);
    // A stray of exactly the limit is still within it, one more is not.
    EXPECT_FALSE(StrayHint(0, 100, 125).has_value());
    EXPECT_FALSE(StrayHint(0, 100, 75).has_value());
    EXPECT_EQ(StrayHint(1, 100, 126),
              "Phase 2 made 126 of the 100 Main Buildings it asked for: 26.0 % more, where 25 % "
              "may be.");
    EXPECT_EQ(StrayHint(0, 500, 449),
              "Phase 1 made 449 of the 500 Main Buildings it asked for: 10.2 % fewer, where 10 % "
              "may be.");
    EXPECT_FALSE(StrayHint(0, 50, 35).has_value());
    EXPECT_TRUE(StrayHint(0, 50, 34).has_value());
}

TEST(TryRuleFile, PassesAllSixSettlementsOfThePreIndustrialRuleFile) {
    const std::optional<RuleFileTrial> trial = Try(BuiltInText("Pre-industrial"));
    ASSERT_TRUE(trial.has_value());
    EXPECT_EQ(trial->mEra, "Pre-industrial");
    for (const TrialSettlement& settlement : trial->mSettlements) {
        EXPECT_TRUE(settlement.Passed()) << Report(settlement);
        EXPECT_EQ(settlement.mPhases.size(), settlement.mSettings.mPhases.size());
    }
}

TEST(TryRuleFile, PassesFiveSettlementsOfTheGruenderzeitRuleFileAndFindsTheLotOfTheSixth) {
    const std::optional<RuleFileTrial> trial = Try(BuiltInText("Gründerzeit"));
    ASSERT_TRUE(trial.has_value());
    ASSERT_EQ(trial->mSettlements.size(), 6U);
    for (std::size_t i = 0; i < 5; ++i) {
        EXPECT_TRUE(trial->mSettlements[i].Passed()) << Report(trial->mSettlements[i]);
    }
    // A Lot of villas grown after a grown_town doesn't reach a street, as about one in five such
    // Settlements has. That is a mistake of Growth or Lots, not of the Rule File, and not yet
    // mended. This test fails once it is, and then expects all six to pass.
    const TrialSettlement& villas = trial->mSettlements[5];
    EXPECT_EQ(villas.mDistrictKind, "villas");
    ASSERT_EQ(villas.mMistakes.size(), 1U) << Report(villas);
    EXPECT_TRUE(villas.mMistakes[0].starts_with("Lot ")) << villas.mMistakes[0];
    EXPECT_TRUE(villas.mMistakes[0].ends_with(" doesn't reach a street.")) << villas.mMistakes[0];
}

TEST(TryRuleFile, PassesTheSettlementsOfTheContemporaryRuleFileThatGrowthCanBuild) {
    const std::optional<RuleFileTrial> trial = Try(BuiltInText("Contemporary"));
    ASSERT_TRUE(trial.has_value());
    std::size_t villageEdges = 0;
    for (const TrialSettlement& settlement : trial->mSettlements) {
        if (settlement.mDistrictKind != "village_edge") {
            EXPECT_TRUE(settlement.Passed()) << Report(settlement);
            continue;
        }
        // Growth can't grow plain_rows as a later Phase yet. This test fails once it can, and then
        // expects these to pass too.
        ++villageEdges;
        ASSERT_TRUE(settlement.mError.has_value()) << Report(settlement);
        EXPECT_NE(settlement.mError->mMessage.find(
                      "a Phase after the first builds only grids_between_main_streets and "
                      "cut_in_two"),
                  std::string::npos)
            << settlement.mError->mMessage;
        EXPECT_TRUE(settlement.mPhases.empty());
    }
    EXPECT_EQ(villageEdges, 2U);
}

TEST(TryRuleFile, PassesAllSixSettlementsOfAMadeUpEraWithOneDistrictKind) {
    const std::optional<RuleFileTrial> trial = Try(Fifties());
    ASSERT_TRUE(trial.has_value());
    EXPECT_EQ(trial->mEra, "1950s");
    EXPECT_EQ(trial->mDistrictKinds, std::vector<std::string>{"housing"});
    EXPECT_TRUE(trial->mLeftOut.empty());
    for (const TrialSettlement& settlement : trial->mSettlements) {
        EXPECT_TRUE(settlement.Passed()) << Report(settlement);
        EXPECT_TRUE(settlement.mHints.empty()) << settlement.mHints.front();
    }
}

TEST(TryRuleFile, RefusesARuleFileWithAMistakeInItsTextAndMakesNoSettlement) {
    // Line 23 of fifties_grid.toml is `leftover = "green"`.
    const std::string text = Fifties("leftover = \"green\"", "leftover = \"meadow\"");
    ThreadPool pool;
    std::size_t heard = 0;
    std::size_t tried = 0;
    const auto progress = [&heard](const CityGrammar::Progress&) {
        ++heard;
    };
    const auto count = [&tried](const TrialSettlement&) {
        ++tried;
    };
    const Result<RuleFileTrial> trial = TryRuleFile(text, &pool, nullptr, progress, nullptr, count);
    ASSERT_FALSE(trial.has_value());
    EXPECT_EQ(trial.error().mCode, ErrorCode::RuleFileInvalid);
    EXPECT_EQ(trial.error().mLine, 23);
    EXPECT_EQ(trial.error().mKeyPath, "housing.lots.leftover");
    EXPECT_EQ(heard, 0U);
    EXPECT_EQ(tried, 0U);
}

TEST(TryRuleFile, ReportsTheSettlementsThatAValueOfZeroAtOneRankKeepsFromBeingMade) {
    // CheckRuleFile works out no value, so it accepts a width of the Lots that is 0 only in a
    // village: the Settlements that start alone have the Rank village, and those that grow after
    // the grown_town the Rank small town.
    const std::string text = Fifties(
        "width = 14", R"(width = [ { when = "rank is village", do = "0 * phase.main_buildings" }, )"
                      R"({ do = 14 } ])");
    ASSERT_TRUE(CityGrammar::CheckRuleFile(text).has_value());
    const std::optional<RuleFileTrial> trial = Try(text);
    ASSERT_TRUE(trial.has_value());
    for (const TrialSettlement& settlement : trial->mSettlements) {
        if (settlement.mSettings.mPhases.size() > 1) {
            EXPECT_TRUE(settlement.Passed()) << Report(settlement);
            continue;
        }
        ASSERT_TRUE(settlement.mError.has_value()) << Report(settlement);
        EXPECT_EQ(settlement.mError->mCode, ErrorCode::OutOfRange);
        EXPECT_TRUE(settlement.mError->mMessage.starts_with(
            "The width of the lots of the District Kind housing gives no length above 0"))
            << settlement.mError->mMessage;
        EXPECT_FALSE(settlement.Passed());
    }
}

TEST(TryRuleFile, ReportsALayoutThatTheChecksRefuse) {
    // Blocks of 400 by 200 m, with few Main Buildings for the length of their streets, stay larger
    // than 5 ha when the Phase is large.
    std::string text = Fifties("block_length = 110", "block_length = 400");
    ReplaceOnce(text, "block_depth = 64", "block_depth = 200");
    ReplaceOnce(text, "main_buildings_per_100_m = 5.5", "main_buildings_per_100_m = 2.9");
    const std::optional<RuleFileTrial> trial = Try(text);
    ASSERT_TRUE(trial.has_value());
    std::size_t refused = 0;
    for (const TrialSettlement& settlement : trial->mSettlements) {
        if (settlement.Passed()) {
            continue;
        }
        ++refused;
        EXPECT_FALSE(settlement.mError.has_value()) << Report(settlement);
        for (const std::string& mistake : settlement.mMistakes) {
            EXPECT_TRUE(mistake.starts_with("Block ") &&
                        mistake.ends_with(" is larger than 50000 m²."))
                << mistake;
        }
    }
    EXPECT_GE(refused, 1U);
}

TEST(TryRuleFile, GivesAHintAndNoMistakeWhenTheMainBuildingsAreFarOff) {
    const std::optional<RuleFileTrial> trial =
        Try(Fifties("main_buildings_per_100_m = 5.5", "main_buildings_per_100_m = 12"));
    ASSERT_TRUE(trial.has_value());
    for (const TrialSettlement& settlement : trial->mSettlements) {
        EXPECT_TRUE(settlement.Passed()) << Report(settlement);
        ASSERT_EQ(settlement.mHints.size(), 1U) << Report(settlement);
        const CityGrammar::SettlementPhase& last = settlement.mPhases.back();
        EXPECT_EQ(settlement.mHints[0], CityGrammar::Detail::StrayHint(
                                            settlement.mPhases.size() - 1, last.mMainBuildingsAsked,
                                            last.mMainBuildingsMade));
        EXPECT_LT(last.mMainBuildingsMade, last.mMainBuildingsAsked);
    }
}

TEST(TryRuleFile, FindsTheSameWithOneThreadAndWithMany) {
    // The Contemporary Rule File, whose Settlements pass, fail to be made and have hints.
    const std::string_view text = BuiltInText("Contemporary");
    ThreadPool one(1);
    ThreadPool many(8);
    const Result<RuleFileTrial> onOne = TryRuleFile(text, &one, nullptr);
    const Result<RuleFileTrial> onMany = TryRuleFile(text, &many, nullptr);
    const Result<RuleFileTrial> onCaller = TryRuleFile(text, nullptr, nullptr);
    ASSERT_TRUE(onOne.has_value());
    ASSERT_TRUE(onMany.has_value());
    ASSERT_TRUE(onCaller.has_value());
    for (const RuleFileTrial* other : {&onMany.value(), &onCaller.value()}) {
        ASSERT_EQ(onOne->mSettlements.size(), other->mSettlements.size());
        for (std::size_t i = 0; i < onOne->mSettlements.size(); ++i) {
            const TrialSettlement& a = onOne->mSettlements[i];
            const TrialSettlement& b = other->mSettlements[i];
            EXPECT_EQ(Report(a), Report(b));
            EXPECT_EQ(a.mMistakes, b.mMistakes);
            EXPECT_EQ(a.mHints, b.mHints);
            EXPECT_EQ(a.mPhases, b.mPhases);
        }
    }
}

TEST(TryRuleFile, KeepsTheSettingsThatMakeTheSameSettlement) {
    const std::string text = Fifties();
    const std::optional<RuleFileTrial> trial = Try(text);
    ASSERT_TRUE(trial.has_value());
    std::vector<std::string_view> texts{text};
    for (const BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }
    for (const TrialSettlement& settlement : trial->mSettlements) {
        const Result<CityGrammar::Settlement> made =
            CityGrammar::MakeSettlement(settlement.mSettings, texts, nullptr, nullptr);
        ASSERT_TRUE(made.has_value()) << made.error().mMessage;
        const std::span<const CityGrammar::SettlementPhase> phases = made->Phases();
        EXPECT_EQ(std::vector<CityGrammar::SettlementPhase>(phases.begin(), phases.end()),
                  settlement.mPhases);
    }
}

TEST(TryRuleFile, TellsTheHostOfEachSettlementWhileItGoes) {
    ThreadPool pool;
    std::vector<std::uint64_t> seeds;
    std::size_t heard = 0;
    const auto progress = [&heard](const CityGrammar::Progress&) {
        ++heard;
    };
    const auto tried = [&seeds](const TrialSettlement& settlement) {
        seeds.push_back(settlement.mSettings.mSeed);
    };
    const Result<RuleFileTrial> trial =
        TryRuleFile(BuiltInText("Pre-industrial"), &pool, nullptr, progress, nullptr, tried);
    ASSERT_TRUE(trial.has_value());
    EXPECT_EQ(seeds, (std::vector<std::uint64_t>{1, 2, 3, 4, 5, 6}));
    // Each step of each Settlement, at its start and its end.
    EXPECT_GE(heard, 6U * 2U * 4U);
}

TEST(TryRuleFile, PassesTheLogOnToTheHostAsItsSinkWantsIt) {
    // The Settlements of the Contemporary Rule File log warnings of Amenities that found no room.
    ThreadPool pool;
    CityGrammar::Testing::RecordingLogSink warnings(CityGrammar::LogLevel::Warning);
    const Result<RuleFileTrial> trial = TryRuleFile(BuiltInText("Contemporary"), &pool, &warnings);
    ASSERT_TRUE(trial.has_value());
    const std::vector<CityGrammar::Testing::RecordingLogSink::Record> records = warnings.Records();
    EXPECT_FALSE(records.empty());
    for (const CityGrammar::Testing::RecordingLogSink::Record& record : records) {
        EXPECT_LE(record.mLevel, CityGrammar::LogLevel::Warning) << record.mMessage;
    }
    // The warnings that the host didn't want still tell the check of the Amenities why one is
    // missing.
    CityGrammar::Testing::RecordingLogSink errors(CityGrammar::LogLevel::Error);
    const Result<RuleFileTrial> quiet = TryRuleFile(BuiltInText("Contemporary"), &pool, &errors);
    ASSERT_TRUE(quiet.has_value());
    EXPECT_TRUE(errors.Records().empty());
    for (std::size_t i = 0; i < quiet->mSettlements.size(); ++i) {
        EXPECT_EQ(quiet->mSettlements[i].mMistakes, trial->mSettlements[i].mMistakes);
    }
}

TEST(TryRuleFile, StopsWhenTheHostSetsTheFlag) {
    ThreadPool pool;
    std::atomic<bool> stop = false;
    std::size_t tried = 0;
    const auto count = [&tried](const TrialSettlement&) {
        ++tried;
    };
    // Set during the first step of the first Settlement.
    const auto progress = [&stop](const CityGrammar::Progress&) {
        stop = true;
    };
    const Result<RuleFileTrial> trial =
        TryRuleFile(BuiltInText("Pre-industrial"), &pool, nullptr, progress, &stop, count);
    ASSERT_FALSE(trial.has_value());
    EXPECT_EQ(trial.error().mCode, ErrorCode::Stopped);
    EXPECT_EQ(tried, 0U);

    // Set before it starts: it makes nothing.
    std::size_t heard = 0;
    const auto listen = [&heard](const CityGrammar::Progress&) {
        ++heard;
    };
    const Result<RuleFileTrial> before =
        TryRuleFile(BuiltInText("Pre-industrial"), &pool, nullptr, listen, &stop, count);
    ASSERT_FALSE(before.has_value());
    EXPECT_EQ(before.error().mCode, ErrorCode::Stopped);
    EXPECT_EQ(heard, 0U);
}
