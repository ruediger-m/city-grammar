#include "Placement/AmenityValues.hpp"

#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

// What the Amenities of the Centre and those of later Phases work their lines out with: the Main
// Buildings asked for up to a Phase, the facts for everywhere of a Phase, and the values of a line.

using CityGrammar::Rank;
using CityGrammar::Region;
using CityGrammar::Result;
using CityGrammar::SettlementSettings;
using CityGrammar::Detail::AmenityDefinition;
using CityGrammar::Detail::AmenityValues;
using CityGrammar::Detail::DistrictKind;
using CityGrammar::Detail::EverywhereFacts;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::PhaseFacts;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::SettlementMainBuildingsUpTo;

namespace {

constexpr std::string_view kGruenderzeit = "Gründerzeit";

// The Gründerzeit Rule File, with the lines of `amenities` of `tenements` replaced by `lines`.
RuleFile GruenderzeitWith(std::string_view lines) {
    const CityGrammar::BuiltInRuleFile* builtIn = RuleFileChecks::BuiltInOfEra(kGruenderzeit);
    EXPECT_NE(builtIn, nullptr);
    std::string text = builtIn != nullptr ? std::string(builtIn->mText) : std::string();
    const std::size_t from = text.find("[tenements.amenities]\n");
    const std::size_t to = text.find("\n# ---------- Middle-class rows");
    EXPECT_NE(from, std::string::npos);
    EXPECT_NE(to, std::string::npos);
    if (from != std::string::npos && to != std::string::npos) {
        text.replace(from, to - from, "[tenements.amenities]\n" + std::string(lines) + "\n");
    }
    Result<RuleFile> file = CityGrammar::Detail::ReadRuleFile(text);
    EXPECT_TRUE(file.has_value()) << file.error().mMessage << " " << file.error().mKeyPath;
    return file.has_value() ? std::move(file).value() : RuleFile{};
}

// Two Phases asking for 300 and then `asked` Main Buildings, the second with the Rank `rank` and
// one District of `tenements`, District 0.
Layout TwoPhases(std::uint32_t asked, std::string rank) {
    Layout layout;
    layout.mPhases.push_back({.mEra = "Pre-industrial", .mMainBuildingsAsked = 300});
    layout.mPhases.push_back({.mEra = std::string(kGruenderzeit),
                              .mRank = std::move(rank),
                              .mMainBuildingsAsked = asked});
    layout.mDistricts.push_back(
        {.mEra = std::string(kGruenderzeit), .mDistrictKind = "tenements", .mPhase = 1});
    return layout;
}

// The line named `name` of `tenements` in `file`.
const AmenityDefinition& LineOf(const RuleFile& file, std::string_view name) {
    const auto kind = std::ranges::find(file.mDistrictKinds, "tenements", &DistrictKind::mName);
    EXPECT_NE(kind, file.mDistrictKinds.end());
    const auto line = std::ranges::find(kind->mAmenities, name, &AmenityDefinition::mName);
    EXPECT_NE(line, kind->mAmenities.end());
    return *line;
}

std::size_t TenementsIndex(const RuleFile& file) {
    return static_cast<std::size_t>(
        std::ranges::find(file.mDistrictKinds, "tenements", &DistrictKind::mName) -
        file.mDistrictKinds.begin());
}

} // namespace

// ---- The Main Buildings asked for up to a Phase

TEST(SettlementMainBuildingsUpTo, AddsUpThePhasesUpToAndWithTheOneAsked) {
    Layout layout = TwoPhases(200, "small_town");
    layout.mPhases.push_back({.mMainBuildingsAsked = 50});
    EXPECT_EQ(SettlementMainBuildingsUpTo(layout, 0), 300.0);
    EXPECT_EQ(SettlementMainBuildingsUpTo(layout, 1), 500.0);
    EXPECT_EQ(SettlementMainBuildingsUpTo(layout, 2), 550.0);
    // Phases that the Layout lacks add nothing.
    EXPECT_EQ(SettlementMainBuildingsUpTo(layout, 7), 550.0);
    EXPECT_EQ(SettlementMainBuildingsUpTo(Layout{}, 0), 0.0);
}

// ---- The facts for everywhere of a Phase

TEST(PhaseFacts, TakeTheRankAndTheMainBuildingsOfThePhaseAndThoseBefore) {
    const Layout layout = TwoPhases(200, "small_town");
    const FactValues facts = PhaseFacts(layout, 1, Region::North);
    EXPECT_EQ(facts.mValues, EverywhereFacts(Rank::SmallTown, Region::North, 200.0, 500.0).mValues);
    // A Rank that is no word of the fact counts as a village.
    EXPECT_EQ(PhaseFacts(TwoPhases(200, "hamlet"), 1, Region::North).mValues,
              EverywhereFacts(Rank::Village, Region::North, 200.0, 500.0).mValues);
}

// ---- The values of a line

TEST(AmenityValues, TakesTheFactsOfTheDistrictsPhase) {
    const RuleFile file = GruenderzeitWith(
        R"(court = { when = "not rank is village", where = "corner", width = [ { when = "rank is big_city", do = 70 }, { do = 40 } ] })");
    const SettlementSettings settings{.mSeed = 1};
    const AmenityDefinition& court = LineOf(file, "court");

    AmenityValues city(TwoPhases(200, "big_city"), 0, file, TenementsIndex(file), settings);
    EXPECT_TRUE(city.Holds(court));
    EXPECT_EQ(city.Number(court.mWidthM, "court.width"), 70.0);
    EXPECT_EQ(city.SettlementMainBuildings(), 500.0);

    AmenityValues town(TwoPhases(200, "small_town"), 0, file, TenementsIndex(file), settings);
    EXPECT_TRUE(town.Holds(court));
    EXPECT_EQ(town.Number(court.mWidthM, "court.width"), 40.0);

    // A Rank that is no word of the fact counts as a village.
    AmenityValues unknown(TwoPhases(200, "hamlet"), 0, file, TenementsIndex(file), settings);
    EXPECT_FALSE(unknown.Holds(court));
}

TEST(AmenityValues, GivesTheFirstNumberAboveZero) {
    const RuleFile file = GruenderzeitWith(
        R"(court = { where = "corner", width = [ { do = 0 }, { do = -5 }, { when = "settlement.main_buildings >= 500", do = 30 }, { do = 20 } ] })");
    const SettlementSettings settings{.mSeed = 1};
    const AmenityDefinition& court = LineOf(file, "court");

    // 300 and 200 Main Buildings: the third case applies, as both Phases count.
    AmenityValues five(TwoPhases(200, "small_town"), 0, file, TenementsIndex(file), settings);
    EXPECT_TRUE(five.Holds(court));
    EXPECT_EQ(five.Number(court.mWidthM, "court.width"), 30.0);
    AmenityValues four(TwoPhases(199, "small_town"), 0, file, TenementsIndex(file), settings);
    EXPECT_EQ(four.Number(court.mWidthM, "court.width"), 20.0);
    // Without cases, there is none.
    EXPECT_EQ(four.Number(court.mLengthM, "court.length"), std::nullopt);
}
