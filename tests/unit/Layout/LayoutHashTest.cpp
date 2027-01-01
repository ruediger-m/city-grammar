#include "Layout/LayoutHash.hpp"

#include "Layout/Layout.hpp"
#include "Rules/Facts.hpp"
#include "unit/Placement/HandMadeLots.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <format>
#include <functional>
#include <string>
#include <vector>

using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::CornerLandKind;
using CityGrammar::Detail::DrawKind;
using CityGrammar::Detail::Footpath;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::HashLayout;
using CityGrammar::Detail::KeptChoice;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutDifferences;
using CityGrammar::Detail::LotDraw;
using CityGrammar::Detail::OpenLand;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::RoofType;
using CityGrammar::Detail::RuleSource;
using CityGrammar::Detail::Section;
using CityGrammar::Detail::Tree;
using CityGrammar::Detail::TreeModel;
using CityGrammar::Detail::WallFace;
using CityGrammar::Detail::WallLine;
using HandMadeLots::AtM;
using HandMadeLots::MakeLots;
using HandMadeLots::RectangleM;

namespace {

// Two Lots with a building, open land and a wall on the first, in a District of one Phase, with a
// tree, a footpath and a pond beside them.
Layout Example() {
    Layout layout = MakeLots({});
    layout.mFootprints.push_back(Footprint{
        .mLot = 0,
        .mOutline = RectangleM(0, 0, 18, 12),
        .mSharedWalls = {false, true, false, false},
        .mStoreys = 4,
        .mEavesHeightGu = 14'000,
        .mRoofType = RoofType::Mansard,
        .mRoofPitch = 0.75,
        .mFaces = {WallFace::Street, WallFace::Neighbour, WallFace::Courtyard, WallFace::Neighbour},
        .mNeighbourEavesGu = {{}, 14'000, {}, {}},
        .mBuildingKey = 99});
    layout.mOpenLand.push_back(OpenLand{.mKind = OpenLandKind::Courtyard,
                                        .mBlock = 0,
                                        .mLot = 0,
                                        .mArea = {RectangleM(0, 12, 18, 40)}});
    layout.mWalls.push_back(WallLine{.mBlock = 0, .mLot = 0, .mLine = {AtM(0, 20), AtM(18, 20)}});
    layout.mPhases[0].mRank = "small_town";
    layout.mPhases[0].mMainBuildingsAsked = 3;
    layout.mPhases[0].mMainBuildingsMade = 2;
    layout.mCentre = AtM(-10, -10);
    layout.mTrees.push_back(
        Tree{.mPlace = AtM(-6, 30), .mCrownRadiusGu = 2'600, .mModel = TreeModel::Dark});
    layout.mFootpaths.push_back(
        Footpath{.mCentreLine = {AtM(-8, 0), AtM(-8, 40)}, .mHalfWidthGu = 1'000});
    layout.mWater.push_back({RectangleM(-30, 10, -20, 20)});
    return layout;
}

} // namespace

TEST(LayoutHash, GivesTheValuesItIsPinnedTo) {
    EXPECT_EQ(HashLayout(Layout{}), 0x8621A03FE0BBDB7BULL)
        << std::format("{:#018x}", HashLayout(Layout{}));
    EXPECT_EQ(HashLayout(Example()), 0x353BCB78FD5690F2ULL)
        << std::format("{:#018x}", HashLayout(Example()));
}

TEST(LayoutHash, LeavesOutTheRulesThatPlacedABuildingAndGaveItsStoreys) {
    const Layout plain = Example();
    Layout named = plain;
    named.mFootprints[0].mPlacedBy = RuleSource{
        .mDistrictKind = "tenements", .mSection = Section::Placement, .mName = "Lot", .mCase = 2};
    named.mFootprints[0].mStoreysFrom = RuleSource{
        .mDistrictKind = "rows", .mSection = Section::Buildings, .mName = "storeys", .mCase = 1};
    EXPECT_NE(named, plain);
    EXPECT_EQ(HashLayout(named), HashLayout(plain));
}

TEST(LayoutHash, ChangesWithEveryOtherPartOfTheLayout) {
    const std::vector<std::function<void(Layout&)>> changes = {
        [](Layout& layout) { layout.mPhases[0].mEra = "Other"; },
        [](Layout& layout) { layout.mPhases[0].mRank = "big_city"; },
        [](Layout& layout) { layout.mPhases[0].mMainBuildingsAsked = 4; },
        [](Layout& layout) { layout.mPhases[0].mMainBuildingsMade = 3; },
        [](Layout& layout) { layout.mCentre.mNorth += 1; },
        [](Layout& layout) { layout.mDistricts[0].mPhase = 1; },
        [](Layout& layout) { layout.mDistricts[0].mEra = "Other"; },
        [](Layout& layout) { layout.mDistricts[0].mDistrictKind = "rows"; },
        [](Layout& layout) { layout.mDistricts[0].mOutline[0][0].mEast += 1; },
        [](Layout& layout) { layout.mStreets[0].mHalfWidthGu += 1; },
        [](Layout& layout) { layout.mStreets[0].mIsMainStreet = true; },
        [](Layout& layout) { layout.mStreets[0].mCentreLine[1].mNorth += 1; },
        [](Layout& layout) { layout.mBlocks[0].mDistrict = 1; },
        [](Layout& layout) { layout.mBlocks[0].mAmenity = AmenityKind::MarketSquare; },
        [](Layout& layout) { layout.mBlocks[0].mPartOf = 0; },
        [](Layout& layout) { layout.mLots[1].mBlock = 1; },
        [](Layout& layout) { layout.mLots[0].mPartner.reset(); },
        [](Layout& layout) { layout.mLots[0].mAmenity = AmenityKind::Green; },
        [](Layout& layout) {
            layout.mLots[0].mKeptChoices = {KeptChoice{.mChoice = "use", .mResult = 1.0}};
        },
        [](Layout& layout) {
            layout.mLots[0].mKeptChoices = {
                KeptChoice{.mChoice = "use", .mResult = std::string("farm")}};
        },
        [](Layout& layout) {
            layout.mLots[0].mDraw =
                LotDraw{.mCutFor = DrawKind::SingleHouse, .mFacing = {.mEast = 1, .mNorth = 0}};
        },
        [](Layout& layout) { layout.mFootprints[0].mLot = 1; },
        [](Layout& layout) { layout.mFootprints[0].mOutline[2].mEast += 1; },
        [](Layout& layout) { layout.mFootprints[0].mSharedWalls[0] = true; },
        [](Layout& layout) { layout.mFootprints[0].mStoreys = 5; },
        [](Layout& layout) { layout.mFootprints[0].mEavesHeightGu += 1; },
        [](Layout& layout) { layout.mFootprints[0].mRoofType = RoofType::Gabled; },
        [](Layout& layout) { layout.mFootprints[0].mPart = BuildingPart::Shed; },
        [](Layout& layout) { layout.mFootprints[0].mMainBuilding = 0; },
        [](Layout& layout) { layout.mFootprints[0].mRoofPitch = 0.7500000000000001; },
        [](Layout& layout) { layout.mFootprints[0].mBaseHeightGu = 1; },
        [](Layout& layout) { layout.mFootprints[0].mGroundFloorHeightGu = 1; },
        [](Layout& layout) { layout.mFootprints[0].mStoreyHeightGu = 1; },
        [](Layout& layout) { layout.mFootprints[0].mFaces[2] = WallFace::Street; },
        [](Layout& layout) { layout.mFootprints[0].mNeighbourEavesGu[1] = 13'999; },
        [](Layout& layout) { layout.mFootprints[0].mBuildingKey = 98; },
        [](Layout& layout) { layout.mOpenLand[0].mKind = OpenLandKind::Green; },
        [](Layout& layout) { layout.mOpenLand[0].mBlock = 1; },
        [](Layout& layout) { layout.mOpenLand[0].mLot.reset(); },
        [](Layout& layout) { layout.mOpenLand[0].mArea[0][2].mNorth -= 1; },
        [](Layout& layout) { layout.mWalls[0].mBlock = 1; },
        [](Layout& layout) { layout.mWalls[0].mLot = 1; },
        [](Layout& layout) { layout.mWalls[0].mLine[1].mEast -= 1; },
        [](Layout& layout) { layout.mTrees[0].mPlace.mEast += 1; },
        [](Layout& layout) { layout.mTrees[0].mCrownRadiusGu += 1; },
        [](Layout& layout) { layout.mTrees[0].mModel = TreeModel::Light; },
        [](Layout& layout) { layout.mFootpaths[0].mCentreLine[1].mNorth += 1; },
        [](Layout& layout) { layout.mFootpaths[0].mHalfWidthGu += 1; },
        [](Layout& layout) { layout.mWater[0][0][2].mEast += 1; },
        [](Layout& layout) { layout.mOpenLand[0].mKind = OpenLandKind::Square; },
        // The same elements in other lists.
        [](Layout& layout) { layout.mWalls.clear(); },
        [](Layout& layout) { layout.mLots.pop_back(); },
        [](Layout& layout) { layout.mPhases.push_back(layout.mPhases[0]); },
        [](Layout& layout) { layout.mTrees.push_back(layout.mTrees[0]); },
        [](Layout& layout) { layout.mFootpaths.clear(); },
        [](Layout& layout) { layout.mWater.clear(); },
        [](Layout& layout) {
            layout.mCornerLand.push_back(
                {.mKind = CornerLandKind::CutOff, .mArea = {{AtM(0, 0), AtM(3, 0), AtM(0, 3)}}});
        },
        [](Layout& layout) {
            layout.mCornerLand.push_back({.mKind = CornerLandKind::SmallSquare,
                                          .mArea = {{AtM(0, 0), AtM(3, 0), AtM(0, 3)}}});
        },
    };
    const std::uint64_t plain = HashLayout(Example());
    for (std::size_t i = 0; i < changes.size(); ++i) {
        Layout changed = Example();
        changes[i](changed);
        EXPECT_NE(HashLayout(changed), plain) << "change " << i;
    }
}

TEST(LayoutHash, ChangesWithWhatALotWasCutForAndWhichWayItFaces) {
    Layout drawn = Example();
    drawn.mLots[0].mDraw =
        LotDraw{.mCutFor = DrawKind::SingleHouse, .mFacing = {.mEast = 1, .mNorth = 0}};
    const std::vector<std::function<void(LotDraw&)>> changes = {
        [](LotDraw& draw) { draw.mCutFor = DrawKind::SemiDetached; },
        [](LotDraw& draw) { draw.mCutFor = DrawKind::SmallApartmentBuilding; },
        [](LotDraw& draw) { draw.mFacing.mEast = 2; },
        [](LotDraw& draw) { draw.mFacing.mNorth = 1; },
    };
    const std::uint64_t plain = HashLayout(drawn);
    for (std::size_t i = 0; i < changes.size(); ++i) {
        Layout changed = drawn;
        changes[i](*changed.mLots[0].mDraw);
        EXPECT_NE(HashLayout(changed), plain) << "change " << i;
    }
}

// So that no pinned hash changes because the list came.
TEST(LayoutHash, CountsTheCornerLandOnlyWhenThereIsAny) {
    const Layout plain = Example();
    Layout empty = plain;
    empty.mCornerLand.clear();
    EXPECT_EQ(HashLayout(empty), HashLayout(plain));
    Layout one = plain;
    one.mCornerLand.push_back(
        {.mKind = CornerLandKind::CutOff, .mArea = {{AtM(0, 0), AtM(3, 0), AtM(0, 3)}}});
    Layout moved = one;
    moved.mCornerLand[0].mArea[0][1].mEast += 1;
    EXPECT_NE(HashLayout(one), HashLayout(plain));
    EXPECT_NE(HashLayout(moved), HashLayout(one));
}

// A street that is no green axis leaves the hash as it was before the green axis came (#369), so
// the pinned hash of the example holds; a street that is one changes it, and so does which one.
TEST(LayoutHash, CountsTheGreenAxisOnlyForAStreetThatIsOne) {
    const Layout plain = Example();
    ASSERT_GE(plain.mStreets.size(), 1U);
    Layout axis = plain;
    axis.mStreets[0].mIsGreenAxis = true;
    EXPECT_NE(HashLayout(axis), HashLayout(plain));
    Layout other = plain;
    other.mStreets.push_back(other.mStreets[0]);
    Layout otherAxis = other;
    otherAxis.mStreets[1].mIsGreenAxis = true;
    Layout firstAxis = other;
    firstAxis.mStreets[0].mIsGreenAxis = true;
    EXPECT_NE(HashLayout(otherAxis), HashLayout(other));
    EXPECT_NE(HashLayout(otherAxis), HashLayout(firstAxis));
}

TEST(LayoutHash, TellsBlocksOfOneAmenityWithAndWithoutCornerLandApart) {
    Layout partOf = Example();
    partOf.mBlocks[0].mPartOf = 0;
    Layout corner = Example();
    corner.mCornerLand.push_back(
        {.mKind = CornerLandKind::CutOff, .mArea = {{AtM(0, 0), AtM(3, 0), AtM(0, 3)}}});
    Layout both = corner;
    both.mBlocks[0].mPartOf = 0;
    EXPECT_NE(HashLayout(partOf), HashLayout(corner));
    EXPECT_NE(HashLayout(both), HashLayout(partOf));
    EXPECT_NE(HashLayout(both), HashLayout(corner));
}

// What a Lot was cut for counts only when a Lot has it, as Corner land does, so it has to stay
// apart from the other parts that do.
TEST(LayoutHash, TellsLotsCutByDrawsFromCornerLandAndBlocksOfOneAmenity) {
    const LotDraw draw{.mCutFor = DrawKind::SingleHouse, .mFacing = {.mEast = 1, .mNorth = 0}};
    Layout twoLots = Example();
    twoLots.mLots.push_back(twoLots.mLots[0]);
    Layout first = twoLots;
    first.mLots[0].mDraw = draw;
    Layout second = twoLots;
    second.mLots[1].mDraw = draw;
    Layout partOf = twoLots;
    partOf.mBlocks[0].mPartOf = 0;
    Layout both = partOf;
    both.mLots[0].mDraw = draw;
    Layout corner = first;
    corner.mCornerLand.push_back(
        {.mKind = CornerLandKind::CutOff, .mArea = {{AtM(0, 0), AtM(3, 0), AtM(0, 3)}}});
    const std::vector<Layout> layouts = {twoLots, first, second, partOf, both, corner};
    for (std::size_t i = 0; i < layouts.size(); ++i) {
        for (std::size_t j = i + 1; j < layouts.size(); ++j) {
            EXPECT_NE(HashLayout(layouts[i]), HashLayout(layouts[j])) << i << " and " << j;
        }
    }
}

TEST(LayoutDifferences, FindsNoneBetweenTwoCopiesOfALayout) {
    EXPECT_TRUE(LayoutDifferences(Example(), Example()).empty());
}

// The known mistake that the check of the same Layout on 1 and on 8 threads must reject: two
// Layouts that differ.
TEST(LayoutDifferences, ReportsTwoDifferentLayouts) {
    Layout moved = Example();
    moved.mFootprints[0].mOutline[1].mEast += 1;
    moved.mCentre.mNorth += 2;
    const std::vector<std::string> differences = LayoutDifferences(Example(), moved);
    ASSERT_EQ(differences.size(), 3U);
    EXPECT_TRUE(differences[0].starts_with("Their hashes differ: ")) << differences[0];
    EXPECT_TRUE(differences[1].starts_with("Their Centres differ: ")) << differences[1];
    EXPECT_EQ(differences[2], "Their Footprints differ: 1 and 1 of them, the first different at 0");

    Layout shorter = Example();
    shorter.mLots.pop_back();
    EXPECT_EQ(
        LayoutDifferences(Example(), shorter),
        (std::vector<std::string>{std::format("Their hashes differ: {:016x} and {:016x}",
                                              HashLayout(Example()), HashLayout(shorter)),
                                  "Their Lots differ: 2 and 1 of them, the first different at 1"}));
}

TEST(LayoutDifferences, ReportsDifferentCornerLand) {
    Layout cut = Example();
    cut.mCornerLand.push_back(
        {.mKind = CornerLandKind::CutOff, .mArea = {{AtM(0, 0), AtM(3, 0), AtM(0, 3)}}});
    const std::vector<std::string> differences = LayoutDifferences(Example(), cut);
    ASSERT_EQ(differences.size(), 2U);
    EXPECT_EQ(differences[1],
              "Their pieces of Corner land differ: 0 and 1 of them, the first different at 0");
}

// What the hash leaves out, `==` still sees.
TEST(LayoutDifferences, ReportsADifferenceThatTheHashLeavesOut) {
    Layout named = Example();
    named.mFootprints[0].mPlacedBy = RuleSource{
        .mDistrictKind = "tenements", .mSection = Section::Placement, .mName = "Lot", .mCase = 2};
    EXPECT_EQ(LayoutDifferences(Example(), named),
              std::vector<std::string>{
                  "Their Footprints differ: 1 and 1 of them, the first different at 0"});
}

TEST(LayoutDifferences, NamesAStreetThatIsAGreenAxisInOneLayoutAlone) {
    Layout axis = Example();
    axis.mStreets[0].mIsGreenAxis = true;
    const std::vector<std::string> lines = LayoutDifferences(Example(), axis);
    EXPECT_NE(std::ranges::find(lines, std::string("Street 0 is a green axis in one and not in the "
                                                   "other")),
              lines.end());
}
