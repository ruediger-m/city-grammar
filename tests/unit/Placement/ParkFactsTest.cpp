#include "Placement/ParkFacts.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "HandMadeLots.hpp"
#include "Layout/BlockSides.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Placement/Placement.hpp"
#include "PlacementChecks.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Layout/ExampleLayout.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// The facts `street.park` and `block.park` (#369): an edge faces a park where it lies along a side
// of its Block that faces one (FindBlockSides), and the Contemporary Rule File that ships answers
// to both on a whole Block made by hand.

using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::EdgeFacesPark;
using CityGrammar::Detail::FindBlockSides;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LotPlacement;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::PlacementSettings;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::SidesOfBlock;
using ExampleLayout::AtM;
using ExampleLayout::RectangleM;

namespace {

// A street from west to east along north 0, 12 m wide, a Block of Lots south of it, from 0 to 100
// m east and from 50 m to 6 m south, and a park north of it, from 0 to 100 m east and from 6 to 46
// m north: the Block has one side at the park, its north side.
Layout BlockAtAPark() {
    Layout layout;
    layout.mStreets.push_back(
        {.mCentreLine = {AtM(-100, 0), AtM(200, 0)}, .mHalfWidthGu = MetresToGu(6.0)});
    layout.mBlocks.push_back({.mDistrict = 0, .mArea = {RectangleM(0, -50, 100, -6)}});
    layout.mBlocks.push_back(
        {.mDistrict = 0, .mArea = {RectangleM(0, 6, 100, 46)}, .mAmenity = AmenityKind::Park});
    return layout;
}

TEST(EdgeFacesPark, HoldsOnTheSideOfABlockAtAParkAloneAndOnEachPieceOfIt) {
    const Layout layout = BlockAtAPark();
    const std::optional<std::vector<SidesOfBlock>> sides = FindBlockSides(layout);
    ASSERT_TRUE(sides.has_value());
    const SidesOfBlock& block = sides->at(0);
    EXPECT_TRUE(block.mAtPark);
    const Ring& ring = layout.mBlocks[0].mArea.front();
    ASSERT_EQ(ring.size(), 4U);
    std::size_t atPark = 0;
    for (std::size_t edge = 0; edge < ring.size(); ++edge) {
        const bool faces =
            EdgeFacesPark(layout.mBlocks[0].mArea, block, ring[edge], ring[(edge + 1) % 4]);
        // RectangleM runs south, east, north, west: the north side is edge 2.
        EXPECT_EQ(faces, edge == 2) << "edge " << edge;
        atPark += faces ? 1U : 0U;
    }
    EXPECT_EQ(atPark, 1U);
    // The front of a Lot on that side, a piece of it, faces the park too, and one on the south side
    // or across the Block doesn't.
    EXPECT_TRUE(EdgeFacesPark(layout.mBlocks[0].mArea, block, AtM(60, -6), AtM(40, -6)));
    EXPECT_FALSE(EdgeFacesPark(layout.mBlocks[0].mArea, block, AtM(40, -50), AtM(60, -50)));
    EXPECT_FALSE(EdgeFacesPark(layout.mBlocks[0].mArea, block, AtM(60, -20), AtM(40, -20)));
    // The park itself faces no park across the street.
    EXPECT_FALSE(sides->at(1).mAtPark);
}

// kOnBlockSideM on both sides of its edge: an edge along the north side, whose middle lies a grid
// unit less than kOnBlockSideM inside the Block, faces the park, and one whose middle lies exactly
// kOnBlockSideM inside doesn't.
TEST(EdgeFacesPark, TakesASideOnlyWhenTheMiddleLiesLessThanKOnBlockSideMFromIt) {
    const Layout layout = BlockAtAPark();
    const std::optional<std::vector<SidesOfBlock>> sides = FindBlockSides(layout);
    ASSERT_TRUE(sides.has_value());
    const SidesOfBlock& block = sides->at(0);
    const std::int64_t northSideGu = MetresToGu(-6.0);
    const std::int64_t limitGu = MetresToGu(CityGrammar::Detail::kOnBlockSideM);
    const auto edgeAt = [&](std::int64_t northGu) {
        return EdgeFacesPark(layout.mBlocks[0].mArea, block,
                             GridPoint{.mEast = MetresToGu(60.0), .mNorth = northGu},
                             GridPoint{.mEast = MetresToGu(40.0), .mNorth = northGu});
    };
    EXPECT_TRUE(edgeAt(northSideGu - limitGu + 1));
    EXPECT_FALSE(edgeAt(northSideGu - limitGu));
}

TEST(EdgeFacesPark, IsNoWhenTheSidesDontFitTheBlock) {
    const Layout layout = BlockAtAPark();
    const Ring& ring = layout.mBlocks[0].mArea.front();
    EXPECT_FALSE(EdgeFacesPark(layout.mBlocks[0].mArea, SidesOfBlock{}, ring[2], ring[3]));
}

// A whole Block of `kind`, 120 m wide and 80 m deep, north of a street 16 m wide, and across
// that street a park, 40 m deep: the Block's south side, edge 0, faces the park.
Layout WholeBlockAtAPark(std::string kind) {
    Layout layout = HandMadeLots::MakeLots({.mDistrictKind = std::move(kind),
                                            .mCount = 1,
                                            .mWidthM = 120,
                                            .mDepthM = 80,
                                            .mPartners = false});
    layout.mDistricts[0].mOutline = {HandMadeLots::RectangleM(-20.0, -60.0, 140.0, 100.0)};
    layout.mBlocks.push_back({.mDistrict = 0,
                              .mArea = {HandMadeLots::RectangleM(0.0, -56.0, 120.0, -16.0)},
                              .mAmenity = AmenityKind::Park});
    return layout;
}

// The settings of Placement for `layout`, with what the sides of its Blocks face when `atPark`
// is set, else with nothing known of them.
PlacementSettings SettingsOf(const Layout& layout, std::uint64_t seed, bool atPark) {
    PlacementSettings settings{
        .mSeed = seed,
        .mPhase = 0,
        .mPhaseFacts = {.mRank = "small_town", .mRegion = "north", .mMainBuildings = 400.0},
        .mCentre = HandMadeLots::AtM(0.0, -500.0),
        .mBlockSides = {}};
    if (atPark) {
        settings.mBlockSides = FindBlockSides(layout).value_or(std::vector<SidesOfBlock>{});
        EXPECT_EQ(settings.mBlockSides.size(), layout.mBlocks.size());
    }
    return settings;
}

// How many Footprints of `placement` the rule `rule` placed.
std::size_t PlacedBy(const LotPlacement& placement, const std::string& rule) {
    std::size_t count = 0;
    for (const Footprint& footprint : placement.mFootprints) {
        count += footprint.mPlacedBy.mName == rule ? 1U : 0U;
    }
    return count;
}

// In `inner_city`, ShortPiece builds the side at the park, and only that side: without the park,
// Row builds it.
TEST(ParkFacts, InTheInnerCityShortPieceBuildsTheSideAtTheParkAlone) {
    const std::optional<RuleFile> file = RuleFileChecks::ReadBuiltInOfEra("Contemporary");
    ASSERT_TRUE(file.has_value());
    const Layout layout = WholeBlockAtAPark("inner_city");
    const std::optional<std::vector<SidesOfBlock>> sides = FindBlockSides(layout);
    ASSERT_TRUE(sides.has_value());
    ASSERT_TRUE(sides->at(0).mAtPark);
    for (std::uint64_t seed = 1; seed <= 5; ++seed) {
        SCOPED_TRACE(seed);
        const LotPlacement atPark =
            PlacementChecks::Place(layout, 0, *file, SettingsOf(layout, seed, true));
        EXPECT_GE(PlacedBy(atPark, "ShortPiece"), 2U);
        for (const Footprint& footprint : atPark.mFootprints) {
            if (footprint.mPlacedBy.mName != "ShortPiece") {
                continue;
            }
            // Each stands at the south side, with its front on it.
            bool front = false;
            for (std::size_t i = 0; i < footprint.mOutline.size(); ++i) {
                front = front ||
                        EdgeFacesPark(layout.mBlocks[0].mArea, sides->at(0), footprint.mOutline[i],
                                      footprint.mOutline[(i + 1) % footprint.mOutline.size()]);
            }
            EXPECT_TRUE(front);
        }
        const LotPlacement without =
            PlacementChecks::Place(layout, 0, *file, SettingsOf(layout, seed, false));
        EXPECT_EQ(PlacedBy(without, "ShortPiece"), 0U);
    }
}

// In `apartments`, a Block at the park gets freestanding buildings: no two of them touch.
TEST(ParkFacts, InApartmentsNoTwoBuildingsOfABlockAtTheParkTouch) {
    const std::optional<RuleFile> file = RuleFileChecks::ReadBuiltInOfEra("Contemporary");
    ASSERT_TRUE(file.has_value());
    const Layout layout = WholeBlockAtAPark("apartments");
    std::size_t buildings = 0;
    for (std::uint64_t seed = 1; seed <= 5; ++seed) {
        SCOPED_TRACE(seed);
        const LotPlacement atPark =
            PlacementChecks::Place(layout, 0, *file, SettingsOf(layout, seed, true));
        EXPECT_GT(PlacedBy(atPark, "LoosePiece"), 0U);
        const std::vector<Footprint>& footprints = atPark.mFootprints;
        for (std::size_t i = 0; i < footprints.size(); ++i) {
            for (std::size_t j = i + 1; j < footprints.size(); ++j) {
                if (footprints[i].mMainBuilding != footprints[j].mMainBuilding) {
                    EXPECT_FALSE(CityGrammar::Detail::RingsNearer(
                        footprints[i].mOutline, footprints[j].mOutline,
                        CityGrammar::Detail::kRoundingGu + 1))
                        << "Footprints " << i << " and " << j << " touch";
                }
            }
        }
        buildings += footprints.size();
    }
    EXPECT_GT(buildings, 0U);
}

} // namespace
