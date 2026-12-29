#include "Geometry/Grid.hpp"
#include "HandMadeLots.hpp"
#include "Layout/Layout.hpp"
#include "Placement/Placement.hpp"
#include "PlacementChecks.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

// Placement with the Rule File of the Pre-industrial Era that ships, built into the library, on
// Lots made by hand.

using CityGrammar::Result;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::KeptChoice;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LotPlacement;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::PlacementSettings;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RoofType;
using CityGrammar::Detail::RuleFile;
using HandMadeLots::AtM;
using HandMadeLots::MakeLots;
using HandMadeLots::RectangleM;
using PlacementChecks::DepthM;
using PlacementChecks::Place;
using PlacementChecks::WidthM;
using RuleFileChecks::ReadBuiltIn;
using RuleFileChecks::ReadBuiltInOfEra;
using RuleFileChecks::ReadTestRules;

namespace {

PlacementSettings Settings(std::uint64_t seed, std::string rank = "small_town") {
    return PlacementSettings{
        .mSeed = seed,
        .mPhase = 0,
        .mPhaseFacts = {.mRank = std::move(rank), .mRegion = "north", .mMainBuildings = 400.0},
        .mCentre = AtM(0.0, -500.0),
        .mParkBlocks = {}};
}

// One Lot of `widthM` x `depthM` of the District Kind `kind`, for the Amenity `amenity`.
Layout AmenityLot(std::string kind, AmenityKind amenity, std::int64_t widthM, std::int64_t depthM) {
    Layout layout = MakeLots({.mDistrictKind = std::move(kind),
                              .mCount = 1,
                              .mWidthM = widthM,
                              .mDepthM = depthM,
                              .mPartners = false});
    layout.mLots[0].mAmenity = amenity;
    return layout;
}

// How far all `footprints` together reach along north, in metres.
double DepthOfAllM(const std::vector<Footprint>& footprints) {
    Ring corners;
    for (const Footprint& footprint : footprints) {
        corners.insert(corners.end(), footprint.mOutline.begin(), footprint.mOutline.end());
    }
    return corners.empty() ? 0.0 : DepthM(corners);
}

// `text`, a Rule File, without its sections `[kind.buildings]` and its choices per building, which
// only those ask: each such section up to the next table, and each line of `per = "building"`.
std::string WithoutBuildings(std::string_view text) {
    std::istringstream lines{std::string(text)};
    std::string kept;
    bool inBuildings = false;
    for (std::string line; std::getline(lines, line);) {
        if (line.starts_with("[")) {
            inBuildings = line.ends_with(".buildings]");
        }
        if (!inBuildings && line.find("per = \"building\"") == std::string::npos) {
            kept += line + "\n";
        }
    }
    return kept;
}

// `text`, a Rule File, with `tower_height` and `tower_top` taken out of each line that has them,
// each key with what it gives and the comma before it.
std::string WithoutTowerKeys(std::string_view text) {
    std::istringstream lines{std::string(text)};
    std::string kept;
    for (std::string line; std::getline(lines, line);) {
        for (const std::string_view key : {", tower_top = \"", ", tower_height = "}) {
            const std::size_t from = line.find(key);
            if (from == std::string::npos) {
                continue;
            }
            // A share list ends at its closing quote, a number at the next comma or brace.
            const std::size_t to = key.ends_with('"') ? line.find('"', from + key.size()) + 1
                                                      : line.find_first_of(",}", from + key.size());
            line.erase(from, to - from);
        }
        kept += line + "\n";
    }
    return kept;
}

} // namespace

TEST(PreIndustrialPlacement, BuildsAChurchOnALotForTheChurch) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Pre-industrial");
    ASSERT_TRUE(file.has_value());
    // With 400 Main Buildings in the Phase, a village church is 13 x 32 m, and a town church
    // 20 x 45 m. The Lot's longest side runs north, and so does the church.
    for (const auto& [kind, lengthM] :
         {std::pair{"village", 32.0}, std::pair{"grown_town", 45.0},
          std::pair{"planned_town", 45.0}, std::pair{"green_village", 32.0}}) {
        SCOPED_TRACE(kind);
        const LotPlacement placed =
            Place(AmenityLot(kind, AmenityKind::Church, 40, 60), 0, *file, Settings(3));
        ASSERT_GE(placed.mFootprints.size(), 2U);
        const Footprint& nave = placed.mFootprints[0];
        EXPECT_EQ(nave.mPart, BuildingPart::MainBuilding);
        EXPECT_EQ(nave.mPlacedBy.mName, "Lot");
        // Its tower and any arms belong to the nave.
        for (std::size_t i = 1; i < placed.mFootprints.size(); ++i) {
            EXPECT_EQ(placed.mFootprints[i].mPart, BuildingPart::SideWing);
            EXPECT_EQ(placed.mFootprints[i].mMainBuilding, 0U);
        }
        EXPECT_NEAR(DepthOfAllM(placed.mFootprints), lengthM, 0.01);
    }
}

TEST(PreIndustrialPlacement, BuildsATownHallOf12By12MetresWithTwoStoreysAndItsOwnHeights) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Pre-industrial");
    ASSERT_TRUE(file.has_value());
    for (const std::string kind : {"grown_town", "planned_town"}) {
        for (const std::string rank : {"small_town", "big_city"}) {
            SCOPED_TRACE(std::format("{} in a {}", kind, rank));
            const LotPlacement placed =
                Place(AmenityLot(kind, AmenityKind::TownHall, 12, 12), 0, *file, Settings(5, rank));
            ASSERT_EQ(placed.mFootprints.size(), 1U);
            const Footprint& hall = placed.mFootprints[0];
            EXPECT_EQ(hall.mPart, BuildingPart::MainBuilding);
            EXPECT_EQ(hall.mOutline, RectangleM(0, 0, 12, 12));
            EXPECT_EQ(hall.mStoreys, 2);
            EXPECT_EQ(hall.mBaseHeightGu, MetresToGu(0.35));
            EXPECT_EQ(hall.mGroundFloorHeightGu, MetresToGu(4.0));
            EXPECT_EQ(hall.mStoreyHeightGu, MetresToGu(3.6));
            EXPECT_EQ(hall.mEavesHeightGu, MetresToGu(0.35 + 4.0 + 3.6));
        }
    }
}

TEST(PreIndustrialPlacement, CoversATownLotThatIsTooShallowForTheFrontRowWithAHouse) {
    const std::optional<RuleFile> shipped = ReadBuiltInOfEra("Pre-industrial");
    const Result<RuleFile> tested = ReadRuleFile(ReadTestRules("pre_industrial.toml"));
    ASSERT_TRUE(shipped.has_value());
    ASSERT_TRUE(tested.has_value());
    for (const RuleFile* file : {&*shipped, &tested.value()}) {
        for (const std::string kind : {"grown_town", "planned_town"}) {
            SCOPED_TRACE(std::format("{}, {} file", kind, file == &*shipped ? "shipped" : "test"));
            // The front row is at least 9 m deep. Two Lots, so that the Block isn't one Lot.
            const Layout layout = MakeLots({.mDistrictKind = kind,
                                            .mCount = 2,
                                            .mWidthM = 8,
                                            .mDepthM = 7,
                                            .mPartners = false});
            std::size_t houses = 0;
            for (std::uint64_t seed = 0; seed < 40; ++seed) {
                const LotPlacement placed = Place(layout, 0, *file, Settings(seed));
                if (placed.mFootprints.empty()) {
                    // One of the few Lots left open behind a wall, as deeper ones are.
                    EXPECT_FALSE(placed.mWalls.empty()) << seed;
                    continue;
                }
                ++houses;
                ASSERT_EQ(placed.mFootprints.size(), 1U) << seed;
                EXPECT_EQ(placed.mFootprints[0].mPart, BuildingPart::MainBuilding);
                EXPECT_EQ(placed.mFootprints[0].mOutline, RectangleM(0, 0, 8, 7));
            }
            EXPECT_GE(houses, 30U);
        }
    }
}

TEST(PreIndustrialPlacement, BuildsShedsWithAGabledRoofOfPitch0Point6InTheGardensOfCottages) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Pre-industrial");
    ASSERT_TRUE(file.has_value());
    // Two Lots, so that the Block isn't one Lot that stays whole and keeps its buildings apart.
    Layout layout = MakeLots({.mDistrictKind = "village",
                              .mCount = 2,
                              .mWidthM = 16,
                              .mDepthM = 34,
                              .mPartners = false});
    layout.mLots[0].mKeptChoices = {
        KeptChoice{.mChoice = "use", .mResult = std::string("cottage")},
        KeptChoice{.mChoice = "gable_on", .mResult = std::string("yes")}};
    std::size_t sheds = 0;
    for (std::uint64_t seed = 0; seed < 40; ++seed) {
        const LotPlacement placed = Place(layout, 0, *file, Settings(seed));
        for (const Footprint& footprint : placed.mFootprints) {
            // ShedRow makes a Shed, no longer a rear building.
            EXPECT_NE(footprint.mPart, BuildingPart::RearBuilding) << seed;
            if (footprint.mPart != BuildingPart::Shed) {
                continue;
            }
            ++sheds;
            EXPECT_EQ(footprint.mPlacedBy.mName, "ShedRow") << seed;
            EXPECT_EQ(footprint.mRoofType, RoofType::Gabled) << seed;
            EXPECT_EQ(footprint.mRoofPitch, 0.6) << seed;
            EXPECT_EQ(footprint.mStoreys, 1) << seed;
            EXPECT_EQ(footprint.mBaseHeightGu, 0) << seed;
            EXPECT_EQ(footprint.mGroundFloorHeightGu, MetresToGu(2.3)) << seed;
            // 7 m along the Lot's front and 5.5 m deep.
            EXPECT_NEAR(WidthM(footprint.mOutline), 7.0, 0.01) << seed;
            EXPECT_NEAR(DepthM(footprint.mOutline), 5.5, 0.01) << seed;
        }
    }
    // A garden gets a ShedRow 60 times in 100.
    EXPECT_GE(sheds, 15U);
}

TEST(PreIndustrialPlacement, GivesMainBuildingsTheStoreysOfTheirRankAndOtherBuildingsOne) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Pre-industrial");
    ASSERT_TRUE(file.has_value());
    using Storeys = std::set<std::int32_t>;
    const std::map<std::string, Storeys> village = {{"village", {1, 2}},
                                                    {"small_town", {1, 2}},
                                                    {"middle_sized_town", {2}},
                                                    {"big_city", {2, 3}}};
    const std::map<std::string, Storeys> town = {{"village", {2, 3}},
                                                 {"small_town", {2, 3}},
                                                 {"middle_sized_town", {2, 3}},
                                                 {"big_city", {3, 4}}};
    // Farms 32 m wide and 62 m deep, and narrow and wide town houses 14 m wide and 32 m deep.
    for (const auto& [kind, widthM, depthM, table] :
         {std::tuple{"village", 32, 62, &village}, std::tuple{"grown_town", 14, 32, &town},
          std::tuple{"planned_town", 14, 32, &town}}) {
        const Layout layout = MakeLots({.mDistrictKind = kind,
                                        .mCount = 4,
                                        .mWidthM = widthM,
                                        .mDepthM = depthM,
                                        .mPartners = false});
        for (const auto& [rank, expected] : *table) {
            SCOPED_TRACE(std::format("{} in a {}", kind, rank));
            Storeys seen;
            std::size_t others = 0;
            for (std::uint64_t seed = 0; seed < 20; ++seed) {
                for (std::uint32_t lot = 0; lot < layout.mLots.size(); ++lot) {
                    for (const Footprint& footprint :
                         Place(layout, lot, *file, Settings(seed, rank)).mFootprints) {
                        if (footprint.mPart == BuildingPart::MainBuilding) {
                            EXPECT_TRUE(expected.contains(footprint.mStoreys))
                                << footprint.mStoreys << " storeys, seed " << seed;
                            seen.insert(footprint.mStoreys);
                        } else {
                            EXPECT_EQ(footprint.mStoreys, 1) << seed;
                            ++others;
                        }
                    }
                }
            }
            // Each number of the table turns up, and so do buildings other than Main Buildings.
            EXPECT_EQ(seen, expected);
            EXPECT_GE(others, 10U);
        }
    }
}

TEST(PreIndustrialPlacement, PlacesTheSameWithAndWithoutTheSectionsOfBuildings) {
    const auto builtIn = std::ranges::find(CityGrammar::BuiltInRuleFiles(), "Pre-industrial",
                                           &CityGrammar::BuiltInRuleFile::mEra);
    ASSERT_NE(builtIn, CityGrammar::BuiltInRuleFiles().end());
    const std::optional<RuleFile> file = ReadBuiltIn(*builtIn);
    ASSERT_TRUE(file.has_value());
    const CityGrammar::Result<RuleFile> without =
        CityGrammar::Detail::ReadRuleFile(WithoutBuildings(builtIn->mText));
    ASSERT_TRUE(without.has_value()) << without.error().mMessage << " at " << without.error().mLine;
    // The sections are gone, and with them the choices that only they ask.
    ASSERT_EQ(without->mDistrictKinds.size(), file->mDistrictKinds.size());
    for (std::size_t kind = 0; kind < file->mDistrictKinds.size(); ++kind) {
        EXPECT_FALSE(file->mDistrictKinds[kind].mBuildingsRules.empty());
        EXPECT_TRUE(without->mDistrictKinds[kind].mBuildingsRules.empty());
        EXPECT_TRUE(without->mDistrictKinds[kind].mWallColour.empty());
        EXPECT_LT(without->mDistrictKinds[kind].mChoices.size(),
                  file->mDistrictKinds[kind].mChoices.size());
    }
    std::size_t footprints = 0;
    for (const auto& [kind, widthM, depthM] :
         {std::tuple{"village", 32, 62}, std::tuple{"village", 16, 34},
          std::tuple{"green_village", 32, 62}, std::tuple{"grown_town", 9, 32},
          std::tuple{"grown_town", 14, 32}, std::tuple{"planned_town", 8, 32}}) {
        const Layout layout = MakeLots({.mDistrictKind = kind,
                                        .mCount = 3,
                                        .mWidthM = widthM,
                                        .mDepthM = depthM,
                                        .mPartners = false});
        for (const std::string rank : {"village", "small_town", "big_city"}) {
            for (std::uint64_t seed = 0; seed < 8; ++seed) {
                for (std::uint32_t lot = 0; lot < layout.mLots.size(); ++lot) {
                    SCOPED_TRACE(std::format("{} {} x {} m, {}, seed {}, Lot {}", kind, widthM,
                                             depthM, rank, seed, lot));
                    const LotPlacement with = Place(layout, lot, *file, Settings(seed, rank));
                    const LotPlacement plain = Place(layout, lot, *without, Settings(seed, rank));
                    EXPECT_EQ(with.mFootprints, plain.mFootprints);
                    EXPECT_EQ(with.mOpenLand, plain.mOpenLand);
                    EXPECT_EQ(with.mWalls, plain.mWalls);
                    footprints += with.mFootprints.size();
                }
            }
        }
    }
    EXPECT_GE(footprints, 500U);
}

TEST(PreIndustrialPlacement, RaisesTheTowerOfAChurchToTheTowerHeightOfItsDistrictKind) {
    const auto builtIn = std::ranges::find(CityGrammar::BuiltInRuleFiles(), "Pre-industrial",
                                           &CityGrammar::BuiltInRuleFile::mEra);
    ASSERT_NE(builtIn, CityGrammar::BuiltInRuleFiles().end());
    const std::optional<RuleFile> file = ReadBuiltIn(*builtIn);
    ASSERT_TRUE(file.has_value());
    const std::string withoutText = WithoutTowerKeys(builtIn->mText);
    ASSERT_EQ(withoutText.find("tower_height ="), std::string::npos);
    ASSERT_EQ(withoutText.find("tower_top ="), std::string::npos);
    const CityGrammar::Result<RuleFile> without = ReadRuleFile(withoutText);
    ASSERT_TRUE(without.has_value()) << without.error().mMessage << " at " << without.error().mLine;
    for (const auto& [kind, rank, towerM] :
         {std::tuple{"village", "village", 14.5}, std::tuple{"grown_town", "small_town", 30.0}}) {
        SCOPED_TRACE(kind);
        const Layout layout = AmenityLot(kind, AmenityKind::Church, 40, 60);
        const LotPlacement with = Place(layout, 0, *file, Settings(3, rank));
        const LotPlacement plain = Place(layout, 0, *without, Settings(3, rank));
        ASSERT_GE(with.mFootprints.size(), 2U);
        ASSERT_EQ(with.mFootprints.size(), plain.mFootprints.size());
        // The tower, the second Footprint, has its walls as high as `tower_height` says, where
        // without it they are twice as high as the nave's.
        EXPECT_LE(std::abs(with.mFootprints[1].mEavesHeightGu - MetresToGu(towerM)), 1);
        EXPECT_EQ(plain.mFootprints[1].mEavesHeightGu, 2 * plain.mFootprints[0].mEavesHeightGu);
        // Everything else stays as it is.
        std::vector<Footprint> expected = plain.mFootprints;
        expected[1].mEavesHeightGu = with.mFootprints[1].mEavesHeightGu;
        EXPECT_EQ(with.mFootprints, expected);
        EXPECT_EQ(with.mOpenLand, plain.mOpenLand);
        EXPECT_EQ(with.mWalls, plain.mWalls);
    }
}
