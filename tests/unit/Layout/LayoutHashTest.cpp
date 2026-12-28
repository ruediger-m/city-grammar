#include "Layout/LayoutHash.hpp"

#include "Layout/Layout.hpp"
#include "Rules/Facts.hpp"
#include "unit/Placement/HandMadeLots.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <format>
#include <functional>
#include <string>
#include <vector>

using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::HashLayout;
using CityGrammar::Detail::KeptChoice;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::OpenLand;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::RoofType;
using CityGrammar::Detail::RuleSource;
using CityGrammar::Detail::Section;
using CityGrammar::Detail::WallFace;
using CityGrammar::Detail::WallLine;
using HandMadeLots::AtM;
using HandMadeLots::MakeLots;
using HandMadeLots::RectangleM;

namespace {

// Two Lots with a building, open land and a wall on the first.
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
    return layout;
}

} // namespace

TEST(LayoutHash, GivesTheValuesItIsPinnedTo) {
    EXPECT_EQ(HashLayout(Layout{}), 0x2C829ABE1F4532E1ULL)
        << std::format("{:#018x}", HashLayout(Layout{}));
    EXPECT_EQ(HashLayout(Example()), 0xBF1A479B70CAF853ULL)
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
        [](Layout& layout) { layout.mDistricts[0].mEra = "Other"; },
        [](Layout& layout) { layout.mDistricts[0].mDistrictKind = "rows"; },
        [](Layout& layout) { layout.mDistricts[0].mOutline[0][0].mEast += 1; },
        [](Layout& layout) { layout.mStreets[0].mHalfWidthGu += 1; },
        [](Layout& layout) { layout.mStreets[0].mIsMainStreet = true; },
        [](Layout& layout) { layout.mStreets[0].mCentreLine[1].mNorth += 1; },
        [](Layout& layout) { layout.mBlocks[0].mDistrict = 1; },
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
        // The same elements in other lists.
        [](Layout& layout) { layout.mWalls.clear(); },
        [](Layout& layout) { layout.mLots.pop_back(); },
    };
    const std::uint64_t plain = HashLayout(Example());
    for (std::size_t i = 0; i < changes.size(); ++i) {
        Layout changed = Example();
        changes[i](changed);
        EXPECT_NE(HashLayout(changed), plain) << "change " << i;
    }
}
