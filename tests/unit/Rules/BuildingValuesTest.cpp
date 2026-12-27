#include "Rules/BuildingValues.hpp"

#include "RuleFileChecks.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

using CityGrammar::Result;
using CityGrammar::Detail::BuildingValues;
using CityGrammar::Detail::CaseSource;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::KeyOfRepeatedPart;
using CityGrammar::Detail::Place;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::RoofKind;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::Section;
using CityGrammar::Detail::WorkOutBuildingValues;
using RuleFileChecks::ReadTestRules;

namespace {

constexpr std::uint64_t kSeed = 42;
// The metres of the heights are sums of decimals, which doubles hold only nearly.
constexpr double kNearM = 1e-9;

// A Rule File with one District Kind, `town`, whose placement holds `placement` and a rule.
std::optional<RuleFile> ReadPlacement(std::string_view placement) {
    const std::string text = std::string("format = 1\nera = \"Test\"\n\n[town.placement]\n") +
                             std::string(placement) + "\nLot = \"Front\"\n";
    const Result<RuleFile> read = ReadRuleFile(text);
    if (!read.has_value()) {
        ADD_FAILURE() << read.error().mMessage << " at " << read.error().mLine << ":"
                      << read.error().mColumn << ", " << read.error().mKeyPath;
        return std::nullopt;
    }
    return *read;
}

// The facts of Placement at an ordinary place, by a street `streetWidthM` wide.
FactValues PlacementFacts(double streetWidthM = 18.0) {
    FactValues facts;
    facts.Set("rank", std::string("big_city"));
    facts.Set("region", std::string("north"));
    facts.Set("centre.distance", 300.0);
    facts.Set("phase.main_buildings", 400.0);
    facts.Set("street.main", true);
    facts.Set("street.width", streetWidthM);
    facts.Set("block.area", 6000.0);
    facts.Set("block.depth", 60.0);
    facts.Set("lot.width", 16.0);
    facts.Set("lot.depth", 30.0);
    facts.Set("lot.area", 480.0);
    facts.Set("side.number", 2.0);
    facts.Set("lot.corner", false);
    facts.Set("block.park", false);
    facts.Set("street.park", false);
    facts.Set("lot.amenity", std::string("none"));
    return facts;
}

// What the only District Kind of `file` gives a `part` at an ordinary place.
BuildingValues ValuesOf(const RuleFile& file, std::string_view part = "main_building",
                        const FactValues& facts = PlacementFacts(), const Place& place = {}) {
    return WorkOutBuildingValues(file, 0, kSeed, facts, part, place);
}

// The index of the District Kind called `name` in `file`.
std::size_t KindIndex(const RuleFile& file, std::string_view name) {
    for (std::size_t i = 0; i < file.mDistrictKinds.size(); ++i) {
        if (file.mDistrictKinds[i].mName == name) {
            return i;
        }
    }
    ADD_FAILURE() << "no District Kind " << name;
    return 0;
}

std::optional<RuleFile> ReadGruenderzeit() {
    const Result<RuleFile> read = ReadRuleFile(ReadTestRules("gruenderzeit.toml"));
    if (!read.has_value()) {
        ADD_FAILURE() << read.error().mMessage;
        return std::nullopt;
    }
    return *read;
}

} // namespace

TEST(BuildingValues, TheDefaultsGive11Point2MOfEavesFor4Storeys) {
    const std::optional<RuleFile> file = ReadPlacement("storeys = 4");
    ASSERT_TRUE(file.has_value());
    const BuildingValues values = ValuesOf(*file);
    EXPECT_EQ(values.mStoreys, 4);
    EXPECT_EQ(values.mBaseHeightM, 0.0);
    EXPECT_EQ(values.mStoreyHeightM, 2.8);
    EXPECT_EQ(values.mGroundFloorHeightM, 2.8);
    EXPECT_EQ(values.mAtticHeightM, 0.0);
    EXPECT_NEAR(values.mEavesHeightM, 11.2, kNearM);
}

TEST(BuildingValues, AllFourHeightsAddUpToTheEaves) {
    const std::optional<RuleFile> file =
        ReadPlacement("storeys = 4\nbase_height = 0.5\nground_floor_height = 4\n"
                      "storey_height = 3.2\nattic_height = 0.8");
    ASSERT_TRUE(file.has_value());
    const BuildingValues values = ValuesOf(*file);
    EXPECT_EQ(values.mStoreys, 4);
    EXPECT_EQ(values.mBaseHeightM, 0.5);
    EXPECT_EQ(values.mGroundFloorHeightM, 4.0);
    EXPECT_EQ(values.mStoreyHeightM, 3.2);
    EXPECT_EQ(values.mAtticHeightM, 0.8);
    EXPECT_NEAR(values.mEavesHeightM, 14.9, kNearM);
}

TEST(BuildingValues, TheGroundFloorTakesTheStoreyHeightWhenTheFileSaysNothing) {
    const std::optional<RuleFile> file = ReadPlacement("storeys = 2\nstorey_height = 3.5");
    ASSERT_TRUE(file.has_value());
    const BuildingValues values = ValuesOf(*file);
    EXPECT_EQ(values.mGroundFloorHeightM, 3.5);
    EXPECT_NEAR(values.mEavesHeightM, 7.0, kNearM);
}

TEST(BuildingValues, StoreysAtMostLimitsTheStoreysByTheStreet) {
    const std::optional<RuleFile> file =
        ReadPlacement("storeys = 5\nstoreys_at_most = \"street.width / 3.6\"");
    ASSERT_TRUE(file.has_value());
    // 15 / 3.6 is 4.17, rounded down 4.
    EXPECT_EQ(ValuesOf(*file, "main_building", PlacementFacts(15.0)).mStoreys, 4);
    // 20 / 3.6 is 5.56, which leaves the 5.
    EXPECT_EQ(ValuesOf(*file, "main_building", PlacementFacts(20.0)).mStoreys, 5);
    // 2 / 3.6 is below 1, which still allows 1.
    EXPECT_EQ(ValuesOf(*file, "main_building", PlacementFacts(2.0)).mStoreys, 1);
}

TEST(BuildingValues, StoreysAreRoundedDownAndAtLeast1) {
    const std::optional<RuleFile> high = ReadPlacement("storeys = \"lot.width / 5\"");
    ASSERT_TRUE(high.has_value());
    EXPECT_EQ(ValuesOf(*high).mStoreys, 3);
    const std::optional<RuleFile> low = ReadPlacement("storeys = \"lot.width / 50\"");
    ASSERT_TRUE(low.has_value());
    EXPECT_EQ(ValuesOf(*low).mStoreys, 1);
}

TEST(BuildingValues, AGarageAndAShedHave1Storey) {
    const std::optional<RuleFile> file = ReadPlacement("storeys = 4\nstorey_height = 3");
    ASSERT_TRUE(file.has_value());
    for (const std::string_view part : {"garage", "shed"}) {
        const BuildingValues values = ValuesOf(*file, part);
        EXPECT_EQ(values.mStoreys, 1) << part;
        EXPECT_FALSE(values.mStoreysFrom.has_value()) << part;
        EXPECT_NEAR(values.mEavesHeightM, 3.0, kNearM) << part;
    }
    EXPECT_EQ(ValuesOf(*file, "rear_building").mStoreys, 4);
}

TEST(BuildingValues, WithoutStoreysOrACaseThatAppliesABuildingHas1Storey) {
    const std::optional<RuleFile> none = ReadPlacement("storey_height = 3");
    ASSERT_TRUE(none.has_value());
    EXPECT_EQ(ValuesOf(*none).mStoreys, 1);
    EXPECT_FALSE(ValuesOf(*none).mStoreysFrom.has_value());
    const std::optional<RuleFile> noCase =
        ReadPlacement("storeys = [{ when = \"lot.corner\", do = 5 }]");
    ASSERT_TRUE(noCase.has_value());
    EXPECT_EQ(ValuesOf(*noCase).mStoreys, 1);
    EXPECT_FALSE(ValuesOf(*noCase).mStoreysFrom.has_value());
}

TEST(BuildingValues, TheRowsOfTheGruenderzeitGiveASideWing2StoreysAndAMainBuilding3) {
    const std::optional<RuleFile> file = ReadGruenderzeit();
    ASSERT_TRUE(file.has_value());
    const std::size_t rows = KindIndex(*file, "rows");
    const BuildingValues wing =
        WorkOutBuildingValues(*file, rows, kSeed, PlacementFacts(), "side_wing", Place{});
    EXPECT_EQ(wing.mStoreys, 2);
    EXPECT_EQ(wing.mRoof, RoofKind::Gabled);
    EXPECT_EQ(wing.mRoofPitch, 0.32);
    const BuildingValues main =
        WorkOutBuildingValues(*file, rows, kSeed, PlacementFacts(), "main_building", Place{});
    EXPECT_EQ(main.mStoreys, 3);
    EXPECT_EQ(main.mRoofPitch, 0.75);
    EXPECT_NEAR(main.mEavesHeightM, 8.4, kNearM);
}

TEST(BuildingValues, ARoofGivenAsSharesOfWordsIsRolled) {
    const std::optional<RuleFile> file = ReadGruenderzeit();
    ASSERT_TRUE(file.has_value());
    const std::size_t rows = KindIndex(*file, "rows");
    // roof = [{ when = "building.part is main_building", do = "50%: mansard | 50%: gabled" }, ...]
    int mansards = 0;
    int gabled = 0;
    constexpr std::size_t kBuildings = 1000;
    for (std::size_t building = 0; building < kBuildings; ++building) {
        const Place place{.mBlock = 1, .mLot = 2, .mPiece = KeyOfRepeatedPart(0, 1, building)};
        const BuildingValues values =
            WorkOutBuildingValues(*file, rows, kSeed, PlacementFacts(), "main_building", place);
        const BuildingValues again =
            WorkOutBuildingValues(*file, rows, kSeed, PlacementFacts(), "main_building", place);
        EXPECT_EQ(values.mRoof, again.mRoof);
        mansards += values.mRoof == RoofKind::Mansard ? 1 : 0;
        gabled += values.mRoof == RoofKind::Gabled ? 1 : 0;
    }
    EXPECT_EQ(mansards + gabled, static_cast<int>(kBuildings));
    EXPECT_GT(mansards, 430);
    EXPECT_GT(gabled, 430);
}

TEST(BuildingValues, StoreysGivenAsSharesAreRolled) {
    const std::optional<RuleFile> file = ReadPlacement("storeys = \"50%: 2 | rest: 4\"");
    ASSERT_TRUE(file.has_value());
    int twos = 0;
    int fours = 0;
    for (std::size_t building = 0; building < 1000; ++building) {
        const Place place{.mPiece = KeyOfRepeatedPart(0, 0, building)};
        const BuildingValues values = ValuesOf(*file, "main_building", PlacementFacts(), place);
        twos += values.mStoreys == 2 ? 1 : 0;
        fours += values.mStoreys == 4 ? 1 : 0;
    }
    EXPECT_EQ(twos + fours, 1000);
    EXPECT_GT(twos, 430);
    EXPECT_GT(fours, 430);
}

TEST(BuildingValues, WhereTheStoreysCameFromNamesTheCaseThatApplied) {
    const std::optional<RuleFile> file = ReadGruenderzeit();
    ASSERT_TRUE(file.has_value());
    const std::size_t rows = KindIndex(*file, "rows");
    const BuildingValues wing =
        WorkOutBuildingValues(*file, rows, kSeed, PlacementFacts(), "side_wing", Place{});
    EXPECT_EQ(wing.mStoreysFrom, (CaseSource{.mDistrictKind = "rows",
                                             .mSection = Section::Placement,
                                             .mName = "storeys",
                                             .mCase = 0}));
    const BuildingValues main =
        WorkOutBuildingValues(*file, rows, kSeed, PlacementFacts(), "main_building", Place{});
    EXPECT_EQ(main.mStoreysFrom, (CaseSource{.mDistrictKind = "rows",
                                             .mSection = Section::Placement,
                                             .mName = "storeys",
                                             .mCase = 1}));
}

TEST(BuildingValues, WithoutARoofTheRoofIsFlatWithSlope0) {
    const std::optional<RuleFile> file = ReadPlacement("storeys = 2\nroof_pitch = 0.9");
    ASSERT_TRUE(file.has_value());
    const BuildingValues values = ValuesOf(*file);
    EXPECT_EQ(values.mRoof, RoofKind::Flat);
    EXPECT_EQ(values.mRoofPitch, 0.0);
}

TEST(BuildingValues, ASlopingRoofWithoutASlopeGets1) {
    const std::optional<RuleFile> file = ReadPlacement("roof = \"hipped\"");
    ASSERT_TRUE(file.has_value());
    const BuildingValues values = ValuesOf(*file);
    EXPECT_EQ(values.mRoof, RoofKind::Hipped);
    EXPECT_EQ(values.mRoofPitch, 1.0);
}

TEST(BuildingValues, TheSlopeMayAskAboutTheRoof) {
    const std::optional<RuleFile> file =
        ReadPlacement("roof = [{ when = \"building.part is side_wing\", do = \"gabled\" }, "
                      "{ do = \"mansard\" }]\nroof_pitch = [{ when = \"building.roof is "
                      "mansard\", do = 1.4 }, { do = 0.5 }]");
    ASSERT_TRUE(file.has_value());
    EXPECT_EQ(ValuesOf(*file, "main_building").mRoofPitch, 1.4);
    EXPECT_EQ(ValuesOf(*file, "side_wing").mRoofPitch, 0.5);
}

TEST(BuildingValues, ACaseWhoseNumberCantBeUsedLetsTheNextOneWin) {
    // The street is 18 m wide: street.width - 20 is no slope and no height, and 3 / 0 no storeys.
    const std::optional<RuleFile> file = ReadPlacement(
        "storeys = [{ do = \"3 / (street.width - 18)\" }, { do = 2 }]\n"
        "roof = \"gabled\"\nroof_pitch = [{ do = \"street.width - 20\" }, "
        "{ do = 0.6 }]\nstorey_height = [{ do = \"street.width - 20\" }, { do = 3 }]");
    ASSERT_TRUE(file.has_value());
    const BuildingValues values = ValuesOf(*file);
    EXPECT_EQ(values.mStoreys, 2);
    ASSERT_TRUE(values.mStoreysFrom.has_value());
    EXPECT_EQ(values.mStoreysFrom->mCase, 1U);
    EXPECT_EQ(values.mRoofPitch, 0.6);
    EXPECT_EQ(values.mStoreyHeightM, 3.0);
}

TEST(BuildingValues, AHeightWithoutACaseThatAppliesKeepsItsDefault) {
    const std::optional<RuleFile> file =
        ReadPlacement("storey_height = [{ when = \"lot.corner\", do = 4 }]\n"
                      "base_height = [{ when = \"lot.corner\", do = 1 }]");
    ASSERT_TRUE(file.has_value());
    const BuildingValues values = ValuesOf(*file);
    EXPECT_EQ(values.mStoreyHeightM, 2.8);
    EXPECT_EQ(values.mBaseHeightM, 0.0);
}

TEST(BuildingValues, ACaseOfStoreysAtMostWhoseNumberCantBeUsedLetsTheNextOneWin) {
    // The street is 18 m wide: 3 / (street.width - 18) is no number.
    const std::optional<RuleFile> file =
        ReadPlacement("storeys = 5\nstoreys_at_most = [{ do = \"3 / (street.width - 18)\" }, "
                      "{ do = 3 }]");
    ASSERT_TRUE(file.has_value());
    EXPECT_EQ(ValuesOf(*file).mStoreys, 3);
}

TEST(BuildingValues, WhereTheStoreysCameFromStaysWithStoreysWhenStoreysAtMostLowersThem) {
    const std::optional<RuleFile> file =
        ReadPlacement("storeys = [{ when = \"lot.corner\", do = 6 }, { do = 5 }]\n"
                      "storeys_at_most = 2");
    ASSERT_TRUE(file.has_value());
    const BuildingValues values = ValuesOf(*file);
    EXPECT_EQ(values.mStoreys, 2);
    EXPECT_EQ(values.mStoreysFrom, (CaseSource{.mDistrictKind = "town",
                                               .mSection = Section::Placement,
                                               .mName = "storeys",
                                               .mCase = 1}));
}
