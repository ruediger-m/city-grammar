#include "Placement/PlantTrees.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/Directions.hpp"
#include "Layout/Layout.hpp"
#include "Rules/Facts.hpp"
#include "unit/Placement/HandMadeLots.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

// The trees of a Pre-industrial District: orchards on farms, and trees in a churchyard and on a
// green, on Layouts made by hand.

using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::KeptChoice;
using CityGrammar::Detail::kMaxCrownRadiusM;
using CityGrammar::Detail::kMinCrownRadiusM;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::PlantTrees;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::RingSide;
using CityGrammar::Detail::Tree;
using HandMadeLots::AtM;
using HandMadeLots::Block;
using HandMadeLots::Layout;
using HandMadeLots::MakeLots;
using HandMadeLots::RectangleM;

namespace {

constexpr std::uint64_t kSeed = 5;

// A farm of 32 x 62 m at the street, with a house of 10 x 18 m at its front, and a cottage beside
// it.
Layout FarmAndCottage() {
    Layout layout = MakeLots({.mCount = 2, .mWidthM = 32, .mDepthM = 62, .mPartners = false});
    layout.mLots[0].mKeptChoices = {KeptChoice{.mChoice = "use", .mResult = std::string("farm")}};
    layout.mLots[1].mKeptChoices = {
        KeptChoice{.mChoice = "use", .mResult = std::string("cottage")}};
    layout.mFootprints.push_back(Footprint{.mLot = 0, .mOutline = RectangleM(2, 1, 12, 19)});
    return layout;
}

void ExpectCrownInRange(const Tree& tree) {
    EXPECT_GE(tree.mCrownRadiusGu, MetresToGu(kMinCrownRadiusM));
    EXPECT_LE(tree.mCrownRadiusGu, MetresToGu(kMaxCrownRadiusM));
}

TEST(PlantTrees, PlantsAnOrchardBehindTheBuildingsOfAFarmAndNoneOnACottage) {
    Layout layout = FarmAndCottage();
    PlantTrees(layout, 0, kSeed, {});
    // One tree is tried for each 170 m² of 32 x 62 m: 12. Some land beside the Lot.
    ASSERT_FALSE(layout.mTrees.empty());
    EXPECT_LE(layout.mTrees.size(), 12U);
    for (const Tree& tree : layout.mTrees) {
        ExpectCrownInRange(tree);
        // On the farm, at least 5 m behind its house, which ends 19 m from the street.
        EXPECT_EQ(CityGrammar::Detail::Locate(layout.mLots[0].mArea.front(), tree.mPlace),
                  RingSide::Inside);
        EXPECT_GE(GuToMetres(tree.mPlace.mNorth), 24.0);
    }
    // The same seed plants the same trees, after those already there (ADR 0005).
    const std::vector<Tree> first = layout.mTrees;
    PlantTrees(layout, 0, kSeed, {});
    ASSERT_EQ(layout.mTrees.size(), 2 * first.size());
    EXPECT_TRUE(std::equal(first.begin(), first.end(),
                           layout.mTrees.begin() + static_cast<std::ptrdiff_t>(first.size())));
}

TEST(PlantTrees, PlantsTheTreesOfAGreenEveryNineMetresAlongItsMiddle) {
    Layout layout = MakeLots({.mCount = 1, .mWidthM = 32, .mDepthM = 62, .mPartners = false});
    // A green of 200 x 40 m north of the Lot, whose middle runs east at north 120 m.
    layout.mBlocks.push_back(Block{
        .mDistrict = 0, .mArea = {RectangleM(0, 100, 200, 140)}, .mAmenity = AmenityKind::Green});
    const std::vector<PointM> middle = {{.mEastM = 0.0, .mNorthM = 120.0},
                                        {.mEastM = 90.0, .mNorthM = 120.0},
                                        {.mEastM = 200.0, .mNorthM = 120.0}};
    PlantTrees(layout, 0, kSeed, middle);
    ASSERT_GE(layout.mTrees.size(), 10U);
    std::map<std::int64_t, std::size_t> treesAtStep;
    for (const Tree& tree : layout.mTrees) {
        ExpectCrownInRange(tree);
        // From 20 m after the start to 20 m before the end, every 9 m.
        const double stepsM = (GuToMetres(tree.mPlace.mEast) - 20.0) / 9.0;
        const auto step = static_cast<std::int64_t>(std::floor(stepsM + 0.5));
        EXPECT_NEAR(stepsM, static_cast<double>(step), 0.001);
        EXPECT_GE(step, 0);
        EXPECT_LT(20.0 + (9.0 * static_cast<double>(step)), 180.0);
        ++treesAtStep[step];
        // At least 3 m inside the green.
        EXPECT_GE(GuToMetres(tree.mPlace.mNorth), 103.0);
        EXPECT_LE(GuToMetres(tree.mPlace.mNorth), 137.0);
    }
    for (const auto& [step, trees] : treesAtStep) {
        EXPECT_LE(trees, 2U) << step;
    }
    // A green without its middle gets none.
    Layout without = layout;
    without.mTrees.clear();
    PlantTrees(without, 0, kSeed, {});
    EXPECT_TRUE(without.mTrees.empty());
}

TEST(PlantTrees, PlantsTheTreesOfAChurchyardInsideItsEdgeAndAwayFromTheChurch) {
    Layout layout = MakeLots({.mCount = 1, .mWidthM = 32, .mDepthM = 62, .mPartners = false});
    // A churchyard of 60 x 40 m, its centroid at (30, 120), on a Lot of its own, with a church of
    // 24 x 10 m in its middle.
    layout.mBlocks.push_back(Block{
        .mDistrict = 0, .mArea = {RectangleM(0, 100, 60, 140)}, .mAmenity = AmenityKind::Church});
    layout.mLots.push_back(HandMadeLots::Lot{
        .mBlock = 1, .mArea = layout.mBlocks[1].mArea, .mAmenity = AmenityKind::Church});
    layout.mFootprints.push_back(Footprint{.mLot = 1, .mOutline = RectangleM(18, 115, 42, 125)});
    PlantTrees(layout, 0, kSeed, {});
    ASSERT_FALSE(layout.mTrees.empty());
    EXPECT_LE(layout.mTrees.size(), CityGrammar::Detail::kChurchyardTrees);
    for (const Tree& tree : layout.mTrees) {
        ExpectCrownInRange(tree);
        const double eastM = GuToMetres(tree.mPlace.mEast);
        const double northM = GuToMetres(tree.mPlace.mNorth);
        EXPECT_GE(eastM, 2.5);
        EXPECT_LE(eastM, 57.5);
        EXPECT_GE(northM, 102.5);
        EXPECT_LE(northM, 137.5);
        // 19 m east or west and 15 m north or south of the centroid, as far as its direction says.
        const double eastShare = (eastM - 30.0) / 19.0;
        const double northShare = (northM - 120.0) / 15.0;
        EXPECT_NEAR((eastShare * eastShare) + (northShare * northShare), 1.0, 0.001);
        // At least 3 m from the church.
        EXPECT_FALSE(CityGrammar::Detail::PointNearerSegment(tree.mPlace, AtM(18, 115),
                                                             AtM(42, 115), MetresToGu(3.0)) ||
                     CityGrammar::Detail::PointNearerSegment(tree.mPlace, AtM(18, 125),
                                                             AtM(42, 125), MetresToGu(3.0)));
    }
}

TEST(PlantTrees, PlantsNoTreeOnABuildingOrInTheWater) {
    Layout layout = MakeLots({.mCount = 1, .mWidthM = 32, .mDepthM = 62, .mPartners = false});
    // A churchyard all under its church, and a green all under water.
    layout.mBlocks.push_back(Block{
        .mDistrict = 0, .mArea = {RectangleM(0, 100, 60, 140)}, .mAmenity = AmenityKind::Church});
    layout.mLots.push_back(HandMadeLots::Lot{
        .mBlock = 1, .mArea = layout.mBlocks[1].mArea, .mAmenity = AmenityKind::Church});
    layout.mFootprints.push_back(Footprint{.mLot = 1, .mOutline = RectangleM(0, 100, 60, 140)});
    layout.mBlocks.push_back(Block{
        .mDistrict = 0, .mArea = {RectangleM(100, 100, 300, 140)}, .mAmenity = AmenityKind::Green});
    layout.mWater.push_back({RectangleM(100, 100, 300, 140)});
    const std::vector<PointM> middle = {{.mEastM = 100.0, .mNorthM = 120.0},
                                        {.mEastM = 300.0, .mNorthM = 120.0}};
    PlantTrees(layout, 0, kSeed, middle);
    EXPECT_TRUE(layout.mTrees.empty());
    // Without the church and the water, both have trees.
    layout.mFootprints.clear();
    layout.mWater.clear();
    PlantTrees(layout, 0, kSeed, middle);
    EXPECT_TRUE(std::ranges::any_of(
        layout.mTrees, [](const Tree& tree) { return GuToMetres(tree.mPlace.mEast) < 60.0; }));
    EXPECT_TRUE(std::ranges::any_of(
        layout.mTrees, [](const Tree& tree) { return GuToMetres(tree.mPlace.mEast) > 100.0; }));
}

} // namespace
