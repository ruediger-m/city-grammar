#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "HandMadeLots.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Placement/Placement.hpp"
#include "PlacementChecks.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

// Placement with the Rule File of the Gründerzeit that ships, built into the library, on Lots made
// by hand: the storeys and heights of its District Kinds, its Amenities, and the same outlines as
// the Rule File in tests/rules on an ordinary Lot.

using CityGrammar::Result;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LotPlacement;
using CityGrammar::Detail::OpenLand;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::PlacementSettings;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RoofType;
using CityGrammar::Detail::RuleFile;
using HandMadeLots::AtM;
using HandMadeLots::MakeLots;
using HandMadeLots::RectangleM;
using PlacementChecks::DepthM;
using PlacementChecks::ExpectSamePlacement;
using PlacementChecks::Place;
using PlacementChecks::WidthM;
using RuleFileChecks::ReadBuiltInOfEra;
using RuleFileChecks::ReadBuiltInWithAndWithoutBuildings;
using RuleFileChecks::ReadTestRules;
using RuleFileChecks::WithAndWithoutBuildings;

namespace {

const RuleFile& Gruenderzeit() {
    static const RuleFile file = ReadBuiltInOfEra("Gründerzeit").value_or(RuleFile{});
    return file;
}

PlacementSettings Settings(std::uint64_t seed, std::string rank) {
    return PlacementSettings{.mSeed = seed,
                             .mPhase = 0,
                             .mPhaseFacts = {.mRank = std::move(rank),
                                             .mRegion = "north",
                                             .mMainBuildings = 600.0,
                                             .mSettlementMainBuildings = 1'000.0},
                             .mCentre = AtM(0.0, -500.0),
                             .mParkBlocks = {}};
}

// `count` Lots of `widthM` x `depthM` of the District Kind `kind` in a row along the street, as
// MakeLots makes them, but of any width.
Layout RowOfLots(std::string kind, std::int64_t count, double widthM, double depthM,
                 bool partners = true) {
    Layout layout = MakeLots({.mDistrictKind = std::move(kind),
                              .mCount = count,
                              .mWidthM = static_cast<std::int64_t>(std::ceil(widthM)),
                              .mDepthM = static_cast<std::int64_t>(std::ceil(depthM)),
                              .mPartners = partners});
    layout.mBlocks[0].mArea = {RectangleM(0.0, 0.0, static_cast<double>(count) * widthM, depthM)};
    for (std::size_t i = 0; i < layout.mLots.size(); ++i) {
        const double westM = static_cast<double>(i) * widthM;
        layout.mLots[i].mArea = {RectangleM(westM, 0.0, westM + widthM, depthM)};
    }
    return layout;
}

// A Lot of `widthM` x `depthM` of the District Kind `kind` for `amenity`, Lot 0 of two in its
// Block, so that it is no whole Block.
Layout AmenityLot(std::string kind, AmenityKind amenity, double widthM, double depthM) {
    Layout layout = RowOfLots(std::move(kind), 2, widthM, depthM, false);
    layout.mLots[0].mAmenity = amenity;
    return layout;
}

// The kept buildings of `placed` that are `part`.
std::vector<Footprint> OfPart(const LotPlacement& placed, BuildingPart part) {
    std::vector<Footprint> found;
    std::ranges::copy_if(placed.mFootprints, std::back_inserter(found),
                         [part](const Footprint& footprint) { return footprint.mPart == part; });
    return found;
}

// The heights of a building in metres, as the table of the ticket has them.
struct Heights {
    double mBaseM = 0.0;
    double mGroundFloorM = 0.0;
    double mStoreyM = 0.0;
    double mAtticM = 0.0;
};

// Checks the heights of `footprint` against `heights`, its eaves from them and its storeys.
void ExpectHeights(const Footprint& footprint, const Heights& heights) {
    constexpr double kMillimetreM = 0.001;
    EXPECT_NEAR(GuToMetres(footprint.mBaseHeightGu), heights.mBaseM, kMillimetreM);
    EXPECT_NEAR(GuToMetres(footprint.mGroundFloorHeightGu), heights.mGroundFloorM, kMillimetreM);
    if (footprint.mStoreys > 1) {
        EXPECT_NEAR(GuToMetres(footprint.mStoreyHeightGu), heights.mStoreyM, kMillimetreM);
    }
    const double eavesM = heights.mBaseM + heights.mGroundFloorM +
                          (heights.mStoreyM * static_cast<double>(footprint.mStoreys - 1)) +
                          heights.mAtticM;
    EXPECT_NEAR(GuToMetres(footprint.mEavesHeightGu), eavesM, kMillimetreM);
}

// The width and depth of a District Kind's ordinary Lots, as its `lots` and `streets` give them.
struct LotSize {
    std::string_view mKind;
    double mWidthM;
    double mDepthM;
};

constexpr std::array kLotSizes = {LotSize{"tenements", 18.0, 42.0}, LotSize{"rows", 8.0, 40.0},
                                  LotSize{"villas", 20.0, 45.0}};

constexpr std::array<std::string_view, 4> kRanks = {"village", "small_town", "middle_sized_town",
                                                    "big_city"};

} // namespace

// ---- Storeys ------------------------------------------------------------------------------------

namespace {

// The storeys that the Main Buildings of `kind` have at `rank`, each with its share in percent.
std::map<std::int32_t, double> StoreysOfTable(std::string_view kind, std::string_view rank) {
    const std::map<std::string_view, std::array<std::map<std::int32_t, double>, 4>> table = {
        {"tenements",
         {{{{2, 100.0}}, {{2, 50.0}, {3, 50.0}}, {{3, 50.0}, {4, 50.0}}, {{4, 50.0}, {5, 50.0}}}}},
        {"rows", {{{{2, 100.0}}, {{2, 100.0}}, {{2, 50.0}, {3, 50.0}}, {{3, 100.0}}}}},
        {"villas", {{{{2, 100.0}}, {{2, 100.0}}, {{2, 100.0}}, {{2, 50.0}, {3, 50.0}}}}}};
    const auto rankIndex =
        static_cast<std::size_t>(std::ranges::find(kRanks, rank) - kRanks.begin());
    return table.at(kind).at(rankIndex);
}

// Places 2,000 Lots of `kind` at `rank`, a Pair for each of 1,000 seeds, and checks that only the
// storeys of the table appear, each within 4 percentage points of its share, and that the
// buildings of each Lot agree: all have the storeys of its Main Building, but a side wing of rows
// one fewer, and at least 1.
void ExpectStoreysOfTable(std::string_view kind, std::string_view rank) {
    SCOPED_TRACE(std::string(kind) + " " + std::string(rank));
    const auto size = std::ranges::find(kLotSizes, kind, &LotSize::mKind);
    ASSERT_NE(size, kLotSizes.end());
    const Layout layout = RowOfLots(std::string(kind), 2, size->mWidthM, size->mDepthM);
    std::map<std::int32_t, std::size_t> counts;
    std::size_t lots = 0;
    std::size_t otherParts = 0;
    for (std::uint64_t seed = 0; seed < 1'000; ++seed) {
        for (std::uint32_t lot = 0; lot < 2; ++lot) {
            const Result<LotPlacement> placed = CityGrammar::Detail::PlaceLot(
                layout, lot, Gruenderzeit(), Settings(seed, std::string(rank)));
            ASSERT_TRUE(placed.has_value()) << placed.error().mMessage;
            const std::vector<Footprint> mains = OfPart(*placed, BuildingPart::MainBuilding);
            ASSERT_FALSE(mains.empty()) << seed;
            const std::int32_t floors = mains.front().mStoreys;
            ++counts[floors];
            ++lots;
            for (const Footprint& footprint : placed->mFootprints) {
                const bool lower = kind == "rows" && footprint.mPart == BuildingPart::SideWing;
                ASSERT_EQ(footprint.mStoreys, lower ? std::max(floors - 1, 1) : floors)
                    << seed << " part " << static_cast<int>(footprint.mPart);
                otherParts += footprint.mPart != BuildingPart::MainBuilding ? 1U : 0U;
            }
        }
    }
    ASSERT_EQ(lots, 2'000U);
    const std::map<std::int32_t, double> table = StoreysOfTable(kind, rank);
    for (const auto& [storeys, count] : counts) {
        EXPECT_TRUE(table.contains(storeys)) << storeys << " storeys";
    }
    for (const auto& [storeys, share] : table) {
        const double found =
            100.0 * static_cast<double>(counts[storeys]) / static_cast<double>(lots);
        EXPECT_NEAR(found, share, 4.0) << storeys << " storeys";
    }
    // Tenements and rows have side wings and rear buildings to agree.
    if (kind != "villas") {
        EXPECT_GT(otherParts, 500U);
    }
}

} // namespace

TEST(GruenderzeitPlacement, GivesTenementsTheStoreysOfTheirRankOnEveryBuildingOfALot) {
    for (const std::string_view rank : kRanks) {
        ExpectStoreysOfTable("tenements", rank);
    }
}

TEST(GruenderzeitPlacement, GivesRowsTheStoreysOfTheirRankAndTheirSideWingsOneFewer) {
    for (const std::string_view rank : kRanks) {
        ExpectStoreysOfTable("rows", rank);
    }
}

TEST(GruenderzeitPlacement, GivesVillasTheStoreysOfTheirRank) {
    for (const std::string_view rank : kRanks) {
        ExpectStoreysOfTable("villas", rank);
    }
}

// ---- Heights ------------------------------------------------------------------------------------

TEST(GruenderzeitPlacement, GivesEachPartOfEachDistrictKindTheHeightsOfTheTable) {
    // District Kind, the heights of a Main Building, of a side wing and a rear building.
    const std::vector<std::tuple<std::string_view, Heights, Heights>> table = {
        {"tenements", {0.9, 3.9, 3.5, 0.6}, {0.5, 3.9, 3.5, 0.0}},
        {"rows", {0.9, 3.6, 3.4, 0.0}, {0.5, 3.6, 3.4, 0.0}},
        {"villas", {0.9, 3.7, 3.6, 0.0}, {0.5, 3.7, 3.6, 0.0}}};
    for (const auto& [kind, main, other] : table) {
        SCOPED_TRACE(kind);
        const auto size = std::ranges::find(kLotSizes, kind, &LotSize::mKind);
        ASSERT_NE(size, kLotSizes.end());
        const Layout layout = RowOfLots(std::string(kind), 2, size->mWidthM, size->mDepthM);
        std::map<BuildingPart, std::size_t> seen;
        for (std::uint64_t seed = 0; seed < 40; ++seed) {
            const LotPlacement placed =
                Place(layout, 0, Gruenderzeit(), Settings(seed, "big_city"));
            for (const Footprint& footprint : placed.mFootprints) {
                SCOPED_TRACE(static_cast<int>(footprint.mPart));
                ++seen[footprint.mPart];
                ExpectHeights(footprint,
                              footprint.mPart == BuildingPart::MainBuilding ? main : other);
            }
        }
        EXPECT_GT(seen[BuildingPart::MainBuilding], 30U);
        if (kind != "villas") {
            EXPECT_GT(seen[BuildingPart::SideWing], 10U);
        }
        if (kind == "tenements") {
            EXPECT_GT(seen[BuildingPart::RearBuilding], 5U);
        }
    }
}

// ---- The same as the Rule File in tests/rules on an ordinary Lot -------------------------------

TEST(GruenderzeitPlacement, PlacesTheSameOutlinesAndPartsAsTheRuleFileOfTheTestsOnAnOrdinaryLot) {
    const Result<RuleFile> test = ReadRuleFile(ReadTestRules("gruenderzeit.toml"));
    ASSERT_TRUE(test.has_value()) << test.error().mMessage;
    std::size_t buildings = 0;
    for (const LotSize& size : kLotSizes) {
        SCOPED_TRACE(size.mKind);
        const Layout layout = RowOfLots(std::string(size.mKind), 4, size.mWidthM, size.mDepthM);
        for (std::uint64_t seed = 0; seed < 100; ++seed) {
            for (std::uint32_t lot = 0; lot < 4; ++lot) {
                SCOPED_TRACE(seed * 10 + lot);
                const LotPlacement shipped =
                    Place(layout, lot, Gruenderzeit(), Settings(seed, "small_town"));
                const LotPlacement before = Place(layout, lot, *test, Settings(seed, "small_town"));
                ASSERT_EQ(shipped.mFootprints.size(), before.mFootprints.size());
                for (std::size_t i = 0; i < shipped.mFootprints.size(); ++i) {
                    EXPECT_EQ(shipped.mFootprints[i].mOutline, before.mFootprints[i].mOutline);
                    EXPECT_EQ(shipped.mFootprints[i].mPart, before.mFootprints[i].mPart);
                    EXPECT_EQ(shipped.mFootprints[i].mMainBuilding,
                              before.mFootprints[i].mMainBuilding);
                    EXPECT_EQ(shipped.mFootprints[i].mRoofType, before.mFootprints[i].mRoofType);
                }
                ASSERT_EQ(shipped.mOpenLand.size(), before.mOpenLand.size());
                for (std::size_t i = 0; i < shipped.mOpenLand.size(); ++i) {
                    EXPECT_EQ(shipped.mOpenLand[i].mKind, before.mOpenLand[i].mKind);
                    EXPECT_EQ(shipped.mOpenLand[i].mArea, before.mOpenLand[i].mArea);
                }
                buildings += shipped.mFootprints.size();
            }
        }
    }
    EXPECT_GT(buildings, 1'500U);
}

// ---- Amenities ----------------------------------------------------------------------------------

namespace {

constexpr std::array<std::string_view, 3> kKinds = {"tenements", "rows", "villas"};

constexpr Heights kAmenityHeights{.mBaseM = 1.0, .mGroundFloorM = 4.4, .mStoreyM = 4.2};

// Checks that `footprint` has 3 storeys, the heights of a school, the court and the town hall, and
// a hipped roof with a slope of 0.8.
void ExpectThreeHighStoreysAndAHippedRoof(const Footprint& footprint) {
    EXPECT_EQ(footprint.mStoreys, 3);
    ExpectHeights(footprint, kAmenityHeights);
    EXPECT_EQ(footprint.mRoofType, RoofType::Hipped);
    EXPECT_DOUBLE_EQ(footprint.mRoofPitch, 0.8);
}

// The open land of `placed` of kind `kind`.
std::vector<OpenLand> OfKind(const LotPlacement& placed, OpenLandKind kind) {
    std::vector<OpenLand> found;
    std::ranges::copy_if(placed.mOpenLand, std::back_inserter(found),
                         [kind](const OpenLand& land) { return land.mKind == kind; });
    return found;
}

// The area of `land` in square metres.
double AreaSquareM(const OpenLand& land) {
    return CityGrammar::Detail::TwiceAreaToSquareMetres(
        CityGrammar::Detail::TwiceSignedArea(land.mArea));
}

} // namespace

TEST(GruenderzeitPlacement, BuildsASchoolOf60By18MetresBehindAStripOfGreen) {
    for (const std::string_view kind : kKinds) {
        SCOPED_TRACE(kind);
        const LotPlacement placed =
            Place(AmenityLot(std::string(kind), AmenityKind::School, 60, 40), 0, Gruenderzeit(),
                  Settings(1, "small_town"));
        ASSERT_EQ(placed.mFootprints.size(), 1U);
        const Footprint& school = placed.mFootprints[0];
        EXPECT_EQ(school.mPart, BuildingPart::MainBuilding);
        EXPECT_EQ(school.mOutline, RectangleM(0.0, 4.0, 60.0, 22.0));
        ExpectThreeHighStoreysAndAHippedRoof(school);
        const std::vector<OpenLand> yard = OfKind(placed, OpenLandKind::Courtyard);
        ASSERT_EQ(yard.size(), 1U);
        EXPECT_NEAR(AreaSquareM(yard[0]), 60.0 * 18.0, 0.01);
    }
}

TEST(GruenderzeitPlacement, BuildsATownHallOverItsWholeLotOf40By30Metres) {
    for (const std::string_view kind : kKinds) {
        SCOPED_TRACE(kind);
        const LotPlacement placed =
            Place(AmenityLot(std::string(kind), AmenityKind::TownHall, 40, 30), 0, Gruenderzeit(),
                  Settings(2, "middle_sized_town"));
        ASSERT_EQ(placed.mFootprints.size(), 1U);
        const Footprint& townHall = placed.mFootprints[0];
        EXPECT_EQ(townHall.mPart, BuildingPart::MainBuilding);
        EXPECT_EQ(townHall.mOutline, RectangleM(0.0, 0.0, 40.0, 30.0));
        ExpectThreeHighStoreysAndAHippedRoof(townHall);
    }
}

TEST(GruenderzeitPlacement, BuildsAMarketHallOfOneHighStoreyWithACourtyardAroundIt) {
    for (const std::string_view kind : kKinds) {
        SCOPED_TRACE(kind);
        const LotPlacement placed =
            Place(AmenityLot(std::string(kind), AmenityKind::MarketHall, 60, 40), 0, Gruenderzeit(),
                  Settings(3, "big_city"));
        ASSERT_EQ(placed.mFootprints.size(), 1U);
        const Footprint& hall = placed.mFootprints[0];
        EXPECT_EQ(hall.mPart, BuildingPart::MainBuilding);
        EXPECT_EQ(hall.mOutline, RectangleM(4.0, 4.0, 56.0, 36.0));
        EXPECT_EQ(hall.mStoreys, 1);
        ExpectHeights(hall, {.mBaseM = 1.0, .mGroundFloorM = 8.5});
        EXPECT_EQ(hall.mRoofType, RoofType::Hipped);
        EXPECT_DOUBLE_EQ(hall.mRoofPitch, 0.8);
        double courtyardSquareM = 0.0;
        for (const OpenLand& land : OfKind(placed, OpenLandKind::Courtyard)) {
            courtyardSquareM += AreaSquareM(land);
        }
        EXPECT_NEAR(courtyardSquareM, (60.0 * 40.0) - (52.0 * 32.0), 0.01);
    }
}

TEST(GruenderzeitPlacement, BuildsTheCourtAsOneMainBuildingWithTwoSideWingsAndARearBuilding) {
    // Width, depth, Rank.
    for (const auto& [widthM, depthM, rank] :
         {std::tuple{40.0, 35.0, "middle_sized_town"}, std::tuple{70.0, 55.0, "big_city"}}) {
        for (const std::string_view kind : kKinds) {
            SCOPED_TRACE(std::string(kind) + " " + rank);
            const LotPlacement placed =
                Place(AmenityLot(std::string(kind), AmenityKind::Court, widthM, depthM), 0,
                      Gruenderzeit(), Settings(4, rank));
            ASSERT_EQ(placed.mFootprints.size(), 4U);
            const std::vector<Footprint> mains = OfPart(placed, BuildingPart::MainBuilding);
            ASSERT_EQ(mains.size(), 1U);
            EXPECT_EQ(mains[0].mOutline, RectangleM(0.0, 0.0, widthM, 14.0));
            const auto front = static_cast<std::uint32_t>(
                std::ranges::find(placed.mFootprints, BuildingPart::MainBuilding,
                                  &Footprint::mPart) -
                placed.mFootprints.begin());
            const std::vector<Footprint> wings = OfPart(placed, BuildingPart::SideWing);
            ASSERT_EQ(wings.size(), 2U);
            EXPECT_EQ(wings[0].mOutline, RectangleM(0.0, 14.0, 14.0, depthM - 14.0));
            EXPECT_EQ(wings[1].mOutline, RectangleM(widthM - 14.0, 14.0, widthM, depthM - 14.0));
            const std::vector<Footprint> rear = OfPart(placed, BuildingPart::RearBuilding);
            ASSERT_EQ(rear.size(), 1U);
            EXPECT_EQ(rear[0].mOutline, RectangleM(0.0, depthM - 14.0, widthM, depthM));
            for (const Footprint& footprint : placed.mFootprints) {
                SCOPED_TRACE(static_cast<int>(footprint.mPart));
                ExpectThreeHighStoreysAndAHippedRoof(footprint);
                if (footprint.mPart != BuildingPart::MainBuilding) {
                    EXPECT_EQ(footprint.mMainBuilding, front);
                }
            }
            // The courtyard between them is open land.
            const std::vector<OpenLand> courtyard = OfKind(placed, OpenLandKind::Courtyard);
            ASSERT_EQ(courtyard.size(), 1U);
            EXPECT_NEAR(AreaSquareM(courtyard[0]), (widthM - 28.0) * (depthM - 28.0), 0.01);
            EXPECT_TRUE(OfKind(placed, OpenLandKind::Green).empty());
        }
    }
}

namespace {

// `layout` from AmenityLot, `depthM` deep, with a second street along the west side of Lot 0, so
// that it is a corner Lot. That side leans east by `leanM` over its depth.
Layout WithWestStreet(Layout layout, double widthM, double depthM, double leanM) {
    const double lengthM = std::sqrt((depthM * depthM) + (leanM * leanM));
    const double east = leanM / lengthM;
    const double north = depthM / lengthM;
    // Both streets are 16 m wide. The centre line of the second is 8 m from the west side.
    const auto onCentreLine = [&](double northM) {
        return AtM(((northM * east) - 8.0) / north, northM);
    };
    layout.mStreets[0].mCentreLine[0] = onCentreLine(-8.0);
    layout.mStreets.push_back(CityGrammar::Detail::Street{
        .mCentreLine = {onCentreLine(-8.0), onCentreLine(depthM + 20.0)},
        .mHalfWidthGu = layout.mStreets[0].mHalfWidthGu});
    layout.mLots[0].mArea = {
        {AtM(0.0, 0.0), AtM(widthM, 0.0), AtM(widthM, depthM), AtM(leanM, depthM)}};
    layout.mBlocks[0].mArea = {
        {AtM(0.0, 0.0), AtM(2.0 * widthM, 0.0), AtM(2.0 * widthM, depthM), AtM(leanM, depthM)}};
    return layout;
}

} // namespace

TEST(GruenderzeitPlacement, ClosesTheCourtRoundItsCourtyardOnACornerLot) {
    // Width, depth, Rank.
    for (const auto& [widthM, depthM, rank] :
         {std::tuple{40.0, 35.0, "middle_sized_town"}, std::tuple{70.0, 55.0, "big_city"}}) {
        for (const std::string_view kind : kKinds) {
            for (const double leanM : {0.0, 7.0}) {
                SCOPED_TRACE(std::string(kind) + " " + rank + " " + std::to_string(leanM));
                const LotPlacement placed =
                    Place(WithWestStreet(
                              AmenityLot(std::string(kind), AmenityKind::Court, widthM, depthM),
                              widthM, depthM, leanM),
                          0, Gruenderzeit(), Settings(4, rank));
                ASSERT_EQ(placed.mFootprints.size(), 4U);
                const auto main = std::ranges::find(placed.mFootprints, BuildingPart::MainBuilding,
                                                    &Footprint::mPart);
                ASSERT_NE(main, placed.mFootprints.end());
                const auto front = static_cast<std::uint32_t>(main - placed.mFootprints.begin());
                EXPECT_EQ(OfPart(placed, BuildingPart::SideWing).size(), 2U);
                EXPECT_EQ(OfPart(placed, BuildingPart::RearBuilding).size(), 1U);
                for (const Footprint& footprint : placed.mFootprints) {
                    SCOPED_TRACE(static_cast<int>(footprint.mPart));
                    ExpectThreeHighStoreysAndAHippedRoof(footprint);
                    if (footprint.mPart != BuildingPart::MainBuilding) {
                        EXPECT_EQ(footprint.mMainBuilding, front);
                    }
                }
                // The buildings take the whole Lot but the courtyard, so no gap leads out of it.
                ASSERT_EQ(placed.mOpenLand.size(), 1U);
                EXPECT_EQ(placed.mOpenLand[0].mKind, OpenLandKind::Courtyard);
                if (leanM == 0.0) {
                    EXPECT_EQ(placed.mOpenLand[0].mArea,
                              CityGrammar::Detail::Rings{
                                  RectangleM(14.0, 14.0, widthM - 14.0, depthM - 14.0)});
                }
            }
        }
    }
}

TEST(GruenderzeitPlacement, BuildsAChurchOf26By50MetresWithTheHeightsOfAMainBuilding) {
    // District Kind, the eaves of the nave: the base, the ground floor and the attic of a Main
    // Building.
    for (const auto& [kind, naveEavesM] :
         {std::pair{"tenements", 0.9 + 3.9 + 0.6}, std::pair{"rows", 0.9 + 3.6},
          std::pair{"villas", 0.9 + 3.7}}) {
        SCOPED_TRACE(kind);
        const LotPlacement placed = Place(AmenityLot(kind, AmenityKind::Church, 26, 50), 0,
                                          Gruenderzeit(), Settings(5, "small_town"));
        ASSERT_GE(placed.mFootprints.size(), 2U);
        const Footprint& nave = placed.mFootprints[0];
        EXPECT_EQ(nave.mPart, BuildingPart::MainBuilding);
        EXPECT_EQ(nave.mStoreys, 1);
        EXPECT_NEAR(GuToMetres(nave.mEavesHeightGu), naveEavesM, 0.001);
        EXPECT_NEAR(GuToMetres(nave.mBaseHeightGu), 0.9, 0.001);
        // Its tower and its arms, as long as it is, 50 m.
        Ring corners;
        bool tower = false;
        for (std::size_t i = 1; i < placed.mFootprints.size(); ++i) {
            const Footprint& part = placed.mFootprints[i];
            EXPECT_EQ(part.mPart, BuildingPart::SideWing);
            EXPECT_EQ(part.mMainBuilding, 0U);
            EXPECT_EQ(part.mStoreys, 1);
            EXPECT_NEAR(GuToMetres(part.mBaseHeightGu), 0.9, 0.001);
            EXPECT_EQ(part.mRoofType, nave.mRoofType);
            tower = tower || std::abs(GuToMetres(part.mEavesHeightGu) - 37.0) < 0.001;
        }
        EXPECT_TRUE(tower);
        for (const Footprint& footprint : placed.mFootprints) {
            corners.insert(corners.end(), footprint.mOutline.begin(), footprint.mOutline.end());
        }
        ASSERT_FALSE(corners.empty());
        EXPECT_NEAR(DepthM(corners), 50.0, 0.01);
        EXPECT_NEAR(WidthM(corners), 26.0, 0.01);
    }
}

TEST(GruenderzeitPlacement, LeavesTheLotOfASquareAParkAndACemeteryWithoutBuildings) {
    for (const std::string_view kind : kKinds) {
        for (const auto& [amenity, land] :
             {std::pair{AmenityKind::Square, OpenLandKind::Courtyard},
              std::pair{AmenityKind::Park, OpenLandKind::Green},
              std::pair{AmenityKind::Cemetery, OpenLandKind::Green}}) {
            SCOPED_TRACE(std::string(kind) + " " + std::to_string(static_cast<int>(amenity)));
            const LotPlacement placed = Place(AmenityLot(std::string(kind), amenity, 40, 40), 0,
                                              Gruenderzeit(), Settings(6, "small_town"));
            EXPECT_TRUE(placed.mFootprints.empty());
            ASSERT_EQ(placed.mOpenLand.size(), 1U);
            EXPECT_EQ(placed.mOpenLand[0].mKind, land);
        }
    }
}

// ---- The ends of the Sliders --------------------------------------------------------------------

TEST(GruenderzeitPlacement, PlacesLotsAsWideAsBothEndsOfEachSliderForAWidth) {
    // District Kind, the Slider of its width, the depth of its Lots.
    for (const auto& [kind, slider, depthM] :
         {std::tuple{"tenements", "tenement_width", 42.0}, std::tuple{"rows", "row_width", 40.0},
          std::tuple{"villas", "villa_width", 45.0}}) {
        const auto found = std::ranges::find(Gruenderzeit().mSliders, std::string_view(slider),
                                             &CityGrammar::Detail::SliderDefinition::mName);
        ASSERT_NE(found, Gruenderzeit().mSliders.end()) << slider;
        for (const double widthM : {found->mMin, found->mMax}) {
            SCOPED_TRACE(std::string(kind) + " " + std::to_string(widthM));
            const Layout layout = RowOfLots(kind, 4, widthM, depthM);
            std::size_t buildings = 0;
            for (std::uint64_t seed = 0; seed < 20; ++seed) {
                for (std::uint32_t lot = 0; lot < 4; ++lot) {
                    // Place fails the test for a mistake of PlaceLot or of CheckLayout.
                    buildings += Place(layout, lot, Gruenderzeit(), Settings(seed, "big_city"))
                                     .mFootprints.size();
                }
            }
            EXPECT_GT(buildings, 40U);
        }
    }
}

// The look of the buildings changes nothing of the Layout: without the sections `buildings` and the
// choices that only they ask, Placement gives every Lot the same buildings and open land.
TEST(GruenderzeitPlacement, PlacesTheSameWithAndWithoutTheSectionsOfBuildings) {
    const std::optional<WithAndWithoutBuildings> files =
        ReadBuiltInWithAndWithoutBuildings("Gründerzeit");
    ASSERT_TRUE(files.has_value());
    // The width and depth of a villa, which are per building too, stay.
    const auto& villas = files->mWithout.mDistrictKinds.at(2);
    ASSERT_EQ(villas.mName, "villas");
    EXPECT_EQ(villas.mChoices.size(), 4U);
    std::vector<Layout> layouts;
    for (const auto& [kind, widthM, depthM] :
         {std::tuple{"tenements", 18.0, 42.0}, std::tuple{"tenements", 18.0, 30.0},
          std::tuple{"rows", 8.0, 40.0}, std::tuple{"villas", 20.0, 45.0}}) {
        layouts.push_back(RowOfLots(kind, 4, widthM, depthM));
    }
    std::vector<PlacementSettings> settings;
    for (const std::string rank : {"small_town", "middle_sized_town", "big_city"}) {
        for (std::uint64_t seed = 0; seed < 6; ++seed) {
            settings.push_back(Settings(seed, rank));
        }
    }
    EXPECT_GE(ExpectSamePlacement(files->mWith, files->mWithout, layouts, settings), 300U);
}

// ---- The roof of a corner tenement --------------------------------------------------------------

namespace {

// Two Lots of `kind`, `widthM` x `depthM`; Lot 0 is a corner Lot, its west side on a second street.
Layout CornerRow(std::string kind, double widthM, double depthM, double leanM) {
    return WithWestStreet(RowOfLots(std::move(kind), 2, widthM, depthM, false), widthM, depthM,
                          leanM);
}

// The Rule File of the Gründerzeit as it was before corner Lots had a roof of their own: one case
// for every Main Building of `tenements`.
std::optional<RuleFile> WithoutCornerRoof() {
    const CityGrammar::BuiltInRuleFile* builtIn = RuleFileChecks::BuiltInOfEra("Gründerzeit");
    if (builtIn == nullptr) {
        return std::nullopt;
    }
    std::string text(builtIn->mText);
    RuleFileChecks::ReplaceOnce(
        text,
        "  { when = \"building.part is main_building and (lot.amenity is church or (lot.amenity is "
        "none and not lot.corner))\", do = \"50%: mansard | 25%: steep_to_street | 25%: gabled\" "
        "},\n  { when = \"building.part is main_building and lot.amenity is none and "
        "lot.corner\", do = \"67%: mansard | 33%: steep_to_street\" },\n",
        "  { when = \"building.part is main_building and (lot.amenity is none or lot.amenity is "
        "church)\", do = \"50%: mansard | 25%: steep_to_street | 25%: gabled\" },\n");
    const Result<RuleFile> read = ReadRuleFile(text);
    if (!read.has_value()) {
        ADD_FAILURE() << read.error().mMessage;
        return std::nullopt;
    }
    return read.value();
}

} // namespace

// A tenement on a corner Lot stands along both streets, as an L. One gable over the whole depth of
// its Lot would rise almost as high as the house below it, so it gets a mansard or a roof steep to
// the street, in the shares that the two have on other Lots: two to one.
TEST(GruenderzeitPlacement, GivesATenementOnACornerLotAMansardOrARoofSteepToTheStreet) {
    std::map<RoofType, std::size_t> counts;
    std::size_t mains = 0;
    // A corner Lot of tenements is 1.15 times as wide as the others. Neither the Rank nor the lean
    // takes part in the roll, so each seed comes once.
    const std::array layouts = {CornerRow("tenements", 1.15 * 18.0, 42.0, 0.0),
                                CornerRow("tenements", 1.15 * 18.0, 42.0, 7.0)};
    for (std::uint64_t seed = 0; seed < 2'000; ++seed) {
        const std::string_view rank = kRanks.at(seed % kRanks.size());
        SCOPED_TRACE(std::string(rank) + " " + std::to_string(seed));
        const LotPlacement placed =
            Place(layouts.at(seed % 2), 0, Gruenderzeit(), Settings(seed, std::string(rank)));
        const std::vector<Footprint> found = OfPart(placed, BuildingPart::MainBuilding);
        ASSERT_EQ(found.size(), 1U);
        ++counts[found.front().mRoofType];
        ++mains;
    }
    ASSERT_EQ(mains, 2'000U);
    EXPECT_EQ(counts[RoofType::Gabled], 0U);
    EXPECT_EQ(counts[RoofType::Mansard] + counts[RoofType::SteepToStreet], mains);
    const auto share = [&](RoofType roof) {
        return 100.0 * static_cast<double>(counts[roof]) / static_cast<double>(mains);
    };
    EXPECT_NEAR(share(RoofType::Mansard), 67.0, 4.0);
    EXPECT_NEAR(share(RoofType::SteepToStreet), 33.0, 4.0);
}

// Every building that is not the Main Building of a house on a corner Lot keeps the roof it had:
// those on the other Lot next to the corner, those of an ordinary row, and the church on a corner
// Lot, in all three District Kinds.
TEST(GruenderzeitPlacement, GivesEveryOtherBuildingTheRoofItHadBeforeCornerLotsHadTheirOwn) {
    const std::optional<RuleFile> before = WithoutCornerRoof();
    ASSERT_TRUE(before.has_value());
    std::vector<std::pair<Layout, std::vector<std::uint32_t>>> cases;
    for (const LotSize& size : kLotSizes) {
        cases.emplace_back(CornerRow(std::string(size.mKind), size.mWidthM, size.mDepthM, 0.0),
                           std::vector<std::uint32_t>{1});
        cases.emplace_back(RowOfLots(std::string(size.mKind), 4, size.mWidthM, size.mDepthM),
                           std::vector<std::uint32_t>{0, 1, 2, 3});
        Layout church = WithWestStreet(
            AmenityLot(std::string(size.mKind), AmenityKind::Church, 26, 50), 26, 50, 0.0);
        cases.emplace_back(std::move(church), std::vector<std::uint32_t>{0, 1});
    }
    std::map<RoofType, std::size_t> mains;
    std::size_t buildings = 0;
    for (std::size_t index = 0; index < cases.size(); ++index) {
        const auto& [layout, lots] = cases[index];
        for (std::uint64_t seed = 0; seed < 60; ++seed) {
            for (const std::uint32_t lot : lots) {
                SCOPED_TRACE(std::to_string(index) + " " + std::to_string(seed) + " " +
                             std::to_string(lot));
                const LotPlacement now =
                    Place(layout, lot, Gruenderzeit(), Settings(seed, "middle_sized_town"));
                const LotPlacement then =
                    Place(layout, lot, *before, Settings(seed, "middle_sized_town"));
                EXPECT_EQ(now.mFootprints, then.mFootprints);
                EXPECT_EQ(now.mOpenLand, then.mOpenLand);
                for (const Footprint& footprint : OfPart(now, BuildingPart::MainBuilding)) {
                    ++mains[footprint.mRoofType];
                }
                buildings += now.mFootprints.size();
            }
        }
    }
    EXPECT_GT(buildings, 1'500U);
    // Gabled Main Buildings are among them: the roof that corner Lots lose.
    EXPECT_GT(mains[RoofType::Gabled], 100U);
    EXPECT_GT(mains[RoofType::Mansard], 100U);
    EXPECT_GT(mains[RoofType::SteepToStreet], 50U);
}

// ---- Houses on shallow corner Lots of rows ------------------------------------------------------

namespace {

// The width of a corner Lot of rows, 1.6 times that of the others, and their depth.
constexpr double kRowsCornerWidthM = 1.6 * 8.0;
constexpr double kRowsDepthM = 40.0;

// A Block of rows made by hand, 40 m deep between three streets, each 16 m wide: one along its
// south side, where its Lots have their fronts, and one along each end. Its Lots are Pairs: a
// corner Lot 12.8 m wide at each end, and six of 8 m between them. A corner Lot is only 12.8 m
// deep from the street at its end.
Layout RowsBlockBetweenThreeStreets() {
    Layout layout = MakeLots({.mDistrictKind = "rows", .mCount = 8, .mWidthM = 8, .mDepthM = 40});
    const double lengthM = (2.0 * kRowsCornerWidthM) + (6.0 * 8.0);
    std::vector<double> westOfLotM = {0.0};
    for (std::size_t i = 0; i < 8; ++i) {
        westOfLotM.push_back(westOfLotM.back() + (i == 0 || i == 7 ? kRowsCornerWidthM : 8.0));
    }
    for (std::size_t i = 0; i < 8; ++i) {
        layout.mLots[i].mArea = {RectangleM(westOfLotM[i], 0.0, westOfLotM[i + 1], kRowsDepthM)};
    }
    layout.mBlocks[0].mArea = {RectangleM(0.0, 0.0, lengthM, kRowsDepthM)};
    layout.mPhases[0].mEra = "Gründerzeit";
    layout.mDistricts[0].mEra = "Gründerzeit";
    layout.mDistricts[0].mOutline = {RectangleM(-16.0, -16.0, lengthM + 16.0, kRowsDepthM + 30.0)};
    const auto halfWidthGu = layout.mStreets[0].mHalfWidthGu;
    layout.mStreets = {
        CityGrammar::Detail::Street{.mCentreLine = {AtM(-8.0, -8.0), AtM(lengthM + 8.0, -8.0)},
                                    .mHalfWidthGu = halfWidthGu},
        CityGrammar::Detail::Street{.mCentreLine = {AtM(-8.0, -8.0), AtM(-8.0, kRowsDepthM + 30.0)},
                                    .mHalfWidthGu = halfWidthGu},
        CityGrammar::Detail::Street{
            .mCentreLine = {AtM(lengthM + 8.0, -8.0), AtM(lengthM + 8.0, kRowsDepthM + 30.0)},
            .mHalfWidthGu = halfWidthGu}};
    return layout;
}

// The Rule File of the Gründerzeit as it was before shallow corner Lots of rows had a house.
std::optional<RuleFile> WithoutShallowCornerHouse() {
    const CityGrammar::BuiltInRuleFile* builtIn = RuleFileChecks::BuiltInOfEra("Gründerzeit");
    if (builtIn == nullptr) {
        return std::nullopt;
    }
    std::string text(builtIn->mText);
    RuleFileChecks::ReplaceOnce(text,
                                "  { when = \"lot.corner and lot.depth < 16\", do = \"back { 3: "
                                "Green | rest: Front }\" },\n",
                                "");
    const Result<RuleFile> read = ReadRuleFile(text);
    if (!read.has_value()) {
        ADD_FAILURE() << read.error().mMessage;
        return std::nullopt;
    }
    return read.value();
}

// Whether a Main Building of `layout` stands on Lot `lot`.
bool HasMainBuilding(const Layout& layout, std::uint32_t lot) {
    return std::ranges::any_of(layout.mFootprints, [lot](const Footprint& footprint) {
        return footprint.mLot == lot && footprint.mPart == BuildingPart::MainBuilding;
    });
}

} // namespace

// A corner Lot of rows is only as deep as it is wide, 12.8 m, too shallow for 3 m of green, a
// front of 12.5 m and a yard: it gets a house behind its 3 m of green instead.
TEST(GruenderzeitPlacement, BuildsAMainBuildingOnEveryCornerLotOfRowsUnder16MetresDeep) {
    const Layout block = RowsBlockBetweenThreeStreets();
    const std::optional<RuleFile> before = WithoutShallowCornerHouse();
    ASSERT_TRUE(before.has_value());
    std::size_t corners = 0;
    for (const std::string_view rank : kRanks) {
        for (std::uint64_t seed = 0; seed < 10; ++seed) {
            SCOPED_TRACE(std::string(rank) + " " + std::to_string(seed));
            Layout layout = block;
            const Result<void> placed =
                CityGrammar::Detail::PlaceDistrict(layout, 0, std::span(&Gruenderzeit(), 1),
                                                   Settings(seed, std::string(rank)), nullptr);
            ASSERT_TRUE(placed.has_value()) << placed.error().mMessage;
            for (const CityGrammar::Detail::LayoutMistake& mistake :
                 CityGrammar::Detail::CheckLayout(layout)) {
                ADD_FAILURE() << CityGrammar::Detail::Describe(mistake);
            }
            for (const std::uint32_t lot : {0U, 7U}) {
                EXPECT_TRUE(HasMainBuilding(layout, lot)) << "Lot " << lot;
                ++corners;
            }
            // The Lots between them keep theirs.
            for (std::uint32_t lot = 1; lot < 7; ++lot) {
                EXPECT_TRUE(HasMainBuilding(layout, lot)) << "Lot " << lot;
            }
            // Without the new case, the corner Lots stay empty.
            Layout old = block;
            const Result<void> placedBefore = CityGrammar::Detail::PlaceDistrict(
                old, 0, std::span(&*before, 1), Settings(seed, std::string(rank)), nullptr);
            ASSERT_TRUE(placedBefore.has_value()) << placedBefore.error().mMessage;
            EXPECT_FALSE(HasMainBuilding(old, 0));
            EXPECT_FALSE(HasMainBuilding(old, 7));
            if (rank == "middle_sized_town" && seed == 0) {
                PlacementChecks::WritePlan(old,
                                           CITY_GRAMMAR_TEST_OUTPUT "/rows-corners-before.png");
                PlacementChecks::WritePlan(layout, CITY_GRAMMAR_TEST_OUTPUT "/rows-corners.png");
            }
        }
    }
    EXPECT_EQ(corners, 80U);
}
