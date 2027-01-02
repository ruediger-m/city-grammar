#include "Geometry/Grid.hpp"
#include "HandMadeDistricts.hpp"
#include "HandMadeLots.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Placement/Placement.hpp"
#include "PlacementChecks.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

// Placement with the Rule File of the Contemporary Era that ships, built into the library, on Lots
// and whole Blocks made by hand.

using CityGrammar::Result;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::DrawKind;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::LotDraw;
using CityGrammar::Detail::LotPlacement;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::PlacementSettings;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RoofType;
using CityGrammar::Detail::RuleFile;
using HandMadeDistricts::KindSpec;
using HandMadeDistricts::MakeDistricts;
using HandMadeLots::AtM;
using HandMadeLots::MakeLots;
using HandMadeLots::RectangleM;
using PlacementChecks::DepthM;
using PlacementChecks::OfPart;
using PlacementChecks::Place;
using PlacementChecks::WidthM;
using PlacementChecks::WritePlan;
using RuleFileChecks::BuiltInOfEra;
using RuleFileChecks::ReadBuiltInOfEra;
using RuleFileChecks::ReadTestRules;

namespace {

constexpr std::array<std::string_view, 4> kRanks = {"village", "small_town", "middle_sized_town",
                                                    "big_city"};

PlacementSettings Settings(std::uint64_t seed, std::string_view rank = "small_town") {
    return PlacementSettings{
        .mSeed = seed,
        .mPhase = 0,
        .mPhaseFacts = {.mRank = std::string(rank), .mRegion = "north", .mMainBuildings = 400.0},
        .mCentre = AtM(0.0, -500.0),
        .mBlockSides = {}};
}

// `count` Lots of `widthM` x `depthM` of the District Kind `kind`, in a row and not Pairs. With one
// Lot, it is the whole Block.
Layout Lots(std::string kind, std::int64_t count, std::int64_t widthM, std::int64_t depthM) {
    return MakeLots({.mDistrictKind = std::move(kind),
                     .mCount = count,
                     .mWidthM = widthM,
                     .mDepthM = depthM,
                     .mPartners = false});
}

// Two Lots of a pair of semi-detached houses at the village edge, cut by a Draw for them, each
// `widthM` wide and 28 m deep, in a Block of their own.
Layout SemiDetached(double widthM) {
    Layout layout = MakeLots({.mDistrictKind = "village_edge",
                              .mCount = 2,
                              .mWidthM = 12,
                              .mDepthM = 28,
                              .mPartners = true});
    layout.mBlocks[0].mArea = {RectangleM(0.0, 0.0, 2.0 * widthM, 28.0)};
    layout.mLots[0].mArea = {RectangleM(0.0, 0.0, widthM, 28.0)};
    layout.mLots[1].mArea = {RectangleM(widthM, 0.0, 2.0 * widthM, 28.0)};
    for (Lot& lot : layout.mLots) {
        lot.mDraw = LotDraw{.mCutFor = DrawKind::SemiDetached, .mFacing = AtM(1.0, 0.0)};
    }
    return layout;
}

// Checks the heights of `footprint` in metres, and that its eaves are their sum.
void ExpectHeights(const Footprint& footprint, double baseM, double groundFloorM, double storeyM) {
    EXPECT_EQ(footprint.mBaseHeightGu, MetresToGu(baseM));
    EXPECT_EQ(footprint.mGroundFloorHeightGu, MetresToGu(groundFloorM));
    EXPECT_EQ(footprint.mStoreyHeightGu, MetresToGu(storeyM));
    EXPECT_EQ(
        footprint.mEavesHeightGu,
        MetresToGu(baseM + groundFloorM + (storeyM * static_cast<double>(footprint.mStoreys - 1))));
}

// The storeys that the table of the ticket gives one Rank, each with its share in percent.
using StoreyShares = std::map<std::int32_t, double>;

// How the Main Buildings are made for one row of the table of storeys.
struct StoreysCase {
    std::string_view mName;
    std::string mKind;
    std::int64_t mCount;
    std::int64_t mWidthM;
    std::int64_t mDepthM;
    // The shares for each Rank, in the order of kRanks.
    std::array<StoreyShares, 4> mShares;
    // What the Draws cut the Lots for, if anything.
    std::optional<DrawKind> mCutFor = std::nullopt;
};

const std::vector<StoreysCase>& StoreysCases() {
    const double half = 50.0;
    const double third = 100.0 / 3.0;
    static const std::vector<StoreysCase> kCases = {
        {.mName = "apartments",
         .mKind = "apartments",
         .mCount = 2,
         .mWidthM = 60,
         .mDepthM = 40,
         .mShares = {{{{2, half}, {3, half}},
                      {{3, 100.0}},
                      {{3, half}, {4, half}},
                      {{4, half}, {5, half}}}}},
        {.mName = "inner city",
         .mKind = "inner_city",
         .mCount = 2,
         .mWidthM = 60,
         .mDepthM = 40,
         .mShares = {{{{3, 100.0}},
                      {{3, half}, {4, half}},
                      {{4, half}, {5, half}},
                      {{4, third}, {5, third}, {6, third}}}}},
        {.mName = "houses at the village edge",
         .mKind = "village_edge",
         .mCount = 10,
         .mWidthM = 18,
         .mDepthM = 28,
         .mShares = {{{{1, half}, {2, half}}, {{1, half}, {2, half}}, {{2, 100.0}}, {{2, 100.0}}}}},
        {.mName = "small apartment buildings at the village edge",
         .mKind = "village_edge",
         .mCount = 10,
         .mWidthM = 27,
         .mDepthM = 28,
         .mShares = {{{{2, 100.0}}, {{3, 100.0}}, {{3, 100.0}}, {{3, 100.0}}}},
         .mCutFor = DrawKind::SmallApartmentBuilding},
    };
    return kCases;
}

// The Layout with every District of `kinds` placed with `file`, or none after a failure.
std::optional<Layout>
PlacedDistricts(const RuleFile& file, std::span<const KindSpec> kinds,
                const std::vector<std::pair<std::size_t, AmenityKind>>& amenities) {
    Layout layout = MakeDistricts(file.mEra, kinds);
    for (const auto& [lot, amenity] : amenities) {
        layout.mLots.at(lot).mAmenity = amenity;
    }
    for (std::uint32_t district = 0; district < layout.mDistricts.size(); ++district) {
        const Result<void> placed = CityGrammar::Detail::PlaceDistrict(
            layout, district, std::span(&file, 1), Settings(7), nullptr);
        if (!placed.has_value()) {
            ADD_FAILURE() << district << ": " << placed.error().mMessage;
            return std::nullopt;
        }
    }
    return layout;
}

// `text`, a Rule File, without its sections `[kind.buildings]` and the choices that only those ask,
// `choices`: each such section up to the next table, and each line that sets one of those choices.
// The choices that Placement asks, such as `length`, stay.
std::string WithoutBuildings(std::string_view text, std::span<const std::string_view> choices) {
    std::istringstream lines{std::string(text)};
    std::string kept;
    bool inBuildings = false;
    for (std::string line; std::getline(lines, line);) {
        if (line.starts_with("[")) {
            inBuildings = line.ends_with(".buildings]");
        }
        const bool choice = std::ranges::any_of(choices, [&](std::string_view name) {
            return line.starts_with(std::string(name) + " ");
        });
        if (!inBuildings && !choice) {
            kept += line + "\n";
        }
    }
    return kept;
}

} // namespace

TEST(ContemporaryPlacement, GivesMainBuildingsOnlyTheStoreysOfTheirRankEachNearItsShare) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Contemporary");
    ASSERT_TRUE(file.has_value());
    constexpr std::size_t kLeast = 2000;
    for (const StoreysCase& each : StoreysCases()) {
        Layout layout = Lots(each.mKind, each.mCount, each.mWidthM, each.mDepthM);
        if (each.mCutFor.has_value()) {
            // Along the street in the south.
            for (Lot& lot : layout.mLots) {
                lot.mDraw = LotDraw{.mCutFor = *each.mCutFor, .mFacing = AtM(1.0, 0.0)};
            }
        }
        for (std::size_t rank = 0; rank < kRanks.size(); ++rank) {
            SCOPED_TRACE(std::format("{} in a {}", each.mName, kRanks.at(rank)));
            const StoreyShares& expected = each.mShares.at(rank);
            std::map<std::int32_t, std::size_t> seen;
            std::size_t mainBuildings = 0;
            for (std::uint64_t seed = 0; mainBuildings < kLeast && seed < 2 * kLeast; ++seed) {
                for (std::uint32_t lot = 0; lot < layout.mLots.size(); ++lot) {
                    const LotPlacement placed =
                        Place(layout, lot, *file, Settings(seed, kRanks.at(rank)));
                    for (const Footprint& footprint : OfPart(placed, BuildingPart::MainBuilding)) {
                        ++seen[footprint.mStoreys];
                        ++mainBuildings;
                    }
                }
            }
            ASSERT_GE(mainBuildings, kLeast);
            for (const auto& [storeys, count] : seen) {
                EXPECT_TRUE(expected.contains(storeys)) << storeys << " storeys";
            }
            for (const auto& [storeys, share] : expected) {
                const double seenShare =
                    100.0 * static_cast<double>(seen[storeys]) / static_cast<double>(mainBuildings);
                EXPECT_NEAR(seenShare, share, 4.0) << storeys << " storeys";
            }
        }
    }
}

// A Lot of the village edge 28 m wide gets a small apartment building only when it was cut for one
// (`lot.cut_for`). Cut for a single house, or by hand, it gets a house, as no house is larger than
// 14 x 12 m (#233).
TEST(ContemporaryPlacement, PutsASmallApartmentBuildingOnlyOnALotCutForOne) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Contemporary");
    ASSERT_TRUE(file.has_value());
    std::size_t checked = 0;
    for (const std::optional<DrawKind> cutFor :
         {std::optional(DrawKind::SmallApartmentBuilding), std::optional(DrawKind::SingleHouse),
          std::optional<DrawKind>()}) {
        Layout layout = Lots("village_edge", 1, 28, 28);
        if (cutFor.has_value()) {
            layout.mLots[0].mDraw = LotDraw{.mCutFor = *cutFor, .mFacing = AtM(1.0, 0.0)};
        }
        const bool forOne = cutFor == DrawKind::SmallApartmentBuilding;
        for (std::uint64_t seed = 0; seed < 20; ++seed) {
            SCOPED_TRACE(std::format("{} {}", forOne, seed));
            const std::vector<Footprint> main = OfPart(
                Place(layout, 0, *file, Settings(seed, "small_town")), BuildingPart::MainBuilding);
            ASSERT_EQ(main.size(), 1U);
            EXPECT_EQ(WidthM(main[0].mOutline) * DepthM(main[0].mOutline) > 14.0 * 12.0, forOne);
            // A house in a small town has 1 or 2 storeys.
            EXPECT_EQ(main[0].mStoreys == 3, forOne);
            ++checked;
        }
    }
    EXPECT_EQ(checked, 60U);
}

TEST(ContemporaryPlacement, GivesBothHalvesOfAPairOfSemiDetachedHousesTheSameStoreys) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Contemporary");
    ASSERT_TRUE(file.has_value());
    const Layout layout = SemiDetached(10.0);
    std::map<std::int32_t, std::size_t> seen;
    for (std::uint64_t seed = 0; seed < 500; ++seed) {
        // In a village a house has 1 or 2 storeys.
        const std::vector<Footprint> left =
            OfPart(Place(layout, 0, *file, Settings(seed, "village")), BuildingPart::MainBuilding);
        const std::vector<Footprint> right =
            OfPart(Place(layout, 1, *file, Settings(seed, "village")), BuildingPart::MainBuilding);
        ASSERT_EQ(left.size(), 1U) << seed;
        ASSERT_EQ(right.size(), 1U) << seed;
        EXPECT_EQ(left[0].mStoreys, right[0].mStoreys) << seed;
        ++seen[left[0].mStoreys];
    }
    // Both numbers turn up, so the Pairs don't all agree by chance.
    EXPECT_EQ(seen.size(), 2U);
    EXPECT_GE(seen[1], 200U);
    EXPECT_GE(seen[2], 200U);
}

TEST(ContemporaryPlacement, BuildsAHouseOnEveryLotForSemiDetachedHousesFrom8Point7To11Point3M) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Contemporary");
    ASSERT_TRUE(file.has_value());
    std::size_t checked = 0;
    for (std::int64_t tenths = 87; tenths <= 113; ++tenths) {
        const double widthM = static_cast<double>(tenths) / 10.0;
        const Layout layout = SemiDetached(widthM);
        for (std::uint32_t lot = 0; lot < 2; ++lot) {
            for (std::uint64_t seed = 0; seed < 3; ++seed) {
                SCOPED_TRACE(std::format("{} m, Lot {}, seed {}", widthM, lot, seed));
                const LotPlacement placed = Place(layout, lot, *file, Settings(seed));
                const std::vector<Footprint> houses = OfPart(placed, BuildingPart::MainBuilding);
                ASSERT_EQ(houses.size(), 1U);
                // 7 m wide, or 3 m less than the Lot, whichever is smaller, and 11.5 m deep.
                EXPECT_NEAR(WidthM(houses[0].mOutline), std::min(7.0, widthM - 3.0), 0.002);
                EXPECT_NEAR(DepthM(houses[0].mOutline), 11.5, 0.002);
                // It stands against the partner's, at the line between the two Lots.
                const auto [west, east] = std::ranges::minmax(
                    houses[0].mOutline, {}, &CityGrammar::Detail::GridPoint::mEast);
                EXPECT_NEAR(GuToMetres(lot == 0 ? east.mEast : west.mEast), widthM, 0.002);
                EXPECT_EQ(OfPart(placed, BuildingPart::Garage).size(), 1U);
                ++checked;
            }
        }
    }
    EXPECT_EQ(checked, 27U * 2U * 3U);
}

TEST(ContemporaryPlacement, GivesTheHeightsOfEachDistrictKind) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Contemporary");
    ASSERT_TRUE(file.has_value());
    for (const auto& [kind, widthM, groundFloorM, storeyM, roof] :
         {std::tuple{"apartments", 60, 3.1, 3.0, RoofType::Flat},
          std::tuple{"inner_city", 60, 4.2, 3.0, RoofType::Flat},
          std::tuple{"village_edge", 18, 2.9, 2.8, RoofType::Gabled},
          std::tuple{"village_edge", 27, 2.9, 2.8, RoofType::Gabled}}) {
        const Layout layout = Lots(kind, 2, widthM, 40);
        std::size_t mainBuildings = 0;
        for (std::uint64_t seed = 0; seed < 5; ++seed) {
            for (const std::string_view rank : kRanks) {
                SCOPED_TRACE(std::format("{} on {} m, {}, seed {}", kind, widthM, rank, seed));
                const LotPlacement placed = Place(layout, 0, *file, Settings(seed, rank));
                for (const Footprint& footprint : OfPart(placed, BuildingPart::MainBuilding)) {
                    ExpectHeights(footprint, 0.15, groundFloorM, storeyM);
                    EXPECT_EQ(footprint.mRoofType, roof);
                    if (roof == RoofType::Gabled) {
                        EXPECT_EQ(footprint.mRoofPitch, 0.75);
                    }
                    ++mainBuildings;
                }
            }
        }
        EXPECT_GE(mainBuildings, 20U) << kind;
    }
}

TEST(ContemporaryPlacement, GivesAGarageOneStoreyAFlatRoofAndItsOwnHeights) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Contemporary");
    ASSERT_TRUE(file.has_value());
    std::size_t garages = 0;
    std::map<std::int32_t, std::size_t> houseStoreys;
    // Houses on Lots of 18 m and semi-detached ones on Lots of 10 m.
    for (const Layout& layout : {Lots("village_edge", 2, 18, 28), SemiDetached(10.0)}) {
        for (std::uint64_t seed = 0; seed < 20; ++seed) {
            for (std::uint32_t lot = 0; lot < 2; ++lot) {
                SCOPED_TRACE(std::format("Lot {}, seed {}", lot, seed));
                const LotPlacement placed = Place(layout, lot, *file, Settings(seed, "village"));
                for (const Footprint& garage : OfPart(placed, BuildingPart::Garage)) {
                    EXPECT_EQ(garage.mStoreys, 1);
                    EXPECT_EQ(garage.mRoofType, RoofType::Flat);
                    EXPECT_EQ(garage.mRoofPitch, 0.0);
                    ExpectHeights(garage, 0.0, 2.8, 2.8);
                    EXPECT_NEAR(WidthM(garage.mOutline), 3.0, 0.002);
                    EXPECT_NEAR(DepthM(garage.mOutline), 6.0, 0.002);
                    ++garages;
                }
                for (const Footprint& house : OfPart(placed, BuildingPart::MainBuilding)) {
                    ++houseStoreys[house.mStoreys];
                }
            }
        }
    }
    EXPECT_EQ(garages, 80U);
    // Whatever the storeys of the house: a garage beside one of 2 storeys has 1 too.
    EXPECT_GE(houseStoreys[2], 10U);
}

TEST(ContemporaryPlacement, BuildsASchoolOnAWholeBlockOfApartmentsAndOfTheInnerCity) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Contemporary");
    ASSERT_TRUE(file.has_value());
    // A whole Block of 0.7 ha. Its longest side is at the street, and the school stands 4 m behind
    // it: 62 % of the Block's width, 17 m deep, in the middle.
    for (const auto& [kind, groundFloorM] :
         {std::pair{"apartments", 3.1}, std::pair{"inner_city", 4.2}}) {
        Layout layout = Lots(kind, 1, 100, 70);
        layout.mLots[0].mAmenity = AmenityKind::School;
        for (const std::string_view rank : kRanks) {
            SCOPED_TRACE(std::format("{} in a {}", kind, rank));
            const LotPlacement placed = Place(layout, 0, *file, Settings(3, rank));
            ASSERT_EQ(placed.mFootprints.size(), 1U);
            const Footprint& school = placed.mFootprints[0];
            EXPECT_EQ(school.mPart, BuildingPart::MainBuilding);
            EXPECT_EQ(school.mOutline, RectangleM(19, 4, 81, 21));
            EXPECT_EQ(school.mStoreys, 3);
            EXPECT_EQ(school.mRoofType, RoofType::Flat);
            ExpectHeights(school, 0.15, groundFloorM, 3.0);
        }
    }
}

TEST(ContemporaryPlacement, BuildsAKindergartenOnItsLotInEachDistrictKind) {
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Contemporary");
    ASSERT_TRUE(file.has_value());
    // 45 x 40 m at the end of a Block, or three Lots side by side at the village edge, 54 x 28 m.
    // The kindergarten is 30 m wide in the middle and 18 m deep, 4 m behind the street.
    for (const auto& [kind, widthM, depthM, groundFloorM, storeyM] :
         {std::tuple{"apartments", 45, 40, 3.1, 3.0}, std::tuple{"inner_city", 45, 40, 4.2, 3.0},
          std::tuple{"village_edge", 54, 28, 2.9, 2.8}}) {
        Layout layout = Lots(kind, 2, widthM, depthM);
        layout.mLots[0].mAmenity = AmenityKind::Kindergarten;
        const double westM = (static_cast<double>(widthM) - 30.0) / 2.0;
        for (const std::string_view rank : kRanks) {
            SCOPED_TRACE(std::format("{} in a {}", kind, rank));
            const LotPlacement placed = Place(layout, 0, *file, Settings(5, rank));
            ASSERT_EQ(placed.mFootprints.size(), 1U);
            const Footprint& kindergarten = placed.mFootprints[0];
            EXPECT_EQ(kindergarten.mPart, BuildingPart::MainBuilding);
            EXPECT_EQ(kindergarten.mOutline, RectangleM(westM, 4, westM + 30.0, 22));
            EXPECT_EQ(kindergarten.mStoreys, 2);
            EXPECT_EQ(kindergarten.mRoofType, RoofType::Flat);
            ExpectHeights(kindergarten, 0.15, groundFloorM, storeyM);
        }
    }
}

TEST(ContemporaryPlacement, PlacesWholeBlocksWithoutAnAmenityAsTheTestFileDoes) {
    const std::optional<RuleFile> shipped = ReadBuiltInOfEra("Contemporary");
    ASSERT_TRUE(shipped.has_value());
    const Result<RuleFile> tested = ReadRuleFile(ReadTestRules("contemporary.toml"));
    ASSERT_TRUE(tested.has_value());
    std::size_t footprints = 0;
    for (const auto& [kind, widthM, depthM] :
         {std::tuple{"apartments", 140, 100}, std::tuple{"apartments", 100, 76},
          std::tuple{"inner_city", 100, 76}, std::tuple{"inner_city", 98, 66}}) {
        const Layout layout = Lots(kind, 1, widthM, depthM);
        for (const std::string_view rank : kRanks) {
            for (std::uint64_t seed = 0; seed < 10; ++seed) {
                SCOPED_TRACE(
                    std::format("{} {} x {} m, {}, seed {}", kind, widthM, depthM, rank, seed));
                const LotPlacement mine = Place(layout, 0, *shipped, Settings(seed, rank));
                const LotPlacement theirs = Place(layout, 0, tested.value(), Settings(seed, rank));
                ASSERT_EQ(mine.mFootprints.size(), theirs.mFootprints.size());
                for (std::size_t i = 0; i < mine.mFootprints.size(); ++i) {
                    EXPECT_EQ(mine.mFootprints[i].mOutline, theirs.mFootprints[i].mOutline) << i;
                    EXPECT_EQ(mine.mFootprints[i].mPart, theirs.mFootprints[i].mPart) << i;
                }
                EXPECT_EQ(mine.mOpenLand, theirs.mOpenLand);
                footprints += mine.mFootprints.size();
            }
        }
    }
    EXPECT_GE(footprints, 1000U);
}

TEST(ContemporaryPlacement, PlacesTheSameWithAndWithoutTheSectionsOfBuildings) {
    const CityGrammar::BuiltInRuleFile* builtIn = BuiltInOfEra("Contemporary");
    ASSERT_NE(builtIn, nullptr);
    const std::optional<RuleFile> file = ReadBuiltInOfEra("Contemporary");
    ASSERT_TRUE(file.has_value());
    constexpr std::array<std::string_view, 3> kLookChoices = {"set_back", "solar", "roof_tiles"};
    const Result<RuleFile> without = ReadRuleFile(WithoutBuildings(builtIn->mText, kLookChoices));
    ASSERT_TRUE(without.has_value()) << without.error().mMessage << " at " << without.error().mLine;
    // The sections are gone, and with them the choices that only they ask.
    ASSERT_EQ(without->mDistrictKinds.size(), file->mDistrictKinds.size());
    for (std::size_t kind = 0; kind < file->mDistrictKinds.size(); ++kind) {
        EXPECT_FALSE(file->mDistrictKinds[kind].mBuildingsRules.empty());
        EXPECT_TRUE(without->mDistrictKinds[kind].mBuildingsRules.empty());
        EXPECT_TRUE(without->mDistrictKinds[kind].mWallColour.empty());
        // `set_back` is gone, or at the village edge `solar` and `roof_tiles`.
        const std::size_t gone = file->mDistrictKinds[kind].mName == "village_edge" ? 2 : 1;
        EXPECT_EQ(without->mDistrictKinds[kind].mChoices.size() + gone,
                  file->mDistrictKinds[kind].mChoices.size());
    }
    std::size_t footprints = 0;
    std::vector<std::pair<std::string, Layout>> layouts = {
        {"apartments 140 x 100", Lots("apartments", 1, 140, 100)},
        {"apartments 100 x 76", Lots("apartments", 1, 100, 76)},
        {"inner city 98 x 66", Lots("inner_city", 1, 98, 66)},
        {"inner city 100 x 76", Lots("inner_city", 1, 100, 76)},
        {"village edge 18 x 28", Lots("village_edge", 3, 18, 28)},
        {"village edge 27 x 28", Lots("village_edge", 2, 27, 28)},
        {"semi-detached 10 m", SemiDetached(10.0)}};
    for (const auto& [kind, widthM, depthM, amenity] :
         {std::tuple{"apartments", 100, 70, AmenityKind::School},
          std::tuple{"inner_city", 45, 40, AmenityKind::Kindergarten},
          std::tuple{"village_edge", 54, 28, AmenityKind::Kindergarten}}) {
        Layout layout = Lots(kind, 1, widthM, depthM);
        layout.mLots[0].mAmenity = amenity;
        layouts.emplace_back(std::format("{} with an Amenity", kind), std::move(layout));
    }
    for (const auto& [name, layout] : layouts) {
        for (const std::string_view rank : kRanks) {
            for (std::uint64_t seed = 0; seed < 6; ++seed) {
                for (std::uint32_t lot = 0; lot < layout.mLots.size(); ++lot) {
                    SCOPED_TRACE(std::format("{}, {}, seed {}, Lot {}", name, rank, seed, lot));
                    const LotPlacement with = Place(layout, lot, *file, Settings(seed, rank));
                    const LotPlacement plain =
                        Place(layout, lot, without.value(), Settings(seed, rank));
                    EXPECT_EQ(with.mFootprints, plain.mFootprints);
                    EXPECT_EQ(with.mOpenLand, plain.mOpenLand);
                    EXPECT_EQ(with.mWalls, plain.mWalls);
                    EXPECT_EQ(with.mTrees, plain.mTrees);
                    EXPECT_EQ(with.mFootpaths, plain.mFootpaths);
                    footprints += with.mFootprints.size();
                }
            }
        }
    }
    EXPECT_GE(footprints, 1000U);
}

TEST(ContemporaryPlacement, DrawsAPlanOfEachDistrictKindWithASchoolAndBothKindergartens) {
    const std::optional<RuleFile> shipped = ReadBuiltInOfEra("Contemporary");
    ASSERT_TRUE(shipped.has_value());
    const Result<RuleFile> tested = ReadRuleFile(ReadTestRules("contemporary.toml"));
    ASSERT_TRUE(tested.has_value());
    // Kindergartens of 45 x 40 m at the end of a row of apartments and of the inner city, a school
    // on a whole Block of apartments, houses and small apartment buildings at the village edge, and
    // a kindergarten of 54 x 28 m on a whole Block beside semi-detached houses.
    const std::vector<KindSpec> kinds = {
        {.mDistrictKind = "apartments",
         .mWidthM = 45,
         .mDepthM = 40,
         .mCount = 3,
         .mWholeWidthM = 100,
         .mWholeDepthM = 70},
        {.mDistrictKind = "inner_city",
         .mWidthM = 45,
         .mDepthM = 40,
         .mCount = 3,
         .mWholeWidthM = 100,
         .mWholeDepthM = 76},
        {.mDistrictKind = "village_edge",
         .mWidthM = 18,
         .mDepthM = 28,
         .mCount = 5,
         .mWholeWidthM = 54,
         .mWholeDepthM = 28},
        {.mDistrictKind = "village_edge",
         .mWidthM = 10,
         .mDepthM = 28,
         .mCount = 6,
         .mWholeWidthM = 54,
         .mWholeDepthM = 28},
    };
    // Each District has its row, then its whole Block: Lots 0 to 3, 4 to 7, 8 to 13 and 14 to 20.
    const std::vector<std::pair<std::size_t, AmenityKind>> amenities = {
        {2, AmenityKind::Kindergarten},
        {3, AmenityKind::School},
        {6, AmenityKind::Kindergarten},
        {20, AmenityKind::Kindergarten}};
    for (const auto& [file, name] :
         {std::pair{&*shipped, "shipped"}, std::pair{&tested.value(), "test-file"}}) {
        SCOPED_TRACE(name);
        const std::optional<Layout> layout = PlacedDistricts(*file, kinds, amenities);
        ASSERT_TRUE(layout.has_value());
        for (const CityGrammar::Detail::LayoutMistake& mistake :
             CityGrammar::Detail::CheckLayout(*layout)) {
            ADD_FAILURE() << CityGrammar::Detail::Describe(mistake);
        }
        if (file == &*shipped) {
            // One building on each Lot of an Amenity.
            for (const auto& [lot, amenity] : amenities) {
                EXPECT_EQ(std::ranges::count(layout->mFootprints, static_cast<std::uint32_t>(lot),
                                             &Footprint::mLot),
                          1)
                    << lot;
            }
        }
        WritePlan(*layout,
                  std::format("{}/placement-contemporary-{}.png", CITY_GRAMMAR_TEST_OUTPUT, name));
    }
}
