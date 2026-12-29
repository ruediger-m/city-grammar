#include "Rules/BuildingLook.hpp"

#include "Rules/Colours.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

using CityGrammar::Result;
using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::Colours;
using CityGrammar::Detail::CutDirection;
using CityGrammar::Detail::Evaluator;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::KeyOfRepeatedPart;
using CityGrammar::Detail::NumberOrWord;
using CityGrammar::Detail::Place;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::RuleDefinition;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::RuleKind;
using CityGrammar::Detail::SizeKind;
using CityGrammar::Detail::WorkOutBuildingLook;

namespace {

constexpr std::uint64_t kSeed = 42;

// A Rule File with one District Kind, `town`, whose buildings hold `buildings`, and its choices
// `choices`.
std::optional<RuleFile> ReadBuildings(std::string_view buildings, std::string_view choices = {}) {
    std::string text = "format = 1\nera = \"Test\"\n\n";
    if (!choices.empty()) {
        text += "[town.choices]\n" + std::string(choices) + "\n\n";
    }
    text += "[town.placement]\nLot = \"Front\"\n\n[town.buildings]\n" + std::string(buildings) +
            "\nWall = \"Plain\"\n";
    const Result<RuleFile> read = ReadRuleFile(text);
    if (!read.has_value()) {
        ADD_FAILURE() << read.error().mMessage << " at " << read.error().mLine << ":"
                      << read.error().mColumn << ", " << read.error().mKeyPath;
        return std::nullopt;
    }
    return *read;
}

// The facts of Buildings for a whole building with a `roof`, `baseHeightM` above the street.
FactValues BuildingFacts(std::string_view roof = "gabled", double baseHeightM = 0.6) {
    FactValues facts;
    facts.Set("rank", std::string("big_city"));
    facts.Set("region", std::string("north"));
    facts.Set("centre.distance", 300.0);
    facts.Set("phase.main_buildings", 400.0);
    facts.Set("street.main", true);
    facts.Set("building.storeys", 4.0);
    facts.Set("building.eaves_height", 13.0);
    facts.Set("building.corner", false);
    facts.Set("building.roof", std::string(roof));
    facts.Set("building.part", std::string("main_building"));
    facts.Set("building.amenity", std::string("none"));
    facts.Set("building.base_height", baseHeightM);
    facts.Set("building.ground_floor_height", 3.5);
    facts.Set("building.storey_height", 3.0);
    facts.Set("building.depth", 12.0);
    return facts;
}

// The place of the building numbered `building` on one Lot: the building is the piece too.
Place BuildingPlace(std::size_t building) {
    const std::uint64_t key = KeyOfRepeatedPart(0, 0, building);
    return Place{.mBuilding = key, .mPiece = key};
}

// What the only District Kind of `file` gives the building numbered `building`.
BuildingLook LookOf(const RuleFile& file, const FactValues& facts = BuildingFacts(),
                    std::size_t building = 0) {
    Evaluator evaluator(file, 0, kSeed);
    return WorkOutBuildingLook(evaluator, file.mDistrictKinds.at(0), facts,
                               BuildingPlace(building));
}

std::string_view Name(std::size_t colour) {
    return Colours()[colour].mName;
}

} // namespace

// ---- Defaults

TEST(BuildingLook, TheDefaultsAreCreamWallsRedRoofsWhiteFramesAndTheSizesOfTheSpec) {
    const std::optional<RuleFile> file = ReadBuildings("");
    ASSERT_TRUE(file.has_value());
    const BuildingLook look = LookOf(*file);
    EXPECT_EQ(Name(look.mWallColour), "cream");
    EXPECT_EQ(Name(look.mGroundFloorColour), "cream");
    EXPECT_EQ(Name(look.mRoofColour), "red");
    EXPECT_EQ(Name(look.mUpperRoofColour), "red");
    EXPECT_EQ(Name(look.mFrameColour), "white_frame");
    EXPECT_EQ(look.mEavesOverhangM, 0.35);
    // As high as the building's base.
    EXPECT_EQ(look.mPlinthHeightM, 0.6);
    EXPECT_EQ(look.mWindowWidthM, 1.0);
    EXPECT_EQ(look.mWindowHeightM, 1.4);
    EXPECT_EQ(look.mWindowSillM, 0.85);
    EXPECT_EQ(look.mSetBackFloorM, 0.0);
}

TEST(BuildingLook, AFlatRoofHasNoEavesByDefaultAndThePlinthFollowsTheBase) {
    const std::optional<RuleFile> file = ReadBuildings("");
    ASSERT_TRUE(file.has_value());
    const BuildingLook look = LookOf(*file, BuildingFacts("flat", 1.2));
    EXPECT_EQ(look.mEavesOverhangM, 0.0);
    EXPECT_EQ(look.mPlinthHeightM, 1.2);
    EXPECT_EQ(look.mSetBackFloorM, 0.0);
    // A flat roof with eaves that the file asks for has them.
    const std::optional<RuleFile> eaves = ReadBuildings("eaves_overhang = 0.2");
    ASSERT_TRUE(eaves.has_value());
    EXPECT_EQ(LookOf(*eaves, BuildingFacts("flat")).mEavesOverhangM, 0.2);
}

TEST(BuildingLook, TheDefaultEavesAreShorterOnRoofsThatAreSteepAtTheWall) {
    // Without the key, and with one whose only case doesn't apply.
    for (const std::string_view keys :
         {"", "eaves_overhang = [{ when = \"building.depth > 1000\", do = 0.5 }]"}) {
        const std::optional<RuleFile> file = ReadBuildings(std::string(keys));
        ASSERT_TRUE(file.has_value());
        const auto overhangM = [&file](std::string_view roof) {
            return LookOf(*file, BuildingFacts(roof)).mEavesOverhangM;
        };
        EXPECT_EQ(overhangM("flat"), 0.0) << keys;
        EXPECT_EQ(overhangM("gabled"), 0.35) << keys;
        EXPECT_EQ(overhangM("hipped"), 0.35) << keys;
        EXPECT_EQ(overhangM("mansard"), 0.12) << keys;
        EXPECT_EQ(overhangM("steep_to_street"), 0.2) << keys;
    }
    // What the file says wins.
    const std::optional<RuleFile> said = ReadBuildings("eaves_overhang = 0.5");
    ASSERT_TRUE(said.has_value());
    for (const std::string_view roof : {"mansard", "steep_to_street"}) {
        EXPECT_EQ(LookOf(*said, BuildingFacts(roof)).mEavesOverhangM, 0.5) << roof;
    }
}

TEST(BuildingLook, ASetBackFloorCountsOnlyOnAFlatRoof) {
    const std::optional<RuleFile> file = ReadBuildings("set_back_floor = 2.5");
    ASSERT_TRUE(file.has_value());
    EXPECT_EQ(LookOf(*file, BuildingFacts("flat")).mSetBackFloorM, 2.5);
    for (const std::string_view roof : {"gabled", "hipped", "mansard", "steep_to_street"}) {
        EXPECT_EQ(LookOf(*file, BuildingFacts(roof)).mSetBackFloorM, 0.0) << roof;
    }
}

// ---- Plain values, cases and shares

TEST(BuildingLook, ReadsEveryKeyAsAPlainValue) {
    const std::optional<RuleFile> file =
        ReadBuildings("wall_colour = \"ochre\"\nground_floor_colour = \"stone\"\n"
                      "roof_colour = \"slate\"\nupper_roof_colour = \"tin\"\n"
                      "frame_colour = \"dark_frame\"\neaves_overhang = 0.5\n"
                      "plinth_height = \"0.4\"\nwindow_width = 1.2\nwindow_height = 1.6\n"
                      "window_sill = 0.9\nset_back_floor = 3");
    ASSERT_TRUE(file.has_value());
    const BuildingLook look = LookOf(*file, BuildingFacts("flat"));
    EXPECT_EQ(Name(look.mWallColour), "ochre");
    EXPECT_EQ(Name(look.mGroundFloorColour), "stone");
    EXPECT_EQ(Name(look.mRoofColour), "slate");
    EXPECT_EQ(Name(look.mUpperRoofColour), "tin");
    EXPECT_EQ(Name(look.mFrameColour), "dark_frame");
    EXPECT_EQ(look.mEavesOverhangM, 0.5);
    EXPECT_EQ(look.mPlinthHeightM, 0.4);
    EXPECT_EQ(look.mWindowWidthM, 1.2);
    EXPECT_EQ(look.mWindowHeightM, 1.6);
    EXPECT_EQ(look.mWindowSillM, 0.9);
    EXPECT_EQ(look.mSetBackFloorM, 3.0);
}

TEST(BuildingLook, ReadsEveryKeyAsCasesAndTakesTheFirstThatApplies) {
    const std::optional<RuleFile> file = ReadBuildings(
        "wall_colour = [{ when = \"building.corner\", do = \"white\" }, { do = \"rose\" }]\n"
        "ground_floor_colour = [{ when = \"building.storeys > 3\", do = \"brick\" }, "
        "{ do = \"sand\" }]\n"
        "roof_colour = [{ when = \"building.roof is mansard\", do = \"slate\" }, "
        "{ do = \"red_brown\" }]\n"
        "upper_roof_colour = [{ when = \"building.roof is mansard\", do = \"tin\" }, "
        "{ do = \"tar\" }]\n"
        "frame_colour = [{ when = \"rank is village\", do = \"white_frame\" }, "
        "{ do = \"dark_frame\" }]\n"
        "eaves_overhang = [{ when = \"building.roof is flat\", do = 0.1 }, { do = 0.6 }]\n"
        "plinth_height = [{ when = \"street.main\", do = \"building.base_height + 0.3\" }]\n"
        "window_width = [{ when = \"building.depth > 10\", do = 1.1 }, { do = 0.9 }]\n"
        "window_height = [{ when = \"building.depth > 20\", do = 2 }, { do = 1.5 }]\n"
        "window_sill = [{ when = \"centre.distance < 500\", do = 0.7 }, { do = 1 }]\n"
        "set_back_floor = [{ when = \"building.storeys >= 4\", do = 2 }, { do = 0 }]");
    ASSERT_TRUE(file.has_value());
    const BuildingLook mansard = LookOf(*file, BuildingFacts("mansard"));
    EXPECT_EQ(Name(mansard.mWallColour), "rose");
    EXPECT_EQ(Name(mansard.mGroundFloorColour), "brick");
    EXPECT_EQ(Name(mansard.mRoofColour), "slate");
    EXPECT_EQ(Name(mansard.mUpperRoofColour), "tin");
    EXPECT_EQ(Name(mansard.mFrameColour), "dark_frame");
    EXPECT_EQ(mansard.mEavesOverhangM, 0.6);
    EXPECT_NEAR(mansard.mPlinthHeightM, 0.9, 1e-12);
    EXPECT_EQ(mansard.mWindowWidthM, 1.1);
    EXPECT_EQ(mansard.mWindowHeightM, 1.5);
    EXPECT_EQ(mansard.mWindowSillM, 0.7);
    EXPECT_EQ(mansard.mSetBackFloorM, 0.0);
    const BuildingLook flat = LookOf(*file, BuildingFacts("flat"));
    EXPECT_EQ(Name(flat.mRoofColour), "red_brown");
    EXPECT_EQ(Name(flat.mUpperRoofColour), "tar");
    EXPECT_EQ(flat.mEavesOverhangM, 0.1);
    EXPECT_EQ(flat.mSetBackFloorM, 2.0);
}

TEST(BuildingLook, ReadsEachColourAsShares) {
    const std::optional<RuleFile> file = ReadBuildings(
        "wall_colour = \"50%: ochre | rest: blue\"\nground_floor_colour = \"50%: stone | rest: "
        "grey\"\nroof_colour = \"50%: slate | rest: copper\"\nupper_roof_colour = \"50%: tin | "
        "rest: gravel\"\nframe_colour = \"50%: white_frame | rest: dark_frame\"");
    ASSERT_TRUE(file.has_value());
    std::map<std::string_view, int> counts;
    constexpr std::size_t kBuildings = 200;
    for (std::size_t i = 0; i < kBuildings; ++i) {
        const BuildingLook look = LookOf(*file, BuildingFacts(), i);
        for (const std::size_t colour :
             {look.mWallColour, look.mGroundFloorColour, look.mRoofColour, look.mUpperRoofColour,
              look.mFrameColour}) {
            ++counts[Name(colour)];
        }
    }
    // Each of the ten colours turns up, and nothing else.
    EXPECT_EQ(counts.size(), 10U);
    for (const std::string_view colour : {"ochre", "blue", "stone", "grey", "slate", "copper",
                                          "tin", "gravel", "white_frame", "dark_frame"}) {
        EXPECT_GT(counts[colour], 50) << colour;
    }
}

TEST(BuildingLook, TheGroundFloorAndTheUpperRoofFollowTheRolledWallAndRoof) {
    const std::optional<RuleFile> file = ReadBuildings(
        "wall_colour = \"50%: ochre | rest: rose\"\nroof_colour = \"50%: slate | rest: red\"");
    ASSERT_TRUE(file.has_value());
    int ochre = 0;
    int slate = 0;
    constexpr std::size_t kBuildings = 200;
    for (std::size_t i = 0; i < kBuildings; ++i) {
        const BuildingLook look = LookOf(*file, BuildingFacts(), i);
        EXPECT_EQ(look.mGroundFloorColour, look.mWallColour) << i;
        EXPECT_EQ(look.mUpperRoofColour, look.mRoofColour) << i;
        ochre += Name(look.mWallColour) == "ochre" ? 1 : 0;
        slate += Name(look.mRoofColour) == "slate" ? 1 : 0;
    }
    // Both results of each were rolled, so the check above saw both.
    EXPECT_GT(ochre, 50);
    EXPECT_LT(ochre, 150);
    EXPECT_GT(slate, 50);
    EXPECT_LT(slate, 150);
}

TEST(BuildingLook, AChoicePerBuildingGivesEachBuildingTheColourOfItsResult) {
    const std::optional<RuleFile> file = ReadBuildings(
        "wall_colour = [{ when = \"colour is ochre\", do = \"ochre\" }, { do = \"brick\" }]",
        "colour = { per = \"building\", from = \"50%: brick | rest: ochre\" }");
    ASSERT_TRUE(file.has_value());
    Evaluator evaluator(*file, 0, kSeed);
    const FactValues facts = BuildingFacts();
    std::map<std::string, int> counts;
    constexpr std::size_t kBuildings = 200;
    for (std::size_t i = 0; i < kBuildings; ++i) {
        const Place place = BuildingPlace(i);
        const BuildingLook look =
            WorkOutBuildingLook(evaluator, file->mDistrictKinds.at(0), facts, place);
        const std::optional<NumberOrWord> result = evaluator.ChoiceResult(0, facts, place);
        ASSERT_TRUE(result.has_value());
        const std::string& colour = std::get<std::string>(*result);
        EXPECT_EQ(Name(look.mWallColour), colour) << i;
        ++counts[colour];
    }
    EXPECT_GT(counts["ochre"], 50);
    EXPECT_GT(counts["brick"], 50);
}

TEST(BuildingLook, SharesOf50And30And20PercentComeOutWithin2PointsOver10000Buildings) {
    const std::optional<RuleFile> file =
        ReadBuildings("wall_colour = \"50%: cream | 30%: ochre | 20%: rose\"");
    ASSERT_TRUE(file.has_value());
    Evaluator evaluator(*file, 0, kSeed);
    const FactValues facts = BuildingFacts();
    std::map<std::string_view, int> counts;
    constexpr std::size_t kBuildings = 10000;
    for (std::size_t i = 0; i < kBuildings; ++i) {
        ++counts[Name(
            WorkOutBuildingLook(evaluator, file->mDistrictKinds.at(0), facts, BuildingPlace(i))
                .mWallColour)];
    }
    EXPECT_EQ(counts.size(), 3U);
    const auto percent = [&counts](std::string_view colour) {
        return 100.0 * counts[colour] / static_cast<double>(kBuildings);
    };
    EXPECT_NEAR(percent("cream"), 50.0, 2.0);
    EXPECT_NEAR(percent("ochre"), 30.0, 2.0);
    EXPECT_NEAR(percent("rose"), 20.0, 2.0);
}

TEST(BuildingLook, AddingARoofColourChangesNoWallColour) {
    const std::string_view walls = "wall_colour = \"34%: cream | 33%: ochre | 33%: rose\"\n";
    const std::optional<RuleFile> without = ReadBuildings(walls);
    const std::optional<RuleFile> with =
        ReadBuildings(std::string(walls) + "roof_colour = \"50%: slate | rest: red\"");
    ASSERT_TRUE(without.has_value());
    ASSERT_TRUE(with.has_value());
    std::map<std::string_view, int> roofs;
    constexpr std::size_t kBuildings = 300;
    for (std::size_t i = 0; i < kBuildings; ++i) {
        const BuildingLook before = LookOf(*without, BuildingFacts(), i);
        const BuildingLook after = LookOf(*with, BuildingFacts(), i);
        EXPECT_EQ(before.mWallColour, after.mWallColour) << i;
        ++roofs[Name(after.mRoofColour)];
    }
    // The roof colour was rolled for the buildings, with both results.
    EXPECT_GT(roofs["slate"], 100);
    EXPECT_GT(roofs["red"], 100);
}

// ---- Cases that give nothing usable

TEST(BuildingLook, ACaseWhoseSizeIsMissingInfiniteOrBelowItsLimitDoesNotApply) {
    const std::optional<RuleFile> file =
        ReadBuildings("window_width = [{ do = \"building.depth - 20\" }, { do = 1.3 }]\n"
                      "window_height = [{ do = \"building.depth - 12\" }, { do = 1.7 }]\n"
                      "window_sill = [{ do = \"1 / (building.depth - 12)\" }, { do = 0.6 }]\n"
                      "eaves_overhang = [{ do = \"0.5 - building.depth\" }]");
    ASSERT_TRUE(file.has_value());
    const BuildingLook look = LookOf(*file);
    // Below 0.
    EXPECT_EQ(look.mWindowWidthM, 1.3);
    // 0, which a window's height can't be.
    EXPECT_EQ(look.mWindowHeightM, 1.7);
    // Divides by zero.
    EXPECT_EQ(look.mWindowSillM, 0.6);
    // No case applies, so the default holds.
    EXPECT_EQ(look.mEavesOverhangM, 0.35);
}

TEST(BuildingLook, ACaseThatGivesZeroAppliesWhereASizeMayBeZero) {
    const std::optional<RuleFile> file =
        ReadBuildings("plinth_height = [{ do = \"building.depth - 12\" }, { do = 0.9 }]\n"
                      "window_sill = [{ do = \"building.depth - 12\" }, { do = 0.6 }]");
    ASSERT_TRUE(file.has_value());
    const BuildingLook look = LookOf(*file);
    EXPECT_EQ(look.mPlinthHeightM, 0.0);
    EXPECT_EQ(look.mWindowSillM, 0.0);
}

// ---- The new facts

TEST(BuildingLook, TheFacadeRuleOfTheSpecFitsTheGroundFloorAndEachStoreyAbove) {
    const std::optional<RuleFile> file =
        ReadBuildings("Facade = \"up { building.base_height + building.ground_floor_height: "
                      "GroundFloor | repeat building.storey_height: Floor | rest: Plain }\"\n"
                      "GroundFloor = \"Shops\"\nFloor = \"across { repeat 2.7: Window }\"");
    ASSERT_TRUE(file.has_value());
    const RuleDefinition* facade = nullptr;
    for (const RuleDefinition& rule : file->mDistrictKinds.at(0).mBuildingsRules) {
        facade = rule.mName == "Facade" ? &rule : facade;
    }
    ASSERT_NE(facade, nullptr);
    const auto& rule = facade->mCases.at(0).mDo.mValue;
    ASSERT_EQ(rule.mKind, RuleKind::Cut);
    EXPECT_EQ(rule.mDirection, CutDirection::Up);
    ASSERT_EQ(rule.mParts.size(), 3U);
    ASSERT_EQ(rule.mParts[1].mKind, SizeKind::Repeat);
    EXPECT_EQ(rule.mParts[2].mKind, SizeKind::Rest);

    // The heights that Placement works out for a building of 4 storeys, and its eaves.
    Evaluator evaluator(*file, 0, kSeed);
    for (const double storeyHeightM : {3.0, 3.5}) {
        FactValues facts = BuildingFacts("gabled", 0.5);
        facts.Set("building.storey_height", storeyHeightM);
        const double eavesM = 0.5 + 3.5 + (3.0 * storeyHeightM);
        const std::optional<double> groundFloorM =
            evaluator.Calculate(rule.mParts[0].mSizes.at(0), facts, {});
        const std::optional<double> storeyM =
            evaluator.Calculate(rule.mParts[1].mSizes.at(0), facts, {});
        ASSERT_TRUE(groundFloorM.has_value());
        ASSERT_TRUE(storeyM.has_value());
        EXPECT_EQ(*groundFloorM, 4.0);
        EXPECT_EQ(*storeyM, storeyHeightM);
        // One piece for the ground floor, and one for each of the 3 storeys above it.
        EXPECT_EQ(std::floor((eavesM - *groundFloorM) / *storeyM), 3.0) << storeyHeightM;
    }
}
