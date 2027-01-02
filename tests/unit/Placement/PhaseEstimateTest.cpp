#include "Placement/PhaseEstimate.hpp"

#include "Blocks/BlockCorners.hpp"
#include "Blocks/Blocks.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/PhaseFacts.hpp"
#include "Growth/Phases.hpp"
#include "HandMadeLots.hpp"
#include "Layout/Layout.hpp"
#include "Lots/Lots.hpp"
#include "Placement/PhaseAmenities.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// EstimatePhaseMainBuildings on a Phase of the Gründerzeit made by hand: Districts side by side
// north of one street, each the land of one Block.

using CityGrammar::Result;
using CityGrammar::SettlementSettings;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::EstimatePhaseMainBuildings;
using CityGrammar::Detail::kLeastEstimatedBlockSquareM;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::Street;
using HandMadeLots::AtM;
using HandMadeLots::RectangleM;

namespace {

constexpr std::string_view kGruenderzeit = "Gründerzeit";

// Half the width of the street, in metres: it runs east at north 0, so each Block starts this far
// north.
constexpr double kHalfStreetM = 7.5;

// From the built-in Gründerzeit Rule File: `rows` has 10.1 per 100 m of street front, `villas`
// 11.9 per hectare.
constexpr double kRowsPer100M = 10.1;
constexpr double kVillasPerHectare = 11.9;

std::vector<RuleFile> Files() {
    std::vector<RuleFile> files;
    for (const CityGrammar::BuiltInRuleFile& builtIn : CityGrammar::BuiltInRuleFiles()) {
        Result<RuleFile> file = CityGrammar::Detail::ReadRuleFile(builtIn.mText);
        EXPECT_TRUE(file.has_value());
        if (file.has_value()) {
            files.push_back(std::move(file).value());
        }
    }
    return files;
}

// A first Phase, then a Gründerzeit village of 20 Main Buildings, too few for any Amenity, with
// no District yet, and the street.
Layout Phase() {
    Layout layout;
    layout.mPhases.push_back({.mEra = "Pre-industrial", .mRank = "village"});
    layout.mPhases.push_back(
        {.mEra = std::string(kGruenderzeit), .mRank = "village", .mMainBuildingsAsked = 20});
    layout.mStreets.push_back(Street{.mCentreLine = {AtM(-50.0, 0.0), AtM(1000.0, 0.0)},
                                     .mHalfWidthGu = CityGrammar::Detail::MetresToGu(kHalfStreetM),
                                     .mIsMainStreet = false});
    return layout;
}

// Adds a District of `kind` to the Gründerzeit Phase, from the centre line of the street north,
// `westM` to `eastM` and `northM` deep: its Block lies north of the street.
void AddDistrict(Layout& layout, std::string_view kind, double westM, double eastM, double northM) {
    layout.mDistricts.push_back({.mOutline = {RectangleM(westM, 0.0, eastM, northM)},
                                 .mEra = std::string(kGruenderzeit),
                                 .mDistrictKind = std::string(kind),
                                 .mPhase = 1});
}

double Estimate(Layout& layout) {
    return EstimatePhaseMainBuildings(layout, 1, Files(), SettlementSettings{.mSeed = 1}, nullptr,
                                      nullptr);
}

} // namespace

TEST(PhaseEstimate, CountsTheAreaOfABlockByHectareAndItsStreetFrontBy100M) {
    Layout villas = Phase();
    AddDistrict(villas, "villas", 0.0, 100.0, 100.0);
    Layout rows = Phase();
    AddDistrict(rows, "rows", 0.0, 100.0, 100.0);
    // 100 m by 92.5 m.
    EXPECT_NEAR(Estimate(villas), 100.0 * (100.0 - kHalfStreetM) * kVillasPerHectare / 10000.0,
                1e-6);
    // Only the south side lies at the street: the other three sides count nothing.
    EXPECT_NEAR(Estimate(rows), 100.0 * kRowsPer100M / 100.0, 1e-6);
    ASSERT_EQ(villas.mBlocks.size(), 1U);
    EXPECT_FALSE(villas.mBlocks.front().mAmenity.has_value());
}

TEST(PhaseEstimate, CountsABlockOfAtLeast900SquareMetresAndNoSmallerOne) {
    const double sideM = 30.0;
    ASSERT_EQ(sideM * sideM, kLeastEstimatedBlockSquareM);
    Layout atLeast = Phase();
    AddDistrict(atLeast, "villas", 0.0, sideM, kHalfStreetM + sideM);
    Layout smaller = Phase();
    // A grid unit less deep.
    AddDistrict(smaller, "villas", 0.0, sideM,
                kHalfStreetM + sideM - CityGrammar::Detail::GuToMetres(1));
    EXPECT_NEAR(Estimate(atLeast), sideM * sideM * kVillasPerHectare / 10000.0, 1e-9);
    EXPECT_EQ(Estimate(smaller), 0.0);
    ASSERT_EQ(smaller.mBlocks.size(), 1U);
}

TEST(PhaseEstimate, AddsUpTheBlocksOfThePhaseAlone) {
    Layout layout = Phase();
    AddDistrict(layout, "villas", 0.0, 100.0, 100.0);
    AddDistrict(layout, "rows", 200.0, 300.0, 100.0);
    // A District of the first Phase counts nothing.
    layout.mDistricts.push_back({.mOutline = {RectangleM(400.0, 0.0, 500.0, 100.0)},
                                 .mEra = "Pre-industrial",
                                 .mDistrictKind = "grown_town",
                                 .mPhase = 0});
    layout.mBlocks.push_back(
        Block{.mDistrict = 2, .mArea = {RectangleM(400.0, 7.5, 500.0, 100.0)}});
    EXPECT_NEAR(Estimate(layout),
                (100.0 * (100.0 - kHalfStreetM) * kVillasPerHectare / 10000.0) +
                    (100.0 * kRowsPer100M / 100.0),
                1e-6);
}

TEST(PhaseEstimate, CountsOneForEachAmenityWithAMainBuildingAndNoAreaForIt) {
    Layout layout = Phase();
    AddDistrict(layout, "villas", 0.0, 200.0, 100.0);
    // A school on the west half, and a church on the east half with a part of it beside: the part
    // counts nothing of its own.
    layout.mBlocks.push_back(Block{.mDistrict = 0,
                                   .mArea = {RectangleM(0.0, kHalfStreetM, 100.0, 100.0)},
                                   .mAmenity = AmenityKind::School});
    layout.mBlocks.push_back(Block{.mDistrict = 0,
                                   .mArea = {RectangleM(100.0, kHalfStreetM, 150.0, 100.0)},
                                   .mAmenity = AmenityKind::Church});
    layout.mBlocks.push_back(Block{.mDistrict = 0,
                                   .mArea = {RectangleM(150.0, kHalfStreetM, 200.0, 100.0)},
                                   .mAmenity = AmenityKind::Church,
                                   .mPartOf = 1});
    EXPECT_NEAR(Estimate(layout), 2.0, 1e-9);
}

TEST(PhaseEstimate, CountsNoShortSideOfABlockWhoseShortSidesGetNoLots) {
    // A street north from the west end too: the Block, 117.5 m by 52.5 m, lies at the street with
    // its south side, a long one, and its west side, a short one.
    const auto withStreetWest = [](std::string_view era, std::string_view kind) {
        Layout layout = Phase();
        layout.mStreets.push_back(
            Street{.mCentreLine = {AtM(0.0, 0.0), AtM(0.0, 500.0)},
                   .mHalfWidthGu = CityGrammar::Detail::MetresToGu(kHalfStreetM),
                   .mIsMainStreet = false});
        layout.mDistricts.push_back({.mOutline = {RectangleM(0.0, 0.0, 125.0, 60.0)},
                                     .mEra = std::string(era),
                                     .mDistrictKind = std::string(kind),
                                     .mPhase = 1});
        return layout;
    };
    // From the built-in Contemporary Rule File: `village_edge` has 5.0 per 100 m, and
    // `short_side_depth = 0`. 20 Main Buildings are due a rain basin, which takes the Lot of one.
    // The settings have no Phases, so its Lots can't be cut, and it counts its street front.
    constexpr double kVillageEdgePer100M = 5.0;
    Layout villageEdge = withStreetWest("Contemporary", "village_edge");
    EXPECT_NEAR(Estimate(villageEdge), ((125.0 - kHalfStreetM) * kVillageEdgePer100M / 100.0) - 1.0,
                1e-6);
    // `rows` gives its short sides Lots: both sides count.
    Layout rows = withStreetWest(kGruenderzeit, "rows");
    EXPECT_NEAR(Estimate(rows), (125.0 - kHalfStreetM + 60.0 - kHalfStreetM) * kRowsPer100M / 100.0,
                1e-6);
}

TEST(PhaseEstimate, TakesNoLotsForAKindergartenThatABlockOfAnotherDistrictKindHas) {
    // 200 Main Buildings of the village edge are due a rain basin, two playgrounds and a
    // kindergarten. Its Block lies at the street with its south side of 125 m.
    const auto villageEdge = []() {
        Layout layout = Phase();
        layout.mPhases.back() = {
            .mEra = "Contemporary", .mRank = "village", .mMainBuildingsAsked = 200};
        layout.mDistricts.push_back({.mOutline = {RectangleM(200.0, 0.0, 325.0, 60.0)},
                                     .mEra = "Contemporary",
                                     .mDistrictKind = "village_edge",
                                     .mPhase = 1});
        return layout;
    };
    // The settings have no Phases, so its Lots can't be cut, and it counts its street front.
    constexpr double kVillageEdgePer100M = 5.0;
    const double houses = 125.0 * kVillageEdgePer100M / 100.0;
    // Alone, it takes three Lots for the kindergarten.
    Layout alone = villageEdge();
    EXPECT_NEAR(Estimate(alone), houses - 1.0 - 2.0 - 2.0, 1e-6);

    // With apartments in the Phase, the kindergarten takes their Block at the street whole, and no
    // Lots: it counts as the one Main Building it is. Their other Block, of 4 ha, counts by its
    // area, as `apartments` has 14.4 per hectare (#394), and makes the Block at the street less
    // than a quarter of their land.
    Layout mixed = villageEdge();
    for (const CityGrammar::Detail::Ring& outline :
         {RectangleM(0.0, 0.0, 75.0, 87.5), RectangleM(0.0, 300.0, 200.0, 500.0)}) {
        mixed.mDistricts.push_back({.mOutline = {outline},
                                    .mEra = "Contemporary",
                                    .mDistrictKind = "apartments",
                                    .mPhase = 1});
    }
    constexpr double kApartmentsPerHectare = 14.4;
    EXPECT_NEAR(Estimate(mixed), houses + 1.0 - 1.0 - 2.0 + (4.0 * kApartmentsPerHectare), 1e-6);
    EXPECT_EQ(std::ranges::count(mixed.mBlocks, AmenityKind::Kindergarten, &Block::mAmenity), 1);
}

// With settings for its Phases, the village edge, whose Lots are cut by draws, counts one for each
// Lot that the Lots step cuts after the Blocks and their corners, less the Lot of the rain basin
// that 20 Main Buildings are due (#360). Its Block, 117.5 m by 52.5 m, has a street at its south
// and west, and its street front alone would count 5.9 at 5.0 per 100 m.
TEST(PhaseEstimate, CountsTheLotsOfADistrictWhoseLotsAreCutByDraws) {
    Layout layout = Phase();
    layout.mPhases.back() = {.mEra = "Contemporary", .mRank = "village", .mMainBuildingsAsked = 20};
    layout.mStreets.push_back(Street{.mCentreLine = {AtM(0.0, 0.0), AtM(0.0, 500.0)},
                                     .mHalfWidthGu = CityGrammar::Detail::MetresToGu(kHalfStreetM),
                                     .mIsMainStreet = false});
    layout.mDistricts.push_back({.mOutline = {RectangleM(0.0, 0.0, 125.0, 60.0)},
                                 .mEra = "Contemporary",
                                 .mDistrictKind = "village_edge",
                                 .mPhase = 1});
    SettlementSettings settings{.mSeed = 1};
    settings.mPhases = {
        CityGrammar::PhaseSettings{
            .mEra = "Pre-industrial", .mMainBuildings = 150, .mDistrictKind = "village"},
        CityGrammar::PhaseSettings{
            .mEra = "Contemporary", .mMainBuildings = 20, .mDistrictKind = "village_edge"}};
    const std::vector<RuleFile> files = Files();

    // The Lots as the steps after Growth cut them.
    Layout cut = layout;
    CityGrammar::Detail::AddBlocks(cut, 0, nullptr);
    CityGrammar::Detail::AddPhaseAmenities(cut, 1, files, settings, nullptr);
    CityGrammar::Detail::CutBlockCorners(cut, 0, settings.mSeed, nullptr);
    const auto file = std::ranges::find(files, "Contemporary", &RuleFile::mEra);
    ASSERT_NE(file, files.end());
    const Result<std::vector<CityGrammar::Detail::ResolvedPhase>> phases =
        CityGrammar::Detail::ResolvePhases(settings, files);
    ASSERT_TRUE(phases.has_value());
    ASSERT_TRUE(CityGrammar::Detail::AddLots(cut, 0, *file, settings.mSeed,
                                             CityGrammar::Detail::PhaseFactsOf(phases.value()[1]),
                                             nullptr)
                    .has_value());
    ASSERT_GE(cut.mLots.size(), 5U);

    const double estimated =
        EstimatePhaseMainBuildings(layout, 1, files, settings, nullptr, nullptr);
    EXPECT_EQ(estimated, static_cast<double>(cut.mLots.size()) - 1.0);
    EXPECT_NE(estimated, ((125.0 - kHalfStreetM) * 5.0 / 100.0) - 1.0);
    EXPECT_EQ(layout.mLots.size(), cut.mLots.size());
}
