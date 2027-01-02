#include "RuleFileChecks.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "Rules/Sliders.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

// The Rule File of the Contemporary Era that ships in rules/, built into the library: its District
// Kinds, Sliders, counts, `belongs`, values for streets and Lots, and Amenities.

using CityGrammar::BuiltInRuleFile;
using CityGrammar::BuiltInRuleFiles;
using CityGrammar::Result;
using CityGrammar::Detail::AmenityDefinition;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::AmenityWhere;
using CityGrammar::Detail::BelongsShares;
using CityGrammar::Detail::CasesOf;
using CityGrammar::Detail::DistrictKind;
using CityGrammar::Detail::DistrictKindsUsing;
using CityGrammar::Detail::Evaluator;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::MainBuildingsPer;
using CityGrammar::Detail::MoveSlider;
using CityGrammar::Detail::NumberOrWord;
using CityGrammar::Detail::Place;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::SliderDefinition;
using CityGrammar::Detail::SliderUnit;
using CityGrammar::Detail::Technique;
using CityGrammar::Detail::Value;
using CityGrammar::Detail::ValueKind;
using RuleFileChecks::ExpectMainBuildingsFit;
using RuleFileChecks::FindKind;
using RuleFileChecks::ReadBuiltInOfEra;

namespace {

using Words = std::vector<std::string>;

// The facts for everywhere, in a Settlement of Rank `rank` whose Phase asks for `mainBuildings`.
FactValues Everywhere(const std::string& rank, double mainBuildings) {
    FactValues facts;
    facts.Set("rank", rank);
    facts.Set("region", std::string("north"));
    facts.Set("centre.distance", 0.0);
    facts.Set("phase.main_buildings", mainBuildings);
    return facts;
}

// The one value of `key` in `technique`, which has no conditions. Fails the test when there is
// none.
const Value* OnlyValue(const std::optional<Technique>& technique, std::string_view key) {
    const auto* cases = CasesOf(technique, key);
    if (cases == nullptr || cases->size() != 1) {
        ADD_FAILURE() << "no single value of " << key;
        return nullptr;
    }
    EXPECT_FALSE(cases->front().mWhen.has_value()) << key;
    return &cases->front().mDo.mValue;
}

// Checks that `key` of `technique` is the number `number`.
void ExpectNumber(const std::optional<Technique>& technique, std::string_view key, double number) {
    const Value* value = OnlyValue(technique, key);
    ASSERT_NE(value, nullptr);
    ASSERT_EQ(value->mKind, ValueKind::Number) << key;
    EXPECT_EQ(value->mNumber, number) << key;
}

// Checks that `key` of `technique` names the Slider or choice `name`.
void ExpectName(const std::optional<Technique>& technique, std::string_view key,
                std::string_view name) {
    const Value* value = OnlyValue(technique, key);
    ASSERT_NE(value, nullptr);
    ASSERT_EQ(value->mKind, ValueKind::Name) << key;
    EXPECT_EQ(value->mName.mText, name) << key;
}

// The number that the size `cases` of an Amenity gives, which is a plain number; none when the
// file says nothing.
std::optional<double>
SizeOf(const CityGrammar::Detail::Cases<CityGrammar::Detail::Calculation>& cases) {
    if (cases.empty()) {
        return std::nullopt;
    }
    EXPECT_EQ(cases.size(), 1U);
    return cases.front().mDo.mValue.mNumber;
}

// What an Amenity of the file says, short.
struct AmenityLine {
    AmenityKind mKind;
    std::optional<double> mOnePer;
    AmenityWhere mWhere;
    // The text of its `when`'s first name, such as "phase.main_buildings", or empty.
    std::string mWhen;
    std::optional<double> mWidthM;
    std::optional<double> mLengthM;

    friend bool operator==(const AmenityLine&, const AmenityLine&) = default;
};

std::vector<AmenityLine> AmenityLines(const DistrictKind& kind) {
    std::vector<AmenityLine> lines;
    for (const AmenityDefinition& amenity : kind.mAmenities) {
        std::string when;
        if (amenity.mWhen.has_value()) {
            const auto& sides = amenity.mWhen->mValue.mSides;
            when = sides.empty() ? "(condition)" : sides.front().mName.mText;
        }
        lines.push_back(AmenityLine{.mKind = amenity.mKind,
                                    .mOnePer = amenity.mOnePer.has_value()
                                                   ? std::optional(amenity.mOnePer->mValue)
                                                   : std::nullopt,
                                    .mWhere = amenity.mWhere.mValue,
                                    .mWhen = when,
                                    .mWidthM = SizeOf(amenity.mWidthM),
                                    .mLengthM = SizeOf(amenity.mLengthM)});
        EXPECT_FALSE(amenity.mAtMost.has_value()) << amenity.mName;
        EXPECT_TRUE(amenity.mAreaSquareM.empty()) << amenity.mName;
    }
    return lines;
}

} // namespace

TEST(ContemporaryRuleFile, IsBuiltInWithItsThreeDistrictKindsAndTheirCounts) {
    EXPECT_EQ(std::ranges::count(BuiltInRuleFiles(), std::string_view("Contemporary"),
                                 &BuiltInRuleFile::mEra),
              1);
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Contemporary");
    ASSERT_TRUE(file.has_value());
    Words names;
    std::ranges::transform(file->mDistrictKinds, std::back_inserter(names), &DistrictKind::mName);
    EXPECT_EQ(names, (Words{"apartments", "inner_city", "village_edge"}));
    using Fit = std::tuple<std::string_view, MainBuildingsPer, double>;
    for (const auto& [name, per, count] :
         {Fit{"apartments", MainBuildingsPer::HectareOfBlocks, 14.4},
          Fit{"inner_city", MainBuildingsPer::HectareOfBlocks, 22.6},
          Fit{"village_edge", MainBuildingsPer::HundredMetresOfStreetFront, 5.0}}) {
        const DistrictKind* kind = FindKind(*file, name);
        ASSERT_NE(kind, nullptr) << name;
        ExpectMainBuildingsFit(*kind, per, count);
        EXPECT_EQ(kind->mBasedOn, "") << name;
    }
}

TEST(ContemporaryRuleFile, HasFourSlidersAtTheValuesOfTheTestFileEachUsedByItsDistrictKind) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Contemporary");
    ASSERT_TRUE(file.has_value());
    using Expected = std::tuple<std::string_view, double, double, double, double, SliderUnit,
                                std::string_view, std::string_view>;
    for (const auto& [name, value, min, max, step, unit, label, kind] :
         {Expected{"estate_block", 100, 70, 160, 5, SliderUnit::Metres, "Block length",
                   "apartments"},
          Expected{"centre_block", 98, 70, 160, 2, SliderUnit::Metres, "Block length",
                   "inner_city"},
          Expected{"gap_share", 12, 0, 40, 2, SliderUnit::Percent, "Gaps between buildings",
                   "inner_city"},
          Expected{"row_length", 125, 80, 200, 5, SliderUnit::Metres, "Length of a row",
                   "village_edge"}}) {
        SCOPED_TRACE(name);
        const auto slider = std::ranges::find(file->mSliders, name, &SliderDefinition::mName);
        ASSERT_NE(slider, file->mSliders.end());
        EXPECT_EQ(slider->mValue, value);
        EXPECT_EQ(slider->mMin, min);
        EXPECT_EQ(slider->mMax, max);
        EXPECT_EQ(slider->mStep, step);
        EXPECT_EQ(slider->mUnit, unit);
        EXPECT_EQ(slider->mLabel, label);
        const std::vector<std::size_t> users =
            DistrictKindsUsing(*file, static_cast<std::size_t>(slider - file->mSliders.begin()));
        ASSERT_EQ(users.size(), 1U);
        EXPECT_EQ(file->mDistrictKinds.at(users[0]).mName, kind);
    }
    EXPECT_EQ(file->mSliders.size(), 4U);

    const DistrictKind* apartments = FindKind(*file, "apartments");
    const DistrictKind* inner = FindKind(*file, "inner_city");
    const DistrictKind* edge = FindKind(*file, "village_edge");
    ASSERT_NE(apartments, nullptr);
    ASSERT_NE(inner, nullptr);
    ASSERT_NE(edge, nullptr);
    ExpectName(apartments->mStreets, "block_length", "estate_block");
    ExpectName(inner->mStreets, "block_length", "centre_block");
    ExpectName(edge->mStreets, "block_length", "row_length");
}

TEST(ContemporaryRuleFile, GivesTheStreetsAndLotsTheirNewValues) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Contemporary");
    ASSERT_TRUE(file.has_value());
    const DistrictKind* apartments = FindKind(*file, "apartments");
    const DistrictKind* inner = FindKind(*file, "inner_city");
    const DistrictKind* edge = FindKind(*file, "village_edge");
    ASSERT_NE(apartments, nullptr);
    ASSERT_NE(inner, nullptr);
    ASSERT_NE(edge, nullptr);
    ExpectNumber(apartments->mStreets, "main_street", 24);
    ExpectNumber(apartments->mStreets, "axis_lean", 0);
    ExpectNumber(inner->mStreets, "main_street", 24);
    ExpectNumber(inner->mStreets, "axis_lean", 30);
    ExpectNumber(edge->mStreets, "main_street", 12);
    ExpectNumber(edge->mLots, "semi_detached_share", 22);
    ExpectNumber(edge->mLots, "vary", 13);
    ExpectNumber(edge->mLots, "short_side_depth", 0);
    ExpectNumber(edge->mLots, "least_depth", 15.5);
    // What the test file has stays.
    ExpectNumber(apartments->mStreets, "block_depth", 76);
    ExpectNumber(inner->mStreets, "block_depth", 66);
    ExpectNumber(edge->mStreets, "street", 8);
    ExpectNumber(edge->mLots, "semi_detached", 10);
    ExpectNumber(edge->mLots, "small_apartment_building", 27);
}

TEST(ContemporaryRuleFile, PutsVillageEdgesInVillagesAndSmallPhasesAndEstatesAndCentresInTowns) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Contemporary");
    ASSERT_TRUE(file.has_value());
    // apartments, inner_city and village_edge.
    using Shares = std::vector<double>;
    const Shares edge = {0.0, 0.0, 100.0};
    const Shares town = {70.0, 30.0, 0.0};
    const Shares city = {50.0, 50.0, 0.0};
    for (const auto& [rank, mainBuildings, expected] :
         {std::tuple{"village", 299.0, edge}, std::tuple{"village", 300.0, edge},
          std::tuple{"small_town", 299.0, edge}, std::tuple{"small_town", 300.0, town},
          std::tuple{"middle_sized_town", 299.0, town},
          std::tuple{"middle_sized_town", 300.0, town}, std::tuple{"big_city", 299.0, city},
          std::tuple{"big_city", 300.0, city}}) {
        SCOPED_TRACE(std::format("{}, a Phase of {}", rank, mainBuildings));
        EXPECT_EQ(BelongsShares(*file, Everywhere(rank, mainBuildings)), expected);
    }
}

TEST(ContemporaryRuleFile, HasTheAmenitiesOfEachDistrictKind) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Contemporary");
    ASSERT_TRUE(file.has_value());
    const std::vector<AmenityLine> town = {
        {AmenityKind::Square, 300.0, AmenityWhere::MainStreet, "", std::nullopt, std::nullopt},
        {AmenityKind::School, 300.0, AmenityWhere::Park, "", std::nullopt, std::nullopt},
        {AmenityKind::Kindergarten, 150.0, AmenityWhere::SideStreet, "", 45.0, 40.0},
        {AmenityKind::Park, std::nullopt, AmenityWhere::OuterEdge, "phase.main_buildings", 40.0,
         std::nullopt}};
    for (const std::string_view name : {"apartments", "inner_city"}) {
        const DistrictKind* kind = FindKind(*file, name);
        ASSERT_NE(kind, nullptr);
        EXPECT_EQ(AmenityLines(*kind), town) << name;
    }
    const DistrictKind* edge = FindKind(*file, "village_edge");
    ASSERT_NE(edge, nullptr);
    EXPECT_EQ(
        AmenityLines(*edge),
        (std::vector<AmenityLine>{
            {AmenityKind::RainBasin, std::nullopt, AmenityWhere::FieldSide, "phase.main_buildings",
             std::nullopt, std::nullopt},
            {AmenityKind::Playground, 90.0, AmenityWhere::SideStreet, "", std::nullopt,
             std::nullopt},
            {AmenityKind::Kindergarten, 200.0, AmenityWhere::SideStreet, "", 54.0, std::nullopt}}));

    // The park comes from a Phase of 100 Main Buildings on, the rain basin from 12.
    for (const auto& [name, amenity, from] :
         {std::tuple{"apartments", 3U, 100.0}, std::tuple{"inner_city", 3U, 100.0},
          std::tuple{"village_edge", 0U, 12.0}}) {
        const DistrictKind* kind = FindKind(*file, name);
        ASSERT_NE(kind, nullptr) << name;
        const auto index = static_cast<std::size_t>(kind - file->mDistrictKinds.data());
        const AmenityDefinition& definition = file->mDistrictKinds[index].mAmenities.at(amenity);
        ASSERT_TRUE(definition.mWhen.has_value());
        Evaluator evaluator(*file, index, 1);
        for (const auto& [mainBuildings, holds] :
             {std::pair{from - 1.0, false}, std::pair{from, true}}) {
            EXPECT_EQ(evaluator.Holds(definition.mWhen->mValue,
                                      Everywhere("small_town", mainBuildings), Place{}),
                      holds)
                << name << ", " << mainBuildings;
        }
    }
}

TEST(ContemporaryRuleFile, GivesTheInnerCityGapsAsOftenAsGapShareSays) {
    const auto builtIn =
        std::ranges::find(BuiltInRuleFiles(), "Contemporary", &BuiltInRuleFile::mEra);
    ASSERT_NE(builtIn, BuiltInRuleFiles().end());
    constexpr std::size_t kBuildings = 4000;
    for (const double share : {0.0, 12.0, 40.0}) {
        SCOPED_TRACE(share);
        const Result<std::string> moved = MoveSlider(builtIn->mText, "gap_share", share);
        ASSERT_TRUE(moved.has_value()) << moved.error().mMessage;
        const Result<RuleFile> file = ReadRuleFile(*moved);
        ASSERT_TRUE(file.has_value()) << file.error().mMessage;
        const DistrictKind* inner = FindKind(*file, "inner_city");
        ASSERT_NE(inner, nullptr);
        const auto index = static_cast<std::size_t>(inner - file->mDistrictKinds.data());
        const auto gap = std::ranges::find(inner->mChoices, std::string("gap"),
                                           &CityGrammar::Detail::ChoiceDefinition::mName);
        ASSERT_NE(gap, inner->mChoices.end());
        Evaluator evaluator(*file, index, 11);
        std::size_t gaps = 0;
        for (std::size_t building = 0; building < kBuildings; ++building) {
            // Ten buildings on each Lot, ten Lots in each Block.
            const Place place{.mBlock = building / 100,
                              .mLot = (building / 10) % 10,
                              .mBuilding = (building % 10) + 1};
            const std::optional<NumberOrWord> result = evaluator.ChoiceResult(
                static_cast<std::size_t>(gap - inner->mChoices.begin()), FactValues{}, place);
            ASSERT_TRUE(result.has_value());
            const double* metres = std::get_if<double>(&*result);
            ASSERT_NE(metres, nullptr);
            // A gap is 11 m, or there is none.
            EXPECT_TRUE(*metres == 11.0 || *metres == 0.0) << *metres;
            gaps += *metres > 0.0 ? 1U : 0U;
        }
        EXPECT_NEAR(100.0 * static_cast<double>(gaps) / static_cast<double>(kBuildings), share,
                    4.0);
    }
}
