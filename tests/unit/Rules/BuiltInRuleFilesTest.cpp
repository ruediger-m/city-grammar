#include "RuleFileChecks.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/RuleFiles.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

// The Rule Files of rules/, built into the library.

using CityGrammar::BuiltInRuleFile;
using CityGrammar::BuiltInRuleFiles;
using CityGrammar::Detail::AmenityDefinition;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::BelongsShares;
using CityGrammar::Detail::DistrictKind;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::MainBuildingsPer;
using CityGrammar::Detail::NumberOrWord;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::SliderDefinition;
using CityGrammar::Detail::SliderUnit;
using CityGrammar::Detail::TowerTop;
using CityGrammar::Detail::TowerTopNames;
using CityGrammar::Detail::ValueKind;
using RuleFileChecks::DescribeCases;
using RuleFileChecks::FindKind;
using RuleFileChecks::ReadBuiltIn;
using RuleFileChecks::ReadBuiltInOfEra;

namespace {

// The files in rules/, in the order of their names.
std::vector<std::filesystem::path> FilesInRules() {
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(CITY_GRAMMAR_RULES)) {
        if (entry.is_regular_file() && entry.path().extension() == ".toml") {
            files.push_back(entry.path());
        }
    }
    std::ranges::sort(files);
    return files;
}

// The bytes of the file at `path`.
std::string BytesOf(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    EXPECT_TRUE(file.good()) << path;
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

const SliderDefinition* FindSlider(const RuleFile& file, std::string_view name) {
    const auto found = std::ranges::find(file.mSliders, name, &SliderDefinition::mName);
    return found != file.mSliders.end() ? &*found : nullptr;
}

// The facts for everywhere, in a Settlement of Rank `rank`.
FactValues Everywhere(const std::string& rank) {
    FactValues facts;
    facts.Set("rank", rank);
    facts.Set("region", std::string("north"));
    facts.Set("centre.distance", 0.0);
    facts.Set("phase.main_buildings", 100.0);
    return facts;
}

} // namespace

TEST(BuiltInRuleFiles, AreTheFilesInRulesByteForByte) {
    const std::vector<std::filesystem::path> files = FilesInRules();
    ASSERT_EQ(BuiltInRuleFiles().size(), files.size());
    ASSERT_FALSE(files.empty());
    for (std::size_t i = 0; i < files.size(); ++i) {
        SCOPED_TRACE(files[i].string());
        EXPECT_EQ(BuiltInRuleFiles()[i].mText, BytesOf(files[i]));
        EXPECT_EQ(BuiltInRuleFiles()[i].mFileName, files[i].stem().string());
    }
}

TEST(BuiltInRuleFiles, ReadWithoutAMistakeAndHaveTheEraTheirFileSays) {
    for (const BuiltInRuleFile& builtIn : BuiltInRuleFiles()) {
        const std::optional<RuleFile> read = ReadBuiltIn(builtIn);
        ASSERT_TRUE(read.has_value());
        EXPECT_EQ(read->mEra, builtIn.mEra);
    }
}

TEST(BuiltInRuleFiles, PreIndustrialHasItsFourDistrictKindsAndBothSliders) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Pre-industrial");
    ASSERT_TRUE(file.has_value());
    EXPECT_EQ(file->mEra, "Pre-industrial");
    std::vector<std::string> names;
    std::ranges::transform(file->mDistrictKinds, std::back_inserter(names), &DistrictKind::mName);
    EXPECT_EQ(names,
              (std::vector<std::string>{"village", "grown_town", "planned_town", "green_village"}));

    const SliderDefinition* junctions = FindSlider(*file, "junctions");
    ASSERT_NE(junctions, nullptr);
    EXPECT_EQ(junctions->mValue, 55.0);
    EXPECT_EQ(junctions->mMin, 40.0);
    EXPECT_EQ(junctions->mMax, 90.0);
    EXPECT_EQ(junctions->mStep, 5.0);
    EXPECT_EQ(junctions->mUnit, SliderUnit::Metres);
    EXPECT_EQ(junctions->mLabel, "Distance between lanes");
    const SliderDefinition* townLot = FindSlider(*file, "town_lot");
    ASSERT_NE(townLot, nullptr);
    EXPECT_EQ(townLot->mValue, 8.7);
    EXPECT_EQ(townLot->mMin, 6.0);
    EXPECT_EQ(townLot->mMax, 14.0);
    EXPECT_EQ(townLot->mStep, 0.1);
    EXPECT_EQ(townLot->mUnit, SliderUnit::Metres);
    EXPECT_EQ(townLot->mLabel, "Lot width");

    // village.streets.junctions and the narrow houses of grown_town.lots.width use them.
    const DistrictKind* village = FindKind(*file, "village");
    ASSERT_NE(village, nullptr);
    ASSERT_TRUE(village->mStreets.has_value());
    const auto lanes = std::ranges::find(village->mStreets->mValues, std::string("junctions"),
                                         &CityGrammar::Detail::TechniqueValue::mKey);
    ASSERT_NE(lanes, village->mStreets->mValues.end());
    ASSERT_EQ(lanes->mValue.size(), 1U);
    EXPECT_EQ(lanes->mValue[0].mDo.mValue.mKind, ValueKind::Name);
    EXPECT_EQ(lanes->mValue[0].mDo.mValue.mName.mText, "junctions");
    const DistrictKind* grown = FindKind(*file, "grown_town");
    ASSERT_NE(grown, nullptr);
    ASSERT_TRUE(grown->mLots.has_value());
    const auto width = std::ranges::find(grown->mLots->mValues, std::string("width"),
                                         &CityGrammar::Detail::TechniqueValue::mKey);
    ASSERT_NE(width, grown->mLots->mValues.end());
    ASSERT_EQ(width->mValue.size(), 2U);
    EXPECT_EQ(width->mValue[1].mDo.mValue.mKind, ValueKind::Name);
    EXPECT_EQ(width->mValue[1].mDo.mValue.mName.mText, "town_lot");
}

TEST(BuiltInRuleFiles, PreIndustrialPutsVillagesInVillagesAndTownsInEveryOtherRank) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Pre-industrial");
    ASSERT_TRUE(file.has_value());
    // village, grown_town, planned_town and green_village, scaled to 100 together.
    EXPECT_EQ(BelongsShares(*file, Everywhere("village")),
              (std::vector<double>{100.0, 0.0, 0.0, 0.0}));
    for (const std::string rank : {"small_town", "middle_sized_town", "big_city"}) {
        SCOPED_TRACE(rank);
        EXPECT_EQ(BelongsShares(*file, Everywhere(rank)),
                  (std::vector<double>{0.0, 50.0, 50.0, 0.0}));
    }
    // Each states its own share, 100 for village and 50 for each town.
    for (const auto& [name, share] : {std::pair{"village", 100.0}, std::pair{"grown_town", 50.0},
                                      std::pair{"planned_town", 50.0}}) {
        const DistrictKind* kind = FindKind(*file, name);
        ASSERT_NE(kind, nullptr);
        ASSERT_EQ(kind->mBelongs.size(), 1U) << name;
        EXPECT_EQ(kind->mBelongs[0].mShare.mValue, share) << name;
    }
}

TEST(BuiltInRuleFiles, PreIndustrialSaysHowManyMainBuildingsFitPer100MetresOfStreetFront) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Pre-industrial");
    ASSERT_TRUE(file.has_value());
    // Tuned on the list of 200 Settlements (SettlementListTest.cpp), each District Kind its own.
    for (const auto& [name, count] :
         {std::pair{"village", 2.75}, std::pair{"grown_town", 7.5}, std::pair{"planned_town", 8.0},
          std::pair{"green_village", 3.35}}) {
        const DistrictKind* kind = FindKind(*file, name);
        ASSERT_NE(kind, nullptr);
        ASSERT_TRUE(kind->mMainBuildingsFit.has_value()) << name;
        EXPECT_EQ(kind->mMainBuildingsFit->mPer, MainBuildingsPer::HundredMetresOfStreetFront)
            << name;
        EXPECT_EQ(kind->mMainBuildingsFit->mCount.mValue, count) << name;
    }
}

TEST(BuiltInRuleFiles, PreIndustrialGreenVillageIsAVillageAlwaysRoundAGreenThatBelongsNowhere) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Pre-industrial");
    ASSERT_TRUE(file.has_value());
    const DistrictKind* green = FindKind(*file, "green_village");
    ASSERT_NE(green, nullptr);
    EXPECT_EQ(green->mBasedOn, "village");
    // An empty `belongs` of its own, in place of village's.
    EXPECT_TRUE(green->mBelongs.empty());
    const auto form = std::ranges::find(green->mChoices, std::string("form"),
                                        &CityGrammar::Detail::ChoiceDefinition::mName);
    ASSERT_NE(form, green->mChoices.end());
    EXPECT_EQ(form->mPer, CityGrammar::Detail::ChoicePer::District);
    EXPECT_EQ(form->mResults, (std::vector<NumberOrWord>{std::string("green")}));
    // It takes over the rest of village, such as its Placement and its church.
    const DistrictKind* village = FindKind(*file, "village");
    ASSERT_NE(village, nullptr);
    EXPECT_EQ(green->mPlacementRules.size(), village->mPlacementRules.size());
    EXPECT_EQ(green->mAmenities.size(), village->mAmenities.size());
}

TEST(BuiltInRuleFiles, PreIndustrialGivesTheChurchTowersOfVillagesAndTownsTheirHeightAndTop) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Pre-industrial");
    ASSERT_TRUE(file.has_value());
    // green_village takes them over from village, and planned_town from grown_town.
    for (const auto& [kind, height, top] :
         {std::tuple{"village", "14.5", "34%: saddle_roof | 33%: pyramid | 33%: onion"},
          std::tuple{"green_village", "14.5", "34%: saddle_roof | 33%: pyramid | 33%: onion"},
          std::tuple{"grown_town", "30", "50%: pyramid | 50%: spire"},
          std::tuple{"planned_town", "30", "50%: pyramid | 50%: spire"}}) {
        SCOPED_TRACE(kind);
        const DistrictKind* read = FindKind(*file, kind);
        ASSERT_NE(read, nullptr);
        const auto church =
            std::ranges::find(read->mAmenities, AmenityKind::Church, &AmenityDefinition::mKind);
        ASSERT_NE(church, read->mAmenities.end());
        EXPECT_EQ(DescribeCases(church->mTowerHeightM), height);
        EXPECT_EQ(DescribeCases<TowerTop>(church->mTowerTop, TowerTopNames()), top);
    }
}
