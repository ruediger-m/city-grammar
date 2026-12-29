#include "RuleFileChecks.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <variant>
#include <vector>

// The Placement rules that the prototypes of the three Eras wrote, each in a complete Rule File.

using CityGrammar::Result;
using CityGrammar::Detail::Calculation;
using CityGrammar::Detail::CalculationKind;
using CityGrammar::Detail::ChoiceDefinition;
using CityGrammar::Detail::ChoicePer;
using CityGrammar::Detail::Comparison;
using CityGrammar::Detail::ConditionKind;
using CityGrammar::Detail::CutDirection;
using CityGrammar::Detail::DistrictKind;
using CityGrammar::Detail::MainBuildingsPer;
using CityGrammar::Detail::NameKind;
using CityGrammar::Detail::NumberOrWord;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::RoofKind;
using CityGrammar::Detail::RoofNames;
using CityGrammar::Detail::Rule;
using CityGrammar::Detail::RuleDefinition;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::RuleKind;
using CityGrammar::Detail::ShareKind;
using CityGrammar::Detail::Shares;
using CityGrammar::Detail::SideKind;
using CityGrammar::Detail::SizeKind;
using CityGrammar::Detail::SliderUnit;
using CityGrammar::Detail::Technique;
using CityGrammar::Detail::Value;
using CityGrammar::Detail::ValueKind;
using RuleFileChecks::DescribeCases;
using RuleFileChecks::FindRule;
using RuleFileChecks::Keys;
using RuleFileChecks::ReadTestRules;
using RuleFileChecks::RuleNames;

namespace {

using Words = std::vector<std::string>;
using Results = std::vector<NumberOrWord>;

// The Rule File `name` in tests/rules, read. Fails the test when it can't be read.
std::optional<RuleFile> ReadRules(std::string_view name) {
    const std::string text = ReadTestRules(name);
    const Result<RuleFile> read = ReadRuleFile(text);
    if (!read.has_value()) {
        ADD_FAILURE() << name << ": " << read.error().mMessage << " at " << read.error().mLine
                      << ":" << read.error().mColumn << ", " << read.error().mKeyPath;
        return std::nullopt;
    }
    return *read;
}

Words KindNames(const RuleFile& file) {
    Words names;
    for (const DistrictKind& kind : file.mDistrictKinds) {
        names.push_back(kind.mName);
    }
    return names;
}

// The first case of the value `key` of `technique`. Fails the test when there is none.
const Value* FindValue(const Technique& technique, std::string_view key) {
    for (const auto& value : technique.mValues) {
        if (value.mKey == key && !value.mValue.empty()) {
            return &value.mValue[0].mDo.mValue;
        }
    }
    ADD_FAILURE() << "no value " << key;
    return nullptr;
}

void ExpectNumber(const Technique& technique, std::string_view key, double number) {
    const Value* value = FindValue(technique, key);
    ASSERT_NE(value, nullptr);
    EXPECT_EQ(value->mKind, ValueKind::Number) << key;
    EXPECT_EQ(value->mNumber, number) << key;
}

void ExpectWord(const Technique& technique, std::string_view key, std::string_view word) {
    const Value* value = FindValue(technique, key);
    ASSERT_NE(value, nullptr);
    EXPECT_EQ(value->mKind, ValueKind::Word) << key;
    EXPECT_EQ(value->mWord, word) << key;
}

const DistrictKind* FindKind(const RuleFile& file, std::string_view name) {
    for (const DistrictKind& kind : file.mDistrictKinds) {
        if (kind.mName == name) {
            return &kind;
        }
    }
    ADD_FAILURE() << "no District Kind " << name;
    return nullptr;
}

// Checks that `kind` has none of what the ticket leaves out: no `belongs`, no Buildings rules
// and no `storeys_at_most`.
void ExpectNothingLeftOut(const DistrictKind& kind) {
    EXPECT_TRUE(kind.mBelongs.empty()) << kind.mName;
    EXPECT_TRUE(kind.mBuildingsRules.empty()) << kind.mName;
    EXPECT_TRUE(kind.mStoreysAtMost.empty()) << kind.mName;
}

struct ExpectedChoice {
    std::string mName;
    ChoicePer mPer;
    Results mResults;
};

void ExpectChoices(const DistrictKind& kind, const std::vector<ExpectedChoice>& expected) {
    ASSERT_EQ(kind.mChoices.size(), expected.size()) << kind.mName;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        EXPECT_EQ(kind.mChoices[i].mName, expected[i].mName) << kind.mName;
        EXPECT_EQ(kind.mChoices[i].mPer, expected[i].mPer) << expected[i].mName;
        EXPECT_EQ(kind.mChoices[i].mResults, expected[i].mResults) << expected[i].mName;
    }
}

NumberOrWord Word(const char* word) {
    return std::string(word);
}

struct ExpectedFit {
    std::string mKind;
    MainBuildingsPer mPer;
    double mCount;
};

// Checks how many Main Buildings fit in each District Kind of `file`, in file order.
void ExpectMainBuildingsFit(const RuleFile& file, const std::vector<ExpectedFit>& expected) {
    ASSERT_EQ(file.mDistrictKinds.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const DistrictKind& kind = file.mDistrictKinds[i];
        EXPECT_EQ(kind.mName, expected[i].mKind);
        RuleFileChecks::ExpectMainBuildingsFit(kind, expected[i].mPer, expected[i].mCount);
    }
}

} // namespace

// ---- Gründerzeit

TEST(EraRuleFiles, ReadsTheDistrictKindsAndSlidersOfGruenderzeit) {
    const std::optional<RuleFile> file = ReadRules("gruenderzeit.toml");
    ASSERT_TRUE(file.has_value());
    EXPECT_EQ(file->mEra, "Gründerzeit");
    EXPECT_EQ(KindNames(*file), (Words{"tenements", "rows", "villas"}));
    ASSERT_EQ(file->mSliders.size(), 1U);
    const auto& rearShare = file->mSliders[0];
    EXPECT_EQ(rearShare.mName, "rear_share");
    EXPECT_EQ(rearShare.mValue, 50.0);
    EXPECT_EQ(rearShare.mMin, 0.0);
    EXPECT_EQ(rearShare.mMax, 100.0);
    EXPECT_EQ(rearShare.mStep, 5.0);
    EXPECT_EQ(rearShare.mUnit, SliderUnit::Percent);
    EXPECT_EQ(rearShare.mLabel, "Rear buildings");
    for (const DistrictKind& kind : file->mDistrictKinds) {
        EXPECT_EQ(kind.mBasedOn, "") << kind.mName;
        ExpectNothingLeftOut(kind);
    }
}

TEST(EraRuleFiles, ReadsTheStreetsLotsAndStoreysOfGruenderzeit) {
    const std::optional<RuleFile> file = ReadRules("gruenderzeit.toml");
    ASSERT_TRUE(file.has_value());
    struct Expected {
        double mBlockLengthM;
        double mBlockDepthM;
        double mSideStreetM;
        double mLotWidthM;
    };
    const std::vector<Expected> expected = {
        {.mBlockLengthM = 140, .mBlockDepthM = 84, .mSideStreetM = 15, .mLotWidthM = 18},
        {.mBlockLengthM = 165, .mBlockDepthM = 80, .mSideStreetM = 15, .mLotWidthM = 8},
        {.mBlockLengthM = 200, .mBlockDepthM = 90, .mSideStreetM = 13, .mLotWidthM = 20},
    };
    ASSERT_EQ(file->mDistrictKinds.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const DistrictKind& kind = file->mDistrictKinds[i];
        ASSERT_TRUE(kind.mStreets.has_value()) << kind.mName;
        EXPECT_EQ(Keys(*kind.mStreets), (Words{"technique", "main_street", "block_length",
                                               "block_depth", "side_street", "wide_street"}));
        ExpectWord(*kind.mStreets, "technique", "grids_between_main_streets");
        ExpectNumber(*kind.mStreets, "main_street", 24);
        ExpectNumber(*kind.mStreets, "block_length", expected[i].mBlockLengthM);
        ExpectNumber(*kind.mStreets, "block_depth", expected[i].mBlockDepthM);
        ExpectNumber(*kind.mStreets, "side_street", expected[i].mSideStreetM);
        ExpectNumber(*kind.mStreets, "wide_street", 20);
        ASSERT_TRUE(kind.mLots.has_value()) << kind.mName;
        EXPECT_EQ(Keys(*kind.mLots), (Words{"technique", "width"}));
        ExpectWord(*kind.mLots, "technique", "strips");
        ExpectNumber(*kind.mLots, "width", expected[i].mLotWidthM);
    }

    const auto expectFixedStoreys = [](const DistrictKind& kind, double storeys) {
        ASSERT_EQ(kind.mStoreys.size(), 1U) << kind.mName;
        EXPECT_FALSE(kind.mStoreys[0].mWhen.has_value());
        const auto* fixed = std::get_if<Calculation>(&kind.mStoreys[0].mDo.mValue);
        ASSERT_NE(fixed, nullptr) << kind.mName;
        EXPECT_EQ(fixed->mKind, CalculationKind::Number);
        EXPECT_EQ(fixed->mNumber, storeys);
    };
    expectFixedStoreys(file->mDistrictKinds[0], 4);
    expectFixedStoreys(file->mDistrictKinds[2], 2);
    const DistrictKind& rows = file->mDistrictKinds[1];
    ASSERT_EQ(rows.mStoreys.size(), 2U);
    ASSERT_TRUE(rows.mStoreys[0].mWhen.has_value());
    EXPECT_EQ(rows.mStoreys[0].mWhen->mValue.mKind, ConditionKind::IsWord);
    EXPECT_EQ(rows.mStoreys[0].mWhen->mValue.mName.mText, "building.part");
    EXPECT_EQ(rows.mStoreys[0].mWhen->mValue.mWord, "side_wing");
    EXPECT_EQ(std::get<Calculation>(rows.mStoreys[0].mDo.mValue).mNumber, 2.0);
    EXPECT_FALSE(rows.mStoreys[1].mWhen.has_value());
    EXPECT_EQ(std::get<Calculation>(rows.mStoreys[1].mDo.mValue).mNumber, 3.0);
}

TEST(EraRuleFiles, ReadsHowManyMainBuildingsFitInGruenderzeit) {
    const std::optional<RuleFile> file = ReadRules("gruenderzeit.toml");
    ASSERT_TRUE(file.has_value());
    ASSERT_NO_FATAL_FAILURE(ExpectMainBuildingsFit(
        *file, {{"tenements", MainBuildingsPer::HundredMetresOfStreetFront, 4.3},
                {"rows", MainBuildingsPer::HundredMetresOfStreetFront, 10.1},
                {"villas", MainBuildingsPer::HectareOfBlocks, 11.9}}));
    // The number itself, where it stands in the file.
    EXPECT_EQ(file->mDistrictKinds[0].mMainBuildingsFit->mCount.mPosition.mLine, 9);
    EXPECT_EQ(file->mDistrictKinds[0].mMainBuildingsFit->mCount.mPosition.mColumn, 28);
}

TEST(EraRuleFiles, ReadsTheChoicesAndRulesOfGruenderzeit) {
    const std::optional<RuleFile> file = ReadRules("gruenderzeit.toml");
    ASSERT_TRUE(file.has_value());
    ASSERT_EQ(file->mDistrictKinds.size(), 3U);
    const DistrictKind& tenements = file->mDistrictKinds[0];
    const DistrictKind& rows = file->mDistrictKinds[1];
    const DistrictKind& villas = file->mDistrictKinds[2];

    ExpectChoices(
        tenements,
        {{"fullness", ChoicePer::Block, {Word("nearly_empty"), Word("normal"), Word("packed")}},
         {"rear_building", ChoicePer::Pair, {Word("yes"), Word("no")}}});
    ExpectChoices(rows, {{"wing_length", ChoicePer::Pair, {6.0, 9.0, 11.0, 14.0}}});
    ExpectChoices(villas, {{"double", ChoicePer::Pair, {Word("yes"), Word("no")}},
                           {"width", ChoicePer::Building, {12.0, 13.5, 15.0, 17.0}},
                           {"depth", ChoicePer::Building, {11.0, 12.5, 14.0, 16.0}}});

    EXPECT_EQ(RuleNames(tenements.mPlacementRules), (Words{"Lot", "Yard", "Wing"}));
    EXPECT_EQ(RuleNames(rows.mPlacementRules), (Words{"Lot", "Yard", "Wing"}));
    EXPECT_EQ(RuleNames(villas.mPlacementRules), (Words{"Lot", "House"}));
    const RuleDefinition* yard = FindRule(tenements.mPlacementRules, "Yard");
    ASSERT_NE(yard, nullptr);
    EXPECT_EQ(yard->mCases.size(), 6U);
    const RuleDefinition* house = FindRule(villas.mPlacementRules, "House");
    ASSERT_NE(house, nullptr);
    EXPECT_EQ(house->mCases.size(), 2U);
}

TEST(EraRuleFiles, ReadsAConditionWithBracketsAndAMinInGruenderzeit) {
    const std::optional<RuleFile> file = ReadRules("gruenderzeit.toml");
    ASSERT_TRUE(file.has_value());
    const DistrictKind& tenements = file->mDistrictKinds.at(0);
    const RuleDefinition* yard = FindRule(tenements.mPlacementRules, "Yard");
    ASSERT_NE(yard, nullptr);
    ASSERT_EQ(yard->mCases.size(), 6U);

    // lot.depth > 32.5 and (fullness is packed or rear_building is yes)
    const auto& packed = yard->mCases[3];
    ASSERT_TRUE(packed.mWhen.has_value());
    const auto& when = packed.mWhen->mValue;
    ASSERT_EQ(when.mKind, ConditionKind::And);
    ASSERT_EQ(when.mParts.size(), 2U);
    const auto& depth = when.mParts[0];
    EXPECT_EQ(depth.mKind, ConditionKind::Compare);
    EXPECT_EQ(depth.mComparison, Comparison::Greater);
    ASSERT_EQ(depth.mSides.size(), 2U);
    EXPECT_EQ(depth.mSides[0].mName.mText, "lot.depth");
    EXPECT_EQ(depth.mSides[0].mName.mKind, NameKind::Fact);
    EXPECT_EQ(depth.mSides[1].mNumber, 32.5);
    const auto& either = when.mParts[1];
    ASSERT_EQ(either.mKind, ConditionKind::Or);
    ASSERT_EQ(either.mParts.size(), 2U);
    EXPECT_EQ(either.mParts[0].mKind, ConditionKind::IsWord);
    EXPECT_EQ(either.mParts[0].mName.mKind, NameKind::Choice);
    EXPECT_EQ(either.mParts[0].mName.mIndex, 0U);
    EXPECT_EQ(either.mParts[0].mWord, "packed");
    EXPECT_EQ(either.mParts[1].mName.mText, "rear_building");
    EXPECT_EQ(either.mParts[1].mName.mIndex, 1U);
    EXPECT_EQ(either.mParts[1].mWord, "yes");
    EXPECT_FALSE(packed.mChance.has_value());

    // back { min(20, lot.depth - 23): Wing | 10.5: RearBuilding | rest: Courtyard }
    const Rule& cut = packed.mDo.mValue;
    ASSERT_EQ(cut.mKind, RuleKind::Cut);
    EXPECT_EQ(cut.mDirection, CutDirection::Back);
    EXPECT_FALSE(cut.mFrom.has_value());
    ASSERT_EQ(cut.mParts.size(), 3U);
    ASSERT_EQ(cut.mParts[0].mSizes.size(), 1U);
    const Calculation& smaller = cut.mParts[0].mSizes[0];
    ASSERT_EQ(smaller.mKind, CalculationKind::Min);
    ASSERT_EQ(smaller.mTerms.size(), 2U);
    EXPECT_EQ(smaller.mTerms[0].mNumber, 20.0);
    EXPECT_EQ(smaller.mTerms[1].mKind, CalculationKind::Sum);
    EXPECT_EQ(cut.mParts[0].mShape.mKind, NameKind::Rule);
    EXPECT_EQ(cut.mParts[0].mShape.mIndex, 2U);
    EXPECT_EQ(cut.mParts[1].mShape.mKind, NameKind::Shape);
    EXPECT_EQ(cut.mParts[1].mShape.mText, "RearBuilding");
    EXPECT_EQ(cut.mParts[2].mKind, SizeKind::Rest);
    EXPECT_EQ(cut.mParts[2].mShape.mText, "Courtyard");

    // The case with both `when` and `chance`.
    ASSERT_TRUE(yard->mCases[1].mWhen.has_value());
    ASSERT_TRUE(yard->mCases[1].mChance.has_value());
    EXPECT_EQ(yard->mCases[1].mChance->mValue.mNumber, 35.0);
}

TEST(EraRuleFiles, ReadsSharesWithASliderInGruenderzeit) {
    const std::optional<RuleFile> file = ReadRules("gruenderzeit.toml");
    ASSERT_TRUE(file.has_value());
    const ChoiceDefinition& rear = file->mDistrictKinds.at(0).mChoices.at(1);
    ASSERT_EQ(rear.mFrom.size(), 1U);
    const Shares& shares = rear.mFrom[0].mDo.mValue;
    ASSERT_EQ(shares.mParts.size(), 2U);
    EXPECT_EQ(shares.mParts[0].mKind, ShareKind::Slider);
    EXPECT_EQ(shares.mParts[0].mSlider.mText, "rear_share");
    EXPECT_EQ(shares.mParts[0].mSlider.mIndex, 0U);
    EXPECT_EQ(shares.mParts[0].mResult, Word("yes"));
    EXPECT_EQ(shares.mParts[1].mKind, ShareKind::Rest);
    EXPECT_EQ(shares.mParts[1].mResult, Word("no"));
}

TEST(EraRuleFiles, ReadsACutFromThePairedSideAndACutWithRestTwiceInGruenderzeit) {
    const std::optional<RuleFile> file = ReadRules("gruenderzeit.toml");
    ASSERT_TRUE(file.has_value());
    const DistrictKind& villas = file->mDistrictKinds.at(2);
    const RuleDefinition* house = FindRule(villas.mPlacementRules, "House");
    ASSERT_NE(house, nullptr);
    ASSERT_EQ(house->mCases.size(), 2U);

    // across from paired_side { width: Front | at least 5: Green }
    const Rule& paired = house->mCases[0].mDo.mValue;
    EXPECT_EQ(paired.mDirection, CutDirection::Across);
    ASSERT_TRUE(paired.mFrom.has_value());
    EXPECT_EQ(paired.mFrom->mKind, SideKind::PairedSide);
    ASSERT_EQ(paired.mParts.size(), 2U);
    EXPECT_EQ(paired.mParts[0].mKind, SizeKind::Length);
    EXPECT_EQ(paired.mParts[0].mSizes.at(0).mName.mKind, NameKind::Choice);
    EXPECT_EQ(paired.mParts[0].mSizes.at(0).mName.mText, "width");
    EXPECT_EQ(paired.mParts[1].mKind, SizeKind::AtLeast);
    EXPECT_EQ(paired.mParts[1].mSizes.at(0).mNumber, 5.0);

    // across { rest: Green | width: Front | rest: Green }
    const Rule& middle = house->mCases[1].mDo.mValue;
    EXPECT_FALSE(middle.mFrom.has_value());
    ASSERT_EQ(middle.mParts.size(), 3U);
    EXPECT_EQ(middle.mParts[0].mKind, SizeKind::Rest);
    EXPECT_EQ(middle.mParts[1].mKind, SizeKind::Length);
    EXPECT_EQ(middle.mParts[1].mShape.mText, "Front");
    EXPECT_EQ(middle.mParts[2].mKind, SizeKind::Rest);
    EXPECT_EQ(middle.mParts[2].mShape.mText, "Green");
}

// ---- Contemporary

TEST(EraRuleFiles, ReadsTheDistrictKindsStreetsAndLotsOfContemporary) {
    const std::optional<RuleFile> file = ReadRules("contemporary.toml");
    ASSERT_TRUE(file.has_value());
    EXPECT_EQ(file->mEra, "Contemporary");
    EXPECT_TRUE(file->mSliders.empty());
    EXPECT_EQ(KindNames(*file), (Words{"apartments", "inner_city", "village_edge"}));

    for (std::size_t i = 0; i < 2; ++i) {
        const DistrictKind& kind = file->mDistrictKinds.at(i);
        ASSERT_TRUE(kind.mStreets.has_value()) << kind.mName;
        EXPECT_EQ(Keys(*kind.mStreets),
                  (Words{"technique", "street", "first_streets", "first_rounds", "green_axis",
                         "block_length", "block_depth"}));
        ExpectWord(*kind.mStreets, "technique", "cut_in_two");
        ExpectNumber(*kind.mStreets, "street", 15);
        ExpectNumber(*kind.mStreets, "first_streets", 21);
        ExpectNumber(*kind.mStreets, "first_rounds", 2);
        ExpectNumber(*kind.mStreets, "green_axis", 40);
        ASSERT_TRUE(kind.mLots.has_value()) << kind.mName;
        EXPECT_EQ(Keys(*kind.mLots), (Words{"technique"}));
        ExpectWord(*kind.mLots, "technique", "whole_block");
    }
    ExpectNumber(*file->mDistrictKinds[0].mStreets, "block_length", 100);
    ExpectNumber(*file->mDistrictKinds[0].mStreets, "block_depth", 76);
    ExpectNumber(*file->mDistrictKinds[1].mStreets, "block_length", 98);
    ExpectNumber(*file->mDistrictKinds[1].mStreets, "block_depth", 66);

    const DistrictKind& edge = file->mDistrictKinds.at(2);
    ASSERT_TRUE(edge.mStreets.has_value());
    EXPECT_EQ(Keys(*edge.mStreets), (Words{"technique", "street", "block_length"}));
    ExpectWord(*edge.mStreets, "technique", "plain_rows");
    ExpectNumber(*edge.mStreets, "street", 8);
    ExpectNumber(*edge.mStreets, "block_length", 125);
    ASSERT_TRUE(edge.mLots.has_value());
    EXPECT_EQ(Keys(*edge.mLots), (Words{"technique", "width", "depth", "semi_detached",
                                        "small_apartment_building", "leftover"}));
    ExpectWord(*edge.mLots, "technique", "strips");
    ExpectNumber(*edge.mLots, "width", 18);
    ExpectNumber(*edge.mLots, "depth", 28);
    ExpectNumber(*edge.mLots, "semi_detached", 10);
    ExpectNumber(*edge.mLots, "small_apartment_building", 27);
    ExpectWord(*edge.mLots, "leftover", "join");

    for (const DistrictKind& kind : file->mDistrictKinds) {
        EXPECT_EQ(kind.mBasedOn, "") << kind.mName;
        ExpectNothingLeftOut(kind);
    }
}

TEST(EraRuleFiles, ReadsHowManyMainBuildingsFitInContemporary) {
    const std::optional<RuleFile> file = ReadRules("contemporary.toml");
    ASSERT_TRUE(file.has_value());
    ExpectMainBuildingsFit(*file,
                           {{"apartments", MainBuildingsPer::HundredMetresOfStreetFront, 2.8},
                            {"inner_city", MainBuildingsPer::HundredMetresOfStreetFront, 3.6},
                            {"village_edge", MainBuildingsPer::HundredMetresOfStreetFront, 6.7}});
}

TEST(EraRuleFiles, ReadsTheChoicesStoreysAndRulesOfContemporary) {
    const std::optional<RuleFile> file = ReadRules("contemporary.toml");
    ASSERT_TRUE(file.has_value());
    ASSERT_EQ(file->mDistrictKinds.size(), 3U);
    const DistrictKind& apartments = file->mDistrictKinds[0];
    const DistrictKind& inner = file->mDistrictKinds[1];
    const DistrictKind& edge = file->mDistrictKinds[2];

    const Results lengths = {16.0, 19.0, 22.0, 25.0};
    ExpectChoices(
        apartments,
        {{"pattern", ChoicePer::Block, {Word("open_edge"), Word("freestanding"), Word("rows")}},
         {"length", ChoicePer::Building, lengths},
         {"gap", ChoicePer::Building, {12.0, 0.0}},
         {"offset", ChoicePer::Building, {0.0, 0.8, 1.6}}});
    ExpectChoices(
        inner,
        {{"pattern", ChoicePer::Block, {Word("closed"), Word("one_side_open"), Word("two_angles")}},
         {"open_side", ChoicePer::Block, {1.0, 2.0, 3.0, 4.0}},
         {"first_corner", ChoicePer::Block, {1.0, 2.0}},
         {"length", ChoicePer::Building, lengths},
         {"gap", ChoicePer::Building, {11.0, 0.0}}});
    ExpectChoices(edge, {{"setback", ChoicePer::Lot, {3.5, 4.5, 5.5, 6.5}},
                         {"garage_left", ChoicePer::Lot, {Word("yes"), Word("no")}},
                         {"width", ChoicePer::Building, {10.0, 11.0, 12.5, 14.0}},
                         {"depth", ChoicePer::Building, {9.0, 10.0, 11.0, 12.0}}});

    ASSERT_EQ(apartments.mStoreys.size(), 1U);
    const auto* apartmentStoreys = std::get_if<Shares>(&apartments.mStoreys[0].mDo.mValue);
    ASSERT_NE(apartmentStoreys, nullptr);
    EXPECT_EQ(apartmentStoreys->mParts.size(), 2U);
    ASSERT_EQ(inner.mStoreys.size(), 1U);
    const auto* innerStoreys = std::get_if<Shares>(&inner.mStoreys[0].mDo.mValue);
    ASSERT_NE(innerStoreys, nullptr);
    ASSERT_EQ(innerStoreys->mParts.size(), 3U);
    EXPECT_EQ(innerStoreys->mParts[2].mResult, NumberOrWord(6.0));
    ASSERT_EQ(edge.mStoreys.size(), 2U);
    ASSERT_TRUE(edge.mStoreys[0].mWhen.has_value());
    EXPECT_EQ(edge.mStoreys[0].mWhen->mValue.mSides.at(0).mName.mText, "lot.width");
    EXPECT_EQ(std::get<Calculation>(edge.mStoreys[0].mDo.mValue).mNumber, 3.0);
    EXPECT_EQ(std::get<Calculation>(edge.mStoreys[1].mDo.mValue).mNumber, 2.0);

    EXPECT_EQ(RuleNames(apartments.mPlacementRules),
              (Words{"Lot", "Edge", "Piece", "House", "LooseEdge", "LoosePiece", "Strip", "Row",
                     "Court", "Middle", "MiddleRow"}));
    EXPECT_EQ(RuleNames(inner.mPlacementRules),
              (Words{"Lot", "Edge", "Row", "Piece", "ShortPiece"}));
    EXPECT_EQ(RuleNames(edge.mPlacementRules),
              (Words{"Lot", "FlatsRow", "HalfRow", "HouseRow", "GarageSide"}));
}

TEST(EraRuleFiles, ReadsAConditionWithBracketsAndARepeatInContemporary) {
    const std::optional<RuleFile> file = ReadRules("contemporary.toml");
    ASSERT_TRUE(file.has_value());
    const DistrictKind& inner = file->mDistrictKinds.at(1);
    const RuleDefinition* edge = FindRule(inner.mPlacementRules, "Edge");
    ASSERT_NE(edge, nullptr);
    ASSERT_EQ(edge->mCases.size(), 4U);

    // pattern is two_angles and (side.number is first_corner or side.number is first_corner + 2)
    ASSERT_TRUE(edge->mCases[2].mWhen.has_value());
    const auto& when = edge->mCases[2].mWhen->mValue;
    ASSERT_EQ(when.mKind, ConditionKind::And);
    ASSERT_EQ(when.mParts.size(), 2U);
    EXPECT_EQ(when.mParts[0].mWord, "two_angles");
    const auto& either = when.mParts[1];
    ASSERT_EQ(either.mKind, ConditionKind::Or);
    ASSERT_EQ(either.mParts.size(), 2U);
    for (const auto& part : either.mParts) {
        EXPECT_EQ(part.mKind, ConditionKind::Compare);
        EXPECT_EQ(part.mComparison, Comparison::Is);
        ASSERT_EQ(part.mSides.size(), 2U);
        EXPECT_EQ(part.mSides[0].mName.mKind, NameKind::Fact);
        EXPECT_EQ(part.mSides[0].mName.mText, "side.number");
    }
    EXPECT_EQ(either.mParts[0].mSides[1].mName.mText, "first_corner");
    const Calculation& plusTwo = either.mParts[1].mSides[1];
    ASSERT_EQ(plusTwo.mKind, CalculationKind::Sum);
    ASSERT_EQ(plusTwo.mTerms.size(), 2U);
    EXPECT_EQ(plusTwo.mTerms[0].mName.mText, "first_corner");
    EXPECT_EQ(plusTwo.mTerms[1].mNumber, 2.0);

    // across { repeat length + 11: ShortPiece }, when the street is a park.
    ASSERT_TRUE(edge->mCases[0].mWhen.has_value());
    EXPECT_EQ(edge->mCases[0].mWhen->mValue.mKind, ConditionKind::Fact);
    EXPECT_EQ(edge->mCases[0].mWhen->mValue.mName.mText, "street.park");
    const Rule& repeat = edge->mCases[0].mDo.mValue;
    ASSERT_EQ(repeat.mParts.size(), 1U);
    EXPECT_EQ(repeat.mParts[0].mKind, SizeKind::Repeat);
    EXPECT_EQ(repeat.mParts[0].mSizes.at(0).mKind, CalculationKind::Sum);
    EXPECT_EQ(repeat.mParts[0].mShape.mKind, NameKind::Rule);
    EXPECT_EQ(repeat.mParts[0].mShape.mIndex, 4U);

    // around { 3: Green | 16: Edge | rest: Court }
    const RuleDefinition* lot = FindRule(file->mDistrictKinds.at(0).mPlacementRules, "Lot");
    ASSERT_NE(lot, nullptr);
    const Rule& around = lot->mCases.at(2).mDo.mValue;
    EXPECT_EQ(around.mDirection, CutDirection::Around);
    ASSERT_EQ(around.mParts.size(), 3U);
    EXPECT_EQ(around.mParts[2].mShape.mText, "Court");
    EXPECT_EQ(around.mParts[2].mShape.mIndex, 8U);
}

// ---- Pre-industrial

TEST(EraRuleFiles, ReadsTheDistrictKindsAndSlidersOfPreIndustrial) {
    const std::optional<RuleFile> file = ReadRules("pre_industrial.toml");
    ASSERT_TRUE(file.has_value());
    EXPECT_EQ(file->mEra, "Pre-industrial");
    EXPECT_EQ(KindNames(*file), (Words{"village", "grown_town", "planned_town"}));
    ASSERT_EQ(file->mSliders.size(), 1U);
    const auto& joined = file->mSliders[0];
    EXPECT_EQ(joined.mName, "joined_share");
    EXPECT_EQ(joined.mValue, 60.0);
    EXPECT_EQ(joined.mMin, 0.0);
    EXPECT_EQ(joined.mMax, 100.0);
    EXPECT_EQ(joined.mStep, 5.0);
    EXPECT_EQ(joined.mUnit, SliderUnit::Percent);
    EXPECT_EQ(joined.mLabel, "Yards joined");
    ASSERT_EQ(file->mDistrictKinds.size(), 3U);
    EXPECT_EQ(file->mDistrictKinds[0].mBasedOn, "");
    EXPECT_EQ(file->mDistrictKinds[1].mBasedOn, "");
    EXPECT_EQ(file->mDistrictKinds[2].mBasedOn, "grown_town");
}

TEST(EraRuleFiles, SaysNothingAboutHowManyMainBuildingsFitInPreIndustrial) {
    // The first Phase of a Pre-industrial Settlement doesn't need it.
    const std::optional<RuleFile> file = ReadRules("pre_industrial.toml");
    ASSERT_TRUE(file.has_value());
    ASSERT_EQ(file->mDistrictKinds.size(), 3U);
    for (const DistrictKind& kind : file->mDistrictKinds) {
        EXPECT_FALSE(kind.mMainBuildingsFit.has_value()) << kind.mName;
    }
}

TEST(EraRuleFiles, ReadsTheChoicesAndRulesOfPreIndustrial) {
    const std::optional<RuleFile> file = ReadRules("pre_industrial.toml");
    ASSERT_TRUE(file.has_value());
    const DistrictKind* village = FindKind(*file, "village");
    const DistrictKind* grown = FindKind(*file, "grown_town");
    ASSERT_NE(village, nullptr);
    ASSERT_NE(grown, nullptr);

    ASSERT_NO_FATAL_FAILURE(ExpectChoices(
        *village, {{"form", ChoicePer::District, {Word("crossing"), Word("green"), Word("road")}},
                   {"use", ChoicePer::Lot, {Word("farm"), Word("cottage")}},
                   {"house_side", ChoicePer::Lot, {Word("left"), Word("right")}},
                   {"gable_on", ChoicePer::Lot, {Word("yes"), Word("no")}},
                   {"yard",
                    ChoicePer::Lot,
                    {Word("three_sided"), Word("four_sided"), Word("hook"), Word("loose")}},
                   {"joined", ChoicePer::Lot, {Word("yes"), Word("no")}}}));
    ExpectChoices(*grown, {{"use", ChoicePer::Lot, {Word("wide"), Word("narrow")}},
                           {"house_side", ChoicePer::Lot, {Word("left"), Word("right")}},
                           {"gap", ChoicePer::Lot, {0.9, 0.0}},
                           {"depth", ChoicePer::Lot, {9.0, 11.0, 13.0}},
                           {"wing", ChoicePer::Lot, {Word("yes"), Word("no")}},
                           {"rear", ChoicePer::Lot, {Word("yes"), Word("no")}}});

    // A choice whose shares depend on facts.
    const ChoiceDefinition& use = village->mChoices.at(1);
    ASSERT_EQ(use.mFrom.size(), 4U);
    ASSERT_TRUE(use.mFrom[1].mWhen.has_value());
    EXPECT_EQ(use.mFrom[1].mWhen->mValue.mKind, ConditionKind::And);
    EXPECT_FALSE(use.mFrom[3].mWhen.has_value());

    // joined_share: yes | rest: no
    const Shares& joined = village->mChoices.at(5).mFrom.at(0).mDo.mValue;
    ASSERT_EQ(joined.mParts.size(), 2U);
    EXPECT_EQ(joined.mParts[0].mKind, ShareKind::Slider);
    EXPECT_EQ(joined.mParts[0].mSlider.mText, "joined_share");
    EXPECT_EQ(joined.mParts[1].mKind, ShareKind::Rest);

    EXPECT_EQ(RuleNames(village->mPlacementRules),
              (Words{"Lot", "YardRow", "HouseRow", "LongHouseRow", "GateYard", "GateBuilding",
                     "LooseBarn", "CottageRow", "LongCottageRow", "Garden", "ShedRow"}));
    EXPECT_EQ(RuleNames(grown->mPlacementRules), (Words{"Lot", "GapRow", "Yard", "WingRow"}));
    for (const DistrictKind& kind : file->mDistrictKinds) {
        ExpectNothingLeftOut(kind);
        EXPECT_EQ(kind.mStoreys.size(), 2U) << kind.mName;
    }

    // across from house_side { 8.5: Front | rest: GateBuilding | 7: SideWing }
    const RuleDefinition* yardRow = FindRule(village->mPlacementRules, "YardRow");
    ASSERT_NE(yardRow, nullptr);
    const Rule& fourSided = yardRow->mCases.at(0).mDo.mValue;
    ASSERT_TRUE(fourSided.mFrom.has_value());
    EXPECT_EQ(fourSided.mFrom->mKind, SideKind::Choice);
    EXPECT_EQ(fourSided.mFrom->mChoice.mText, "house_side");
    EXPECT_EQ(fourSided.mFrom->mChoice.mIndex, 2U);
    ASSERT_EQ(fourSided.mParts.size(), 3U);
    EXPECT_EQ(fourSided.mParts[1].mKind, SizeKind::Rest);
    EXPECT_EQ(fourSided.mParts[1].mShape.mKind, NameKind::Rule);
}

TEST(EraRuleFiles, ReadsTheStreetsAndLotsOfPreIndustrial) {
    const std::optional<RuleFile> file = ReadRules("pre_industrial.toml");
    ASSERT_TRUE(file.has_value());
    const DistrictKind* village = FindKind(*file, "village");
    const DistrictKind* grown = FindKind(*file, "grown_town");
    ASSERT_NE(village, nullptr);
    ASSERT_NE(grown, nullptr);

    // `centre = "form"` names a choice per District, and `centre = "market"` is a plain word.
    ASSERT_TRUE(village->mStreets.has_value());
    EXPECT_EQ(Keys(*village->mStreets), (Words{"technique", "centre", "main_street", "lane",
                                               "junctions", "follow_centre", "dead_ends"}));
    ExpectWord(*village->mStreets, "technique", "grown_lanes");
    const Value* form = FindValue(*village->mStreets, "centre");
    ASSERT_NE(form, nullptr);
    EXPECT_EQ(form->mKind, ValueKind::Name);
    EXPECT_EQ(form->mName.mKind, NameKind::Choice);
    EXPECT_EQ(form->mName.mIndex, 0U);
    ASSERT_TRUE(grown->mStreets.has_value());
    ExpectWord(*grown->mStreets, "centre", "market");
    ExpectNumber(*grown->mStreets, "lane", 6.2);

    // main_street = [ { when = "phase.main_buildings > 45", do = 15 }, { do = 13 } ]
    const auto& mainStreet = village->mStreets->mValues.at(2).mValue;
    ASSERT_EQ(mainStreet.size(), 2U);
    ASSERT_TRUE(mainStreet[0].mWhen.has_value());
    EXPECT_EQ(mainStreet[0].mWhen->mValue.mSides.at(0).mName.mText, "phase.main_buildings");
    EXPECT_EQ(mainStreet[0].mDo.mValue.mNumber, 15.0);
    EXPECT_EQ(mainStreet[1].mDo.mValue.mNumber, 13.0);

    ASSERT_TRUE(village->mLots.has_value());
    EXPECT_EQ(Keys(*village->mLots),
              (Words{"technique", "width", "depth", "vary", "corner_width", "leftover"}));
    ExpectWord(*village->mLots, "technique", "nearest_front");
    ExpectWord(*village->mLots, "leftover", "green");
    const auto& width = village->mLots->mValues.at(1).mValue;
    ASSERT_EQ(width.size(), 2U);
    ASSERT_TRUE(width[0].mWhen.has_value());
    EXPECT_EQ(width[0].mWhen->mValue.mName.mKind, NameKind::Choice);
    EXPECT_EQ(width[0].mWhen->mValue.mWord, "farm");
    EXPECT_EQ(width[0].mDo.mValue.mNumber, 32.0);
    EXPECT_EQ(width[1].mDo.mValue.mNumber, 16.0);

    // corner_width = [ { when = "street.main", do = 20 }, { do = 15 } ], and 9 m or 8 m in the
    // towns.
    for (const auto& [kind, mainM, otherM] :
         {std::tuple{village, 20.0, 15.0}, std::tuple{grown, 9.0, 8.0}}) {
        ASSERT_TRUE(kind->mLots.has_value());
        const auto& cornerWidth = kind->mLots->mValues.at(4).mValue;
        EXPECT_EQ(kind->mLots->mValues.at(4).mKey, "corner_width");
        ASSERT_EQ(cornerWidth.size(), 2U);
        ASSERT_TRUE(cornerWidth[0].mWhen.has_value());
        EXPECT_EQ(cornerWidth[0].mWhen->mValue.mName.mText, "street.main");
        EXPECT_EQ(cornerWidth[0].mDo.mValue.mNumber, mainM);
        EXPECT_EQ(cornerWidth[1].mDo.mValue.mNumber, otherM);
    }
}

TEST(EraRuleFiles, PlannedTownTakesOverWhatItDoesntSayFromGrownTown) {
    const std::optional<RuleFile> file = ReadRules("pre_industrial.toml");
    ASSERT_TRUE(file.has_value());
    const DistrictKind* grown = FindKind(*file, "grown_town");
    const DistrictKind* planned = FindKind(*file, "planned_town");
    ASSERT_NE(grown, nullptr);
    ASSERT_NE(planned, nullptr);
    EXPECT_EQ(planned->mBasedOn, "grown_town");

    // Its own streets and Lots.
    ASSERT_TRUE(planned->mStreets.has_value());
    EXPECT_EQ(Keys(*planned->mStreets),
              (Words{"technique", "rows", "row_distance", "cross_streets", "main_street", "lane"}));
    ExpectWord(*planned->mStreets, "technique", "parallel_streets");
    ExpectNumber(*planned->mStreets, "rows", 3);
    ExpectNumber(*planned->mStreets, "row_distance", 37);
    ExpectNumber(*planned->mStreets, "cross_streets", 84);
    ASSERT_TRUE(planned->mLots.has_value());
    ExpectNumber(*planned->mLots, "vary", 8);
    EXPECT_EQ(planned->mLots->mValues.at(4).mKey, "corner_width");
    EXPECT_EQ(planned->mLots->mValues.at(4).mValue.at(1).mDo.mValue.mNumber, 8.0);
    EXPECT_EQ(planned->mLots->mValues.at(1).mValue.at(1).mDo.mValue.mNumber, 7.8);

    // Its own use, gap and wing in place of those of grown_town, which keep their order.
    ASSERT_NO_FATAL_FAILURE(
        ExpectChoices(*planned, {{"use", ChoicePer::Lot, {Word("wide"), Word("narrow")}},
                                 {"house_side", ChoicePer::Lot, {Word("left"), Word("right")}},
                                 {"gap", ChoicePer::Lot, {1.7}},
                                 {"depth", ChoicePer::Lot, {9.0, 11.0, 13.0}},
                                 {"wing", ChoicePer::Lot, {Word("yes"), Word("no")}},
                                 {"rear", ChoicePer::Lot, {Word("yes"), Word("no")}}}));
    EXPECT_EQ(planned->mChoices[0].mFrom.at(0).mDo.mValue.mParts.at(0).mPercent, 3.0);
    EXPECT_EQ(planned->mChoices[4].mFrom.at(0).mDo.mValue.mParts.at(0).mPercent, 30.0);
    EXPECT_EQ(planned->mChoices[5].mFrom.at(0).mDo.mValue.mParts.at(0).mPercent, 70.0);

    // All of grown_town's Placement and storeys, standing where grown_town has them.
    ASSERT_EQ(RuleNames(planned->mPlacementRules), RuleNames(grown->mPlacementRules));
    for (std::size_t i = 0; i < grown->mPlacementRules.size(); ++i) {
        const auto& own = planned->mPlacementRules[i].mCases;
        const auto& base = grown->mPlacementRules[i].mCases;
        ASSERT_EQ(own.size(), base.size());
        for (std::size_t j = 0; j < base.size(); ++j) {
            EXPECT_EQ(own[j].mDo.mPosition.mLine, base[j].mDo.mPosition.mLine);
        }
    }
    ASSERT_EQ(planned->mStoreys.size(), 2U);
    EXPECT_EQ(planned->mStoreys[0].mDo.mPosition.mLine, grown->mStoreys[0].mDo.mPosition.mLine);
}

namespace {

struct ExpectedRoof {
    std::string_view mKind;
    std::string mRoof;
    std::string mRoofPitch;
};

// Checks the roof and its slope of each District Kind in `expected`, as DescribeCases writes them.
void ExpectRoofs(const RuleFile& file, const std::vector<ExpectedRoof>& expected) {
    for (const ExpectedRoof& roof : expected) {
        const DistrictKind* kind = FindKind(file, roof.mKind);
        ASSERT_NE(kind, nullptr) << roof.mKind;
        EXPECT_EQ(DescribeCases<RoofKind>(kind->mRoof, RoofNames()), roof.mRoof) << roof.mKind;
        EXPECT_EQ(DescribeCases(kind->mRoofPitch), roof.mRoofPitch) << roof.mKind;
    }
}

} // namespace

TEST(EraRuleFiles, ReadsTheRoofsOfGruenderzeit) {
    const std::optional<RuleFile> file = ReadRules("gruenderzeit.toml");
    ASSERT_TRUE(file.has_value());
    ExpectRoofs(
        *file, {{.mKind = "tenements",
                 .mRoof = "when building.part is main_building: 50%: mansard | 25%: "
                          "steep_to_street | 25%: gabled; gabled",
                 .mRoofPitch = "when building.part is main_building: 0.75; 0.32"},
                {.mKind = "rows",
                 .mRoof = "when building.part is main_building: 50%: mansard | 50%: gabled; gabled",
                 .mRoofPitch = "when building.part is main_building: 0.75; 0.32"},
                {.mKind = "villas", .mRoof = "50%: hipped | 50%: mansard", .mRoofPitch = "0.9"}});
}

TEST(EraRuleFiles, ReadsTheRoofsOfContemporary) {
    const std::optional<RuleFile> file = ReadRules("contemporary.toml");
    ASSERT_TRUE(file.has_value());
    ASSERT_NO_FATAL_FAILURE(
        ExpectRoofs(*file, {{.mKind = "apartments", .mRoof = "flat", .mRoofPitch = ""},
                            {.mKind = "inner_city", .mRoof = "flat", .mRoofPitch = ""},
                            {.mKind = "village_edge", .mRoof = "gabled", .mRoofPitch = "0.75"}}));
    const DistrictKind* edge = FindKind(*file, "village_edge");
    ASSERT_NE(edge, nullptr);
    ASSERT_EQ(edge->mRoof.size(), 1U);
    EXPECT_EQ(std::get<RoofKind>(edge->mRoof[0].mDo.mValue), RoofKind::Gabled);
}

TEST(EraRuleFiles, ReadsTheRoofsOfPreIndustrialAndPlannedTownTakesThemOver) {
    const std::optional<RuleFile> file = ReadRules("pre_industrial.toml");
    ASSERT_TRUE(file.has_value());
    ASSERT_NO_FATAL_FAILURE(
        ExpectRoofs(*file, {{.mKind = "village", .mRoof = "gabled", .mRoofPitch = "1.05"},
                            {.mKind = "grown_town", .mRoof = "gabled", .mRoofPitch = "1.2"},
                            {.mKind = "planned_town", .mRoof = "gabled", .mRoofPitch = "1.2"}}));
    const DistrictKind* grown = FindKind(*file, "grown_town");
    const DistrictKind* planned = FindKind(*file, "planned_town");
    ASSERT_NE(grown, nullptr);
    ASSERT_NE(planned, nullptr);
    EXPECT_EQ(planned->mRoofPitch.at(0).mDo.mPosition.mLine,
              grown->mRoofPitch.at(0).mDo.mPosition.mLine);
}
