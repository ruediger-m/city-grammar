#include "Layout/PhaseEnds.hpp"

#include "Layout/Layout.hpp"
#include "Layout/LayoutHash.hpp"
#include "unit/Layout/ExampleLayout.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <string>

// What a Layout was after one of its Phases (#373): EndOf says how long its lists were and what was
// there yet, and LayoutUpTo gives it back from the Layout that later Phases have added to.

using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::CornerLandKind;
using CityGrammar::Detail::EndOf;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutDifferences;
using CityGrammar::Detail::LayoutUpTo;
using CityGrammar::Detail::LineKind;
using CityGrammar::Detail::PhaseEnd;
using CityGrammar::Detail::Railway;
using CityGrammar::Detail::River;
using CityGrammar::Detail::Station;
using ExampleLayout::AtM;
using ExampleLayout::Example;
using ExampleLayout::RectangleM;

namespace {

// Lays out the river, with the Passage of street 0 across it.
void AddRiver(Layout& layout) {
    layout.mRiver = River{.mCentreLine = {AtM(-120, -200), AtM(-120, 200)},
                          .mWaterWidthGu = CityGrammar::Detail::MetresToGu(20.0),
                          .mWater = {RectangleM(-130, -200, -110, 200)},
                          .mLand = {RectangleM(-136, -200, -104, 200)}};
    layout.mPassages.push_back(
        {.mStreet = 0, .mLine = LineKind::River, .mArea = {RectangleM(-130, -6, -110, 6)}});
}

// Lays out the railway, with the Passage of street 0 across it.
void AddRailway(Layout& layout) {
    layout.mRailway = Railway{.mCentreLine = {AtM(220, -200), AtM(220, 200)},
                              .mLand = {RectangleM(210, -200, 230, 200)}};
    layout.mPassages.push_back(
        {.mStreet = 0, .mLine = LineKind::Railway, .mArea = {RectangleM(210, -6, 230, 6)}});
}

// Takes a station over as TakeOverStation does: a Block, its one Lot and its building at the ends
// of their lists, and Layout::mStation, which names the Lot.
void AddStation(Layout& layout) {
    const auto block = static_cast<std::uint32_t>(layout.mBlocks.size());
    const auto lot = static_cast<std::uint32_t>(layout.mLots.size());
    layout.mBlocks.push_back({.mDistrict = 1,
                              .mArea = {RectangleM(184, 20, 210, 60)},
                              .mAmenity = AmenityKind::Station});
    layout.mLots.push_back({.mBlock = block,
                            .mArea = {RectangleM(184, 20, 210, 60)},
                            .mAmenity = AmenityKind::Station});
    layout.mFootprints.push_back(ExampleLayout::FootprintOn(
        lot, RectangleM(198, 28, 210, 52), 2, CityGrammar::Detail::RoofType::Hipped,
        CityGrammar::Detail::BuildingPart::MainBuilding));
    layout.mStation = Station{.mLot = lot, .mFront = 3, .mMiddle = AtM(210, 40)};
}

// Adds one more element at the end of each list, which a later Phase could have made.
void AddToEachList(Layout& layout) {
    layout.mPhases.push_back(layout.mPhases.back());
    layout.mDistricts.push_back(layout.mDistricts.back());
    layout.mStreets.push_back(layout.mStreets.back());
    layout.mBlocks.push_back(layout.mBlocks.back());
    layout.mLots.push_back(layout.mLots.back());
    layout.mFootprints.push_back(layout.mFootprints.back());
    layout.mOpenLand.push_back(layout.mOpenLand.back());
    layout.mWalls.push_back(layout.mWalls.back());
    layout.mTrees.push_back(layout.mTrees.back());
    layout.mFootpaths.push_back(layout.mFootpaths.back());
    layout.mWater.push_back(layout.mWater.back());
    layout.mCornerLand.push_back(
        {.mKind = CornerLandKind::CutOff, .mArea = {{AtM(6, 6), AtM(9, 6), AtM(6, 9)}}});
    layout.mPassages.push_back(
        {.mStreet = 1, .mLine = LineKind::River, .mArea = {RectangleM(-6, 150, 6, 170)}});
}

// The example Layout with every field that it leaves empty filled too.
Layout Full() {
    Layout layout = Example();
    layout.mCentre = AtM(3, 4);
    AddRiver(layout);
    AddRailway(layout);
    layout.mLinesInBorough = true;
    AddStation(layout);
    AddToEachList(layout);
    return layout;
}

// Checks that `after`, which later Phases have added to, still gives `before` back.
void ExpectGivesBack(const Layout& after, const Layout& before) {
    const Layout back = LayoutUpTo(after, EndOf(before));
    for (const std::string& difference : LayoutDifferences(back, before)) {
        ADD_FAILURE() << difference;
    }
    EXPECT_TRUE(back == before);
}

} // namespace

TEST(PhaseEnds, GiveTheWholeLayoutBackAtItsOwnEnd) {
    const Layout layout = Full();
    ExpectGivesBack(layout, layout);
    ExpectGivesBack(Example(), Example());
    ExpectGivesBack(Layout{}, Layout{});
}

TEST(PhaseEnds, LeaveOutWhatALaterPhaseAddedToEachList) {
    const Layout before = Full();
    Layout after = before;
    AddToEachList(after);
    EXPECT_NE(EndOf(after), EndOf(before));
    ExpectGivesBack(after, before);
}

TEST(PhaseEnds, LeaveOutTheRiverAndTheRailwayBeforeTheyWereThere) {
    const Layout before = Example();
    Layout river = before;
    AddRiver(river);
    Layout both = river;
    AddRailway(both);
    both.mLinesInBorough = true;
    ExpectGivesBack(river, before);
    ExpectGivesBack(both, river);
    ExpectGivesBack(both, before);
}

// No Settlement gets a station yet. One comes with the first Phase that is large enough, and never
// changes afterwards.
TEST(PhaseEnds, LeaveOutTheStationBeforeItWasThereAndKeepItAfterwards) {
    const Layout before = Example();
    Layout with = before;
    AddStation(with);
    Layout later = with;
    AddToEachList(later);
    EXPECT_FALSE(EndOf(before).mStation);
    EXPECT_TRUE(EndOf(with).mStation);
    ExpectGivesBack(with, before);
    ExpectGivesBack(later, before);
    ExpectGivesBack(later, with);
    // The station alone tells two ends apart.
    Layout without = with;
    without.mStation.reset();
    PhaseEnd end = EndOf(without);
    EXPECT_NE(end, EndOf(with));
    end.mStation = true;
    EXPECT_EQ(end, EndOf(with));
}
