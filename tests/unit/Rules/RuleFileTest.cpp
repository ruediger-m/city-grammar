#include "Rules/RuleFile.hpp"

#include "RuleFileChecks.hpp"
#include "Rules/Colours.hpp"
#include "Rules/Facts.hpp"
#include "Rules/Notation.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

using CityGrammar::Error;
using CityGrammar::ErrorCode;
using CityGrammar::Result;
using CityGrammar::Detail::AmenityDefinition;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::AmenityWhere;
using CityGrammar::Detail::CalculationKind;
using CityGrammar::Detail::ChoicePer;
using CityGrammar::Detail::Colours;
using CityGrammar::Detail::ConditionKind;
using CityGrammar::Detail::CutDirection;
using CityGrammar::Detail::DistrictKind;
using CityGrammar::Detail::DistrictKindIndex;
using CityGrammar::Detail::DistrictKindNamed;
using CityGrammar::Detail::MainBuildingsPer;
using CityGrammar::Detail::NameKind;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::RoofKind;
using CityGrammar::Detail::RoofNames;
using CityGrammar::Detail::RuleDefinition;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::RuleKind;
using CityGrammar::Detail::Shapes;
using CityGrammar::Detail::Shares;
using CityGrammar::Detail::SideKind;
using CityGrammar::Detail::SizeKind;
using CityGrammar::Detail::SliderUnit;
using CityGrammar::Detail::TowerTop;
using CityGrammar::Detail::TowerTopNames;
using CityGrammar::Detail::ValueKind;
using RuleFileChecks::DescribeCases;
using RuleFileChecks::ExpectMainBuildingsFit;
using RuleFileChecks::FindRule;
using RuleFileChecks::Keys;
using RuleFileChecks::ReadTestRules;
using RuleFileChecks::RuleNames;

namespace {

std::string ReadExample() {
    return ReadTestRules("example.toml");
}

// A small file without mistakes, which the tests below change in one place.
constexpr std::string_view kSmall = R"(format = 1
era = "Test"

[sliders]
share = { value = 20, min = 0, max = 30, step = 5, unit = "%", label = "Share" }
width = { value = 10, min = 5, max = 20, step = 1, unit = "m", label = "Width" }

[town]
belongs = [{ when = "rank is village", share = 60 }]
streets = { technique = "grid", centre = "form" }
lots = { technique = "strips", width = 16, leftover = "join" }

[town.choices]
form = { per = "district", from = "50%: square | rest: line" }
side = { per = "lot", from = "50%: left | rest: right" }
height = { per = "lot", from = "50%: 1 | rest: 2" }
colour = { per = "building", from = "50%: brick | rest: ochre" }

[town.placement]
storeys = "2"
storeys_at_most = "4"
Lot = "back { 12: Front | rest: Green }"

[town.buildings]
Wall = "up { repeat 3: Floor }"
Floor = "across { repeat 2.5: Window }"
)";

// `text` with its only `from` replaced by `to`.
std::string Replace(std::string_view text, std::string_view from, std::string_view to) {
    const std::size_t at = text.find(from);
    EXPECT_NE(at, std::string_view::npos) << from;
    EXPECT_EQ(text.find(from, at + 1), std::string_view::npos) << from;
    std::string changed(text);
    if (at != std::string_view::npos) {
        changed.replace(at, from.size(), to);
    }
    return changed;
}

struct Where {
    std::int32_t mLine = 0;
    std::int32_t mColumn = 0;
};

// Where `needle` first stands in `text`, `skip` characters further on, counted from 1 in
// characters.
Where Find(std::string_view text, std::string_view needle, std::int32_t skip = 0) {
    const std::size_t at = text.find(needle);
    EXPECT_NE(at, std::string_view::npos) << needle;
    Where where{.mLine = 1, .mColumn = 1 + skip};
    for (std::size_t i = 0; i < at && i < text.size(); ++i) {
        if (text[i] == '\n') {
            ++where.mLine;
            where.mColumn = 1 + skip;
        } else if ((static_cast<unsigned char>(text[i]) & 0xC0U) != 0x80U) {
            ++where.mColumn;
        }
    }
    return where;
}

void ExpectAccepted(std::string_view text) {
    const Result<RuleFile> read = ReadRuleFile(text);
    EXPECT_TRUE(read.has_value()) << (read.has_value() ? "" : read.error().mMessage) << " at "
                                  << (read.has_value() ? 0 : read.error().mLine) << ":"
                                  << (read.has_value() ? 0 : read.error().mColumn);
}

Error ExpectMistake(std::string_view text, Where where, std::string_view message = {}) {
    const Result<RuleFile> read = ReadRuleFile(text);
    if (read.has_value()) {
        ADD_FAILURE() << "the file was accepted";
        return Error{.mCode = ErrorCode::OutOfRange};
    }
    const Error& error = read.error();
    EXPECT_EQ(error.mCode, ErrorCode::RuleFileInvalid);
    EXPECT_EQ(error.mLine, where.mLine) << error.mMessage;
    EXPECT_EQ(error.mColumn, where.mColumn) << error.mMessage;
    EXPECT_NE(error.mMessage.find(message), std::string::npos) << error.mMessage;
    return error;
}

// ---- The example

TEST(RuleFile, ReadsTheEraAndTheSlidersOfTheExample) {
    const std::string example = ReadExample();
    const Result<RuleFile> read = ReadRuleFile(example);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage << " at " << read.error().mLine;
    EXPECT_EQ(read->mEra, "Gründerzeit");
    ASSERT_EQ(read->mSliders.size(), 2U);
    const auto& width = read->mSliders[0];
    EXPECT_EQ(width.mName, "lot_width");
    EXPECT_EQ(width.mValue, 18.0);
    EXPECT_EQ(width.mMin, 9.0);
    EXPECT_EQ(width.mMax, 40.0);
    EXPECT_EQ(width.mStep, 0.5);
    EXPECT_EQ(width.mUnit, SliderUnit::Metres);
    EXPECT_EQ(width.mLabel, "Lot width");
    EXPECT_EQ(width.mPosition.mLine, 5);
    const auto& share = read->mSliders[1];
    EXPECT_EQ(share.mName, "rear_share");
    EXPECT_EQ(share.mUnit, SliderUnit::Percent);
    EXPECT_EQ(share.mMax, 100.0);
    EXPECT_EQ(share.mStep, 5.0);
    EXPECT_EQ(share.mLabel, "Rear buildings");
}

TEST(RuleFile, ReadsEveryValueOfTenementsInTheExample) {
    const std::string example = ReadExample();
    const Result<RuleFile> read = ReadRuleFile(example);
    ASSERT_TRUE(read.has_value());
    ASSERT_EQ(read->mDistrictKinds.size(), 2U);
    const DistrictKind& kind = read->mDistrictKinds[0];
    EXPECT_EQ(kind.mName, "tenements");
    EXPECT_EQ(kind.mBasedOn, "");

    ASSERT_EQ(kind.mBelongs.size(), 2U);
    EXPECT_EQ(kind.mBelongs[0].mShare.mValue, 70.0);
    EXPECT_EQ(kind.mBelongs[0].mWhen.mValue.mName.mText, "rank");
    EXPECT_EQ(kind.mBelongs[0].mWhen.mValue.mWord, "big_city");
    EXPECT_EQ(kind.mBelongs[0].mWhen.mPosition.mLine, 11);
    EXPECT_EQ(kind.mBelongs[0].mWhen.mPosition.mColumn, 13);
    EXPECT_TRUE(kind.mBelongs[0].mWhen.mExact);
    EXPECT_EQ(kind.mBelongs[1].mShare.mValue, 40.0);
    EXPECT_EQ(kind.mBelongs[1].mWhen.mValue.mWord, "middle_sized_town");

    EXPECT_FALSE(kind.mStreets.has_value());
    ASSERT_TRUE(kind.mLots.has_value());
    EXPECT_EQ(Keys(*kind.mLots),
              (std::vector<std::string>{"technique", "width", "depth", "leftover"}));
    const auto& technique = kind.mLots->mValues[0].mValue.at(0).mDo.mValue;
    EXPECT_EQ(technique.mKind, ValueKind::Word);
    EXPECT_EQ(technique.mWord, "strips");
    const auto& width = kind.mLots->mValues[1].mValue.at(0).mDo.mValue;
    EXPECT_EQ(width.mKind, ValueKind::Name);
    EXPECT_EQ(width.mName.mKind, NameKind::Slider);
    EXPECT_EQ(width.mName.mIndex, 0U);
    const auto& depth = kind.mLots->mValues[2].mValue.at(0).mDo.mValue;
    EXPECT_EQ(depth.mKind, ValueKind::Number);
    EXPECT_EQ(depth.mNumber, 60.0);
    EXPECT_EQ(kind.mLots->mValues[3].mValue.at(0).mDo.mValue.mWord, "join");

    ASSERT_EQ(kind.mChoices.size(), 1U);
    EXPECT_EQ(kind.mChoices[0].mName, "colour");
    EXPECT_EQ(kind.mChoices[0].mPer, ChoicePer::Building);
    ASSERT_EQ(kind.mChoices[0].mFrom.size(), 1U);
    EXPECT_EQ(kind.mChoices[0].mFrom[0].mDo.mValue.mParts.size(), 3U);
    using Results = std::vector<CityGrammar::Detail::NumberOrWord>;
    EXPECT_EQ(kind.mChoices[0].mResults,
              (Results{std::string("ochre"), std::string("grey"), std::string("brick")}));

    ASSERT_EQ(kind.mStoreysAtMost.size(), 1U);
    EXPECT_EQ(kind.mStoreysAtMost[0].mDo.mValue.mKind, CalculationKind::Product);
    EXPECT_EQ(kind.mStoreysAtMost[0].mDo.mPosition.mLine, 20);
    EXPECT_EQ(kind.mStoreysAtMost[0].mDo.mPosition.mColumn, 20);
    ASSERT_EQ(kind.mStoreys.size(), 3U);
    EXPECT_TRUE(kind.mStoreys[0].mWhen.has_value());
    const auto* fours = std::get_if<Shares>(&kind.mStoreys[0].mDo.mValue);
    ASSERT_NE(fours, nullptr);
    EXPECT_EQ(fours->mParts.size(), 2U);
    ASSERT_TRUE(kind.mStoreys[1].mWhen.has_value());
    EXPECT_EQ(kind.mStoreys[1].mWhen->mValue.mWord, "middle_sized_town");
    const auto* threes = std::get_if<Shares>(&kind.mStoreys[1].mDo.mValue);
    ASSERT_NE(threes, nullptr);
    ASSERT_EQ(threes->mParts.size(), 2U);
    EXPECT_EQ(threes->mParts[0].mResult, CityGrammar::Detail::NumberOrWord(3.0));
    EXPECT_EQ(threes->mParts[1].mResult, CityGrammar::Detail::NumberOrWord(4.0));
    EXPECT_FALSE(kind.mStoreys[2].mWhen.has_value());
    EXPECT_TRUE(
        std::holds_alternative<CityGrammar::Detail::Calculation>(kind.mStoreys[2].mDo.mValue));

    EXPECT_EQ(RuleNames(kind.mPlacementRules), (std::vector<std::string>{"Lot", "Yard", "Court"}));
    const RuleDefinition* yard = FindRule(kind.mPlacementRules, "Yard");
    ASSERT_NE(yard, nullptr);
    ASSERT_EQ(yard->mCases.size(), 2U);
    ASSERT_TRUE(yard->mCases[0].mChance.has_value());
    EXPECT_EQ(yard->mCases[0].mChance->mValue.mName.mText, "rear_share");
    EXPECT_EQ(yard->mCases[0].mDo.mValue.mKind, RuleKind::Cut);
    EXPECT_EQ(yard->mCases[0].mDo.mValue.mParts.size(), 3U);
    EXPECT_EQ(yard->mCases[1].mDo.mValue.mKind, RuleKind::Shape);
    // Court is a rule of the section, at its index.
    EXPECT_EQ(yard->mCases[1].mDo.mValue.mShape.mKind, NameKind::Rule);
    EXPECT_EQ(yard->mCases[1].mDo.mValue.mShape.mIndex, 2U);
    EXPECT_EQ(yard->mCaseKeyPaths, (std::vector<std::string>{"tenements.placement.Yard[0].do",
                                                             "tenements.placement.Yard[1].do"}));
    const RuleDefinition* lot = FindRule(kind.mPlacementRules, "Lot");
    ASSERT_NE(lot, nullptr);
    ASSERT_EQ(lot->mCases.size(), 1U);
    EXPECT_EQ(lot->mCases[0].mDo.mValue.mKind, RuleKind::Cut);
    EXPECT_EQ(lot->mCases[0].mDo.mValue.mParts.size(), 2U);
    EXPECT_EQ(lot->mCaseKeyPaths, std::vector<std::string>{"tenements.placement.Lot"});
    const RuleDefinition* court = FindRule(kind.mPlacementRules, "Court");
    ASSERT_NE(court, nullptr);
    ASSERT_EQ(court->mCases.size(), 1U);
    const auto& courtCut = court->mCases[0].mDo.mValue;
    EXPECT_EQ(courtCut.mKind, RuleKind::Cut);
    EXPECT_EQ(courtCut.mDirection, CutDirection::Across);
    ASSERT_TRUE(courtCut.mFrom.has_value());
    EXPECT_EQ(courtCut.mFrom->mKind, SideKind::PairedSide);
    ASSERT_EQ(courtCut.mParts.size(), 2U);
    EXPECT_EQ(courtCut.mParts[0].mKind, SizeKind::Rectangle);
    EXPECT_EQ(courtCut.mParts[0].mShape.mText, "SideWing");
    EXPECT_EQ(courtCut.mParts[1].mKind, SizeKind::Rest);

    EXPECT_EQ(RuleNames(kind.mBuildingsRules),
              (std::vector<std::string>{"StreetWall", "GroundFloor", "Floor"}));
    const RuleDefinition* ground = FindRule(kind.mBuildingsRules, "GroundFloor");
    ASSERT_NE(ground, nullptr);
    ASSERT_EQ(ground->mCases.size(), 2U);
    EXPECT_EQ(ground->mCases[0].mWhen->mValue.mParts.size(), 2U);
    EXPECT_EQ(ground->mCases[0].mDo.mValue.mShape.mKind, NameKind::Shape);
    EXPECT_EQ(ground->mCases[0].mDo.mValue.mShape.mText, "Shops");
    EXPECT_FALSE(ground->mCases[1].mWhen.has_value());
    EXPECT_EQ(ground->mCases[1].mDo.mValue.mShape.mKind, NameKind::Rule);
    const RuleDefinition* wall = FindRule(kind.mBuildingsRules, "StreetWall");
    ASSERT_NE(wall, nullptr);
    const auto& wallCut = wall->mCases.at(0).mDo.mValue;
    EXPECT_EQ(wallCut.mDirection, CutDirection::Up);
    ASSERT_EQ(wallCut.mParts.size(), 2U);
    EXPECT_EQ(wallCut.mParts[0].mKind, SizeKind::Length);
    EXPECT_EQ(wallCut.mParts[1].mKind, SizeKind::Repeat);
    EXPECT_EQ(wallCut.mParts[1].mShape.mText, "Floor");
    const RuleDefinition* floor = FindRule(kind.mBuildingsRules, "Floor");
    ASSERT_NE(floor, nullptr);
    const auto& floorCut = floor->mCases.at(0).mDo.mValue;
    EXPECT_EQ(floorCut.mDirection, CutDirection::Across);
    ASSERT_EQ(floorCut.mParts.size(), 1U);
    EXPECT_EQ(floorCut.mParts[0].mKind, SizeKind::Repeat);
    EXPECT_EQ(floorCut.mParts[0].mShape.mText, "Window");
}

TEST(RuleFile, RowsTakeOverWhatTheyDontSayThemselves) {
    const std::string example = ReadExample();
    const Result<RuleFile> read = ReadRuleFile(example);
    ASSERT_TRUE(read.has_value());
    const DistrictKind& rows = read->mDistrictKinds.at(1);
    EXPECT_EQ(rows.mName, "rows");
    EXPECT_EQ(rows.mBasedOn, "tenements");

    // Its own.
    ASSERT_EQ(rows.mBelongs.size(), 1U);
    EXPECT_EQ(rows.mBelongs[0].mShare.mValue, 50.0);
    EXPECT_EQ(rows.mBelongs[0].mWhen.mValue.mWord, "middle_sized_town");
    ASSERT_TRUE(rows.mLots.has_value());
    EXPECT_EQ(Keys(*rows.mLots),
              (std::vector<std::string>{"technique", "width", "depth", "leftover"}));
    EXPECT_EQ(rows.mLots->mValues[0].mValue.at(0).mDo.mValue.mWord, "strips");
    EXPECT_EQ(rows.mLots->mValues[1].mValue.at(0).mDo.mValue.mNumber, 8.0);
    EXPECT_EQ(rows.mLots->mValues[2].mValue.at(0).mDo.mValue.mNumber, 35.0);
    EXPECT_EQ(rows.mLots->mValues[3].mValue.at(0).mDo.mValue.mWord, "join");
    EXPECT_FALSE(rows.mStreets.has_value());
    ASSERT_EQ(rows.mStoreys.size(), 1U);
    EXPECT_EQ(rows.mStoreys[0].mDo.mPosition.mLine, 48);
    const RuleDefinition* yard = FindRule(rows.mPlacementRules, "Yard");
    ASSERT_NE(yard, nullptr);
    ASSERT_EQ(yard->mCases.size(), 1U);
    EXPECT_EQ(yard->mCases[0].mDo.mValue.mKind, RuleKind::Shape);
    const RuleDefinition* court = FindRule(rows.mPlacementRules, "Court");
    ASSERT_NE(court, nullptr);
    EXPECT_EQ(court->mCases.at(0).mDo.mPosition.mLine, 50);
    const auto& courtCut = court->mCases.at(0).mDo.mValue;
    ASSERT_EQ(courtCut.mParts.size(), 2U);
    EXPECT_EQ(courtCut.mParts[0].mKind, SizeKind::Rectangle);
    EXPECT_EQ(courtCut.mParts[0].mShape.mText, "SideWing");

    // Taken over from tenements.
    ASSERT_EQ(rows.mChoices.size(), 1U);
    EXPECT_EQ(rows.mChoices[0].mName, "colour");
    EXPECT_EQ(RuleNames(rows.mBuildingsRules),
              (std::vector<std::string>{"StreetWall", "GroundFloor", "Floor"}));
    EXPECT_EQ(RuleNames(rows.mPlacementRules), (std::vector<std::string>{"Lot", "Yard", "Court"}));
    const RuleDefinition* lot = FindRule(rows.mPlacementRules, "Lot");
    ASSERT_NE(lot, nullptr);
    EXPECT_EQ(lot->mCases.at(0).mDo.mPosition.mLine, 26);
    ASSERT_EQ(rows.mStoreysAtMost.size(), 1U);
    EXPECT_EQ(rows.mStoreysAtMost[0].mDo.mPosition.mLine, 20);
}

TEST(RuleFile, AcceptsTheSmallFileOfTheseTests) {
    ExpectAccepted(kSmall);
    const Result<RuleFile> read = ReadRuleFile(kSmall);
    ASSERT_TRUE(read.has_value());
    const auto& streets = read->mDistrictKinds.at(0).mStreets;
    ASSERT_TRUE(streets.has_value());
    const auto& centre = streets->mValues.at(1).mValue.at(0).mDo.mValue;
    EXPECT_EQ(centre.mKind, ValueKind::Name);
    EXPECT_EQ(centre.mName.mKind, NameKind::Choice);
}

// ---- The lines of the spec

TEST(RuleFile, GivesTheColumnOfAMistakeInsideATextOfTheExample) {
    const std::string example = ReadExample();
    ExpectMistake(Replace(example, "Lot  = \"back { 12.5: Front | rest: Yard }\"",
                          "Lot = \"back { 12.5: Front | rest: Yrad }\""),
                  {.mLine = 26, .mColumn = 35}, "no shape called `Yrad`. Did you mean `Yard`?");
    ExpectMistake(Replace(example, "street.width / 3.6", "street.widht / 3.6"),
                  {.mLine = 20, .mColumn = 20}, "no fact called `street.widht`");
    ExpectMistake(Replace(example, "Lot  = \"back { 12.5: Front | rest: Yard }\"",
                          "Lot  = \"back { 12.5: Front | rest: Yard }\"\n"
                          "Yard2 = \"back { 11: Court | rest Green }\""),
                  {.mLine = 27, .mColumn = 34});
    ExpectMistake(Replace(example, "storeys = \"3\"", "storeys = \"80%: 4 | 30%: 5\""),
                  {.mLine = 48, .mColumn = 12}, "shares add up to 110");
}

TEST(RuleFile, GivesTheColumnOfAMistakeInsideATextOfAnOtherwiseCorrectFile) {
    // The four lines of the spec, each in an otherwise correct file.
    const std::string base = Replace(kSmall, "Lot = \"back { 12: Front | rest: Green }\"",
                                     "Lot = \"back { 12: Front | rest: Yard }\"\nYard = \"Green\"");
    ExpectAccepted(base);
    const std::string lot = Replace(base, "Lot = \"back { 12: Front | rest: Yard }\"",
                                    "Lot = \"back { 12.5: Front | rest: Yrad }\"");
    ExpectMistake(lot, {.mLine = Find(lot, "Lot =").mLine, .mColumn = 35}, "no shape called");
    const std::string most =
        Replace(base, "storeys_at_most = \"4\"", "storeys_at_most = \"street.widht / 3.6\"");
    ExpectMistake(most, {.mLine = Find(most, "storeys_at_most").mLine, .mColumn = 20},
                  "no fact called");
    const std::string yard = Replace(
        base, "Yard = \"Green\"", "Yard = \"back { 11: Court | rest Green }\"\nCourt = \"Green\"");
    ExpectMistake(yard, {.mLine = Find(yard, "Yard =").mLine, .mColumn = 33}, "`:`");
    const std::string storeys = Replace(base, "storeys = \"2\"", "storeys = \"80%: 4 | 30%: 5\"");
    ExpectMistake(storeys, {.mLine = Find(storeys, "storeys =").mLine, .mColumn = 12},
                  "shares add up to 110");
}

TEST(RuleFile, CountsColumnsInCharactersBehindUmlauts) {
    const std::string example = ReadExample();
    const std::string changed = Replace(example, "Lot  = \"back { 12.5: Front | rest: Yard }\"",
                                        "# Rückgebäude für Höfe\n\"Frönt\" = \"Front\"\nLot = "
                                        "\"back { 12.5: Frönt | rest: Yrad }\"");
    ExpectMistake(changed, {.mLine = 28, .mColumn = 35}, "no shape called `Yrad`");
    ExpectAccepted(Replace(changed, "Yrad", "Yard"));
}

TEST(RuleFile, PutsAMistakeInATextWithEscapesAtTheStartOfThatText) {
    const std::string escaped = Replace(kSmall, "Lot = \"back { 12: Front | rest: Green }\"",
                                        "Lot = \"back { 12: Front |\\trest: Grene }\"");
    ExpectMistake(escaped, Find(escaped, "\"back"), "no shape called `Grene`");
    ExpectAccepted(Replace(escaped, "Grene", "Green"));
    const std::string triple = Replace(kSmall, "Lot = \"back { 12: Front | rest: Green }\"",
                                       "Lot = \"\"\"back { 12: Front | rest: Grene }\"\"\"");
    ExpectMistake(triple, Find(triple, "\"\"\"back"), "no shape called `Grene`");
    ExpectAccepted(Replace(triple, "Grene", "Green"));
    // A literal text without triple quotes stands as it is.
    const std::string literal = Replace(kSmall, "Lot = \"back { 12: Front | rest: Green }\"",
                                        "Lot = 'back { 12: Front | rest: Grene }'");
    ExpectMistake(literal, Find(literal, "Grene"), "no shape called `Grene`");
}

// ---- Mistakes in the file, each next to a file that is accepted

TEST(RuleFile, PutsAMistakeOfTomlBeforeAnEarlierMistakeOfOurs) {
    const std::string changed =
        Replace(Replace(kSmall, "era = \"Test\"", "era = 5"), "storeys = \"2\"", "storeys = = 2");
    const Error error = ExpectMistake(changed, Find(changed, "= = 2", 2), "not valid TOML");
    EXPECT_EQ(error.mKeyPath, "");
    ExpectMistake(Replace(kSmall, "era = \"Test\"", "era = 5"), Find(kSmall, "\"Test\""),
                  "`era` must be a text");
    ExpectAccepted(Replace(kSmall, "storeys = \"2\"", "storeys = 2"));
}

TEST(RuleFile, PutsAWrongFormatBeforeAnEarlierMistakeOfOurs) {
    const std::string changed = Replace(kSmall, "format = 1\n", "formats = 2\nformat = 2\n");
    const Error error = ExpectMistake(changed, Find(changed, "format = 2", 9),
                                      "format 2 is not one this program reads. It reads format 1.");
    EXPECT_EQ(error.mKeyPath, "format");
    ExpectMistake(Replace(changed, "format = 2", "format = 1"), {.mLine = 1, .mColumn = 1},
                  "no key called `formats`. Did you mean `format`?");
    ExpectMistake(Replace(kSmall, "format = 1", "format = 1.0"), {.mLine = 1, .mColumn = 10},
                  "whole number");
    ExpectMistake(Replace(kSmall, "format = 1\n", ""), {.mLine = 1, .mColumn = 1}, "format");
    ExpectAccepted(Replace(kSmall, "format = 1\nera = \"Test\"", "era = \"Test\"\nformat = 1"));
}

TEST(RuleFile, NeedsAnEra) {
    const Error error =
        ExpectMistake(Replace(kSmall, "era = \"Test\"\n", ""), {.mLine = 1, .mColumn = 1}, "era");
    EXPECT_EQ(error.mKeyPath, "era");
    ExpectAccepted(Replace(kSmall, "era = \"Test\"", "era = \"Barock\""));
}

TEST(RuleFile, NeedsEveryFieldOfASlider) {
    const std::string changed = Replace(kSmall, "step = 1, ", "");
    const Error error =
        ExpectMistake(changed, Find(changed, "width = { value"), "the Slider `width` needs `step`");
    EXPECT_EQ(error.mKeyPath, "sliders.width");
    ExpectAccepted(Replace(kSmall, "step = 1, ", "step = 2, "));
    // A Slider as a table of its own.
    ExpectAccepted(Replace(kSmall, "[town]",
                           "[sliders.depth]\nvalue = 3\nmin = 0\nmax = 5\nstep = 1\nunit = "
                           "\"m\"\nlabel = \"Depth\"\n\n[town]"));
}

TEST(RuleFile, KeepsASliderWithinItsLimits) {
    const std::string outside = Replace(kSmall, "value = 10, min = 5", "value = 21, min = 5");
    const Error error = ExpectMistake(outside, Find(outside, "21"),
                                      "`value` 21 is outside the limits of `width`, 5 to 20");
    EXPECT_EQ(error.mKeyPath, "sliders.width.value");
    const std::string still = Replace(kSmall, "value = 10, min = 5", "value = 20, min = 5");
    ExpectAccepted(still);
    const std::string step = Replace(kSmall, "step = 1,", "step = 0,");
    ExpectMistake(step, Find(step, "0, unit = \"m\""), "`step` must be above 0");
    ExpectAccepted(Replace(kSmall, "step = 1,", "step = 0.1,"));
    const std::string percent = Replace(kSmall, "max = 30", "max = 130");
    ExpectMistake(percent, Find(percent, "130"), "can't be above 100");
    const std::string negative = Replace(kSmall, "min = 5", "min = -5");
    ExpectMistake(negative, Find(negative, "-5"), "can't be below 0");
}

TEST(RuleFile, GivesTheFirstOfSeveralMistakesInOneSlider) {
    const std::string both = Replace(Replace(kSmall, "value = 10, min = 5", "value = 21, min = 5"),
                                     "unit = \"m\"", "unit = \"km\"");
    ExpectMistake(both, Find(both, "21"), "outside the limits");
    const std::string step =
        Replace(Replace(kSmall, "step = 1,", "step = 0,"), "label = \"Width\"", "label = 3");
    ExpectMistake(step, Find(step, "0, unit = \"m\""), "`step` must be above 0");
    ExpectAccepted(Replace(kSmall, "unit = \"m\"", "unit = \"%\""));
}

TEST(RuleFile, RejectsABadUnitLeftoverOrPer) {
    const std::string unit = Replace(kSmall, "unit = \"m\"", "unit = \"km\"");
    ExpectMistake(unit, Find(unit, "\"km\""), "`unit` is \"m\" or \"%\"");
    ExpectAccepted(Replace(kSmall, "unit = \"m\"", "unit = \"%\""));
    const std::string leftover = Replace(kSmall, "leftover = \"join\"", "leftover = \"jion\"");
    const Error error = ExpectMistake(leftover, Find(leftover, "\"jion\""),
                                      "`leftover` is `green`, `join` or `cut`. Did you mean "
                                      "`join`?");
    EXPECT_EQ(error.mKeyPath, "town.lots.leftover");
    ExpectAccepted(Replace(kSmall, "leftover = \"join\"", "leftover = \"cut\""));
    const std::string per =
        Replace(kSmall, "per = \"lot\", from = \"50%: left", "per = \"house\", from = \"50%: left");
    ExpectMistake(per, Find(per, "\"house\""), "`per` is `building`");
    ExpectAccepted(
        Replace(kSmall, "per = \"lot\", from = \"50%: left", "per = \"pair\", from = \"50%: left"));
}

TEST(RuleFile, RejectsInfAndNan) {
    const std::string inf = Replace(kSmall, "width = 16", "width = inf");
    const Error error = ExpectMistake(inf, Find(inf, "inf"), "`inf`");
    EXPECT_EQ(error.mKeyPath, "town.lots.width");
    const std::string nan = Replace(kSmall, "max = 20", "max = nan");
    ExpectMistake(nan, Find(nan, "nan"), "`nan`");
    const std::string minus = Replace(kSmall, "share = 60", "share = -inf");
    ExpectMistake(minus, Find(minus, "-inf"), "`inf`");
    ExpectAccepted(Replace(kSmall, "width = 16", "width = 16.5"));
}

TEST(RuleFile, RejectsAnUnknownKeyWithASuggestion) {
    const std::string kind = Replace(kSmall, "lots = {", "lost = {");
    const Error error =
        ExpectMistake(kind, Find(kind, "lost"), "no key called `lost`. Did you mean `lots`?");
    EXPECT_EQ(error.mKeyPath, "town.lost");
    const std::string slider = Replace(kSmall, "step = 1,", "stpe = 1, step = 1,");
    ExpectMistake(slider, Find(slider, "stpe"), "Did you mean `step`?");
    const std::string choice = Replace(kSmall, "per = \"lot\", from = \"50%: 1",
                                       "per = \"lot\", form = 1, from = \"50%: 1");
    ExpectMistake(choice, Find(choice, "form = 1"), "Did you mean `from`?");
    const std::string placement = Replace(kSmall, "storeys = \"2\"", "storey = \"2\"");
    ExpectMistake(placement, Find(placement, "storey ="), "Did you mean `storeys`?");
    const std::string buildings = Replace(kSmall, "Wall =", "wall = \"Floor\"\nWall =");
    ExpectMistake(buildings, Find(buildings, "wall"), "capital letter");
    const std::string inCase =
        Replace(kSmall, "storeys = \"2\"", "storeys = [{ doo = \"2\", do = \"2\" }]");
    ExpectMistake(inCase, Find(inCase, "doo"), "no key called");
    const std::string chance =
        Replace(kSmall, "storeys = \"2\"", "storeys = [{ chanse = 5, do = \"2\" }]");
    ExpectMistake(chance, Find(chance, "chanse"), "Did you mean `chance`?");
    const std::string top = Replace(kSmall, "era = \"Test\"", "era = \"Test\"\nslider = 1");
    ExpectMistake(top, Find(top, "slider"), "Did you mean `sliders`?");
    ExpectAccepted(Replace(kSmall, "storeys = \"2\"", "storeys = [{ chance = 5, do = \"2\" }]"));
}

TEST(RuleFile, AcceptsARuleWhoseNameStartsWithAnUmlaut) {
    const std::string umlauts =
        Replace(Replace(kSmall, "Lot = \"back { 12: Front | rest: Green }\"",
                        "\"Überbau\" = \"Front\"\nLot = \"back { 12: Überbau | rest: Green }\""),
                "Wall = \"up { repeat 3: Floor }\"",
                "\"Öffnung\" = \"Window\"\nWall = \"up { repeat 3: Floor }\"");
    const Result<RuleFile> read = ReadRuleFile(umlauts);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage;
    EXPECT_NE(FindRule(read->mDistrictKinds.at(0).mPlacementRules, "Überbau"), nullptr);
    EXPECT_NE(FindRule(read->mDistrictKinds.at(0).mBuildingsRules, "Öffnung"), nullptr);
    const std::string small = Replace(kSmall, "Wall =", "öffnung = \"Window\"\nWall =");
    ExpectMistake(Replace(small, "öffnung", "\"öffnung\""), Find(small, "öffnung"),
                  "capital letter");
}

TEST(RuleFile, RejectsABasedOnThatIsUnknownOrBasedOnAnother) {
    const std::string base = std::string(kSmall) + "\n[village]\nbased_on = \"town\"\n";
    ExpectAccepted(base);
    const std::string unknown = Replace(base, "\"town\"", "\"twon\"");
    const Error error = ExpectMistake(unknown, Find(unknown, "based_on"),
                                      "no District Kind called `twon`. Did you mean `town`?");
    EXPECT_EQ(error.mKeyPath, "village.based_on");
    const std::string chain = base + "\n[hamlet]\nbased_on = \"village\"\n";
    ExpectMistake(chain, Find(chain, "based_on = \"village\""), "based on another");
    ExpectAccepted(base + "\n[hamlet]\nbased_on = \"town\"\n");
}

TEST(RuleFile, RejectsARuleThatIsANumber) {
    const std::string number =
        Replace(kSmall, "Lot = \"back { 12: Front | rest: Green }\"", "Lot = 12");
    ExpectMistake(number, Find(number, "12"), "a rule is a text");
    const std::string inCase =
        Replace(kSmall, "Lot = \"back { 12: Front | rest: Green }\"", "Lot = [{ do = 12 }]");
    const Error error = ExpectMistake(inCase, Find(inCase, "12"), "a rule is a text");
    EXPECT_EQ(error.mKeyPath, "town.placement.Lot[0].do");
    ExpectAccepted(Replace(kSmall, "Lot = \"back { 12: Front | rest: Green }\"",
                           "Lot = [{ do = \"Green\" }]"));
}

// ---- What each text may use

TEST(RuleFile, RejectsAnEmptyListOfCasesButNotAnEmptyBelongs) {
    const std::string storeys = Replace(kSmall, "storeys = \"2\"", "storeys = []");
    ExpectMistake(storeys, Find(storeys, "[]"), "at least one case");
    const std::string rule =
        Replace(kSmall, "Floor = \"across { repeat 2.5: Window }\"", "Floor = []");
    ExpectMistake(rule, Find(rule, "[]"), "at least one case");
    // An empty `belongs` drops the one of the District Kind it is based on.
    const std::string base = std::string(kSmall) + "\n[village]\nbased_on = \"town\"\n";
    const Result<RuleFile> takenOver = ReadRuleFile(base);
    ASSERT_TRUE(takenOver.has_value()) << takenOver.error().mMessage;
    EXPECT_EQ(takenOver->mDistrictKinds.at(1).mBelongs.size(), 1U);
    const Result<RuleFile> dropped = ReadRuleFile(base + "belongs = []\n");
    ASSERT_TRUE(dropped.has_value()) << dropped.error().mMessage;
    EXPECT_TRUE(dropped->mDistrictKinds.at(1).mBelongs.empty());
}

TEST(RuleFile, RejectsALotFactInAValueOfLots) {
    const std::string changed = Replace(kSmall, "width = 16", "width = \"lot.width\"");
    ExpectMistake(changed, Find(changed, "lot.width"), "`lot.width` can't be used here");
    ExpectAccepted(Replace(kSmall, "width = 16", "width = \"block.depth / 3\""));
    // With cases, as in the spec.
    ExpectAccepted(Replace(kSmall, "width = 16",
                           "width = [{ when = \"height is 1\", do = 32 }, { do = 16 }]"));
}

TEST(RuleFile, RejectsAStreetForAWholeDistrictOrBlock) {
    const std::string changed =
        Replace(kSmall, "from = \"50%: square | rest: line\"",
                "from = [{ when = \"street.main\", do = \"50%: square | rest: line\" }, "
                "{ do = \"rest: square\" }]");
    ExpectMistake(changed, Find(changed, "street.main"), "`street.main` can't be used here");
    // A choice per Lot may ask about the street, as in the spec.
    ExpectAccepted(Replace(kSmall, "from = \"50%: left | rest: right\"",
                           "from = [{ when = \"street.main\", do = \"80%: left | 20%: right\" "
                           "}, { do = \"16%: left | 84%: right\" }]"));
    const std::string block = Replace(
        kSmall, "from = \"50%: square | rest: line\"",
        "from = [{ when = \"block.area > 100\", do = \"rest: square\" }, { do = \"rest: line\" }]");
    ExpectMistake(block, Find(block, "block.area"), "can't be used here");
    // A Block has several streets too.
    const std::string perBlock = Replace(
        kSmall, "side = { per = \"lot\", from = \"50%: left | rest: right\" }",
        "side = { per = \"block\", from = [{ when = \"block.area > 100\", do = \"rest: left\" "
        "}, { do = \"rest: right\" }] }");
    ExpectAccepted(perBlock);
    const std::string blockStreet = Replace(perBlock, "block.area > 100", "street.main");
    ExpectMistake(blockStreet, Find(blockStreet, "street.main"), "can't be used here");
    const std::string belongs = Replace(kSmall, "rank is village", "street.main");
    ExpectMistake(belongs, Find(belongs, "street.main"), "can't be used here");
    // `streets` lays the streets out, so none is there to ask about. Lots stand at one.
    const std::string cases = "[{ when = \"street.main\", do = 1 }, { do = 2 }]";
    const std::string streets = Replace(kSmall, "centre = \"form\"", "centre = " + cases);
    ExpectMistake(streets, Find(streets, "street.main"), "can't be used here");
    ExpectAccepted(Replace(kSmall, "width = 16", "width = " + cases));
}

TEST(RuleFile, RejectsAChoiceThatAsksAboutAnotherChoice) {
    const std::string changed = Replace(
        kSmall, "from = \"50%: brick | rest: ochre\"",
        "from = [{ when = \"side is left\", do = \"rest: brick\" }, { do = \"rest: ochre\" }]");
    ExpectMistake(changed, Find(changed, "side is"), "`side` can't be used here");
    ExpectAccepted(Replace(kSmall, "from = \"50%: brick | rest: ochre\"",
                           "from = [{ when = \"street.width > 3\", do = \"rest: brick\" }, "
                           "{ do = \"rest: ochre\" }]"));
}

TEST(RuleFile, RejectsAChoiceWithANumberAndAWordAsResults) {
    const std::string within =
        Replace(kSmall, "from = \"50%: 1 | rest: 2\"", "from = \"50%: 1 | rest: tall\"");
    ExpectMistake(within, Find(within, "rest: tall"),
                  "the results of `height` must be all numbers or all words, and `tall` is a "
                  "word");
    const std::string across =
        Replace(kSmall, "from = \"50%: brick | rest: ochre\"",
                "from = [{ when = \"street.main\", do = \"rest: brick\" }, { do = \"50%: 4 | rest: "
                "ochre\" }]");
    const Error error = ExpectMistake(across, Find(across, "50%: 4"),
                                      "the results of `colour` must be all numbers or all words, "
                                      "and `4` is a number");
    EXPECT_EQ(error.mKeyPath, "town.choices.colour.from[1].do");
    const std::string yes =
        Replace(kSmall, "from = \"50%: 1 | rest: 2\"", "from = \"50%: 1 | rest: yes\"");
    ExpectMistake(yes, Find(yes, "rest: yes"), "`yes` is a word");
    ExpectAccepted(Replace(kSmall, "from = \"50%: 1 | rest: 2\"", "from = \"50%: 1 | rest: 2.5\""));
}

TEST(RuleFile, GivesTheFirstOfSeveralMistakesInOneChoice) {
    // A mix in the first case comes before a mistake in the second.
    const std::string mix =
        Replace(kSmall, "from = \"50%: brick | rest: ochre\"",
                "from = [{ when = \"street.main\", do = \"50%: 4 | rest: ochre\" }, "
                "{ do = \"rest: brik |\" }]");
    ExpectMistake(mix, Find(mix, "rest: ochre"), "`ochre` is a word");
    ExpectAccepted(Replace(Replace(mix, "rest: brik |", "rest: 5"), "rest: ochre", "rest: 6"));
    // A mistake in `from` comes before a bad `per` written after it.
    const std::string per =
        Replace(kSmall, "side = { per = \"lot\", from = \"50%: left | rest: right\" }",
                "side = { from = \"50%: left | 60%: right\", per = \"house\" }");
    ExpectMistake(per, Find(per, "50%: left"), "shares add up to 110");
    const std::string onlyPer = Replace(per, "60%", "rest");
    ExpectMistake(onlyPer, Find(onlyPer, "\"house\""), "`per` is `building`");
    ExpectAccepted(Replace(onlyPer, "house", "lot"));
}

TEST(RuleFile, RejectsAChoicePerBuildingInAValueOfLots) {
    const std::string changed = Replace(kSmall, "width = 16", "width = \"colour\"");
    ExpectMistake(changed, Find(changed, "colour\""), "`colour` can't be used here");
    const std::string calculation = Replace(kSmall, "width = 16", "width = \"height * 8\"");
    ExpectAccepted(calculation);
    ExpectAccepted(Replace(kSmall, "width = 16", "width = \"side\""));
}

TEST(RuleFile, FindsADistrictKindByItsName) {
    RuleFile file;
    file.mDistrictKinds.push_back(DistrictKind{.mName = "town"});
    file.mDistrictKinds.push_back(DistrictKind{.mName = "suburb"});
    const DistrictKind* suburb = DistrictKindNamed(file, "suburb");
    ASSERT_NE(suburb, nullptr);
    EXPECT_EQ(suburb, &file.mDistrictKinds[1]);
    EXPECT_EQ(DistrictKindIndex(file, *suburb), 1U);
    EXPECT_EQ(DistrictKindNamed(file, "town"), &file.mDistrictKinds[0]);
    EXPECT_EQ(DistrictKindIndex(file, file.mDistrictKinds[0]), 0U);
}

TEST(RuleFile, FindsNoDistrictKindForANameItLacks) {
    RuleFile file;
    EXPECT_EQ(DistrictKindNamed(file, "town"), nullptr);
    file.mDistrictKinds.push_back(DistrictKind{.mName = "town"});
    EXPECT_EQ(DistrictKindNamed(file, "Town"), nullptr);
    EXPECT_EQ(DistrictKindNamed(file, ""), nullptr);
}

TEST(RuleFile, KeepsOnlyAWordThatIsNoKnownNameAsAPlainWord) {
    const std::string fact = Replace(kSmall, "centre = \"form\"", "centre = \"rank\"");
    ExpectMistake(fact, Find(fact, "rank\""), "can't be used in a calculation");
    const std::string word = Replace(kSmall, "centre = \"form\"", "centre = \"market\"");
    const Result<RuleFile> read = ReadRuleFile(word);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage;
    const auto& centre = read->mDistrictKinds.at(0).mStreets->mValues.at(1).mValue.at(0).mDo.mValue;
    EXPECT_EQ(centre.mKind, ValueKind::Word);
    EXPECT_EQ(centre.mWord, "market");
    ExpectAccepted(Replace(kSmall, "centre = \"form\"", "centre = \"centre.distance / 2\""));
}

TEST(RuleFile, KeepsAWordOfTheNotationAsAPlainWord) {
    for (const std::string_view word : {"around", "back", "rest", "x"}) {
        const Result<RuleFile> read = ReadRuleFile(
            Replace(kSmall, "technique = \"grid\"", std::format("technique = \"{}\"", word)));
        ASSERT_TRUE(read.has_value()) << word << ": " << read.error().mMessage;
        const auto& technique =
            read->mDistrictKinds.at(0).mStreets->mValues.at(0).mValue.at(0).mDo.mValue;
        EXPECT_EQ(technique.mKind, ValueKind::Word) << word;
        EXPECT_EQ(technique.mWord, word);
    }
    // More than the word alone is still a calculation.
    const std::string more = Replace(kSmall, "centre = \"form\"", "centre = \"back + 1\"");
    ExpectMistake(more, Find(more, "back + 1"), "found `back`");
}

TEST(RuleFile, KeepsBuildingsFactsOutOfPlacementButBuildingPartInStoreys) {
    const std::string placement = Replace(kSmall, "Lot = \"back { 12: Front | rest: Green }\"",
                                          "Lot = [{ when = \"building.corner\", do = \"Front\" }, "
                                          "{ do = \"Green\" }]");
    ExpectMistake(placement, Find(placement, "building.corner"), "can't be used here");
    const std::string storeys = Replace(
        kSmall, "storeys = \"2\"",
        "storeys = [{ when = \"building.part is side_wing\", do = \"1\" }, { do = \"2\" }]");
    ExpectAccepted(storeys);
    const std::string most = Replace(
        kSmall, "storeys_at_most = \"4\"",
        "storeys_at_most = [{ when = \"building.part is side_wing\", do = 3 }, { do = 4 }]");
    ExpectMistake(most, Find(most, "building.part"), "`building.part` can't be used here");
}

TEST(RuleFile, LetsStoreysAskTheChoicesOfALotButNotThoseOfABuilding) {
    // So that all buildings of a Lot can agree on their storeys.
    ExpectAccepted(Replace(kSmall, "storeys = \"2\"", "storeys = \"height + 1\""));
    ExpectAccepted(Replace(kSmall, "storeys = \"2\"", "storeys = \"share / 10 + 1\""));
    const std::string changed =
        Replace(kSmall, "storeys = \"2\"",
                "storeys = [{ when = \"colour is brick\", do = 3 }, { do = 2 }]");
    ExpectMistake(changed, Find(changed, "colour is"), "`colour` can't be used here");
    const std::string most =
        Replace(kSmall, "storeys_at_most = \"4\"", "storeys_at_most = \"height + 1\"");
    ExpectMistake(most, Find(most, "height + 1"), "`height` can't be used here");
    // A rule may use it.
    ExpectAccepted(
        Replace(kSmall, "Lot = \"back { 12: Front | rest: Green }\"",
                "Lot = [{ when = \"colour is brick\", do = \"Front\" }, { do = \"Green\" }]"));
}

TEST(RuleFile, KeepsAroundOutOfBuildings) {
    const std::string changed = Replace(kSmall, "Floor = \"across { repeat 2.5: Window }\"",
                                        "Floor = \"around { 1: Window | rest: Window }\"");
    ExpectMistake(changed, Find(changed, "around"), "`around` exists only in Placement");
    ExpectAccepted(Replace(kSmall, "Lot = \"back { 12: Front | rest: Green }\"",
                           "Lot = \"around { 3: Green | rest: Front }\""));
}

TEST(RuleFile, NeedsLeftAndRightForAChoiceAfterFrom) {
    const std::string changed = Replace(kSmall, "Lot = \"back { 12: Front | rest: Green }\"",
                                        "Lot = \"across from form { 12: Front | rest: Green }\"");
    ExpectMistake(changed, Find(changed, "form {"), "form");
    ExpectAccepted(Replace(kSmall, "Lot = \"back { 12: Front | rest: Green }\"",
                           "Lot = \"across from side { 12: Front | rest: Green }\""));
}

TEST(RuleFile, RejectsSharesWithASliderButNoRest) {
    const std::string changed = Replace(kSmall, "from = \"50%: brick | rest: ochre\"",
                                        "from = \"share: brick | 50%: ochre\"");
    ExpectMistake(changed, Find(changed, "share: brick"), "rest");
    ExpectAccepted(Replace(kSmall, "from = \"50%: brick | rest: ochre\"",
                           "from = \"share: brick | rest: ochre\""));
    const std::string yesNo =
        Replace(kSmall, "from = \"50%: brick | rest: ochre\"", "from = \"share: yes | 50%: no\"");
    ExpectMistake(yesNo, Find(yesNo, "share: yes"), "rest");
}

TEST(RuleFile, RejectsANumberComparedWithAName) {
    const std::string changed = Replace(kSmall, "rank is village", "centre.distance is village");
    ExpectMistake(changed, Find(changed, "village\""));
    ExpectAccepted(Replace(kSmall, "rank is village", "centre.distance > 100"));
}

// ---- Several mistakes, and the order of District Kinds

TEST(RuleFile, GivesTheFirstOfSeveralMistakes) {
    const std::string changed =
        Replace(Replace(Replace(kSmall, "Floor = \"across { repeat 2.5: Window }\"",
                                "Floor = \"across { repeat 2.5: Windw }\""),
                        "storeys = \"2\"", "storeys = \"street.lenght\""),
                "share = 60", "share = 160");
    ExpectMistake(changed, Find(changed, "160"), "percentage");
    ExpectMistake(Replace(changed, "160", "60"), Find(changed, "street.lenght"), "no fact");
    // A mistake in a choice doesn't make the rules that use it seem wrong as well.
    const std::string choice = Replace(
        Replace(kSmall, "from = \"50%: left | rest: right\"", "from = \"50%: left | 60%: right\""),
        "Lot = \"back { 12: Front | rest: Green }\"",
        "Lot = \"across from side { 12: Front | rest: Green }\"");
    ExpectMistake(choice, Find(choice, "50%: left |"), "shares add up to 110");
}

TEST(RuleFile, BlamesASliderBehindTheRulesThatDependOnIt) {
    // The Sliders stand last, and `colour` is picked by one of them.
    constexpr std::string_view kSliders =
        "\n[sliders]\nshare = { value = 20, min = 0, max = 30, step = 5, unit = \"%\", label = "
        "\"Share\" }\n";
    const std::string last =
        "format = 1\nera = \"Test\"\n\n[town.choices]\n"
        "colour = { per = \"lot\", from = \"share: brick | rest: ochre\" }\n\n"
        "[town.placement]\n"
        "Lot = [{ when = \"colour is brick\", do = \"Front\" }, { do = \"Green\" }]\n" +
        std::string(kSliders);
    ExpectAccepted(last);
    const std::string unit = Replace(last, "\"%\"", "\"km\"");
    ExpectMistake(unit, Find(unit, "\"km\""), "`unit` is");
    // A mistake of the rule's own that names neither still comes first.
    const std::string own = Replace(unit, "do = \"Front\"", "do = \"Facade\"");
    ExpectMistake(own, Find(own, "Facade"), "no shape called `Facade`");
}

TEST(RuleFile, KeepsTheOrderOfTheDistrictKindsInTheFile) {
    const std::string text = std::string(kSmall) +
                             "\n[zoo.choices]\nkind = { per = \"lot\", from = \"rest: a\" }\n"
                             "\n[apple]\nbased_on = \"town\"\n\n[middle.placement]\nLot = "
                             "\"Green\"\n\n[middle]\nbased_on = \"town\"\n";
    const Result<RuleFile> read = ReadRuleFile(text);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage << " " << read.error().mLine;
    ASSERT_EQ(read->mDistrictKinds.size(), 4U);
    EXPECT_EQ(read->mDistrictKinds[0].mName, "town");
    EXPECT_EQ(read->mDistrictKinds[1].mName, "zoo");
    EXPECT_EQ(read->mDistrictKinds[2].mName, "apple");
    EXPECT_EQ(read->mDistrictKinds[3].mName, "middle");
    // middle's own Lot replaces town's.
    EXPECT_EQ(read->mDistrictKinds[3].mPlacementRules.at(0).mCases.at(0).mDo.mValue.mKind,
              RuleKind::Shape);
}

// `name` repeated `count` times, with dots between.
std::string Dotted(std::string_view name, std::size_t count) {
    std::string key(name);
    for (std::size_t i = 1; i < count; ++i) {
        key += std::format(".{}", name);
    }
    return key;
}

TEST(RuleFile, NeverCrashesOnTablesInsideTables) {
    constexpr std::size_t kMany = 100'000;
    const std::string small(kSmall);
    // As the name of a table, as a key, in quotes, and behind texts that hold quotes and dots.
    for (const std::string& key :
         {std::format("[{}]\n", Dotted("a", kMany)), std::format("{} = 1\n", Dotted("a", kMany)),
          std::format("[{}]\n", Dotted("\"a.b\"", kMany)),
          std::format("[{}]\n", Dotted("'a' ", kMany))}) {
        const std::string text =
            std::format("{}{}{}", small, "# it's\n[t]\na = \"\\\" # .\"\nb = '''\n'\"''''\n", key);
        const Where where = Find(text, key.substr(0, 9), key.starts_with('[') ? 1 : 0);
        ExpectMistake(text, where, "a key has at most 16 parts");
    }
    // The deepest tables that toml++ lets through, 31 around a number, are read. Their keys don't
    // exist.
    constexpr std::size_t kDeep = 31;
    std::string deepest = small + "[t]\n";
    for (std::size_t i = 0; i < kDeep; ++i) {
        deepest += std::format("{} = {{ ", Dotted("a", 16));
    }
    deepest += "a = 1" + std::string(kDeep, '}') + "\n";
    ExpectMistake(deepest, Find(deepest, "a.a"), "no key called `a`");
    // Tables in braces, each with a key as long as it may be, end at a mistake of TOML.
    std::string nested = small + "[t]\n";
    for (std::size_t i = 0; i < kMany / 100; ++i) {
        nested += std::format("{} = {{ ", Dotted("a", 16));
    }
    const Result<RuleFile> read = ReadRuleFile(nested);
    ASSERT_FALSE(read.has_value());
    EXPECT_NE(read.error().mMessage.find("not valid TOML"), std::string::npos);
}

TEST(RuleFile, LimitsThePartsOfAKeyAlone) {
    const std::string small(kSmall);
    // 16 parts are read, and are then a key that doesn't exist.
    const std::string most = small + std::format("[{}]\n", Dotted("a", 16));
    ExpectMistake(most, Find(most, "a.a", 2), "no key called `a`");
    const std::string more = small + std::format("[{}]\n", Dotted("a", 17));
    ExpectMistake(more, Find(more, "a.a"), "a key has at most 16 parts");
    // Dots in comments and texts count for nothing.
    const std::string dots = Dotted("a", 40);
    ExpectAccepted(small + "# " + dots + "\n");
    ExpectAccepted(small + "[village]\nstreets = { note = [{ do = \"grid\" }] } # \"" + dots +
                   "\n");
    const std::string label = Replace(kSmall, "\"Share\"", "\"" + dots + "\"");
    ExpectAccepted(label);
    ExpectAccepted(Replace(kSmall, "\"Share\"", "'\\" + dots + "'"));
    ExpectAccepted(Replace(kSmall, "era = \"Test\"", "era = \"\"\"\n\"" + dots + "\n\"\"\""));
    // A mistake of TOML before the key comes back first.
    const std::string both = Replace(more, "storeys = \"2\"", "storeys = = 2");
    ExpectMistake(both, Find(both, "= = 2", 2), "not valid TOML");
}

TEST(RuleFile, ReportsACharacterBeyondAsciiOutsideTextsAndComments) {
    // toml++ 3.4.0 reaches undefined behaviour on these, so it never sees them.
    const std::string small(kSmall);
    for (const std::string_view line : {"a = 1 ü\n", "aü = 1\n", "[a ü]\n", "a = ü\n"}) {
        const std::string text = small + std::string(line);
        ExpectMistake(text, Find(text, "ü"), "a character beyond ASCII may only stand");
    }
    // A mistake of TOML before it comes back first.
    const std::string both = small + "a = = 1 ü\n";
    ExpectMistake(both, Find(both, "= 1 ü"), "not valid TOML");
    // In texts and comments, and as a byte order mark at the start, it is fine.
    ExpectAccepted(small + "# ü 🏠\n");
    ExpectAccepted(Replace(kSmall, "\"Share\"", "\"Grünfläche 🏠\""));
    ExpectAccepted("\xEF\xBB\xBF" + small);
}

// Reads `example` cut off after every byte, and checks that each one is read or has a mistake with
// a place in the file.
void ExpectNoCrashWhenCutShort(const std::string& example) {
    std::size_t errors = 0;
    std::size_t files = 0;
    for (std::size_t length = 0; length <= example.size(); ++length) {
        const Result<RuleFile> read = ReadRuleFile(std::string_view(example).substr(0, length));
        if (read.has_value()) {
            ++files;
        } else {
            ++errors;
            EXPECT_EQ(read.error().mCode, ErrorCode::RuleFileInvalid);
            EXPECT_GE(read.error().mLine, 1);
            EXPECT_GE(read.error().mColumn, 1);
        }
    }
    EXPECT_EQ(errors + files, example.size() + 1);
    EXPECT_GT(errors, 0U);
    EXPECT_GT(files, 0U);
}

TEST(RuleFile, NeverCrashesOnAFileCutShort) {
    for (const std::string_view name : {"example.toml", "buildings.toml"}) {
        SCOPED_TRACE(name);
        ExpectNoCrashWhenCutShort(ReadTestRules(name));
    }
}

// ---- Amenities

// The names of the Amenities of `kind`, in their order.
std::vector<std::string> AmenityNamesOf(const DistrictKind& kind) {
    std::vector<std::string> names;
    for (const AmenityDefinition& amenity : kind.mAmenities) {
        names.push_back(amenity.mName);
    }
    return names;
}

// The single number of a size with one case and neither `when` nor `chance`, or -1.
double OnlyNumber(const CityGrammar::Detail::Cases<CityGrammar::Detail::Calculation>& size) {
    if (size.size() != 1 || size[0].mWhen.has_value() || size[0].mChance.has_value() ||
        size[0].mDo.mValue.mKind != CalculationKind::Number) {
        return -1.0;
    }
    return size[0].mDo.mValue.mNumber;
}

TEST(RuleFile, ReadsEveryLineOfTheAmenitiesOfTheSpec) {
    const std::string file = ReadTestRules("amenities.toml");
    const Result<RuleFile> read = ReadRuleFile(file);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage << " at " << read.error().mLine << ":"
                                  << read.error().mColumn;
    const DistrictKind& kind = read->mDistrictKinds.at(0);
    ASSERT_EQ(AmenityNamesOf(kind),
              (std::vector<std::string>{"square", "church", "school", "market_hall", "court"}));
    const AmenityDefinition& square = kind.mAmenities[0];
    EXPECT_EQ(square.mKind, AmenityKind::Square);
    EXPECT_EQ(square.mPosition.mLine, 28);
    EXPECT_EQ(square.mPosition.mColumn, 1);
    ASSERT_TRUE(square.mOnePer.has_value());
    EXPECT_EQ(square.mOnePer->mValue, 250.0);
    EXPECT_EQ(square.mOnePer->mPosition.mColumn, 27);
    EXPECT_FALSE(square.mAtMost.has_value());
    EXPECT_EQ(square.mWhere.mValue, AmenityWhere::MainStreet);
    EXPECT_FALSE(square.mWhen.has_value());
    EXPECT_TRUE(square.mWidthM.empty());
    EXPECT_TRUE(square.mLengthM.empty());
    EXPECT_TRUE(square.mAreaSquareM.empty());

    const AmenityDefinition& church = kind.mAmenities[1];
    EXPECT_EQ(church.mKind, AmenityKind::Church);
    EXPECT_EQ(church.mOnePer->mValue, 600.0);
    EXPECT_EQ(church.mWhere.mValue, AmenityWhere::Square);
    EXPECT_EQ(OnlyNumber(church.mWidthM), 26.0);
    EXPECT_EQ(OnlyNumber(church.mLengthM), 50.0);
    EXPECT_TRUE(church.mAreaSquareM.empty());

    const AmenityDefinition& school = kind.mAmenities[2];
    EXPECT_EQ(school.mKind, AmenityKind::School);
    EXPECT_EQ(school.mOnePer->mValue, 300.0);
    EXPECT_EQ(school.mWhere.mValue, AmenityWhere::SideStreet);
    EXPECT_EQ(OnlyNumber(school.mWidthM), 60.0);

    const AmenityDefinition& hall = kind.mAmenities[3];
    EXPECT_EQ(hall.mKind, AmenityKind::MarketHall);
    EXPECT_EQ(hall.mOnePer->mValue, 1000.0);
    EXPECT_EQ(hall.mWhere.mValue, AmenityWhere::MainStreet);
    EXPECT_EQ(OnlyNumber(hall.mWidthM), 60.0);
    ASSERT_TRUE(hall.mWhen.has_value());
    EXPECT_EQ(hall.mWhen->mValue.mKind, ConditionKind::IsWord);
    EXPECT_EQ(hall.mWhen->mValue.mName.mText, "rank");
    EXPECT_EQ(hall.mWhen->mValue.mWord, "big_city");

    const AmenityDefinition& court = kind.mAmenities[4];
    EXPECT_EQ(court.mKind, AmenityKind::Court);
    EXPECT_FALSE(court.mOnePer.has_value());
    ASSERT_TRUE(court.mAtMost.has_value());
    EXPECT_EQ(court.mAtMost->mValue, 1);
    EXPECT_EQ(court.mWhere.mValue, AmenityWhere::Corner);
    ASSERT_TRUE(court.mWhen.has_value());
    EXPECT_EQ(court.mWhen->mValue.mKind, ConditionKind::Not);
}

TEST(RuleFile, TakesOverTheAmenitiesLineByLine) {
    const std::string file = ReadTestRules("amenities.toml");
    const Result<RuleFile> read = ReadRuleFile(file);
    ASSERT_TRUE(read.has_value());
    const DistrictKind& rows = read->mDistrictKinds.at(1);
    EXPECT_EQ(rows.mBasedOn, "tenements");
    // Those it doesn't have itself in their order, its own `school` in place of the other, and
    // its new ones after them.
    ASSERT_EQ(AmenityNamesOf(rows),
              (std::vector<std::string>{"square", "church", "school", "market_hall", "court",
                                        "park", "market_square"}));
    // Taken over.
    EXPECT_EQ(rows.mAmenities[1].mPosition.mLine, 29);
    EXPECT_EQ(OnlyNumber(rows.mAmenities[1].mLengthM), 50.0);
    EXPECT_EQ(rows.mAmenities[4].mAtMost->mValue, 1);
    // Its own line replaces the whole line, so the width of the other is gone.
    const AmenityDefinition& school = rows.mAmenities[2];
    EXPECT_EQ(school.mPosition.mLine, 39);
    EXPECT_EQ(school.mOnePer->mValue, 400.0);
    EXPECT_TRUE(school.mWidthM.empty());
}

TEST(RuleFile, AcceptsAnAmenityWithNeitherOnePerNorAtMost) {
    const std::string file = ReadTestRules("amenities.toml");
    const Result<RuleFile> read = ReadRuleFile(file);
    ASSERT_TRUE(read.has_value());
    const AmenityDefinition& park = read->mDistrictKinds.at(1).mAmenities.at(5);
    EXPECT_EQ(park.mKind, AmenityKind::Park);
    EXPECT_FALSE(park.mOnePer.has_value());
    EXPECT_FALSE(park.mAtMost.has_value());
    EXPECT_EQ(park.mWhere.mValue, AmenityWhere::OuterEdge);
    EXPECT_EQ(OnlyNumber(park.mWidthM), 40.0);
    ASSERT_TRUE(park.mWhen.has_value());
    EXPECT_EQ(park.mWhen->mValue.mKind, ConditionKind::Compare);
}

TEST(RuleFile, ReadsTheSizeOfAnAmenityAsACalculationOrCases) {
    const std::string file = ReadTestRules("amenities.toml");
    const Result<RuleFile> read = ReadRuleFile(file);
    ASSERT_TRUE(read.has_value());
    const AmenityDefinition& market = read->mDistrictKinds.at(1).mAmenities.at(6);
    EXPECT_EQ(market.mKind, AmenityKind::MarketSquare);
    EXPECT_EQ(market.mWhere.mValue, AmenityWhere::Centre);
    ASSERT_EQ(market.mAreaSquareM.size(), 1U);
    EXPECT_EQ(market.mAreaSquareM[0].mDo.mValue.mKind, CalculationKind::Product);
    ASSERT_EQ(market.mLengthM.size(), 2U);
    ASSERT_TRUE(market.mLengthM[0].mWhen.has_value());
    EXPECT_EQ(market.mLengthM[0].mWhen->mValue.mSides.at(0).mName.mText, "phase.main_buildings");
    EXPECT_EQ(market.mLengthM[0].mDo.mValue.mNumber, 32.0);
    EXPECT_FALSE(market.mLengthM[1].mWhen.has_value());
    EXPECT_EQ(market.mLengthM[1].mDo.mValue.mNumber, 23.0);
}

TEST(RuleFile, AcceptsTheAmenityOfALotInStoreysAndRulesThatEndInChurchOrPlayground) {
    const std::string file = ReadTestRules("amenities.toml");
    const Result<RuleFile> read = ReadRuleFile(file);
    ASSERT_TRUE(read.has_value());
    const DistrictKind& kind = read->mDistrictKinds.at(0);
    ASSERT_EQ(kind.mStoreys.size(), 2U);
    const auto& when = kind.mStoreys[0].mWhen;
    ASSERT_TRUE(when.has_value());
    EXPECT_EQ(when->mValue.mName.mText, "lot.amenity");
    EXPECT_EQ(when->mValue.mWord, "school");
    const RuleDefinition* lot = FindRule(kind.mPlacementRules, "Lot");
    ASSERT_NE(lot, nullptr);
    ASSERT_EQ(lot->mCases.size(), 3U);
    EXPECT_EQ(lot->mCases[0].mDo.mValue.mKind, RuleKind::Shape);
    EXPECT_EQ(lot->mCases[0].mDo.mValue.mShape.mText, "Church");
    // A rule named after an Amenity is an ordinary rule.
    EXPECT_EQ(lot->mCases[1].mDo.mValue.mShape.mKind, NameKind::Rule);
    EXPECT_EQ(lot->mCases[1].mDo.mValue.mShape.mText, "School");
    const RuleDefinition* yard = FindRule(kind.mPlacementRules, "Yard");
    ASSERT_NE(yard, nullptr);
    EXPECT_EQ(yard->mCases.at(0).mDo.mValue.mParts.at(0).mShape.mText, "Playground");
    EXPECT_EQ(yard->mCases.at(0).mDo.mValue.mParts.at(0).mShape.mKind, NameKind::Shape);
    const RuleDefinition* floor = FindRule(kind.mBuildingsRules, "Floor");
    ASSERT_NE(floor, nullptr);
    EXPECT_EQ(floor->mCases.at(0).mWhen->mValue.mName.mText, "building.amenity");
}

// kSmall with a line of `amenities`, which the tests below change in one place.
std::string WithAmenities() {
    return std::string(kSmall) +
           "\n[town.amenities]\n"
           "school = { one_per = 300, where = \"side_street\", width = 60, when = \"rank is "
           "big_city\" }\n";
}

TEST(RuleFile, RejectsMistakesInTheAmenities) {
    ExpectAccepted(WithAmenities());
    const std::string unknown = Replace(WithAmenities(), "school =", "scool =");
    const Error error = ExpectMistake(unknown, Find(unknown, "scool"),
                                      "no Amenity called `scool`. Did you mean `school`?");
    EXPECT_EQ(error.mKeyPath, "town.amenities.scool");
    const std::string where = Replace(WithAmenities(), "\"side_street\"", "\"sidestreet\"");
    ExpectMistake(where, Find(where, "\"sidestreet\""), "Did you mean `side_street`?");
    const std::string key = Replace(WithAmenities(), "width = 60", "widht = 60");
    ExpectMistake(key, Find(key, "widht"), "no key called `widht`. Did you mean `width`?");
    const std::string zero = Replace(WithAmenities(), "one_per = 300", "one_per = 0");
    ExpectMistake(zero, Find(zero, "0, where"), "`one_per` must be above 0");
    const std::string half = Replace(WithAmenities(), "one_per = 300", "at_most = 1.5");
    ExpectMistake(half, Find(half, "1.5"), "`at_most` must be a whole number above 0");
    const std::string lotFact = Replace(WithAmenities(), "rank is big_city", "street.width > 10");
    ExpectMistake(lotFact, Find(lotFact, "street.width > 10"), "`street.width` can't be used here");
    const std::string inSize =
        Replace(WithAmenities(), "width = 60", "width = [{ when = \"lot.corner\", do = 60 }]");
    ExpectMistake(inSize, Find(inSize, "lot.corner"), "`lot.corner` can't be used here");
}

TEST(RuleFile, AcceptsAnAmenityWithBothOnePerAndAtMost) {
    const std::string both =
        Replace(WithAmenities(), "one_per = 300", "one_per = 300, at_most = 2");
    const Result<RuleFile> read = ReadRuleFile(both);
    ASSERT_TRUE(read.has_value());
    const AmenityDefinition& school = read->mDistrictKinds.at(0).mAmenities.at(0);
    ASSERT_TRUE(school.mOnePer.has_value());
    EXPECT_EQ(school.mOnePer->mValue, 300.0);
    ASSERT_TRUE(school.mAtMost.has_value());
    EXPECT_EQ(school.mAtMost->mValue, 2);
}

TEST(RuleFile, LetsTheSizeAndWhenOfAnAmenityAskTheSliders) {
    const std::string sliders = Replace(WithAmenities(), "width = 60, when = \"rank is big_city\"",
                                        "width = \"width * 3\", when = \"share > 10\"");
    const Result<RuleFile> read = ReadRuleFile(sliders);
    ASSERT_TRUE(read.has_value());
    const AmenityDefinition& school = read->mDistrictKinds.at(0).mAmenities.at(0);
    ASSERT_EQ(school.mWidthM.size(), 1U);
    EXPECT_EQ(school.mWidthM[0].mDo.mValue.mKind, CalculationKind::Product);
    ASSERT_TRUE(school.mWhen.has_value());
    EXPECT_EQ(school.mWhen->mValue.mSides.at(0).mName.mKind, NameKind::Slider);
}

TEST(RuleFile, RejectsAOnePerThatIsNoNumberOrBelowZero) {
    const std::string word = Replace(WithAmenities(), "one_per = 300", "one_per = \"many\"");
    ExpectMistake(word, Find(word, "\"many\""), "`one_per` must be a number");
    const std::string negative = Replace(WithAmenities(), "one_per = 300", "one_per = -5");
    ExpectMistake(negative, Find(negative, "-5"), "`one_per` must be above 0, not -5");
    const std::string zero = Replace(WithAmenities(), "one_per = 300", "at_most = 0");
    ExpectMistake(zero, Find(zero, "0, where"), "`at_most` must be a whole number above 0");
}

TEST(RuleFile, NeedsWhereAndATableForAnAmenity) {
    const std::string noWhere = Replace(WithAmenities(), "where = \"side_street\", ", "");
    ExpectMistake(noWhere, Find(noWhere, "school ="), "the Amenity `school` needs `where`");
    const std::string notTable = Replace(WithAmenities(), "school = {", "school = 3\nchurch = {");
    ExpectMistake(notTable, Find(notTable, "3\n"), "an Amenity is a table");
    const std::string amenitiesNumber = Replace(kSmall, "lots = {", "amenities = 1\nlots = {");
    ExpectMistake(amenitiesNumber, Find(amenitiesNumber, "1\nlots"), "`amenities` must be a table");
    const std::string negative = Replace(WithAmenities(), "one_per = 300", "at_most = -2");
    ExpectMistake(negative, Find(negative, "-2"), "`at_most` must be a whole number above 0");
}

TEST(RuleFile, ChecksTheAmenityOfALotOrBuilding) {
    const std::string lot = "Lot = \"back { 12: Front | rest: Green }\"";
    const std::string unknown =
        Replace(kSmall, lot,
                "Lot = [{ when = \"lot.amenity is scool\", do = \"Front\" }, { do = \"Green\" }]");
    ExpectMistake(unknown, Find(unknown, "scool"), "Did you mean `school`?");
    ExpectAccepted(
        Replace(kSmall, lot,
                "Lot = [{ when = \"lot.amenity is none\", do = \"Front\" }, { do = \"Church\" }]"));
    const std::string floor = "Floor = \"across { repeat 2.5: Window }\"";
    const std::string inBuildings =
        Replace(kSmall, floor,
                "Floor = [{ when = \"lot.amenity is school\", do = \"Window\" }, "
                "{ do = \"Window\" }]");
    ExpectMistake(inBuildings, Find(inBuildings, "lot.amenity"),
                  "`lot.amenity` can't be used here");
    ExpectAccepted(Replace(kSmall, floor,
                           "Floor = [{ when = \"building.amenity is court\", do = \"Window\" }, "
                           "{ do = \"Window\" }]"));
    const std::string inPlacement = Replace(
        kSmall, lot,
        "Lot = [{ when = \"building.amenity is court\", do = \"Front\" }, { do = \"Green\" }]");
    ExpectMistake(inPlacement, Find(inPlacement, "building.amenity"), "can't be used here");
}

// ---- How many Main Buildings fit

// kSmall with `main_buildings_per_100_m` in town, and village based on town with `own` added.
std::string WithMainBuildings(std::string_view own = {}) {
    return Replace(kSmall, "[town]\n", "[town]\nmain_buildings_per_100_m = 4.3\n") +
           std::format("\n[village]\nbased_on = \"town\"\n{}", own);
}

TEST(RuleFile, ReadsHowManyMainBuildingsFitPer100MOrPerHectare) {
    const Result<RuleFile> per100M = ReadRuleFile(WithMainBuildings());
    ASSERT_TRUE(per100M.has_value()) << per100M.error().mMessage;
    const DistrictKind& town = per100M->mDistrictKinds.at(0);
    ASSERT_NO_FATAL_FAILURE(
        ExpectMainBuildingsFit(town, MainBuildingsPer::HundredMetresOfStreetFront, 4.3));
    EXPECT_EQ(town.mMainBuildingsFit->mCount.mPosition.mLine, 9);
    EXPECT_EQ(town.mMainBuildingsFit->mCount.mPosition.mColumn, 28);

    const std::string hectare =
        Replace(kSmall, "[town]\n", "[town]\nmain_buildings_per_hectare = 12\n");
    const Result<RuleFile> perHectare = ReadRuleFile(hectare);
    ASSERT_TRUE(perHectare.has_value()) << perHectare.error().mMessage;
    ExpectMainBuildingsFit(perHectare->mDistrictKinds.at(0), MainBuildingsPer::HectareOfBlocks,
                           12.0);
}

TEST(RuleFile, AcceptsADistrictKindThatSaysNothingAboutHowManyMainBuildingsFit) {
    const Result<RuleFile> read = ReadRuleFile(kSmall);
    ASSERT_TRUE(read.has_value());
    EXPECT_FALSE(read->mDistrictKinds.at(0).mMainBuildingsFit.has_value());
}

TEST(RuleFile, TakesOverHowManyMainBuildingsFitUnlessTheDistrictKindSaysItself) {
    // Taken over.
    const Result<RuleFile> taken = ReadRuleFile(WithMainBuildings());
    ASSERT_TRUE(taken.has_value()) << taken.error().mMessage;
    const DistrictKind& village = taken->mDistrictKinds.at(1);
    ASSERT_NO_FATAL_FAILURE(
        ExpectMainBuildingsFit(village, MainBuildingsPer::HundredMetresOfStreetFront, 4.3));
    EXPECT_EQ(village.mMainBuildingsFit->mCount.mPosition.mLine, 9);

    // Replaced by the same key.
    const Result<RuleFile> same = ReadRuleFile(WithMainBuildings("main_buildings_per_100_m = 7\n"));
    ASSERT_TRUE(same.has_value()) << same.error().mMessage;
    ExpectMainBuildingsFit(same->mDistrictKinds.at(1), MainBuildingsPer::HundredMetresOfStreetFront,
                           7.0);
    ExpectMainBuildingsFit(same->mDistrictKinds.at(0), MainBuildingsPer::HundredMetresOfStreetFront,
                           4.3);

    // Replaced by the other key, which is no mistake.
    const Result<RuleFile> other =
        ReadRuleFile(WithMainBuildings("main_buildings_per_hectare = 11.9\n"));
    ASSERT_TRUE(other.has_value()) << other.error().mMessage;
    ExpectMainBuildingsFit(other->mDistrictKinds.at(1), MainBuildingsPer::HectareOfBlocks, 11.9);
}

TEST(RuleFile, RejectsBothWaysOfSayingHowManyMainBuildingsFitInOneDistrictKind) {
    // At the one that stands later, whichever key it is.
    const std::string both =
        WithMainBuildings("main_buildings_per_hectare = 11.9\nmain_buildings_per_100_m = 7\n");
    const Error error = ExpectMistake(both, Find(both, "main_buildings_per_100_m = 7"),
                                      "a District Kind has `main_buildings_per_100_m` or "
                                      "`main_buildings_per_hectare`, not both");
    EXPECT_EQ(error.mKeyPath, "village.main_buildings_per_100_m");
    const std::string inTown = Replace(WithMainBuildings(), "\n[town.choices]",
                                       "main_buildings_per_hectare = 2\n\n[town.choices]");
    const Error townError =
        ExpectMistake(inTown, Find(inTown, "main_buildings_per_hectare"), "not both");
    EXPECT_EQ(townError.mKeyPath, "town.main_buildings_per_hectare");
}

TEST(RuleFile, RejectsAWrongNumberOfMainBuildingsThatFit) {
    const std::string_view key = "main_buildings_per_100_m = 4.3";
    const std::string zero = Replace(WithMainBuildings(), key, "main_buildings_per_100_m = 0");
    const Error error =
        ExpectMistake(zero, Find(zero, "0\n"), "`main_buildings_per_100_m` must be above 0, not 0");
    EXPECT_EQ(error.mKeyPath, "town.main_buildings_per_100_m");
    const std::string negative =
        Replace(WithMainBuildings(), key, "main_buildings_per_100_m = -4.3");
    ExpectMistake(negative, Find(negative, "-4.3"),
                  "`main_buildings_per_100_m` must be above 0, not -4.3");
    const std::string text =
        Replace(WithMainBuildings(), key, "main_buildings_per_100_m = \"4.3\"");
    ExpectMistake(text, Find(text, "\"4.3\""),
                  "`main_buildings_per_100_m` is a plain number, not a text");
    const std::string calculation =
        Replace(WithMainBuildings(), key, "main_buildings_per_100_m = \"2 * 2\"");
    ExpectMistake(calculation, Find(calculation, "\"2 * 2\""), "not a text");
    const std::string cases =
        Replace(WithMainBuildings(), key,
                "main_buildings_per_100_m = [{ when = \"rank is village\", do = 4 }, { do = 3 }]");
    ExpectMistake(cases, Find(cases, "[{"),
                  "`main_buildings_per_100_m` is one plain number, not a list of cases");
    const std::string hectare = WithMainBuildings("main_buildings_per_hectare = -1\n");
    ExpectMistake(hectare, Find(hectare, "-1"),
                  "`main_buildings_per_hectare` must be above 0, not -1");
    const std::string table =
        Replace(WithMainBuildings(), key, "main_buildings_per_100_m = { a = 1 }");
    ExpectMistake(table, Find(table, "{ a"), "`main_buildings_per_100_m` must be a number");
}

TEST(RuleFile, SuggestsTheRightKeyForHowManyMainBuildingsFit) {
    const std::string typo = Replace(WithMainBuildings(), "main_buildings_per_100_m = 4.3",
                                     "main_buildings_per_100m = 4.3");
    const Error error = ExpectMistake(typo, Find(typo, "main_buildings_per_100m"),
                                      "no key called `main_buildings_per_100m`. Did you mean "
                                      "`main_buildings_per_100_m`?");
    EXPECT_EQ(error.mKeyPath, "town.main_buildings_per_100m");
}

// ---- Roofs, the parts of walls and roofs, and church towers

// The names that the cases of a rule end in, case after case, in the order they stand.
std::vector<std::string> ShapesOf(const RuleDefinition& rule) {
    std::vector<std::string> shapes;
    for (const auto& read : rule.mCases) {
        const CityGrammar::Detail::Rule& value = read.mDo.mValue;
        if (value.mKind == RuleKind::Shape) {
            shapes.push_back(value.mShape.mText);
        }
        for (const auto& part : value.mParts) {
            shapes.push_back(part.mShape.mText);
        }
    }
    return shapes;
}

TEST(RuleFile, ReadsTheRoofsThePartsOfWallsAndRoofsAndTheChurchTowerOfTheSpec) {
    const std::string file = ReadTestRules("buildings.toml");
    const Result<RuleFile> read = ReadRuleFile(file);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage << " at " << read.error().mLine << ":"
                                  << read.error().mColumn;
    const DistrictKind& kind = read->mDistrictKinds.at(0);
    EXPECT_EQ(kind.mName, "tenements");

    // The roof: shares for the Main Building, a word for the others.
    ASSERT_EQ(kind.mRoof.size(), 2U);
    EXPECT_EQ(DescribeCases<RoofKind>(kind.mRoof, RoofNames()),
              "when building.part is main_building: 50%: mansard | 25%: steep_to_street | 25%: "
              "gabled; gabled");
    EXPECT_EQ(std::get<RoofKind>(kind.mRoof[1].mDo.mValue), RoofKind::Gabled);
    EXPECT_EQ(kind.mRoof[1].mDo.mPosition.mLine, 10);
    EXPECT_EQ(DescribeCases(kind.mRoofPitch), "when building.part is main_building: 0.75; 0.32");

    // Every rule for the buildings, ending in the new shapes.
    ASSERT_EQ(RuleNames(kind.mBuildingsRules),
              (std::vector<std::string>{"StreetWall", "GroundFloor", "Floor", "StreetRoof"}));
    const auto shapes = [&kind](std::string_view name) {
        const RuleDefinition* rule = FindRule(kind.mBuildingsRules, name);
        EXPECT_NE(rule, nullptr) << name;
        return rule != nullptr ? ShapesOf(*rule) : std::vector<std::string>{};
    };
    EXPECT_EQ(shapes("StreetWall"),
              (std::vector<std::string>{"GroundFloor", "Band", "Floor", "Cornice"}));
    EXPECT_EQ(shapes("GroundFloor"), (std::vector<std::string>{"Shops", "Door", "Gateway"}));
    EXPECT_EQ(shapes("Floor"), (std::vector<std::string>{"Plain", "Balcony", "Plain", "Window"}));
    EXPECT_EQ(shapes("StreetRoof"), (std::vector<std::string>{"Dormer"}));
    const RuleDefinition* wall = FindRule(kind.mBuildingsRules, "StreetWall");
    ASSERT_NE(wall, nullptr);
    const auto& parts = wall->mCases.at(0).mDo.mValue.mParts;
    ASSERT_EQ(parts.size(), 4U);
    EXPECT_EQ(wall->mCases[0].mDo.mValue.mDirection, CutDirection::Up);
    EXPECT_EQ(parts[0].mShape.mKind, NameKind::Rule);
    EXPECT_EQ(parts[1].mShape.mKind, NameKind::Shape);
    EXPECT_EQ(parts[1].mSizes.at(0).mNumber, 0.3);
    EXPECT_EQ(parts[2].mKind, SizeKind::Repeat);
    EXPECT_EQ(parts[3].mSizes.at(0).mNumber, 0.45);
    const RuleDefinition* floor = FindRule(kind.mBuildingsRules, "Floor");
    ASSERT_NE(floor, nullptr);
    ASSERT_TRUE(floor->mCases.at(0).mWhen.has_value());
    EXPECT_EQ(floor->mCases[0].mWhen->mValue.mKind, ConditionKind::And);
    EXPECT_EQ(floor->mCases[0].mDo.mValue.mParts.at(1).mSizes.at(0).mNumber, 2.7);

    // The church, with its tower.
    ASSERT_EQ(kind.mAmenities.size(), 1U);
    const AmenityDefinition& church = kind.mAmenities[0];
    EXPECT_EQ(church.mKind, AmenityKind::Church);
    EXPECT_EQ(church.mOnePer->mValue, 600.0);
    EXPECT_EQ(church.mWhere.mValue, AmenityWhere::Square);
    EXPECT_EQ(OnlyNumber(church.mWidthM), 26.0);
    EXPECT_EQ(OnlyNumber(church.mLengthM), 50.0);
    EXPECT_EQ(OnlyNumber(church.mTowerHeightM), 37.0);
    ASSERT_EQ(church.mTowerTop.size(), 1U);
    EXPECT_EQ(std::get<TowerTop>(church.mTowerTop[0].mDo.mValue), TowerTop::Spire);
}

TEST(RuleFile, TakesOverTheRoofAndHasItsOwnRoofPitch) {
    const std::string file = ReadTestRules("buildings.toml");
    const Result<RuleFile> read = ReadRuleFile(file);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage;
    const DistrictKind& tenements = read->mDistrictKinds.at(0);
    const DistrictKind& rows = read->mDistrictKinds.at(1);
    EXPECT_EQ(rows.mBasedOn, "tenements");
    EXPECT_EQ(DescribeCases<RoofKind>(rows.mRoof, RoofNames()),
              DescribeCases<RoofKind>(tenements.mRoof, RoofNames()));
    EXPECT_EQ(rows.mRoof.at(0).mDo.mPosition.mLine, tenements.mRoof.at(0).mDo.mPosition.mLine);
    // Its own slope asks about the roof that was picked.
    EXPECT_EQ(DescribeCases(rows.mRoofPitch),
              "when building.roof is hipped: 0.9; when building.roof is mansard: 1.1; 0.75");
    EXPECT_EQ(DescribeCases(tenements.mRoofPitch),
              "when building.part is main_building: 0.75; 0.32");
}

TEST(RuleFile, ReadsATowerTopAsAWordSharesOrCasesAndATowerHeightAsCases) {
    const std::string file = ReadTestRules("buildings.toml");
    const Result<RuleFile> read = ReadRuleFile(file);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage;
    const DistrictKind& rows = read->mDistrictKinds.at(1);
    ASSERT_EQ(rows.mAmenities.size(), 1U);
    const AmenityDefinition& church = rows.mAmenities[0];
    EXPECT_EQ(church.mWhere.mValue, AmenityWhere::Centre);
    EXPECT_EQ(DescribeCases(church.mTowerHeightM), "when rank is big_city: 45; (calculation)");
    EXPECT_EQ(church.mTowerHeightM.at(1).mDo.mValue.mKind, CalculationKind::Sum);
    EXPECT_EQ(DescribeCases<TowerTop>(church.mTowerTop, TowerTopNames()),
              "when rank is village: saddle_roof; 34%: saddle_roof | 33%: pyramid | 33%: onion");
    EXPECT_EQ(std::get<TowerTop>(church.mTowerTop.at(0).mDo.mValue), TowerTop::SaddleRoof);

    const std::string shares = Replace(WithAmenities(), "school = {",
                                       "church = { where = \"square\", tower_top = \"50%: onion | "
                                       "rest: pyramid\" }\nschool = {");
    const Result<RuleFile> withShares = ReadRuleFile(shares);
    ASSERT_TRUE(withShares.has_value()) << withShares.error().mMessage;
    EXPECT_EQ(DescribeCases<TowerTop>(withShares->mDistrictKinds.at(0).mAmenities.at(0).mTowerTop,
                                      TowerTopNames()),
              "50%: onion | rest: pyramid");
}

TEST(RuleFile, NamesTheTowerTopsInTheOrderOfTowerTop) {
    const std::vector<std::string_view> names(TowerTopNames().begin(), TowerTopNames().end());
    EXPECT_EQ(names, (std::vector<std::string_view>{"saddle_roof", "pyramid", "onion", "spire"}));
    EXPECT_EQ(names.at(static_cast<std::size_t>(TowerTop::Onion)), "onion");
    EXPECT_EQ(names.at(static_cast<std::size_t>(TowerTop::Spire)), "spire");
}

TEST(RuleFile, AcceptsEveryPartOfWallsAndRoofsInBuildings) {
    const std::vector<std::string_view> parts = {
        "Plain",   "Door", "Gateway", "ShutteredWindow", "TimberWindow", "TimberWall", "Balcony",
        "Cornice", "Band", "Dormer",  "Chimney",         "SolarPanels",  "Bay",        "FlatBay"};
    for (const std::string_view part : parts) {
        const std::string changed =
            Replace(kSmall, "Floor = \"across { repeat 2.5: Window }\"",
                    std::format("Floor = \"across {{ repeat 2.5: {} }}\"", part));
        const Result<RuleFile> read = ReadRuleFile(changed);
        ASSERT_TRUE(read.has_value()) << part << ": " << read.error().mMessage;
        const RuleDefinition* floor = FindRule(read->mDistrictKinds.at(0).mBuildingsRules, "Floor");
        ASSERT_NE(floor, nullptr);
        const auto& shape = floor->mCases.at(0).mDo.mValue.mParts.at(0).mShape;
        EXPECT_EQ(shape.mKind, NameKind::Shape) << part;
        EXPECT_EQ(shape.mText, part);
    }
}

TEST(RuleFile, KeepsANameThatARuleHasForTheRule) {
    const std::string changed = Replace(kSmall, "Floor = \"across { repeat 2.5: Window }\"",
                                        "Floor = \"across { repeat 2.5: Door }\"\n"
                                        "Door = \"across { rest: Window }\"");
    const Result<RuleFile> read = ReadRuleFile(changed);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage;
    const RuleDefinition* floor = FindRule(read->mDistrictKinds.at(0).mBuildingsRules, "Floor");
    ASSERT_NE(floor, nullptr);
    EXPECT_EQ(floor->mCases.at(0).mDo.mValue.mParts.at(0).mShape.mKind, NameKind::Rule);
}

TEST(RuleFile, LetsTheRoofPitchAndTheBuildingsAskAboutAMansard) {
    const std::string pitch =
        Replace(kSmall, "storeys_at_most = \"4\"",
                "storeys_at_most = \"4\"\nroof = \"mansard\"\nroof_pitch = [{ when = "
                "\"building.roof is mansard\", do = 1.4 }, { do = \"0.5 + 0.25\" }]");
    const Result<RuleFile> read = ReadRuleFile(pitch);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage;
    const DistrictKind& town = read->mDistrictKinds.at(0);
    EXPECT_EQ(DescribeCases<RoofKind>(town.mRoof, RoofNames()), "mansard");
    EXPECT_EQ(DescribeCases(town.mRoofPitch), "when building.roof is mansard: 1.4; (calculation)");
    ExpectAccepted(Replace(kSmall, "Floor = \"across { repeat 2.5: Window }\"",
                           "Floor = [{ when = \"building.roof is mansard\", do = "
                           "\"Window\" }, { do = \"Dormer\" }]"));
    // A roof_pitch next to a roof it doesn't count for is no mistake.
    ExpectAccepted(Replace(kSmall, "storeys_at_most = \"4\"",
                           "storeys_at_most = \"4\"\nroof = \"flat\"\nroof_pitch = 0.3"));
}

TEST(RuleFile, AcceptsADistrictKindWithoutRoofOrTower) {
    const Result<RuleFile> read = ReadRuleFile(WithAmenities());
    ASSERT_TRUE(read.has_value());
    const DistrictKind& town = read->mDistrictKinds.at(0);
    EXPECT_TRUE(town.mRoof.empty());
    EXPECT_TRUE(town.mRoofPitch.empty());
    EXPECT_TRUE(town.mAmenities.at(0).mTowerHeightM.empty());
    EXPECT_TRUE(town.mAmenities.at(0).mTowerTop.empty());
}

// kSmall with the line `line` after `storeys_at_most`, such as a `roof` or a `roof_pitch`.
std::string WithRoof(std::string_view line) {
    return Replace(kSmall, "storeys_at_most = \"4\"",
                   std::format("storeys_at_most = \"4\"\n{}", line));
}

TEST(RuleFile, RejectsMistakesInTheRoof) {
    const std::string typo = WithRoof("roof = \"mansart\"");
    const Error error = ExpectMistake(typo, Find(typo, "\"mansart\""), "Did you mean `mansard`?");
    EXPECT_EQ(error.mKeyPath, "town.placement.roof");
    const std::string number = WithRoof("roof = 2");
    ExpectMistake(number, Find(number, "2\n"),
                  "`roof` is `flat`, `gabled`, `hipped`, `mansard` or `steep_to_street`, or "
                  "shares of these words");
    const std::string sharesNumber = WithRoof("roof = \"50%: flat | 50%: 3\"");
    ExpectMistake(sharesNumber, Find(sharesNumber, "50%: 3"),
                  "the results of `roof` must be words, and `3` is a number");
    const std::string sharesWord = WithRoof("roof = \"50%: flat | 50%: hiped\"");
    const Error wordError = ExpectMistake(sharesWord, Find(sharesWord, "50%: hiped"),
                                          "`hiped` is no result for `roof`");
    EXPECT_NE(wordError.mMessage.find("Did you mean `hipped`?"), std::string::npos);
    const std::string inCases = WithRoof("roof = [{ when = \"building.part is side_wing\", do = "
                                         "\"flat\" }, { do = \"gabeld\" }]");
    ExpectMistake(inCases, Find(inCases, "\"gabeld\""), "Did you mean `gabled`?");
    const std::string itself = WithRoof("roof = [{ when = \"building.roof is flat\", do = "
                                        "\"flat\" }, { do = \"gabled\" }]");
    ExpectMistake(itself, Find(itself, "building.roof"), "`building.roof` can't be used here");
    const std::string typoKey = WithRoof("rof = \"flat\"");
    ExpectMistake(typoKey, Find(typoKey, "rof ="), "Did you mean `roof`?");
}

TEST(RuleFile, RejectsARoofPitchThatIsNotAboveZero) {
    const std::string zero = WithRoof("roof_pitch = 0");
    const Error error =
        ExpectMistake(zero, Find(zero, "0\nLot"), "`roof_pitch` must be above 0, not 0");
    EXPECT_EQ(error.mKeyPath, "town.placement.roof_pitch");
    const std::string negative = WithRoof("roof_pitch = -1");
    ExpectMistake(negative, Find(negative, "-1"), "`roof_pitch` must be above 0, not -1");
    const std::string inCase = WithRoof("roof_pitch = [{ when = \"building.roof is hipped\", do = "
                                        "-0.5 }, { do = 1 }]");
    ExpectMistake(inCase, Find(inCase, "-0.5"), "`roof_pitch` must be above 0, not -0.5");
    // A number in a text is a plain number too.
    const std::string zeroText = WithRoof("roof_pitch = \"0\"");
    ExpectMistake(zeroText, Find(zeroText, "\"0\""), "`roof_pitch` must be above 0, not 0");
    ExpectAccepted(WithRoof("roof_pitch = \"0.75\""));
    const std::string storeyFact = WithRoof("roof_pitch = \"storey.number / 2\"");
    ExpectMistake(storeyFact, Find(storeyFact, "storey.number"),
                  "`storey.number` can't be used here");
}

// ---- The heights of a building

TEST(RuleFile, ReadsTheFourHeightsOfABuilding) {
    const std::string heights =
        WithRoof("base_height = 0.5\nground_floor_height = \"3 + 1\"\n"
                 "storey_height = [{ when = \"building.part is side_wing\", do = 2.9 }, "
                 "{ do = \"3.2\" }]\nattic_height = \"street.width / 20\"");
    const Result<RuleFile> read = ReadRuleFile(heights);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage;
    const DistrictKind& town = read->mDistrictKinds.at(0);
    EXPECT_EQ(DescribeCases(town.mBaseHeightM), "0.5");
    EXPECT_EQ(DescribeCases(town.mGroundFloorHeightM), "(calculation)");
    EXPECT_EQ(DescribeCases(town.mStoreyHeightM), "when building.part is side_wing: 2.9; 3.2");
    EXPECT_EQ(DescribeCases(town.mAtticHeightM), "(calculation)");
    EXPECT_EQ(town.mBaseHeightM.at(0).mDo.mPosition.mLine, Find(heights, "base_height").mLine);
}

TEST(RuleFile, LeavesTheHeightsEmptyWhenTheFileSaysNothing) {
    const Result<RuleFile> read = ReadRuleFile(kSmall);
    ASSERT_TRUE(read.has_value());
    const DistrictKind& town = read->mDistrictKinds.at(0);
    EXPECT_TRUE(town.mBaseHeightM.empty());
    EXPECT_TRUE(town.mGroundFloorHeightM.empty());
    EXPECT_TRUE(town.mStoreyHeightM.empty());
    EXPECT_TRUE(town.mAtticHeightM.empty());
}

TEST(RuleFile, TakesOverEachHeightOnItsOwn) {
    const std::string text =
        WithRoof("base_height = 0.5\nground_floor_height = 4\nstorey_height = 3.2\n"
                 "attic_height = 0.8") +
        "\n[village]\nbased_on = \"town\"\n\n[village.placement]\nstorey_height = 2.6\n"
        "attic_height = 0\n";
    const Result<RuleFile> read = ReadRuleFile(text);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage;
    const DistrictKind& village = read->mDistrictKinds.at(1);
    EXPECT_EQ(village.mName, "village");
    EXPECT_EQ(DescribeCases(village.mBaseHeightM), "0.5");
    EXPECT_EQ(DescribeCases(village.mGroundFloorHeightM), "4");
    EXPECT_EQ(DescribeCases(village.mStoreyHeightM), "2.6");
    EXPECT_EQ(DescribeCases(village.mAtticHeightM), "0");
    const DistrictKind& town = read->mDistrictKinds.at(0);
    EXPECT_EQ(DescribeCases(town.mStoreyHeightM), "3.2");
    EXPECT_EQ(DescribeCases(town.mAtticHeightM), "0.8");
}

TEST(RuleFile, RejectsANegativeHeight) {
    const std::string negative = WithRoof("storey_height = -1");
    const Error error =
        ExpectMistake(negative, Find(negative, "-1"), "`storey_height` must be at least 0, not -1");
    EXPECT_EQ(error.mKeyPath, "town.placement.storey_height");
    EXPECT_EQ(error.mLine, Find(negative, "storey_height").mLine);
    // The notation has no minus before a number, so a text can't hold a negative one.
    const std::string inText = WithRoof("base_height = \"-0.5\"");
    const Error textError = ExpectMistake(inText, Find(inText, "-0.5"), "found `-`");
    EXPECT_EQ(textError.mKeyPath, "town.placement.base_height");
    const std::string inCase = WithRoof(
        "attic_height = [{ when = \"building.part is side_wing\", do = -0.2 }, { do = 1 }]");
    ExpectMistake(inCase, Find(inCase, "-0.2"), "`attic_height` must be at least 0, not -0.2");
    const std::string ground = WithRoof("ground_floor_height = -4");
    const Error groundError = ExpectMistake(ground, Find(ground, "-4"),
                                            "`ground_floor_height` must be at least 0, not -4");
    EXPECT_EQ(groundError.mKeyPath, "town.placement.ground_floor_height");
    ExpectAccepted(WithRoof("storey_height = 0"));
}

TEST(RuleFile, LetsTheHeightsAskWhatTheStoreysMayAsk) {
    ExpectAccepted(WithRoof("storey_height = [{ when = \"building.part is garage\", do = 2.4 }, "
                            "{ when = \"lot.corner and street.width > 20\", do = 3.5 }, "
                            "{ do = 3 }]"));
    const std::string roof =
        WithRoof("attic_height = [{ when = \"building.roof is flat\", do = 1 }, { do = 0 }]");
    ExpectMistake(roof, Find(roof, "building.roof"), "`building.roof` can't be used here");
    ExpectAccepted(WithRoof("base_height = \"height / 2\""));
    const std::string choice =
        WithRoof("base_height = [{ when = \"colour is brick\", do = 1 }, { do = 0 }]");
    ExpectMistake(choice, Find(choice, "colour is"), "can't be used here");
    const std::string storey = WithRoof("storey_height = \"storey.number\"");
    ExpectMistake(storey, Find(storey, "storey.number"), "`storey.number` can't be used here");
    const std::string typo = WithRoof("storey_heights = 3");
    ExpectMistake(typo, Find(typo, "storey_heights"), "Did you mean `storey_height`?");
}

TEST(RuleFile, KeepsTheRoofPartsOutOfPlacement) {
    const std::string dormer = Replace(kSmall, "Lot = \"back { 12: Front | rest: Green }\"",
                                       "Lot = \"back { 12: Front | rest: Dormer }\"");
    ExpectMistake(dormer, Find(dormer, "Dormer"), "`Dormer` can't be used here");
}

TEST(RuleFile, ReadsABayInPlacementAndInBuildings) {
    const std::string bay = Replace(Replace(kSmall, "Lot = \"back { 12: Front | rest: Green }\"",
                                            "Lot = \"back { 12: Front | 3: Bay | rest: Green }\""),
                                    "Floor = \"across { repeat 2.5: Window }\"",
                                    "Floor = \"across { rest: Plain | 3: Bay | rest: Plain }\"");
    const Result<RuleFile> read = ReadRuleFile(bay);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage;
    const DistrictKind& town = read->mDistrictKinds.at(0);
    const RuleDefinition* floor = FindRule(town.mBuildingsRules, "Floor");
    ASSERT_NE(floor, nullptr);
    const auto& inBuildings = floor->mCases.at(0).mDo.mValue.mParts.at(1).mShape;
    EXPECT_EQ(inBuildings.mKind, NameKind::Shape);
    ASSERT_LT(inBuildings.mIndex, Shapes().size());
    EXPECT_EQ(Shapes()[inBuildings.mIndex].mName, "Bay");
    const RuleDefinition* lot = FindRule(town.mPlacementRules, "Lot");
    ASSERT_NE(lot, nullptr);
    const auto& inPlacement = lot->mCases.at(0).mDo.mValue.mParts.at(1).mShape;
    EXPECT_EQ(inPlacement.mKind, NameKind::Shape);
    EXPECT_EQ(inPlacement.mIndex, inBuildings.mIndex);
}

TEST(RuleFile, RejectsMistakesInAChurchTower) {
    const std::string onSchool = Replace(WithAmenities(), "width = 60", "tower_height = 30");
    const Error error =
        ExpectMistake(onSchool, Find(onSchool, "tower_height"), "only `church` can have");
    EXPECT_EQ(error.mKeyPath, "town.amenities.school.tower_height");
    const std::string topOnSchool = Replace(WithAmenities(), "width = 60", "tower_top = \"spire\"");
    ExpectMistake(topOnSchool, Find(topOnSchool, "tower_top"),
                  "only `church` can have `tower_top`");

    const std::string church = Replace(WithAmenities(), "school = {", "church = {");
    ExpectAccepted(Replace(church, "width = 60", "tower_height = 30, tower_top = \"onion\""));
    const std::string spike = Replace(church, "width = 60", "tower_top = \"spike\"");
    ExpectMistake(spike, Find(spike, "\"spike\""), "Did you mean `spire`?");
    const std::string lotFact =
        Replace(church, "width = 60", "tower_height = \"street.width * 2\"");
    ExpectMistake(lotFact, Find(lotFact, "street.width * 2"), "`street.width` can't be used here");
    const std::string lotCase = Replace(
        church, "width = 60", "tower_height = [{ when = \"lot.corner\", do = 40 }, { do = 30 }]");
    ExpectMistake(lotCase, Find(lotCase, "lot.corner"), "`lot.corner` can't be used here");
    const std::string topNumber = Replace(church, "width = 60", "tower_top = 3");
    ExpectMistake(topNumber, Find(topNumber, "3,"),
                  "`tower_top` is `saddle_roof`, `pyramid`, `onion` or `spire`");
}

} // namespace

// ---- How a building looks

namespace {

// kSmall with `line` among the keys of its buildings.
std::string WithLook(std::string_view line) {
    return Replace(kSmall, "[town.buildings]\n", std::format("[town.buildings]\n{}\n", line));
}

// The names of the colours that `cases` give, in their order, for words, and "(shares)" for
// shares.
std::vector<std::string_view>
ColoursOf(const CityGrammar::Detail::Cases<CityGrammar::Detail::WordOrShares<std::size_t>>& cases) {
    std::vector<std::string_view> names;
    for (const auto& read : cases) {
        const auto* colour = std::get_if<std::size_t>(&read.mDo.mValue);
        names.push_back(colour != nullptr ? Colours()[*colour].mName : "(shares)");
    }
    return names;
}

} // namespace

TEST(RuleFile, ReadsTheColoursAndSizesOfABuildingBesideItsRules) {
    const std::string text =
        WithLook("wall_colour = [{ when = \"colour is ochre\", do = \"ochre\" }, { do = \"brick\" "
                 "}]\nground_floor_colour = \"stone\"\nroof_colour = \"60%: slate | rest: red\"\n"
                 "upper_roof_colour = \"tin\"\nframe_colour = \"dark_frame\"\n"
                 "eaves_overhang = 0.4\nplinth_height = \"building.base_height + 0.2\"\n"
                 "window_width = 1.1\nwindow_height = [{ when = \"building.storeys > 3\", do = 1.6 "
                 "}, { do = 1.4 }]\nwindow_sill = 0.9\nset_back_floor = \"building.depth / 6\"");
    const Result<RuleFile> read = ReadRuleFile(text);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage << " at " << read.error().mLine;
    const DistrictKind& town = read->mDistrictKinds.at(0);
    EXPECT_EQ(ColoursOf(town.mWallColour), (std::vector<std::string_view>{"ochre", "brick"}));
    ASSERT_TRUE(town.mWallColour.at(0).mWhen.has_value());
    EXPECT_EQ(town.mWallColour[0].mWhen->mValue.mName.mKind, NameKind::Choice);
    EXPECT_EQ(ColoursOf(town.mGroundFloorColour), (std::vector<std::string_view>{"stone"}));
    EXPECT_EQ(ColoursOf(town.mRoofColour), (std::vector<std::string_view>{"(shares)"}));
    EXPECT_EQ(std::get<Shares>(town.mRoofColour.at(0).mDo.mValue).mParts.size(), 2U);
    EXPECT_EQ(ColoursOf(town.mUpperRoofColour), (std::vector<std::string_view>{"tin"}));
    EXPECT_EQ(ColoursOf(town.mFrameColour), (std::vector<std::string_view>{"dark_frame"}));
    EXPECT_EQ(DescribeCases(town.mEavesOverhangM), "0.4");
    EXPECT_EQ(DescribeCases(town.mPlinthHeightM), "(calculation)");
    EXPECT_EQ(DescribeCases(town.mWindowWidthM), "1.1");
    EXPECT_EQ(town.mWindowHeightM.size(), 2U);
    EXPECT_EQ(DescribeCases(town.mWindowSillM), "0.9");
    EXPECT_EQ(DescribeCases(town.mSetBackFloorM), "(calculation)");
    EXPECT_EQ(town.mGroundFloorColour.at(0).mDo.mPosition.mLine,
              Find(text, "ground_floor_colour").mLine);
    // The rules of the section stay as they were.
    EXPECT_EQ(RuleNames(town.mBuildingsRules), (std::vector<std::string>{"Wall", "Floor"}));
}

TEST(RuleFile, LeavesTheColoursAndSizesEmptyWhenTheFileSaysNothing) {
    const Result<RuleFile> read = ReadRuleFile(kSmall);
    ASSERT_TRUE(read.has_value());
    const DistrictKind& town = read->mDistrictKinds.at(0);
    EXPECT_TRUE(town.mWallColour.empty());
    EXPECT_TRUE(town.mGroundFloorColour.empty());
    EXPECT_TRUE(town.mRoofColour.empty());
    EXPECT_TRUE(town.mUpperRoofColour.empty());
    EXPECT_TRUE(town.mFrameColour.empty());
    EXPECT_TRUE(town.mEavesOverhangM.empty());
    EXPECT_TRUE(town.mPlinthHeightM.empty());
    EXPECT_TRUE(town.mWindowWidthM.empty());
    EXPECT_TRUE(town.mWindowHeightM.empty());
    EXPECT_TRUE(town.mWindowSillM.empty());
    EXPECT_TRUE(town.mSetBackFloorM.empty());
}

TEST(RuleFile, ADistrictKindThatSetsOnlyTheRoofColourKeepsTheOtherKeysOfItsBase) {
    const std::string text =
        WithLook("wall_colour = \"ochre\"\nground_floor_colour = \"stone\"\n"
                 "roof_colour = \"slate\"\nupper_roof_colour = \"tin\"\n"
                 "frame_colour = \"dark_frame\"\neaves_overhang = 0.4\nplinth_height = 0.5\n"
                 "window_width = 1.1\nwindow_height = 1.6\nwindow_sill = 0.9\n"
                 "set_back_floor = 2") +
        "\n[village]\nbased_on = \"town\"\n\n[village.buildings]\nroof_colour = \"red\"\n";
    const Result<RuleFile> read = ReadRuleFile(text);
    ASSERT_TRUE(read.has_value()) << read.error().mMessage << " at " << read.error().mLine;
    const DistrictKind& village = read->mDistrictKinds.at(1);
    EXPECT_EQ(village.mName, "village");
    EXPECT_EQ(ColoursOf(village.mRoofColour), (std::vector<std::string_view>{"red"}));
    EXPECT_EQ(ColoursOf(village.mWallColour), (std::vector<std::string_view>{"ochre"}));
    EXPECT_EQ(ColoursOf(village.mGroundFloorColour), (std::vector<std::string_view>{"stone"}));
    EXPECT_EQ(ColoursOf(village.mUpperRoofColour), (std::vector<std::string_view>{"tin"}));
    EXPECT_EQ(ColoursOf(village.mFrameColour), (std::vector<std::string_view>{"dark_frame"}));
    EXPECT_EQ(DescribeCases(village.mEavesOverhangM), "0.4");
    EXPECT_EQ(DescribeCases(village.mPlinthHeightM), "0.5");
    EXPECT_EQ(DescribeCases(village.mWindowWidthM), "1.1");
    EXPECT_EQ(DescribeCases(village.mWindowHeightM), "1.6");
    EXPECT_EQ(DescribeCases(village.mWindowSillM), "0.9");
    EXPECT_EQ(DescribeCases(village.mSetBackFloorM), "2");
    // It keeps the rules of its base too, and the base its own roof colour.
    EXPECT_EQ(RuleNames(village.mBuildingsRules), (std::vector<std::string>{"Wall", "Floor"}));
    EXPECT_EQ(ColoursOf(read->mDistrictKinds.at(0).mRoofColour),
              (std::vector<std::string_view>{"slate"}));
}

TEST(RuleFile, RejectsAnUnknownKeyOfTheLookOfABuildingWithASuggestion) {
    const std::string text = WithLook("wall_colur = \"ochre\"");
    const Error error =
        ExpectMistake(text, Find(text, "wall_colur"), "Did you mean `wall_colour`?");
    EXPECT_EQ(error.mKeyPath, "town.buildings.wall_colur");
    // A word far from every key says how rules are named.
    const std::string other = WithLook("height = 3");
    const Error otherError = ExpectMistake(other, Find(other, "height = 3"),
                                           "the name of a rule starts with a capital letter");
    EXPECT_EQ(otherError.mKeyPath, "town.buildings.height");
}

TEST(RuleFile, RejectsAnUnknownColourWithASuggestion) {
    const std::string text = WithLook("wall_colour = \"ochra\"");
    const Error error = ExpectMistake(text, Find(text, "\"ochra\""), "Did you mean `ochre`?");
    EXPECT_EQ(error.mKeyPath, "town.buildings.wall_colour");
    const std::string inShares = WithLook("roof_colour = \"50%: slate | rest: coper\"");
    const Error sharesError = ExpectMistake(inShares, Find(inShares, "rest: coper"),
                                            "`coper` is no result for `roof_colour`");
    EXPECT_NE(sharesError.mMessage.find("Did you mean `copper`?"), std::string::npos);
    EXPECT_EQ(sharesError.mKeyPath, "town.buildings.roof_colour");
    const std::string inCase =
        WithLook("frame_colour = [{ when = \"street.main\", do = \"dark_frame\" }, "
                 "{ do = \"white_frme\" }]");
    const Error caseError =
        ExpectMistake(inCase, Find(inCase, "\"white_frme\""), "Did you mean `white_frame`?");
    EXPECT_EQ(caseError.mKeyPath, "town.buildings.frame_colour[1].do");
    // The bare name of a choice is no colour: a case asks it.
    const std::string choice = WithLook("wall_colour = \"colour\"");
    ExpectMistake(choice, Find(choice, "\"colour\""), "`wall_colour` is `cream`");
}

TEST(RuleFile, RejectsAColourOfTheWrongListAndNamesTheRightWords) {
    const std::string slate = WithLook("wall_colour = \"slate\"");
    const Error error = ExpectMistake(
        slate, Find(slate, "\"slate\""),
        "`slate` is no colour for `wall_colour`, which is `cream`, `white`, `ochre`, `sand`, "
        "`rose`, `grey`, `green`, `blue`, `brick`, `stone`, `light_stone`, `grey_wood` or "
        "`brown_wood`");
    EXPECT_EQ(error.mKeyPath, "town.buildings.wall_colour");
    EXPECT_EQ(error.mMessage.find("Did you mean"), std::string::npos) << error.mMessage;
    const std::string brick = WithLook("upper_roof_colour = \"50%: red | rest: brick\"");
    const Error brickError = ExpectMistake(brick, Find(brick, "rest: brick"),
                                           "`brick` is no colour for `upper_roof_colour`, which "
                                           "is `red`, `red_brown`");
    EXPECT_EQ(brickError.mKeyPath, "town.buildings.upper_roof_colour");
    const std::string glass = WithLook("frame_colour = \"glass\"");
    ExpectMistake(glass, Find(glass, "\"glass\""),
                  "`glass` is no colour for `frame_colour`, which is `white_frame` or "
                  "`dark_frame`");
    const std::string ground = WithLook("ground_floor_colour = \"plinth\"");
    ExpectMistake(ground, Find(ground, "\"plinth\""), "is no colour for `ground_floor_colour`");
}

TEST(RuleFile, RejectsEachGreyOfTheSurroundings) {
    // The four greys of the Surroundings in 3D (#364) are the program's own.
    for (const std::string_view grey :
         {"surroundings_1", "surroundings_2", "surroundings_3", "surroundings_4"}) {
        SCOPED_TRACE(grey);
        for (const std::string_view key : {"wall_colour", "ground_floor_colour", "roof_colour",
                                           "upper_roof_colour", "frame_colour"}) {
            const std::string text = WithLook(std::format("{} = \"{}\"", key, grey));
            const Error error = ExpectMistake(text, Find(text, std::format("\"{}\"", grey)),
                                              std::format("`{}` is no colour for `{}`", grey, key));
            EXPECT_EQ(error.mKeyPath, std::format("town.buildings.{}", key));
        }
        const std::string inShares =
            WithLook(std::format("wall_colour = \"50%: cream | rest: {}\"", grey));
        ExpectMistake(inShares, Find(inShares, std::format("rest: {}", grey)),
                      std::format("`{}` is no colour for `wall_colour`", grey));
    }
}

TEST(RuleFile, RejectsANumberAsAColour) {
    const std::string text = WithLook("roof_colour = 3");
    const Error error = ExpectMistake(text, Find(text, "3\n"),
                                      "`roof_colour` is `red`, `red_brown`, `brown`, `slate`, "
                                      "`tin`, `tar`, `planted`, `gravel`, `anthracite` or "
                                      "`copper`, or shares of these words");
    EXPECT_EQ(error.mKeyPath, "town.buildings.roof_colour");
    const std::string inShares = WithLook("wall_colour = \"50%: cream | rest: 2\"");
    ExpectMistake(inShares, Find(inShares, "cream | rest: 2", 8),
                  "the results of `wall_colour` must be words, and `2` is a number");
}

TEST(RuleFile, RejectsASizeOfABuildingBelowItsLimit) {
    const std::string width = WithLook("window_width = 0");
    const Error error =
        ExpectMistake(width, Find(width, "0\n"), "`window_width` must be above 0, not 0");
    EXPECT_EQ(error.mKeyPath, "town.buildings.window_width");
    const std::string height = WithLook("window_height = \"0\"");
    ExpectMistake(height, Find(height, "\"0\""), "`window_height` must be above 0, not 0");
    for (const std::string_view key :
         {"eaves_overhang", "plinth_height", "window_sill", "set_back_floor"}) {
        const std::string negative = WithLook(std::format("{} = -0.5", key));
        const Error negativeError =
            ExpectMistake(negative, Find(negative, "-0.5"),
                          std::format("`{}` must be at least 0, not -0.5", key));
        EXPECT_EQ(negativeError.mKeyPath, std::format("town.buildings.{}", key));
        ExpectAccepted(WithLook(std::format("{} = 0", key)));
    }
    const std::string inCase =
        WithLook("window_sill = [{ when = \"street.main\", do = -1 }, { do = 0.9 }]");
    const Error caseError =
        ExpectMistake(inCase, Find(inCase, "-1"), "`window_sill` must be at least 0, not -1");
    EXPECT_EQ(caseError.mKeyPath, "town.buildings.window_sill[0].do");
}

TEST(RuleFile, RefusesTheFactsThatAreNotAboutAWholeBuildingInItsLook) {
    const std::string number = WithLook("window_sill = \"storey.number / 2\"");
    const Error numberError =
        ExpectMistake(number, Find(number, "storey.number"), "`storey.number` can't be used here");
    EXPECT_EQ(numberError.mKeyPath, "town.buildings.window_sill");
    const std::string top =
        WithLook("eaves_overhang = [{ when = \"storey.top\", do = 0.5 }, { do = 0.3 }]");
    const Error topError =
        ExpectMistake(top, Find(top, "storey.top"), "`storey.top` can't be used here");
    EXPECT_EQ(topError.mKeyPath, "town.buildings.eaves_overhang[0].when");
    const std::string faces = WithLook(
        "wall_colour = [{ when = \"wall.faces is street\", do = \"ochre\" }, { do = \"grey\" }]");
    const Error facesError =
        ExpectMistake(faces, Find(faces, "wall.faces"), "`wall.faces` can't be used here");
    EXPECT_EQ(facesError.mKeyPath, "town.buildings.wall_colour[0].when");
    // The rules keep them.
    ExpectAccepted(Replace(kSmall, "Floor = \"across { repeat 2.5: Window }\"",
                           "Floor = [{ when = \"storey.top and wall.faces is street and "
                           "storey.number > 1\", do = \"Plain\" }, { do = \"Window\" }]"));
    // They may ask the Sliders, the choices and the other facts of Buildings.
    ExpectAccepted(WithLook("plinth_height = \"width / 20 + building.ground_floor_height / 10\"\n"
                            "roof_colour = [{ when = \"height is 2 and building.roof is "
                            "mansard and rank is village\", do = \"slate\" }, { do = \"red\" }]"));
}

TEST(RuleFile, RefusesTheHeightsAndTheDepthOfABuildingInLotsAndPlacement) {
    for (const std::string_view fact : {"building.base_height", "building.ground_floor_height",
                                        "building.storey_height", "building.depth"}) {
        const std::string lots = Replace(kSmall, "width = 16", std::format("width = \"{}\"", fact));
        const Error lotsError =
            ExpectMistake(lots, Find(lots, fact), std::format("`{}` can't be used here", fact));
        EXPECT_EQ(lotsError.mKeyPath, "town.lots.width");
        const std::string storeys =
            Replace(kSmall, "storeys = \"2\"", std::format("storeys = \"{} / 3\"", fact));
        ExpectMistake(storeys, Find(storeys, fact), std::format("`{}` can't be used here", fact));
        const std::string rule =
            Replace(kSmall, "Lot = \"back { 12: Front | rest: Green }\"",
                    std::format("Lot = \"back {{ {}: Front | rest: Green }}\"", fact));
        const Error ruleError =
            ExpectMistake(rule, Find(rule, fact), std::format("`{}` can't be used here", fact));
        EXPECT_EQ(ruleError.mKeyPath, "town.placement.Lot");
        // The rules of Buildings may use it.
        ExpectAccepted(Replace(kSmall, "Wall = \"up { repeat 3: Floor }\"",
                               std::format("Wall = \"up {{ repeat {}: Floor }}\"", fact)));
    }
}

TEST(RuleFile, ReadsEveryKeyOfTheLookOfABuildingInTheTestFile) {
    const Result<RuleFile> read = ReadRuleFile(ReadTestRules("buildings.toml"));
    ASSERT_TRUE(read.has_value()) << read.error().mMessage << " at " << read.error().mLine;
    const DistrictKind& tenements = read->mDistrictKinds.at(0);
    EXPECT_EQ(ColoursOf(tenements.mWallColour), (std::vector<std::string_view>{"(shares)"}));
    EXPECT_EQ(ColoursOf(tenements.mGroundFloorColour), (std::vector<std::string_view>{"stone"}));
    EXPECT_EQ(ColoursOf(tenements.mRoofColour), (std::vector<std::string_view>{"slate", "red"}));
    EXPECT_EQ(ColoursOf(tenements.mUpperRoofColour), (std::vector<std::string_view>{"tin"}));
    EXPECT_EQ(ColoursOf(tenements.mFrameColour), (std::vector<std::string_view>{"(shares)"}));
    EXPECT_EQ(DescribeCases(tenements.mEavesOverhangM), "0.5");
    EXPECT_EQ(DescribeCases(tenements.mPlinthHeightM), "(calculation)");
    EXPECT_EQ(DescribeCases(tenements.mWindowWidthM), "1.2");
    EXPECT_EQ(tenements.mWindowHeightM.size(), 2U);
    EXPECT_EQ(DescribeCases(tenements.mWindowSillM), "0.8");
    EXPECT_EQ(tenements.mSetBackFloorM.size(), 2U);
    // `rows` has a roof colour of its own and takes over the rest.
    const DistrictKind& rows = read->mDistrictKinds.at(1);
    EXPECT_EQ(ColoursOf(rows.mRoofColour), (std::vector<std::string_view>{"anthracite"}));
    EXPECT_EQ(ColoursOf(rows.mGroundFloorColour), (std::vector<std::string_view>{"stone"}));
    EXPECT_EQ(DescribeCases(rows.mWindowSillM), "0.8");
}
