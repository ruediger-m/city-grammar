#include "Growth/Phases.hpp"
#include "Layout/LayoutHash.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "SettlementFile/SettlementFileText.hpp"
#include "SettlementFile/Version.hpp"

#include <CityGrammar/Presets.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementFile.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The Presets of presets/, and how a Preset is read.

using CityGrammar::BuiltInRuleFile;
using CityGrammar::ErrorCode;
using CityGrammar::PhaseSettings;
using CityGrammar::Preset;
using CityGrammar::RailwaySettings;
using CityGrammar::Rank;
using CityGrammar::Region;
using CityGrammar::Result;
using CityGrammar::RiverSettings;
using CityGrammar::Settlement;
using CityGrammar::SettlementFile;
using CityGrammar::SettlementSettings;
using CityGrammar::Detail::ReadPreset;
using CityGrammar::Detail::ReadSettlementFile;
using CityGrammar::Detail::ResolvedPhase;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::Version;

namespace {

constexpr Version kVersion = {.mMajor = 1, .mMinor = 2, .mPatch = 0};

PhaseSettings Phase(std::string era, std::int64_t mainBuildings,
                    std::optional<std::string> districtKind = std::nullopt,
                    std::optional<Rank> rank = std::nullopt) {
    return {.mEra = std::move(era),
            .mMainBuildings = mainBuildings,
            .mDistrictKind = std::move(districtKind),
            .mRank = rank};
}

PhaseSettings Gruenderzeit(std::int64_t mainBuildings) {
    return Phase("Gründerzeit", mainBuildings);
}

PhaseSettings Contemporary(std::int64_t mainBuildings) {
    return Phase("Contemporary", mainBuildings);
}

// A grown town of 130 with the Rank small town, which three of the Presets start with.
PhaseSettings GrownTown() {
    return Phase("Pre-industrial", 130, "grown_town", Rank::SmallTown);
}

// The seven Presets as the ticket's table gives them (#312), in its order.
std::vector<Preset> TheTable() {
    std::vector<Preset> presets;
    presets.push_back(
        {.mTitle = "Village round a green",
         .mSettings = {.mSeed = 1, .mPhases = {Phase("Pre-industrial", 20, "green_village")}}});
    presets.push_back({.mTitle = "Village with new houses at its edge",
                       .mSettings = {.mSeed = 1,
                                     .mPhases = {Phase("Pre-industrial", 150, "village"),
                                                 Phase("Contemporary", 120, "village_edge"),
                                                 Phase("Contemporary", 100, "village_edge")}}});
    presets.push_back({.mTitle = "Small town",
                       .mSettings = {.mSeed = 1, .mPhases = {GrownTown(), Gruenderzeit(900)}}});
    SettlementSettings planned{
        .mSeed = 1, .mPhases = {Phase("Pre-industrial", 130, "planned_town", Rank::SmallTown)}};
    for (int i = 0; i < 5; ++i) {
        planned.mPhases.push_back(Gruenderzeit(140));
    }
    presets.push_back({.mTitle = "Planned town", .mSettings = std::move(planned)});
    presets.push_back({.mTitle = "Borough",
                       .mSettings = {.mSeed = 1,
                                     .mBorough = true,
                                     .mRiver = RiverSettings{},
                                     .mRailway = RailwaySettings{},
                                     .mPhases = {Phase("Pre-industrial", 22, "green_village"),
                                                 Gruenderzeit(700), Contemporary(350)}}});
    presets.push_back(
        {.mTitle = "Large town",
         .mSettings = {.mSeed = 1,
                       .mPhases = {GrownTown(), Gruenderzeit(2400), Contemporary(2470)}}});
    presets.push_back(
        {.mTitle = "Town on a river",
         .mSettings = {.mSeed = 4,
                       .mRiver = RiverSettings{},
                       .mRailway = RailwaySettings{},
                       .mPhases = {GrownTown(), Gruenderzeit(900), Contemporary(1300)}}});
    return presets;
}

void ExpectSameSettings(const SettlementSettings& read, const SettlementSettings& expected) {
    EXPECT_EQ(read.mSeed, expected.mSeed);
    EXPECT_EQ(read.mBorough, expected.mBorough);
    EXPECT_EQ(read.mRegion, expected.mRegion);
    EXPECT_EQ(read.mRiver, expected.mRiver);
    EXPECT_EQ(read.mRailway, expected.mRailway);
    ASSERT_EQ(read.mPhases.size(), expected.mPhases.size());
    for (std::size_t i = 0; i < read.mPhases.size(); ++i) {
        SCOPED_TRACE(std::format("phase {}", i));
        EXPECT_EQ(read.mPhases[i].mEra, expected.mPhases[i].mEra);
        EXPECT_EQ(read.mPhases[i].mMainBuildings, expected.mPhases[i].mMainBuildings);
        EXPECT_EQ(read.mPhases[i].mDistrictKind, expected.mPhases[i].mDistrictKind);
        EXPECT_EQ(read.mPhases[i].mRank, expected.mPhases[i].mRank);
    }
}

std::vector<std::string_view> BuiltInTexts() {
    std::vector<std::string_view> texts;
    for (const BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }
    return texts;
}

// The text of the file at `path`, or none when it can't be read.
std::optional<std::string> ReadText(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) {
        return std::nullopt;
    }
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// The top of a Preset, before its title, as kVersion writes it.
constexpr std::string_view kTop = "format = 1\nmade_with = \"1.2.0\"\n";
// Everything after the title.
constexpr std::string_view kRest =
    "seed = 1\n\n[[phases]]\nera = \"Pre-industrial\"\nmain_buildings = 20\n";

std::string WithTitle(std::string_view titleLine) {
    return std::format("{}{}{}", kTop, titleLine, kRest);
}

void ExpectMistake(std::string_view text, std::int32_t line, std::int32_t column,
                   std::string_view keyPath, std::string_view message) {
    const Result<Preset> read = ReadPreset(text, kVersion);
    ASSERT_FALSE(read.has_value()) << text;
    const CityGrammar::Error& error = read.error();
    EXPECT_EQ(error.mCode, ErrorCode::SettlementFileInvalid);
    EXPECT_EQ(error.mLine, line) << error.mMessage;
    EXPECT_EQ(error.mColumn, column) << error.mMessage;
    EXPECT_EQ(error.mKeyPath, keyPath) << error.mMessage;
    EXPECT_EQ(error.mMessage, message);
}

} // namespace

TEST(Presets, AreTheSevenOfTheTableInItsOrder) {
    const Result<std::span<const Preset>> presets = CityGrammar::Presets();
    ASSERT_TRUE(presets.has_value()) << presets.error().mMessage;
    const std::vector<Preset> table = TheTable();
    ASSERT_EQ(presets->size(), table.size());
    for (std::size_t i = 0; i < table.size(); ++i) {
        SCOPED_TRACE(table[i].mTitle);
        const Preset& preset = (*presets)[i];
        EXPECT_EQ(preset.mTitle, table[i].mTitle);
        ExpectSameSettings(preset.mSettings, table[i].mSettings);
        EXPECT_EQ(preset.mSettings.mRegion, Region::CentreAndSouth);
    }
}

TEST(Presets, EachIsAllowedByTheBuiltInRuleFiles) {
    const std::vector<std::string_view> texts = BuiltInTexts();
    const Result<std::vector<RuleFile>> files = CityGrammar::Detail::ReadRuleFiles(texts);
    ASSERT_TRUE(files.has_value());
    const Result<std::span<const Preset>> presets = CityGrammar::Presets();
    ASSERT_TRUE(presets.has_value()) << presets.error().mMessage;
    std::size_t checked = 0;
    for (const Preset& preset : *presets) {
        const Result<std::vector<ResolvedPhase>> phases =
            CityGrammar::Detail::ResolvePhases(preset.mSettings, *files);
        EXPECT_TRUE(phases.has_value())
            << preset.mTitle << ": " << phases.error().mKeyPath << ": " << phases.error().mMessage;
        if (phases.has_value()) {
            EXPECT_EQ(phases->size(), preset.mSettings.mPhases.size()) << preset.mTitle;
            ++checked;
        }
    }
    EXPECT_EQ(checked, 7U);
}

// The first Preset has the settings of example 1 of tests/examples/, so it makes its Layout, whose
// fingerprint stands beside it.
TEST(Presets, TheFirstMakesTheLayoutOfExampleOne) {
    const std::optional<std::string> fingerprint =
        ReadText(std::filesystem::path(CITY_GRAMMAR_TEST_EXAMPLES) / "example-1.fingerprint");
    ASSERT_TRUE(fingerprint.has_value());
    const Result<std::span<const Preset>> presets = CityGrammar::Presets();
    ASSERT_TRUE(presets.has_value()) << presets.error().mMessage;
    const Preset& first = presets->front();
    const Result<Settlement> made =
        CityGrammar::MakeSettlement(first.mSettings, BuiltInTexts(), nullptr, nullptr);
    ASSERT_TRUE(made.has_value()) << made.error().mMessage;
    EXPECT_EQ(std::format("{:016x}\n",
                          CityGrammar::Detail::HashLayout(CityGrammar::Detail::LayoutOf(*made))),
              *fingerprint);
}

TEST(Presets, AreReadOnceAndStayTheSame) {
    const Result<std::span<const Preset>> first = CityGrammar::Presets();
    const Result<std::span<const Preset>> second = CityGrammar::Presets();
    ASSERT_TRUE(first.has_value()) << first.error().mMessage;
    ASSERT_TRUE(second.has_value()) << second.error().mMessage;
    EXPECT_EQ(first->data(), second->data());
}

TEST(Presets, ReadsTheTitleAndTheSettings) {
    const Result<Preset> read =
        ReadPreset(WithTitle("title = \"Dorf am Bach, über 20\"\n"), kVersion);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage;
    EXPECT_EQ(read->mTitle, "Dorf am Bach, über 20");
    ExpectSameSettings(read->mSettings, {.mSeed = 1, .mPhases = {Phase("Pre-industrial", 20)}});
}

TEST(Presets, ReportsATitleThatIsMissingOrEmpty) {
    ExpectMistake(WithTitle(""), 1, 1, "title",
                  "a Preset needs a `title`, the name it is listed by");
    ExpectMistake(WithTitle("title = \"\"\n"), 3, 9, "title",
                  "the `title` of a Preset may not be empty");
    ExpectMistake(WithTitle("title = 3\n"), 3, 9, "title", "`title` must be a text in quotes");
    // A misspelt title is named with a suggestion, rather than as missing.
    ExpectMistake(WithTitle("tilte = \"Village\"\n"), 3, 1, "tilte",
                  "no key called `tilte`. Did you mean `title`?");
}

TEST(Presets, ReportsATitleOfMoreThanSixtyCharacters) {
    // Characters, not bytes: ü has two bytes.
    const std::string sixty = std::string(59, 'a') + "ü";
    EXPECT_TRUE(ReadPreset(WithTitle(std::format("title = \"{}\"\n", sixty)), kVersion));
    ExpectMistake(WithTitle(std::format("title = \"{}a\"\n", sixty)), 3, 9, "title",
                  "the `title` of a Preset has at most 60 characters, not 61");
}

TEST(Presets, ReportsRuleFiles) {
    ExpectMistake(WithTitle("title = \"Village\"\n") +
                      "\n[[rule_files]]\nera = \"Pre-industrial\"\ntext = \"\"\n",
                  10, 1, "rule_files",
                  "a Preset holds no rules, so it has no `[[rule_files]]`: the Rule Files in use "
                  "apply to it");
}

TEST(Presets, ReportsOtherMistakesAsASettlementFileDoes) {
    ExpectMistake(std::format("{}title = \"Village\"\nseed = -1\n\n[[phases]]\nera = \"a\"\n"
                              "main_buildings = 20\n",
                              kTop),
                  4, 8, "seed", "`seed` must be a whole number from 0 to 9223372036854775807");
}

TEST(Presets, ASettlementFileStillRefusesATitle) {
    const Result<SettlementFile> read =
        ReadSettlementFile(WithTitle("title = \"Village\"\n"), kVersion);
    ASSERT_FALSE(read.has_value());
    EXPECT_EQ(read.error().mCode, ErrorCode::SettlementFileInvalid);
    EXPECT_EQ(read.error().mKeyPath, "title");
    EXPECT_EQ(read.error().mLine, 3);
    EXPECT_EQ(read.error().mMessage, "no key called `title`");
}
