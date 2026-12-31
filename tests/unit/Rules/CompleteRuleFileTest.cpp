#include "Rules/CompleteRuleFile.hpp"

#include "Blocks/Blocks.hpp"
#include "Growth/CentreForms.hpp"
#include "Growth/Growth.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LotsFacts.hpp"
#include "Lots/Lots.hpp"
#include "Rules/RuleFile.hpp"
#include "Rules/Techniques.hpp"
#include "unit/Blocks/BentNet.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// Whether a Rule File that can be read is also complete, by the table of techniques.

using CityGrammar::Error;
using CityGrammar::ErrorCode;
using CityGrammar::Rank;
using CityGrammar::Result;
using CityGrammar::Detail::AddLots;
using CityGrammar::Detail::CheckComplete;
using CityGrammar::Detail::DistrictKind;
using CityGrammar::Detail::FindCentreForm;
using CityGrammar::Detail::FindTechnique;
using CityGrammar::Detail::FindTechniqueKey;
using CityGrammar::Detail::GrowFirstPhase;
using CityGrammar::Detail::GrowthChoice;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::PhaseFacts;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::ResolvedPhase;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::TechniqueDefinition;
using CityGrammar::Detail::TechniqueKey;
using CityGrammar::Detail::Techniques;
using CityGrammar::Detail::TechniqueTable;
using CityGrammar::Detail::TechniqueValueKind;
using RuleFileChecks::BuiltInOfEra;
using RuleFileChecks::ReadBuiltIn;
using RuleFileChecks::ReadTestRules;
using RuleFileChecks::ReplaceOnce;

namespace {

// Where a mistake stands, both counted from 1.
struct Where {
    std::int32_t mLine = 0;
    std::int32_t mColumn = 0;
};

// Where the first `needle` in `text` starts, moved `right` characters to the right. The lines
// before it may hold any UTF-8, its own line only ASCII. Fails the test when `text` lacks it.
Where Find(std::string_view text, std::string_view needle, std::int32_t right = 0) {
    const std::size_t at = text.find(needle);
    EXPECT_NE(at, std::string_view::npos) << needle;
    if (at == std::string_view::npos) {
        return {};
    }
    const std::size_t lineStart =
        text.rfind('\n', at) == std::string_view::npos ? 0 : text.rfind('\n', at) + 1;
    return {.mLine = static_cast<std::int32_t>(std::ranges::count(text.substr(0, at), '\n')) + 1,
            .mColumn = static_cast<std::int32_t>(at - lineStart) + 1 + right};
}

std::string Replaced(std::string text, std::string_view from, std::string_view to) {
    ReplaceOnce(text, from, to);
    return text;
}

// `text` without the line of `key` in the table that starts with `header`.
std::string WithoutKey(std::string text, std::string_view header, std::string_view key) {
    const std::size_t table = text.find(header);
    EXPECT_NE(table, std::string::npos) << header;
    const std::size_t line =
        table == std::string::npos ? table : text.find(std::format("\n{} =", key), table);
    EXPECT_NE(line, std::string::npos) << key;
    if (line != std::string::npos) {
        const std::size_t end = text.find('\n', line + 1);
        text.erase(line + 1, end - line);
    }
    return text;
}

std::optional<RuleFile> Read(std::string_view text) {
    const Result<RuleFile> read = ReadRuleFile(text);
    if (!read.has_value()) {
        ADD_FAILURE() << "ReadRuleFile: " << read.error().mMessage << " at " << read.error().mLine
                      << ":" << read.error().mColumn << ", " << read.error().mKeyPath;
        return std::nullopt;
    }
    return read.value();
}

std::string Describe(const Error& error) {
    return std::format("{} at {}:{}, {}", error.mMessage, error.mLine, error.mColumn,
                       error.mKeyPath);
}

// Checks that `text` can be read and is complete.
void ExpectComplete(std::string_view text) {
    const std::optional<RuleFile> file = Read(text);
    ASSERT_TRUE(file.has_value());
    const Result<void> complete = CheckComplete(*file);
    EXPECT_TRUE(complete.has_value()) << Describe(complete.error());
}

// Checks that `text` can be read, and that CheckComplete finds the mistake `message`, or one that
// holds it, at `where` under `path`.
void ExpectIncomplete(std::string_view text, Where where, std::string_view path,
                      std::string_view message) {
    const std::optional<RuleFile> file = Read(text);
    ASSERT_TRUE(file.has_value());
    const Result<void> complete = CheckComplete(*file);
    ASSERT_FALSE(complete.has_value());
    const Error& error = complete.error();
    EXPECT_EQ(error.mCode, ErrorCode::RuleFileInvalid);
    EXPECT_NE(error.mMessage.find(message), std::string::npos) << Describe(error);
    EXPECT_EQ(error.mKeyPath, path) << Describe(error);
    EXPECT_EQ(error.mLine, where.mLine) << Describe(error);
    EXPECT_EQ(error.mColumn, where.mColumn) << Describe(error);
}

// The shortest complete Rule File, tests/rules/fifties.toml, and the parts that the tests change.
std::string Fifties() {
    return ReadTestRules("fifties.toml");
}
constexpr std::string_view kFiftiesStreets = "technique = \"plain_rows\"\nstreet = 9\n"
                                             "main_street = 14\nblock_length = \"row_length\"\n";
constexpr std::string_view kFiftiesLots =
    "technique = \"strips\"\nwidth = 14\ndepth = 32\nleftover = \"green\"\n";
constexpr std::string_view kFiftiesFit = "main_buildings_per_hectare = 30";
constexpr std::string_view kPer100M = "main_buildings_per_100_m = 5";

// The file with grown lanes round a crossing as its streets.
std::string FiftiesWithLanes() {
    return Replaced(Replaced(Fifties(), kFiftiesStreets,
                             "technique = \"grown_lanes\"\ncentre = \"crossing\"\n"
                             "main_street = 12\nlane = 7\njunctions = 50\n"),
                    kFiftiesFit, kPer100M);
}

// The file with the choice `choice` per District.
std::string FiftiesWithChoice(std::string_view text, std::string_view choice) {
    return Replaced(std::string(text), "[housing.placement]",
                    std::format("[housing.choices]\n{}\n\n[housing.placement]", choice));
}

TEST(CompleteRuleFile, PassesTheRuleFilesThatShip) {
    ASSERT_EQ(CityGrammar::BuiltInRuleFiles().size(), 3U);
    for (const CityGrammar::BuiltInRuleFile& builtIn : CityGrammar::BuiltInRuleFiles()) {
        SCOPED_TRACE(builtIn.mEra);
        const std::optional<RuleFile> file = ReadBuiltIn(builtIn);
        ASSERT_TRUE(file.has_value());
        const Result<void> complete = CheckComplete(*file);
        EXPECT_TRUE(complete.has_value()) << Describe(complete.error());
    }
}

TEST(CompleteRuleFile, PassesTheShortestFileThatCanWork) {
    const std::string text = Fifties();
    EXPECT_EQ(std::ranges::count(text, '\n'), 26);
    ExpectComplete(text);
}

TEST(CompleteRuleFile, GivesTheExpectedMistakeInTheTestFilesThatArentComplete) {
    struct Expected {
        std::string_view mName;
        std::string_view mAt;
        std::string_view mPath;
        std::string_view mMessage;
    };
    // None of the older files gives any District Kind a share. The example has one, but no
    // `streets`.
    const std::vector<Expected> cases = {
        {"amenities.toml", "tenements]", "tenements.belongs", "no District Kind has a `belongs`"},
        {"buildings.toml", "tenements]", "tenements.belongs", "no District Kind has a `belongs`"},
        {"contemporary.toml", "apartments]", "apartments.belongs",
         "no District Kind has a `belongs`"},
        {"example.toml", "tenements]", "tenements.streets",
         "the District Kind `tenements` has no `streets`"},
        {"gruenderzeit.toml", "tenements]", "tenements.belongs",
         "no District Kind has a `belongs`"},
        {"pre_industrial.toml", "village.", "village.belongs", "no District Kind has a `belongs`"},
    };
    for (const Expected& expected : cases) {
        SCOPED_TRACE(expected.mName);
        const std::string text = ReadTestRules(expected.mName);
        ExpectIncomplete(text, Find(text, expected.mAt), expected.mPath, expected.mMessage);
    }
}

// A file with one mistake, and the mistake that CheckComplete finds in it.
struct WrongFile {
    std::string mText;
    // The text that the mistake stands at, and how many characters to the right of its start.
    std::string_view mAt;
    std::int32_t mRight;
    std::string_view mPath;
    std::string_view mMessage;
};

TEST(CompleteRuleFile, FindsEachKindOfMistake) {
    const std::string fifties = Fifties();
    const std::string lanes = FiftiesWithLanes();
    const std::string sizes = FiftiesWithChoice(
        fifties, "size = { per = \"district\", from = \"50%: wide | 50%: narrow\" }");
    const std::string widths =
        FiftiesWithChoice(fifties, "size = { per = \"district\", from = \"50%: 0 | 50%: 9\" }");
    const std::string halves =
        FiftiesWithChoice(fifties, "size = { per = \"district\", from = \"50%: 2 | 50%: 2.5\" }");
    const std::string forms =
        FiftiesWithChoice(lanes, "form = { per = \"district\", from = \"50%: 6 | 50%: 7\" }");
    const std::vector<WrongFile> cases = {
        // 1. No District Kind, or none that belongs anywhere.
        {"format = 1\nera = \"1950s\"\n", "format", 0, "", "the file has no District Kind"},
        {Replaced(fifties, "belongs = [ { when = \"phase.main_buildings > 0\", share = 100 } ]",
                  "belongs = []"),
         "housing]", 0, "housing.belongs",
         "no District Kind has a `belongs` that isn't empty, so no Phase can use one"},
        // 2. Streets and lots, each with a technique of one plain word that exists there.
        {Replaced(fifties, std::format("[housing.streets]\n{}\n", kFiftiesStreets), ""), "housing]",
         0, "housing.streets",
         "the District Kind `housing` has no `streets`, which says how its streets are laid out"},
        {Replaced(fifties, std::format("[housing.lots]\n{}\n", kFiftiesLots), ""), "housing]", 0,
         "housing.lots",
         "the District Kind `housing` has no `lots`, which says how its Blocks are cut into Lots"},
        {Replaced(fifties, "technique = \"plain_rows\"\n", ""), "housing]", 0,
         "housing.streets.technique",
         "the `streets` of `housing` name no `technique`, such as `technique = \"grown_lanes\"`"},
        {FiftiesWithChoice(Replaced(fifties, "\"plain_rows\"", "\"layout\""),
                           "layout = { per = \"district\", from = \"50%: plain_rows | 50%: "
                           "cut_in_two\" }"),
         "technique = \"layout\"", 0, "housing.streets.technique",
         "`technique` is one plain word, such as `grown_lanes`, not a choice or a list of cases"},
        {Replaced(fifties, "technique = \"plain_rows\"",
                  "technique = [ { when = \"rank is village\", do = \"plain_rows\" }, "
                  "{ do = \"cut_in_two\" } ]"),
         "technique = [", 0, "housing.streets.technique",
         "`technique` is one plain word, such as `grown_lanes`, not a choice or a list of cases"},
        {Replaced(fifties, "\"plain_rows\"", "\"plain_row\""), "plain_row", 0,
         "housing.streets.technique",
         "no technique of `streets` called `plain_row`: it is `grown_lanes`, `parallel_streets`, "
         "`grids_between_main_streets`, `cut_in_two` or `plain_rows`. Did you mean "
         "`plain_rows`?"},
        {Replaced(fifties, "\"plain_rows\"", "\"strips\""), "strips", 0,
         "housing.streets.technique", "`strips` is a technique of `lots`, not of `streets`"},
        // 3. Only the keys that the technique has, and all that it needs.
        {Replaced(fifties, "main_street = 14\n", "main_street = 14\nmain_stret = 14\n"),
         "main_stret", 0, "housing.streets.main_stret",
         "the technique `plain_rows` takes no `main_stret`. Did you mean `main_street`?"},
        {Replaced(fifties, "leftover = \"green\"\n", "leftover = \"green\"\nfront = 3\n"),
         "front = 3", 0, "housing.lots.front",
         "the technique `strips` takes no `front`: it takes `width`, `depth`, `corner_width`"},
        {Replaced(fifties, "main_street = 14\n", ""), "technique = \"plain_rows\"", 0,
         "housing.streets.main_street",
         "the `streets` of `housing` lack `main_street`, which the technique `plain_rows` needs: "
         "a number above 0"},
        {Replaced(fifties, "depth = 32\n", "depth = 32\nsemi_detached = 10\n"), "semi_detached", 0,
         "housing.lots.semi_detached",
         "`semi_detached` goes together with `semi_detached_share`, which the `lots` of `housing` "
         "lack"},
        {Replaced(fifties, "depth = 32\n", "depth = 32\nsmall_apartment_building = 27\n"),
         "small_apartment_building", 0, "housing.lots.small_apartment_building",
         "`small_apartment_building` goes together with `semi_detached`, which the `lots` of "
         "`housing` lack"},
        {Replaced(fifties, "depth = 32\n", "depth = 32\nleast_depth = 15.5\n"), "least_depth", 0,
         "housing.lots.least_depth",
         "`least_depth` goes together with `semi_detached`, which the `lots` of `housing` lack"},
        {Replaced(fifties, "depth = 32\n",
                  "depth = 32\nsemi_detached = 10\nsemi_detached_share = 22\nrun = 4\n"),
         "run = 4", 0, "housing.lots.run",
         "`run` can't go with `semi_detached`, which the `lots` of `housing` have too: leave one "
         "of them out"},
        {Replaced(fifties, "depth = 32\n",
                  "depth = 32\ncorner_width = 20\nsemi_detached = 10\nsemi_detached_share = 22\n"),
         "corner_width", 0, "housing.lots.corner_width",
         "`corner_width` can't go with `semi_detached`, which the `lots` of `housing` have too"},
        // 4. Values of the right kind.
        {Replaced(fifties, "leftover = \"green\"",
                  "leftover = [ { when = \"rank is village\", do = \"green\" }, "
                  "{ do = \"cut\" } ]"),
         "leftover = [", 0, "housing.lots.leftover",
         "`leftover` is one plain word, `green`, `join` or `cut`, not a choice or a list of "
         "cases"},
        {Replaced(fifties, "width = 14", "width = \"row_lenght\""), "row_lenght", 0,
         "housing.lots.width",
         "`width` is a number above 0, and `row_lenght` is no Slider or choice. Did you mean "
         "`row_length`?"},
        {Replaced(lanes, "\"crossing\"", "\"crosing\""), "crosing", 0, "housing.streets.centre",
         "`centre` is one of `green`, `road`, `crossing` or `market`, not `crosing`. Did you mean "
         "`crossing`?"},
        {Replaced(lanes, "\"crossing\"", "\"2 * 3\""), "2 * 3", 0, "housing.streets.centre",
         "`centre` is one of `green`, `road`, `crossing` or `market`, not a calculation"},
        {Replaced(lanes, "\"crossing\"", "\"row_length\""), "row_length\"", 0,
         "housing.streets.centre",
         "`centre` is one of `green`, `road`, `crossing` or `market`, and the Slider "
         "`row_length` gives a number"},
        {Replaced(lanes, "centre = \"crossing\"", "centre = 3"), "centre = 3", 9,
         "housing.streets.centre",
         "`centre` is one of `green`, `road`, `crossing` or `market`, not a number"},
        {Replaced(forms, "\"crossing\"\n", "\"form\"\n"), "\"form\"", 1, "housing.streets.centre",
         "the choice `form` can give 6, but `centre` is one of `green`, `road`, `crossing` or "
         "`market`, not a number"},
        {Replaced(sizes, "street = 9", "street = \"size\""), "\"size\"", 1,
         "housing.streets.street",
         "the choice `size` can give `wide`, but `street` is a number above 0"},
        {Replaced(widths, "street = 9", "street = \"size\""), "\"size\"", 1,
         "housing.streets.street",
         "the choice `size` can give 0, but `street` is a number above 0, not 0"},
        {Replaced(fifties, "depth = 32", "depth = 0"), "depth = 0", 8, "housing.lots.depth",
         "`depth` is a number above 0, not 0"},
        {Replaced(fifties, "depth = 32", "depth = \"0.5 - 0.5\""), "0.5 - 0.5", 0,
         "housing.lots.depth", ""},
        {Replaced(fifties, "depth = 32", "depth = 32\nvary = 120"), "vary = 120", 7,
         "housing.lots.vary", "`vary` is a percentage from 0 to 100, not 120"},
        {Replaced(fifties, "depth = 32", "depth = 32\nrun = 0.5"), "run = 0.5", 6,
         "housing.lots.run", "`run` is a whole number of at least 1, not 0.5"},
        {Replaced(fifties, "depth = 32", "depth = 32\nrun = 2.5"), "run = 2.5", 6,
         "housing.lots.run", "`run` is a whole number of at least 1, not 2.5"},
        {Replaced(halves, "depth = 32", "depth = 32\nrun = \"size\""), "\"size\"", 1,
         "housing.lots.run",
         "the choice `size` can give 2.5, but `run` is a whole number of at least 1, not 2.5"},
        {Replaced(fifties, "depth = 32", "depth = 32\nshort_side_depth = -1"),
         "short_side_depth = -1", 19, "housing.lots.short_side_depth",
         "`short_side_depth` is a number of at least 0, not -1"},
        {Replaced(fifties, "depth = 32", "depth = 32\nvary = \"row_length\""), "row_length\"\nl", 0,
         "housing.lots.vary",
         "`vary` is a percentage, so its Slider has to be one in percent, with `unit = \"%\"`, "
         "and `row_length` is in metres"},
        {Replaced(fifties, "width = 14",
                  "width = [ { when = \"rank is village\", do = 12 }, "
                  "{ do = -1 } ]"),
         "-1", 0, "housing.lots.width[1].do", "`width` is a number above 0, not -1"},
        // 5. Storeys, a rule `Lot`, and how many Main Buildings fit.
        {Replaced(fifties, "storeys = 3\n", ""), "housing]", 0, "housing.placement.storeys",
         "the District Kind `housing` has no `storeys` in `placement`"},
        {Replaced(fifties, "Lot = ", "Yard = "), "housing]", 0, "housing.placement.Lot",
         "the District Kind `housing` has no rule `Lot` in `placement`"},
        {Replaced(fifties, std::format("{}\n", kFiftiesFit), ""), "housing]", 0,
         "housing.main_buildings_per_100_m",
         "the District Kind `housing` doesn't say how many Main Buildings fit: it needs "
         "`main_buildings_per_100_m` or `main_buildings_per_hectare`"},
        {Replaced(lanes, kPer100M, kFiftiesFit), "housing]", 0, "housing.main_buildings_per_100_m",
         "the streets `grown_lanes` are laid out by their street front, so the District Kind "
         "`housing` needs `main_buildings_per_100_m`, not `main_buildings_per_hectare`"},
    };
    for (const WrongFile& wrong : cases) {
        SCOPED_TRACE(wrong.mText);
        // The calculation that gives 0 is no plain number, so it passes: what it gives only
        // comes up when a Settlement is made.
        if (wrong.mMessage.empty()) {
            ExpectComplete(wrong.mText);
            continue;
        }
        ExpectIncomplete(wrong.mText, Find(wrong.mText, wrong.mAt, wrong.mRight), wrong.mPath,
                         wrong.mMessage);
    }
}

TEST(CompleteRuleFile, GivesTheFirstOfSeveralMistakesInTheFile) {
    // A missing value counts at `technique`, which stands before the wrong one.
    const std::string text =
        Replaced(Replaced(Fifties(), "street = 9\n", ""), "depth = 32", "depth = 0");
    ExpectIncomplete(text, Find(text, "technique = \"plain_rows\""), "housing.streets.street",
                     "lack `street`");
    // Of two wrong values, the first.
    const std::string values =
        Replaced(Replaced(Fifties(), "width = 14", "width = 0"), "depth = 32", "depth = 0");
    ExpectIncomplete(values, Find(values, "width = 0", 8), "housing.lots.width",
                     "`width` is a number above 0, not 0");
}

// A complete `streets` or `lots` of one technique, and the keys it needs.
struct TechniqueCase {
    TechniqueTable mTable;
    std::string_view mValues;
    std::vector<std::string_view> mNeeded;
};

// The values of each technique, one per line after `technique`, as the shipped files and the
// specs give them. `strips` stands twice, for rows and for the village edge, because not all its
// values can stand together.
std::vector<TechniqueCase> TechniqueCases() {
    return {
        {TechniqueTable::Streets,
         "technique = \"grown_lanes\"\ncentre = \"crossing\"\nmain_street = 12\nlane = 7\n"
         "junctions = 50\nfollow_centre = 50\ndead_ends = 15\n",
         {"centre", "main_street", "lane", "junctions"}},
        {TechniqueTable::Streets,
         "technique = \"parallel_streets\"\nrows = 3\nrow_distance = 37\ncross_streets = 84\n"
         "main_street = 8\nlane = 6.2\n",
         {"rows", "row_distance", "cross_streets", "main_street", "lane"}},
        {TechniqueTable::Streets,
         "technique = \"grids_between_main_streets\"\nmain_street = 24\nblock_length = 140\n"
         "block_depth = 84\nside_street = 15\nwide_street = 20\n",
         {"main_street", "block_length", "block_depth", "side_street", "wide_street"}},
        {TechniqueTable::Streets,
         "technique = \"cut_in_two\"\nstreet = 15\nmain_street = 24\nfirst_streets = 21\n"
         "first_rounds = 2\ngreen_axis = 40\naxis_lean = 30\nblock_length = 98\n"
         "block_depth = 66\n",
         {"street", "main_street", "first_streets", "first_rounds", "green_axis", "axis_lean",
          "block_length", "block_depth"}},
        {TechniqueTable::Streets,
         "technique = \"plain_rows\"\nstreet = 8\nmain_street = 12\nblock_length = 125\n",
         {"street", "main_street", "block_length"}},
        {TechniqueTable::Lots,
         "technique = \"nearest_front\"\nwidth = 16\ndepth = 34\nvary = 20\ncorner_width = 15\n"
         "leftover = \"green\"\n",
         {"width", "depth", "leftover"}},
        {TechniqueTable::Lots,
         "technique = \"strips\"\nwidth = 18\ndepth = 60\ncorner_width = 20\nvary = 14\n"
         "run = 4\nshort_side_depth = 30\nleftover = \"green\"\n",
         {"width", "depth", "leftover"}},
        {TechniqueTable::Lots,
         "technique = \"strips\"\nwidth = 18\ndepth = 28\nvary = 13\nsemi_detached = 10\n"
         "semi_detached_share = 22\nsmall_apartment_building = 27\nleast_depth = 15.5\n"
         "short_side_depth = 0\n"
         "leftover = \"join\"\n",
         {"width", "depth", "leftover"}},
        {TechniqueTable::Lots, "technique = \"whole_block\"\n", {}},
    };
}

// The lines of `values`, each without its line break.
std::vector<std::string> Lines(std::string_view values) {
    std::vector<std::string> lines;
    for (std::size_t start = 0; start < values.size();) {
        const std::size_t end = values.find('\n', start);
        lines.emplace_back(values.substr(start, end - start));
        start = end + 1;
    }
    return lines;
}

// The fifties file with `values` as its streets or lots, and enough Main Buildings per 100 m for
// any technique.
std::string FiftiesWith(TechniqueTable table, std::string_view values) {
    return Replaced(Replaced(Fifties(),
                             table == TechniqueTable::Streets ? kFiftiesStreets : kFiftiesLots,
                             values),
                    kFiftiesFit, kPer100M);
}

TEST(CompleteRuleFile, CoversEveryTechniqueOfTheTableWithAllItsKeys) {
    const std::vector<TechniqueCase> cases = TechniqueCases();
    std::size_t covered = 0;
    for (const TechniqueDefinition& technique : Techniques()) {
        SCOPED_TRACE(technique.mName);
        // The keys of all cases of the technique together, each once.
        std::set<std::string> keys;
        for (const TechniqueCase& each : cases) {
            const std::vector<std::string> lines = Lines(each.mValues);
            if (lines.front() != std::format("technique = \"{}\"", technique.mName)) {
                continue;
            }
            ++covered;
            EXPECT_EQ(each.mTable, technique.mTable);
            for (std::size_t i = 1; i < lines.size(); ++i) {
                keys.insert(lines[i].substr(0, lines[i].find(' ')));
            }
        }
        std::set<std::string> table;
        for (const TechniqueKey& key : technique.mKeys) {
            EXPECT_TRUE(table.emplace(key.mKey).second) << key.mKey;
        }
        EXPECT_EQ(keys, table);
        // Each technique stands in the table once.
        EXPECT_EQ(FindTechnique(technique.mName), &technique);
    }
    // Every case names a technique of the table, and each technique has one, `strips` two.
    EXPECT_EQ(covered, cases.size());
    EXPECT_EQ(cases.size(), Techniques().size() + 1);
    EXPECT_EQ(FindTechnique("strip"), nullptr);
}

TEST(CompleteRuleFile, TakesAwayEachKeyOfEachTechniqueAndAddsOneItDoesntHave) {
    std::size_t needed = 0;
    for (const TechniqueCase& technique : TechniqueCases()) {
        const std::vector<std::string> lines = Lines(technique.mValues);
        const std::string_view table =
            technique.mTable == TechniqueTable::Streets ? "streets" : "lots";
        SCOPED_TRACE(lines.front());
        ExpectComplete(FiftiesWith(technique.mTable, technique.mValues));
        for (std::size_t drop = 1; drop < lines.size(); ++drop) {
            const std::string key = lines[drop].substr(0, lines[drop].find(' '));
            SCOPED_TRACE(key);
            std::string values;
            for (std::size_t i = 0; i < lines.size(); ++i) {
                values += i == drop ? std::string() : lines[i] + "\n";
            }
            const std::string text = FiftiesWith(technique.mTable, values);
            if (std::ranges::find(technique.mNeeded, key) != technique.mNeeded.end()) {
                ++needed;
                ExpectIncomplete(text, Find(text, lines.front()),
                                 std::format("housing.{}.{}", table, key),
                                 std::format("lack `{}`, which the technique", key));
            } else if (key == "semi_detached" || key == "semi_detached_share") {
                const std::string_view other =
                    key == "semi_detached" ? "semi_detached_share" : "semi_detached";
                const Where line = Find(text, std::format("\n{} =", other));
                ExpectIncomplete(text, {.mLine = line.mLine + 1, .mColumn = 1},
                                 std::format("housing.lots.{}", other),
                                 std::format("`{}` goes together with `{}`", other, key));
            } else {
                ExpectComplete(text);
            }
        }
        const std::string added =
            FiftiesWith(technique.mTable, std::format("{}made_up = 1\n", technique.mValues));
        ExpectIncomplete(added, Find(added, "made_up"), std::format("housing.{}.made_up", table),
                         "takes no `made_up`");
    }
    // Every key that a technique needs was taken away once in each of its cases.
    EXPECT_EQ(needed, 34U);
}

TEST(CompleteRuleFile, AsksForTheFormsOfTheCentreThatGrowthBuilds) {
    const TechniqueDefinition* lanes = FindTechnique("grown_lanes");
    ASSERT_NE(lanes, nullptr);
    const TechniqueKey* centre = FindTechniqueKey(*lanes, "centre");
    ASSERT_NE(centre, nullptr);
    ASSERT_EQ(centre->mKind, TechniqueValueKind::Word);
    EXPECT_EQ(centre->mWords.size(), 4U);
    for (const std::string_view word : centre->mWords) {
        EXPECT_TRUE(FindCentreForm(word).has_value()) << word;
    }
    EXPECT_FALSE(FindCentreForm("square").has_value());
}

// ---- The techniques that are built

// The shipped Gründerzeit file with `lots` as the lots of the tenements.
std::string TenementsWith(std::string_view lots) {
    const CityGrammar::BuiltInRuleFile* builtIn = BuiltInOfEra("Gründerzeit");
    std::string text = builtIn == nullptr ? std::string() : std::string(builtIn->mText);
    const std::size_t start = text.find("[tenements.lots]\n");
    const std::size_t end = text.find("\n[", start + 1);
    EXPECT_NE(start, std::string::npos);
    EXPECT_NE(end, std::string::npos);
    if (start != std::string::npos && end != std::string::npos) {
        text.replace(start, end - start, std::format("[tenements.lots]\n{}", lots));
    }
    return text;
}

// The mistake of AddLots on a bent net of tenements cut by `file`, or none.
std::optional<Error> AddLotsMistake(const RuleFile& file) {
    Layout layout = BentNet::District("Gründerzeit", "tenements", 0);
    const Result<void> added = AddLots(
        layout, 0, file, 7, PhaseFacts{.mRank = "big_city", .mMainBuildings = 2000.0}, nullptr);
    if (added.has_value()) {
        return std::nullopt;
    }
    return added.error();
}

TEST(CompleteRuleFile, AgreesWithAddLotsOnWhatTheBuiltTechniquesNeed) {
    // Each with `leftover = "green"`, the only one that AddLots builds.
    const std::vector<TechniqueCase> cases = {
        {TechniqueTable::Lots,
         "technique = \"nearest_front\"\nwidth = 18\ndepth = 60\nvary = 14\ncorner_width = 20\n"
         "leftover = \"green\"\n",
         {"width", "depth", "leftover"}},
        {TechniqueTable::Lots,
         "technique = \"strips\"\nwidth = 18\ndepth = 60\ncorner_width = 20\nvary = 14\n"
         "run = 4\nshort_side_depth = 30\nleftover = \"green\"\n",
         {"width", "depth", "leftover"}},
        {TechniqueTable::Lots, "technique = \"whole_block\"\n", {}},
    };
    std::size_t taken = 0;
    for (const TechniqueCase& technique : cases) {
        SCOPED_TRACE(technique.mValues);
        const std::optional<RuleFile> file = Read(TenementsWith(technique.mValues));
        ASSERT_TRUE(file.has_value());
        const Result<void> complete = CheckComplete(*file);
        EXPECT_TRUE(complete.has_value()) << Describe(complete.error());
        const std::optional<Error> added = AddLotsMistake(*file);
        EXPECT_FALSE(added.has_value()) << added->mMessage;
        for (const std::string_view key : technique.mNeeded) {
            SCOPED_TRACE(key);
            ++taken;
            const std::optional<RuleFile> without =
                Read(WithoutKey(TenementsWith(technique.mValues), "[tenements.lots]", key));
            ASSERT_TRUE(without.has_value());
            const Result<void> lacking = CheckComplete(*without);
            ASSERT_FALSE(lacking.has_value());
            EXPECT_EQ(lacking.error().mKeyPath, std::format("tenements.lots.{}", key));
            const std::optional<Error> mistake = AddLotsMistake(*without);
            ASSERT_TRUE(mistake.has_value());
            EXPECT_NE(mistake->mMessage.find(key), std::string::npos) << mistake->mMessage;
        }
    }
    EXPECT_EQ(taken, 6U);
    // AddLots reads `leftover` as one plain word only.
    const std::optional<RuleFile> listedLeftover =
        Read(TenementsWith("technique = \"strips\"\nwidth = 18\ndepth = 60\nleftover = [ { when = "
                           "\"rank is village\", do = \"green\" }, { do = \"green\" } ]\n"));
    ASSERT_TRUE(listedLeftover.has_value());
    const Result<void> listed = CheckComplete(*listedLeftover);
    ASSERT_FALSE(listed.has_value());
    EXPECT_EQ(listed.error().mKeyPath, "tenements.lots.leftover");
    const std::optional<Error> mistake = AddLotsMistake(*listedLeftover);
    ASSERT_TRUE(mistake.has_value());
    EXPECT_NE(mistake->mMessage.find("leftover"), std::string::npos) << mistake->mMessage;
    // Its runs are whole numbers.
    const std::optional<RuleFile> halfRun = Read(TenementsWith(
        "technique = \"strips\"\nwidth = 18\ndepth = 60\nrun = 2.5\nleftover = \"green\"\n"));
    ASSERT_TRUE(halfRun.has_value());
    const Result<void> half = CheckComplete(*halfRun);
    ASSERT_FALSE(half.has_value());
    EXPECT_EQ(half.error().mKeyPath, "tenements.lots.run");
    const std::optional<Error> runMistake = AddLotsMistake(*halfRun);
    ASSERT_TRUE(runMistake.has_value());
    EXPECT_NE(runMistake->mMessage.find("no whole number"), std::string::npos)
        << runMistake->mMessage;
}

// The phase of `kind` of the shipped Pre-industrial file, with `mainBuildings`.
ResolvedPhase PhaseOf(const RuleFile& file, std::string_view kind, std::int64_t mainBuildings) {
    const auto found = std::ranges::find(file.mDistrictKinds, kind, &DistrictKind::mName);
    EXPECT_NE(found, file.mDistrictKinds.end()) << kind;
    return {.mEra = file.mEra,
            .mRuleFile = 0,
            .mDistrictKind = static_cast<std::size_t>(found - file.mDistrictKinds.begin()),
            .mRank = Rank::SmallTown,
            .mMainBuildings = mainBuildings,
            .mSettlementMainBuildings = mainBuildings};
}

// The mistake of GrowFirstPhase for `kind` of `file`, or none.
std::optional<Error> GrowthMistake(const RuleFile& file, std::string_view kind) {
    Layout layout;
    const Result<GrowthChoice> grown =
        GrowFirstPhase(layout, PhaseOf(file, kind, kind == "planned_town" ? 130 : 80), file, 3);
    if (grown.has_value()) {
        return std::nullopt;
    }
    return grown.error();
}

TEST(CompleteRuleFile, AgreesWithGrowthOnWhatTheBuiltTechniquesNeed) {
    const CityGrammar::BuiltInRuleFile* builtIn = BuiltInOfEra("Pre-industrial");
    ASSERT_NE(builtIn, nullptr);
    const std::string text(builtIn->mText);
    struct Kind {
        std::string_view mName;
        std::string_view mHeader;
        std::vector<std::string_view> mNeeded;
    };
    // A grown town of the form `market` has lanes, so Growth reads all values of `grown_lanes`.
    const std::vector<Kind> kinds = {
        {"grown_town", "[grown_town.streets]", {"centre", "main_street", "lane", "junctions"}},
        {"planned_town",
         "[planned_town.streets]",
         {"rows", "row_distance", "cross_streets", "main_street", "lane"}},
    };
    std::size_t taken = 0;
    for (const Kind& kind : kinds) {
        SCOPED_TRACE(kind.mName);
        const std::optional<RuleFile> file = Read(text);
        ASSERT_TRUE(file.has_value());
        const Result<void> complete = CheckComplete(*file);
        EXPECT_TRUE(complete.has_value()) << Describe(complete.error());
        const std::optional<Error> grown = GrowthMistake(*file, kind.mName);
        EXPECT_FALSE(grown.has_value()) << grown->mMessage;
        for (const std::string_view key : kind.mNeeded) {
            SCOPED_TRACE(key);
            ++taken;
            const std::optional<RuleFile> without = Read(WithoutKey(text, kind.mHeader, key));
            ASSERT_TRUE(without.has_value());
            const Result<void> lacking = CheckComplete(*without);
            ASSERT_FALSE(lacking.has_value());
            EXPECT_EQ(lacking.error().mKeyPath, std::format("{}.streets.{}", kind.mName, key));
            const std::optional<Error> mistake = GrowthMistake(*without, kind.mName);
            ASSERT_TRUE(mistake.has_value());
            EXPECT_NE(mistake->mMessage.find(std::format("lack {}", key)), std::string::npos)
                << mistake->mMessage;
        }
    }
    EXPECT_EQ(taken, 9U);
    // The rows of parallel streets are a whole number.
    const std::optional<RuleFile> halfRows =
        Read(Replaced(WithoutKey(text, "[planned_town.streets]", "rows"),
                      "[planned_town.streets]\n", "[planned_town.streets]\nrows = 2.5\n"));
    ASSERT_TRUE(halfRows.has_value());
    const Result<void> half = CheckComplete(*halfRows);
    ASSERT_FALSE(half.has_value());
    EXPECT_EQ(half.error().mKeyPath, "planned_town.streets.rows");
    const std::optional<Error> mistake = GrowthMistake(*halfRows, "planned_town");
    ASSERT_TRUE(mistake.has_value());
    EXPECT_NE(mistake->mMessage.find("no whole number"), std::string::npos) << mistake->mMessage;
}

// ---- What a District Kind takes over

// The fifties file with a second District Kind, `terraces`, based on `housing`, which says
// `own` besides.
std::string WithTerraces(std::string_view text, std::string_view own) {
    return std::format("{}\n[terraces]\nbased_on = \"housing\"\n{}", text, own);
}

TEST(CompleteRuleFile, CountsWhatABasedOnTakesOverAsItsOwn) {
    ExpectComplete(WithTerraces(Fifties(), ""));
    // A mistake in the streets it takes over is reported once, where it stands.
    const std::string streets =
        WithTerraces(Replaced(Fifties(), "street = 9", "street = 0"), "belongs = []\n");
    ExpectIncomplete(streets, Find(streets, "street = 0", 9), "housing.streets.street",
                     "`street` is a number above 0, not 0");
    // So is one where it stands before its base.
    const std::string before =
        Replaced(Replaced(Fifties(), "street = 9", "street = 0"), "[housing]",
                 "[terraces]\nbased_on = \"housing\"\nbelongs = []\n\n[housing]");
    ExpectIncomplete(before, Find(before, "street = 0", 9), "housing.streets.street",
                     "`street` is a number above 0, not 0");
    // A missing technique or key of streets it takes over is the base's, at the base's name.
    const std::string noTechnique =
        Replaced(Replaced(Fifties(), "technique = \"plain_rows\"\n", ""), "[housing]",
                 "[terraces]\nbased_on = \"housing\"\nbelongs = []\n\n[housing]");
    ExpectIncomplete(noTechnique, Find(noTechnique, "housing]"), "housing.streets.technique",
                     "the `streets` of `housing` name no `technique`");
    const std::string noStreet =
        Replaced(Replaced(Fifties(), "street = 9\n", ""), "[housing]",
                 "[terraces]\nbased_on = \"housing\"\nbelongs = []\n\n[housing]");
    ExpectIncomplete(noStreet, Find(noStreet, "technique = \"plain_rows\""),
                     "housing.streets.street",
                     "the `streets` of `housing` lack `street`, which the technique `plain_rows` "
                     "needs");
    // Streets it takes over need what its own count of Main Buildings can't give.
    const std::string lanes = WithTerraces(Replaced(FiftiesWithLanes(), kPer100M, kFiftiesFit), "");
    ExpectIncomplete(lanes, Find(lanes, "housing]"), "housing.main_buildings_per_100_m",
                     "needs `main_buildings_per_100_m`, not `main_buildings_per_hectare`");
    const std::string ownStreets = WithTerraces(
        Fifties(),
        "[terraces.streets]\ntechnique = \"grown_lanes\"\ncentre = \"road\"\nmain_street = 12\n"
        "lane = 7\njunctions = 50\n");
    ExpectIncomplete(ownStreets, Find(ownStreets, "terraces]"), "terraces.main_buildings_per_100_m",
                     "the streets `grown_lanes` are laid out by their street front, so the "
                     "District Kind `terraces` needs `main_buildings_per_100_m`");
}

TEST(CompleteRuleFile, ChecksTheLotsThatABasedOnReplaces) {
    const std::string text = WithTerraces(
        Fifties(), "[terraces.lots]\ntechnique = \"nearest_front\"\nwidth = 8\ndepth = 30\n");
    ExpectIncomplete(text, Find(text, "technique = \"nearest_front\""), "terraces.lots.leftover",
                     "the `lots` of `terraces` lack `leftover`, which the technique "
                     "`nearest_front` needs: one of `green`, `join` or `cut`");
    ExpectComplete(Replaced(text, "depth = 30\n", "depth = 30\nleftover = \"cut\"\n"));
}

TEST(CompleteRuleFile, CountsAChoiceByAllItsResults) {
    const std::string lanes = FiftiesWithLanes();
    const std::string good = FiftiesWithChoice(
        Replaced(lanes, "\"crossing\"", "\"form\""),
        "form = { per = \"district\", from = \"34%: green | 33%: road | 33%: crossing\" }");
    ExpectComplete(good);
    const std::string wrong = Replaced(good, "33%: road", "33%: raod");
    ExpectIncomplete(wrong, Find(wrong, "\"form\"\n", 1), "housing.streets.centre",
                     "the choice `form` can give `raod`, but `centre` is one of `green`, `road`, "
                     "`crossing` or `market`. Did you mean `road`?");
    // A choice of numbers is a number.
    ExpectComplete(Replaced(
        FiftiesWithChoice(Fifties(), "size = { per = \"district\", from = \"50%: 8 | 50%: 9\" }"),
        "street = 9", "street = \"size\""));
}

TEST(CompleteRuleFile, TakesASliderInPercentForAPercentage) {
    const std::string text =
        Replaced(Replaced(Fifties(), "[sliders]\n",
                          "[sliders]\nlean = { value = 20, min = 0, max = 50, step = 5, unit = "
                          "\"%\", label = \"Lean\" }\n"),
                 "depth = 32", "depth = 32\nvary = \"lean\"");
    ExpectComplete(text);
    // A Slider in percent is a number too.
    ExpectComplete(Replaced(text, "depth = 32", "depth = \"lean\""));
}

} // namespace
