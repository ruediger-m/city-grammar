#include "Layout/LayoutHash.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// A Settlement refuses a Rule File that one of its Phases uses and that isn't complete (#374), with
// the mistake that CheckRuleFile gives, before any step runs.

using CityGrammar::BuiltInRuleFile;
using CityGrammar::CheckedRuleFile;
using CityGrammar::CheckRuleFile;
using CityGrammar::Error;
using CityGrammar::ErrorCode;
using CityGrammar::LogSource;
using CityGrammar::MakeSettlement;
using CityGrammar::PhaseSettings;
using CityGrammar::Progress;
using CityGrammar::Rank;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::SettlementSettings;
using CityGrammar::Detail::HashLayout;
using CityGrammar::Detail::LayoutOf;
using CityGrammar::Testing::RecordingLogSink;
using RuleFileChecks::ReadTestRules;

namespace {

// The texts of the Rule Files that ship, in their order.
std::vector<std::string_view> BuiltInTexts() {
    std::vector<std::string_view> texts;
    for (const BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }
    return texts;
}

// The place among BuiltInTexts() of the Rule File that ships for `era`. Fails the test when none
// does.
std::size_t PlaceOf(std::string_view era) {
    const std::span<const BuiltInRuleFile> files = CityGrammar::BuiltInRuleFiles();
    for (std::size_t place = 0; place < files.size(); ++place) {
        if (files[place].mEra == era) {
            return place;
        }
    }
    ADD_FAILURE() << "no built-in Rule File of the Era " << era;
    return 0;
}

// `text` without what stands from the first `from` up to, but not with, the first `until` after
// it. Fails the test when either doesn't stand in it.
std::string Cut(std::string_view text, std::string_view from, std::string_view until) {
    const std::size_t start = text.find(from);
    EXPECT_NE(start, std::string_view::npos) << from;
    const std::size_t end = start == std::string_view::npos ? start : text.find(until, start);
    EXPECT_NE(end, std::string_view::npos) << until;
    if (end == std::string_view::npos) {
        return std::string(text);
    }
    return std::string(text.substr(0, start)) + std::string(text.substr(end));
}

// `text` without every line that starts with `start`. Fails the test when none does.
std::string WithoutLines(std::string_view text, std::string_view start) {
    std::string result;
    std::size_t removed = 0;
    std::size_t at = 0;
    while (at < text.size()) {
        const std::size_t end = std::min(text.find('\n', at), text.size() - 1) + 1;
        const std::string_view line = text.substr(at, end - at);
        if (line.starts_with(start)) {
            ++removed;
        } else {
            result += line;
        }
        at = end;
    }
    EXPECT_GT(removed, 0U) << start;
    return result;
}

// A village of 150 Main Buildings, the one Phase of the Era Pre-industrial.
SettlementSettings Village() {
    return {.mSeed = 1,
            .mPhases = {PhaseSettings{.mEra = "Pre-industrial", .mMainBuildings = 150}}};
}

// A grown town of 130 Main Buildings and a second Phase of 140 of the Gründerzeit.
SettlementSettings TownAndGruenderzeit() {
    return {.mSeed = 1,
            .mPhases = {PhaseSettings{.mEra = "Pre-industrial",
                                      .mMainBuildings = 130,
                                      .mDistrictKind = "grown_town",
                                      .mRank = Rank::SmallTown},
                        PhaseSettings{.mEra = "Gründerzeit", .mMainBuildings = 140}}};
}

// One thing left out of a Rule File that ships.
struct Lacking {
    std::string mWhat;
    std::string mText;
};

// Makes a Settlement of `settings` with `texts` and expects it refused for the mistake that
// CheckRuleFile finds in texts[place], with that place, and without a step heard or a Phase made.
void ExpectRefused(const SettlementSettings& settings, const std::vector<std::string_view>& texts,
                   std::size_t place) {
    ASSERT_LT(place, texts.size());
    ASSERT_TRUE(CityGrammar::Detail::ReadRuleFile(texts[place]).has_value());
    const Result<CheckedRuleFile> checked = CheckRuleFile(texts[place]);
    ASSERT_FALSE(checked.has_value());
    const Error& expected = checked.error();
    ASSERT_EQ(expected.mCode, ErrorCode::RuleFileInvalid);
    ASSERT_GT(expected.mLine, 0);

    std::vector<Progress> heard;
    const auto progress = [&heard](const Progress& step) {
        heard.push_back(step);
    };
    RecordingLogSink sink;
    const Result<Settlement> made = MakeSettlement(settings, texts, nullptr, &sink, progress);
    ASSERT_FALSE(made.has_value());
    const Error& error = made.error();
    EXPECT_EQ(error.mCode, ErrorCode::RuleFileInvalid);
    EXPECT_EQ(error.mMessage, expected.mMessage);
    EXPECT_EQ(error.mLine, expected.mLine);
    EXPECT_EQ(error.mColumn, expected.mColumn);
    EXPECT_EQ(error.mKeyPath, expected.mKeyPath);
    EXPECT_EQ(error.mRuleFile, place);
    EXPECT_TRUE(heard.empty()) << heard.size() << " steps heard";
    EXPECT_TRUE(sink.RecordsFrom(LogSource::Settlement).empty());
}

} // namespace

TEST(IncompleteRuleFile, IsRefusedWithTheMistakeOfCheckRuleFileForEachThingLeftOut) {
    const std::size_t place = PlaceOf("Pre-industrial");
    const std::string text(BuiltInTexts().at(place));
    // The village comes first in the file, so what it lacks is the first mistake.
    const std::vector<Lacking> cases = {
        {"streets", Cut(text, "[village.streets]\n", "[village.lots]\n")},
        {"lots", Cut(text, "[village.lots]\n", "[village.placement]\n")},
        {"storeys", Cut(text, "storeys    = [", "roof       = ")},
        {"the rule Lot", Cut(text, "Lot = [\n  { when = \"lot.amenity is church\"", "YardRow = [")},
        {"the count for Growth", WithoutLines(text, "main_buildings_per_100_m = 2.75")},
        {"every belongs", WithoutLines(text, "belongs = ")},
        {"a value of a technique", WithoutLines(text, "lane = 9\n")},
    };
    for (const Lacking& lacking : cases) {
        SCOPED_TRACE(lacking.mWhat);
        std::vector<std::string_view> texts = BuiltInTexts();
        texts[place] = lacking.mText;
        ASSERT_NO_FATAL_FAILURE(ExpectRefused(Village(), texts, place));
    }
}

TEST(IncompleteRuleFile, OfASecondPhaseIsRefusedBeforeTheFirstPhaseIsMade) {
    const std::size_t place = PlaceOf("Gründerzeit");
    const std::string text(BuiltInTexts().at(place));
    const std::vector<Lacking> cases = {
        {"the count for Growth", WithoutLines(text, "main_buildings_per_100_m = 4.3")},
        {"a value of a technique", Cut(text, "depth = 60\n", "short_side_depth = 30\n")},
    };
    for (const Lacking& lacking : cases) {
        SCOPED_TRACE(lacking.mWhat);
        std::vector<std::string_view> texts = BuiltInTexts();
        texts[place] = lacking.mText;
        ASSERT_NO_FATAL_FAILURE(ExpectRefused(TownAndGruenderzeit(), texts, place));
    }
}

TEST(IncompleteRuleFile, OfTheEarliestPhaseCountsFirst) {
    const std::size_t first = PlaceOf("Pre-industrial");
    const std::size_t second = PlaceOf("Gründerzeit");
    std::vector<std::string_view> texts = BuiltInTexts();
    const std::string lackingFirst =
        WithoutLines(texts.at(first), "main_buildings_per_100_m = 7.5");
    const std::string lackingSecond =
        WithoutLines(texts.at(second), "main_buildings_per_100_m = 4.3");
    texts[first] = lackingFirst;
    texts[second] = lackingSecond;
    ASSERT_NO_FATAL_FAILURE(ExpectRefused(TownAndGruenderzeit(), texts, first));
}

TEST(IncompleteRuleFile, OfAnEraThatNoPhaseUsesChangesNothing) {
    const std::size_t place = PlaceOf("Gründerzeit");
    std::vector<std::string_view> texts = BuiltInTexts();
    const Result<Settlement> complete = MakeSettlement(Village(), texts, nullptr, nullptr);
    ASSERT_TRUE(complete.has_value()) << complete.error().mMessage;

    const std::string lacking = WithoutLines(texts.at(place), "main_buildings_per_100_m = 4.3");
    ASSERT_FALSE(CheckRuleFile(lacking).has_value());
    texts[place] = lacking;
    const Result<Settlement> made = MakeSettlement(Village(), texts, nullptr, nullptr);
    ASSERT_TRUE(made.has_value()) << made.error().mMessage;
    EXPECT_EQ(HashLayout(LayoutOf(*made)), HashLayout(LayoutOf(*complete)));
}

TEST(IncompleteRuleFile, ComesAfterAMistakeInTheLanguageOfAnotherRuleFile) {
    // The incomplete file is that of the first Phase, and the broken one that of the second, so
    // reading all files comes before checking any.
    const std::size_t first = PlaceOf("Pre-industrial");
    const std::size_t second = PlaceOf("Gründerzeit");
    std::vector<std::string_view> texts = BuiltInTexts();
    const std::string lacking = WithoutLines(texts.at(first), "main_buildings_per_100_m = 7.5");
    ASSERT_FALSE(CheckRuleFile(lacking).has_value());
    const std::string broken = std::string(texts.at(second)) + "\n[tenements\n";
    const Result<CityGrammar::Detail::RuleFile> read = CityGrammar::Detail::ReadRuleFile(broken);
    ASSERT_FALSE(read.has_value());
    texts[first] = lacking;
    texts[second] = broken;

    const Result<Settlement> made = MakeSettlement(TownAndGruenderzeit(), texts, nullptr, nullptr);
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error().mCode, ErrorCode::RuleFileInvalid);
    EXPECT_EQ(made.error().mMessage, read.error().mMessage);
    EXPECT_EQ(made.error().mLine, read.error().mLine);
    EXPECT_EQ(made.error().mRuleFile, second);
}

TEST(IncompleteRuleFile, NoneOfTheCompleteRuleFilesIsRefused) {
    // The three that ship, each by a Phase that uses it, and the two made-up ones of the 1950s.
    std::vector<std::pair<SettlementSettings, std::vector<std::string>>> cases;
    cases.emplace_back(Village(), std::vector<std::string>{});
    cases.emplace_back(TownAndGruenderzeit(), std::vector<std::string>{});
    SettlementSettings edge = Village();
    edge.mPhases.front().mDistrictKind = "village";
    edge.mPhases.push_back(PhaseSettings{
        .mEra = "Contemporary", .mMainBuildings = 100, .mDistrictKind = "village_edge"});
    cases.emplace_back(std::move(edge), std::vector<std::string>{});
    const SettlementSettings fifties = {
        .mSeed = 1,
        .mPhases = {
            PhaseSettings{.mEra = "1950s", .mMainBuildings = 100, .mDistrictKind = "housing"}}};
    // fifties.toml counts its Main Buildings by the hectare only, so it grows after a first Phase.
    SettlementSettings afterTown = TownAndGruenderzeit();
    afterTown.mPhases.back() =
        PhaseSettings{.mEra = "1950s", .mMainBuildings = 300, .mDistrictKind = "housing"};
    cases.emplace_back(std::move(afterTown),
                       std::vector<std::string>{ReadTestRules("fifties.toml")});
    cases.emplace_back(fifties, std::vector<std::string>{ReadTestRules("fifties_grid.toml")});
    for (const auto& [settings, own] : cases) {
        std::vector<std::string_view> texts = BuiltInTexts();
        texts.insert(texts.end(), own.begin(), own.end());
        SCOPED_TRACE(settings.mPhases.back().mEra + (own.empty() ? "" : ", a file of the tests"));
        for (const std::string_view text : texts) {
            const Result<CheckedRuleFile> checked = CheckRuleFile(text);
            EXPECT_TRUE(checked.has_value()) << checked.error().mMessage;
        }
        const Result<Settlement> made = MakeSettlement(settings, texts, nullptr, nullptr);
        EXPECT_TRUE(made.has_value()) << made.error().mMessage;
    }
}
