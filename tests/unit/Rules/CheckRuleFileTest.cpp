#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <vector>

// CheckRuleFile, which tells a host whether a Settlement can be made with a Rule File.

using CityGrammar::CheckedRuleFile;
using CityGrammar::CheckRuleFile;
using CityGrammar::Error;
using CityGrammar::ErrorCode;
using CityGrammar::Result;
using RuleFileChecks::ReadTestRules;
using RuleFileChecks::ReplaceOnce;

namespace {

std::string Describe(const Error& error) {
    return std::format("{} at {}:{}, {}", error.mMessage, error.mLine, error.mColumn,
                       error.mKeyPath);
}

std::string Replaced(std::string text, std::string_view from, std::string_view to) {
    ReplaceOnce(text, from, to);
    return text;
}

// Checks that CheckRuleFile rejects `text` with a mistake at `line` and `column`, under
// `keyPath`, whose message holds `message`.
void ExpectMistake(std::string_view text, std::int32_t line, std::int32_t column,
                   std::string_view keyPath, std::string_view message) {
    const Result<CheckedRuleFile> checked = CheckRuleFile(text);
    ASSERT_FALSE(checked.has_value());
    const Error& error = checked.error();
    EXPECT_EQ(error.mCode, ErrorCode::RuleFileInvalid);
    EXPECT_EQ(error.mLine, line) << Describe(error);
    EXPECT_EQ(error.mColumn, column) << Describe(error);
    EXPECT_EQ(error.mKeyPath, keyPath) << Describe(error);
    EXPECT_NE(error.mMessage.find(message), std::string::npos) << Describe(error);
}

} // namespace

TEST(CheckRuleFile, AcceptsTheRuleFilesThatShipWithTheirEraAndDistrictKinds) {
    ASSERT_FALSE(CityGrammar::BuiltInRuleFiles().empty());
    for (const CityGrammar::BuiltInRuleFile& builtIn : CityGrammar::BuiltInRuleFiles()) {
        SCOPED_TRACE(builtIn.mEra);
        const Result<CheckedRuleFile> checked = CheckRuleFile(builtIn.mText);
        ASSERT_TRUE(checked.has_value()) << Describe(checked.error());
        EXPECT_EQ(checked->mEra, builtIn.mEra);
        EXPECT_FALSE(checked->mDistrictKinds.empty());
    }
}

TEST(CheckRuleFile, NamesTheDistrictKindsInTheOrderOfTheFile) {
    const Result<CheckedRuleFile> checked = CheckRuleFile(ReadTestRules("fifties.toml"));
    ASSERT_TRUE(checked.has_value()) << Describe(checked.error());
    EXPECT_EQ(checked->mEra, "1950s");
    EXPECT_EQ(checked->mDistrictKinds, std::vector<std::string>{"housing"});

    const std::string twoKinds = ReadTestRules("fifties.toml") +
                                 "\n[terraces]\nbased_on = \"housing\"\n\n"
                                 "[terraces.lots]\ntechnique = \"strips\"\nwidth = 7\ndepth = 30\n"
                                 "leftover = \"green\"\n";
    const Result<CheckedRuleFile> both = CheckRuleFile(twoKinds);
    ASSERT_TRUE(both.has_value()) << Describe(both.error());
    EXPECT_EQ(both->mDistrictKinds, (std::vector<std::string>{"housing", "terraces"}));
}

TEST(CheckRuleFile, GivesAMistakeInTheLanguageWithItsLineColumnAndKeyPath) {
    // Line 22 of fifties.toml is `leftover = "green"`.
    ExpectMistake(
        Replaced(ReadTestRules("fifties.toml"), "leftover = \"green\"", "leftover = \"meadow\""),
        22, 12, "housing.lots.leftover", "`green`, `join` or `cut`");
    ExpectMistake("format = 1\nera = \"1950s\"\nthis is no TOML\n", 3, 6, "", "");
}

TEST(CheckRuleFile, GivesAMissingValueOfATechniqueAtItsTechnique) {
    // Line 13 of fifties.toml is `technique = "plain_rows"`.
    ExpectMistake(Replaced(ReadTestRules("fifties.toml"), "street = 9\n", ""), 13, 1,
                  "housing.streets.street", "lack `street`");
}

TEST(CheckRuleFile, GivesADistrictKindWithoutStoreysAtItsName) {
    // Line 8 of fifties.toml is `[housing]`.
    ExpectMistake(Replaced(ReadTestRules("fifties.toml"), "storeys = 3\n", ""), 8, 2,
                  "housing.placement.storeys", "has no `storeys`");
}

TEST(CheckRuleFile, PutsAMistakeInTheLanguageBeforeOneInCompleteness) {
    // Without storeys the file isn't complete, but the word on line 22 is wrong first.
    const std::string text = Replaced(Replaced(ReadTestRules("fifties.toml"), "storeys = 3\n", ""),
                                      "leftover = \"green\"", "leftover = \"meadow\"");
    ExpectMistake(text, 22, 12, "housing.lots.leftover", "`green`, `join` or `cut`");
}

TEST(CheckRuleFile, GivesMissingDistrictKindsAtTheStartOfTheFile) {
    ExpectMistake("format = 1\nera = \"1950s\"\n", 1, 1, "", "has no District Kind");
}
