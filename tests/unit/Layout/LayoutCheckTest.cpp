#include "Layout/LayoutCheck.hpp"

#include "ExampleLayout.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// The check finds every kind of mistake in a changed copy of the example Layout, names the right
// elements, and lets through what rounding to the grid leaves between elements that should meet.

using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::CheckOlderPhasesKept;
using CityGrammar::Detail::CornerLandKind;
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::kGridLimitGu;
using CityGrammar::Detail::kGridUnitsPerMetre;
using CityGrammar::Detail::kMaxBlockSquareM;
using CityGrammar::Detail::kMaxCrownRadiusM;
using CityGrammar::Detail::kMinCrownRadiusM;
using CityGrammar::Detail::kMinStreetFrontM;
using CityGrammar::Detail::kRoundingGu;
using CityGrammar::Detail::kStreetReachGu;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RoofType;
using CityGrammar::Detail::Street;
using ExampleLayout::AtM;
using ExampleLayout::Example;
using ExampleLayout::FootprintOn;
using ExampleLayout::RectangleM;

namespace {

constexpr BuildingPart kMain = BuildingPart::MainBuilding;

// What the check finds, as lines of text, so a failing test says what it found.
std::vector<std::string> Mistakes(const Layout& layout) {
    std::vector<std::string> lines;
    for (const LayoutMistake& mistake : CheckLayout(layout)) {
        lines.push_back(Describe(mistake));
    }
    return lines;
}

// A ring moved by whole grid units.
Ring Moved(Ring ring, std::int64_t eastGu, std::int64_t northGu) {
    for (GridPoint& point : ring) {
        point.mEast += eastGu;
        point.mNorth += northGu;
    }
    return ring;
}

// Takes the Footprints on `lot` out of the layout, for a test that moves the Lot away from them.
// None of the example's Footprints names one on lots 6 or 7 as its Main Building, and those that
// name one come after them, so the indices they name stay right.
void RemoveFootprintsOn(Layout& layout, std::uint32_t lot) {
    std::erase_if(layout.mFootprints,
                  [lot](const Footprint& footprint) { return footprint.mLot == lot; });
}

// The example with lot 4, which lies south of street 0 and east of street 1, moved away from both
// by `gapGu` grid units.
Layout WithLot4Away(std::int64_t gapGu) {
    Layout layout = Example();
    layout.mLots[4].mArea[0] = Moved(layout.mLots[4].mArea[0], gapGu, -gapGu);
    return layout;
}

// A slanted direction whose steps have a whole length in grid units, so a rectangle along it lies
// exactly on the grid. It runs north-east.
struct Slant {
    std::int64_t mEast = 0;
    std::int64_t mNorth = 0;
    std::int64_t mLength = 0;
};

constexpr Slant kSlant3To4{.mEast = 3, .mNorth = 4, .mLength = 5};
constexpr Slant kSlant5To12{.mEast = 5, .mNorth = 12, .mLength = 13};
constexpr Slant kSlant20To21{.mEast = 20, .mNorth = 21, .mLength = 29};

// The point `along` steps further along `slant` and `left` steps to the left of it.
GridPoint Step(const GridPoint& from, const Slant& slant, std::int64_t along, std::int64_t left) {
    return {.mEast = from.mEast + (along * slant.mEast) - (left * slant.mNorth),
            .mNorth = from.mNorth + (along * slant.mNorth) + (left * slant.mEast)};
}

// A rectangle along `slant` from its lowest corner, its sides in steps, as a canonical ring.
Ring SlantedRectangle(const GridPoint& lowest, const Slant& slant, std::int64_t along,
                      std::int64_t left) {
    return {lowest, Step(lowest, slant, along, 0), Step(lowest, slant, along, left),
            Step(lowest, slant, 0, left)};
}

// The example with a slanted street from the end of street 0, and lot 7 on its right, moved away
// from its land by `offset`: a gap of (east * slant.mNorth - north * slant.mEast) / slant.mLength
// grid units.
Layout WithLot7AlongASlantedStreet(const Slant& slant, std::int64_t frontSteps,
                                   const GridPoint& offset) {
    constexpr std::int64_t kStepsPerHalfWidth = kGridUnitsPerMetre;
    constexpr std::int64_t kStepsToLot = 5 * kGridUnitsPerMetre;
    constexpr std::int64_t kLotDepthSteps = 2 * kGridUnitsPerMetre;
    Layout layout = Example();
    const GridPoint from = layout.mStreets[0].mCentreLine.back();
    layout.mStreets.push_back({.mCentreLine = {from, Step(from, slant, 20 * kGridUnitsPerMetre, 0)},
                               .mHalfWidthGu = kStepsPerHalfWidth * slant.mLength,
                               .mIsMainStreet = false});
    GridPoint lowest = Step(from, slant, kStepsToLot, -kStepsPerHalfWidth - kLotDepthSteps);
    lowest.mEast += offset.mEast;
    lowest.mNorth += offset.mNorth;
    layout.mLots[7].mArea = {SlantedRectangle(lowest, slant, frontSteps, kLotDepthSteps)};
    RemoveFootprintsOn(layout, 7);
    return layout;
}

// The example with two more buildings, which share a slanted wall, on lot 8, a large Lot added
// north of the others. The right one, which is shorter, is moved by `offset`: into the left
// one by (north * slant.mEast - east * slant.mNorth) / slant.mLength grid units.
Layout WithNeighboursAlongASlantedWall(const Slant& slant, const GridPoint& offset) {
    constexpr std::int64_t kDepthSteps = 2 * kGridUnitsPerMetre;
    Layout layout = Example();
    // It reaches street 1 and street 2.
    layout.mLots.push_back({.mBlock = 2, .mArea = {RectangleM(6, 104, 500, 500)}});
    const GridPoint wall = AtM(300, 300);
    layout.mFootprints.push_back(
        FootprintOn(8, SlantedRectangle(wall, slant, 2 * kGridUnitsPerMetre, kDepthSteps), 2,
                    RoofType::Gabled, kMain));
    const GridPoint lowest = Step(wall, slant, kGridUnitsPerMetre / 2, -kDepthSteps);
    layout.mFootprints.push_back(
        FootprintOn(8,
                    Moved(SlantedRectangle(lowest, slant, kGridUnitsPerMetre, kDepthSteps),
                          offset.mEast, offset.mNorth),
                    2, RoofType::Gabled, kMain));
    return layout;
}

using Lines = std::vector<std::string>;

// A grid point given in metres, which needn't be whole.
GridPoint AtExactM(double eastM, double northM) {
    return {.mEast = MetresToGu(eastM), .mNorth = MetresToGu(northM)};
}

// A town of `blocksPerSide` by `blocksPerSide` square Blocks between streets 10 m wide, every 70 m
// along both axes. Each Block holds two rows of 7 Lots, each row along a street, and each Lot a
// building at its front that shares its walls with the neighbours in its row. The Lots are 60/7 m
// wide, so their corners are rounded to the grid.
Layout TerracedTown(int blocksPerSide) {
    constexpr double kSpacingM = 70.0;
    constexpr double kHalfWidthM = 5.0;
    constexpr int kLotsPerRow = 7;
    constexpr double kLotDepthM = 30.0;
    constexpr double kBuildingDepthM = 12.0;
    const double sideM = kSpacingM * blocksPerSide;
    Layout layout;
    layout.mPhases.push_back(CityGrammar::Detail::Phase{.mEra = "Gründerzeit"});
    layout.mDistricts.push_back({.mOutline = {{AtExactM(0, 0), AtExactM(sideM, 0),
                                               AtExactM(sideM, sideM), AtExactM(0, sideM)}},
                                 .mEra = "Gründerzeit",
                                 .mDistrictKind = "Tenements"});
    // Each street holds every point where it crosses another.
    for (int line = 0; line <= blocksPerSide; ++line) {
        Street eastWest{.mHalfWidthGu = MetresToGu(kHalfWidthM), .mIsMainStreet = false};
        Street southNorth = eastWest;
        for (int crossing = 0; crossing <= blocksPerSide; ++crossing) {
            eastWest.mCentreLine.push_back(AtExactM(kSpacingM * crossing, kSpacingM * line));
            southNorth.mCentreLine.push_back(AtExactM(kSpacingM * line, kSpacingM * crossing));
        }
        layout.mStreets.push_back(eastWest);
        layout.mStreets.push_back(southNorth);
    }
    const auto rectangle = [](double westM, double southM, double eastM, double northM) {
        return Ring{AtExactM(westM, southM), AtExactM(eastM, southM), AtExactM(eastM, northM),
                    AtExactM(westM, northM)};
    };
    for (int column = 0; column < blocksPerSide; ++column) {
        for (int row = 0; row < blocksPerSide; ++row) {
            const double westM = (kSpacingM * column) + kHalfWidthM;
            const double southM = (kSpacingM * row) + kHalfWidthM;
            const double eastM = (kSpacingM * (column + 1)) - kHalfWidthM;
            const double northM = (kSpacingM * (row + 1)) - kHalfWidthM;
            const auto block = static_cast<std::uint32_t>(layout.mBlocks.size());
            layout.mBlocks.push_back(
                Block{.mDistrict = 0, .mArea = {rectangle(westM, southM, eastM, northM)}});
            for (const bool south : {true, false}) {
                for (int each = 0; each < kLotsPerRow; ++each) {
                    const double lotWestM = westM + ((eastM - westM) * each / kLotsPerRow);
                    const double lotEastM = westM + ((eastM - westM) * (each + 1) / kLotsPerRow);
                    const double lotSouthM = south ? southM : northM - kLotDepthM;
                    const auto lot = static_cast<std::uint32_t>(layout.mLots.size());
                    layout.mLots.push_back(Lot{.mBlock = block,
                                               .mArea = {rectangle(lotWestM, lotSouthM, lotEastM,
                                                                   lotSouthM + kLotDepthM)}});
                    const double buildingSouthM = south ? southM : northM - kBuildingDepthM;
                    Footprint building = FootprintOn(lot,
                                                     rectangle(lotWestM, buildingSouthM, lotEastM,
                                                               buildingSouthM + kBuildingDepthM),
                                                     4, RoofType::Gabled, kMain);
                    building.mSharedWalls[ExampleLayout::kEastEdge] = each + 1 < kLotsPerRow;
                    building.mSharedWalls[ExampleLayout::kWestEdge] = each > 0;
                    layout.mFootprints.push_back(std::move(building));
                }
            }
        }
    }
    return layout;
}

// What CheckOlderPhasesKept finds, as lines of text.
std::vector<std::string> Changes(const Layout& before, const Layout& after) {
    std::vector<std::string> lines;
    for (const LayoutMistake& mistake : CheckOlderPhasesKept(before, after)) {
        lines.push_back(Describe(mistake));
    }
    return lines;
}

// The example with a shed of footprint 3, 1 m wide, that reaches `depthGu` grid units into the
// land of street 0. Lot 2 reaches 3 m into that land, so the shed stays on its Lot.
Layout WithAShedOnStreet0(std::int64_t depthGu) {
    Layout layout = Example();
    layout.mLots[2].mArea = {RectangleM(66, 3, 96, 40)};
    const std::int64_t southGu = MetresToGu(6.0) - depthGu;
    const std::int64_t westGu = MetresToGu(93.0);
    const std::int64_t eastGu = MetresToGu(94.0);
    layout.mFootprints.push_back(FootprintOn(2,
                                             {{.mEast = westGu, .mNorth = southGu},
                                              {.mEast = eastGu, .mNorth = southGu},
                                              AtM(94, 8),
                                              AtM(93, 8)},
                                             1, RoofType::Flat, BuildingPart::Shed, 3));
    return layout;
}

// The example with a shed of footprint 5, on lot 4 in District 1, from 70 to 71 m east and from 20
// to 10 m south. District 0, made by the older Phase, reaches `depthGu` grid units beyond 10 m
// south, so over the shed's width of 1 m it takes 1 m² for every kGridUnitsPerMetre grid units.
Layout WithAShedOnDistrict0(std::int64_t depthGu) {
    Layout layout = Example();
    const std::int64_t southGu = MetresToGu(-10.0) - depthGu;
    layout.mDistricts[0].mOutline = {{{.mEast = 0, .mNorth = southGu},
                                      {.mEast = MetresToGu(100.0), .mNorth = southGu},
                                      AtM(100, 100),
                                      AtM(0, 100)}};
    layout.mFootprints.push_back(
        FootprintOn(4, RectangleM(70, -20, 71, -10), 1, RoofType::Flat, BuildingPart::Shed, 5));
    return layout;
}

// The example with District 1 east of District 0 instead of around it, `gapGu` grid units away
// from it.
Layout WithDistrict1East(std::int64_t gapGu) {
    Layout layout = Example();
    const std::int64_t westGu = MetresToGu(100.0) + gapGu;
    layout.mDistricts[1].mOutline = {{{.mEast = westGu, .mNorth = 0},
                                      AtM(180, 0),
                                      AtM(180, 100),
                                      {.mEast = westGu, .mNorth = MetresToGu(100.0)}}};
    return layout;
}

// The example with a Phase 2 that makes a District, 100 m deep north of street 0, from `westM` to
// `eastM` east of it for each pair in `spans`, in that order. District 1 reaches 180 m east.
Layout WithPhase2Districts(const std::vector<std::pair<std::int64_t, std::int64_t>>& spans) {
    Layout layout = Example();
    layout.mPhases.push_back({.mEra = "Contemporary", .mRank = "small_town"});
    for (const auto& [westM, eastM] : spans) {
        layout.mDistricts.push_back({.mOutline = {RectangleM(westM, 0, eastM, 100)},
                                     .mEra = "Contemporary",
                                     .mDistrictKind = "Villas",
                                     .mPhase = 2});
    }
    return layout;
}

// The line that CheckLayout writes for District `index`, which is apart.
std::string Apart(int index) {
    return std::format("District {} isn't connected to the Districts of the earlier Phases", index);
}

// The example with block 5 added east of the Settlement, 250 m wide and 200 m deep, so 5 ha, and
// then `moreGu` grid units wider.
Layout WithA5HaBlock(std::int64_t moreGu, std::optional<AmenityKind> amenity) {
    Layout layout = Example();
    const std::int64_t eastGu = MetresToGu(450.0) + moreGu;
    layout.mBlocks.push_back({.mDistrict = 1,
                              .mArea = {{AtM(200, 0),
                                         {.mEast = eastGu, .mNorth = 0},
                                         {.mEast = eastGu, .mNorth = MetresToGu(200.0)},
                                         AtM(200, 200)}},
                              .mAmenity = amenity});
    return layout;
}

} // namespace

TEST(LayoutCheck, FindsNoMistakeInTheExampleOrAnEmptyLayout) {
    EXPECT_EQ(Mistakes(Example()), Lines{});
    EXPECT_EQ(Mistakes(Layout{}), Lines{});
}

TEST(LayoutCheck, FindsAnIndexOutsideItsList) {
    Layout layout = Example();
    layout.mFootprints[2].mLot = 99;
    layout.mLots[5].mBlock = 5;
    layout.mBlocks[1].mDistrict = 2;
    layout.mBlocks[2].mPartOf = 99;
    EXPECT_EQ(Mistakes(layout), (Lines{"Block 1 names District 2, which isn't in the Layout",
                                       "Block 2 names Block 99, which isn't in the Layout",
                                       "Lot 5 names Block 5, which isn't in the Layout",
                                       "Footprint 2 names Lot 99, which isn't in the Layout"}));
}

TEST(LayoutCheck, FindsAPointOutsideTheGridLimit) {
    Layout layout = Example();
    layout.mBlocks[2].mArea[0][1].mEast = kGridLimitGu + 1;
    EXPECT_EQ(Mistakes(layout), Lines{"Block 2 reaches beyond the grid limit"});
}

TEST(LayoutCheck, FindsAStreetWhoseLandReachesBeyondTheGridLimit) {
    Layout layout = Example();
    // The point itself is within the limit, but not the street's land around it.
    layout.mStreets[1].mCentreLine.back().mNorth = kGridLimitGu - MetresToGu(6.0);
    EXPECT_EQ(Mistakes(layout), Lines{"street 1 reaches beyond the grid limit"});
}

TEST(LayoutCheck, FindsARingThatIsNotSimple) {
    Layout layout = Example();
    // A bow tie: its second and fourth edges cross.
    std::swap(layout.mLots[3].mArea[0][2], layout.mLots[3].mArea[0][3]);
    EXPECT_EQ(Mistakes(layout), Lines{"Lot 3 has a ring that isn't simple"});
}

TEST(LayoutCheck, FindsRingsThatAreNotCanonical) {
    Layout layout = Example();
    // Footprint 3 starts at its second point, lot 2 runs clockwise, District 1 has its hole first,
    // Block 0 has no rings at all, and Block 3 a ring of two points.
    Ring& outline = layout.mFootprints[3].mOutline;
    std::rotate(outline.begin(), outline.begin() + 1, outline.end());
    std::reverse(layout.mLots[2].mArea[0].begin(), layout.mLots[2].mArea[0].end());
    std::swap(layout.mDistricts[1].mOutline[0], layout.mDistricts[1].mOutline[1]);
    layout.mBlocks[0].mArea.clear();
    layout.mBlocks[3].mArea[0].resize(2);
    EXPECT_EQ(Mistakes(layout), (Lines{"District 1 has rings that aren't canonical",
                                       "Block 0 has rings that aren't canonical",
                                       "Block 3 has rings that aren't canonical",
                                       "Lot 2 has rings that aren't canonical",
                                       "Footprint 3 has rings that aren't canonical"}));
}

TEST(LayoutCheck, FindsAStreetsMistakesInItsData) {
    Layout layout = Example();
    layout.mStreets[0].mCentreLine.resize(1);
    layout.mStreets[1].mCentreLine.insert(layout.mStreets[1].mCentreLine.begin() + 1,
                                          layout.mStreets[1].mCentreLine[1]);
    layout.mStreets[2].mHalfWidthGu = 0;
    EXPECT_EQ(Mistakes(layout), (Lines{"street 0 has a centre line of fewer than two points",
                                       "street 1 has a point twice in a row on its centre line",
                                       "street 2 has a half width of 0 or less"}));
}

TEST(LayoutCheck, FindsAFootprintsMistakesInItsData) {
    Layout layout = Example();
    layout.mFootprints[4].mStoreys = 0;
    layout.mFootprints[6].mSharedWalls.pop_back();
    EXPECT_EQ(Mistakes(layout), (Lines{"Footprint 4 has fewer than one storey",
                                       "Footprint 6 hasn't one shared-wall entry for each edge"}));
}

TEST(LayoutCheck, FindsAnIndexOutsideItsListInThePartsThatPlacementAdds) {
    Layout layout = Example();
    layout.mLots[2].mPartner = 8;
    layout.mFootprints[10].mMainBuilding = 13;
    layout.mOpenLand[0].mBlock = 5;
    layout.mOpenLand[1].mLot = 8;
    layout.mWalls[0].mBlock = 9;
    layout.mWalls[1].mLot = 99;
    EXPECT_EQ(Mistakes(layout), (Lines{"Lot 2 names Lot 8, which isn't in the Layout",
                                       "Footprint 10 names Footprint 13, which isn't in the Layout",
                                       "open land 0 names Block 5, which isn't in the Layout",
                                       "open land 1 names Lot 8, which isn't in the Layout",
                                       "wall line 0 names Block 9, which isn't in the Layout",
                                       "wall line 1 names Lot 99, which isn't in the Layout"}));
}

TEST(LayoutCheck, FindsADistrictWhosePhaseIsNotInTheLayout) {
    Layout layout = Example();
    layout.mDistricts[1].mPhase = 2;
    EXPECT_EQ(Mistakes(layout), Lines{"District 1 names Phase 2, which isn't in the Layout"});
}

TEST(LayoutCheck, FindsADistrictWhoseEraIsNotThatOfItsPhase) {
    Layout layout = Example();
    layout.mDistricts[1].mEra = "Pre-industrial";
    EXPECT_EQ(Mistakes(layout), Lines{"District 1 has another Era than Phase 1, which made it"});
}

TEST(LayoutCheck, FindsWaterWhoseRingIsNotSimpleOrNotCanonical) {
    Layout layout = Example();
    // A second pond, a bow tie whose second and fourth edges cross, and the first one clockwise.
    layout.mWater.push_back({RectangleM(110, -20, 120, -10)});
    std::swap(layout.mWater[1][0][2], layout.mWater[1][0][3]);
    std::reverse(layout.mWater[0][0].begin(), layout.mWater[0][0].end());
    EXPECT_EQ(Mistakes(layout), (Lines{"water 1 has a ring that isn't simple",
                                       "water 0 has rings that aren't canonical"}));
}

TEST(LayoutCheck, FindsCornerLandWhoseRingIsNotSimpleOrNotCanonical) {
    Layout layout = Example();
    // In the street south-west of Block 0: a bow tie, and a triangle clockwise.
    layout.mCornerLand.push_back(
        {.mKind = CornerLandKind::CutOff, .mArea = {{AtM(1, 1), AtM(5, 1), AtM(1, 5), AtM(5, 5)}}});
    layout.mCornerLand.push_back(
        {.mKind = CornerLandKind::SmallSquare, .mArea = {{AtM(1, 1), AtM(1, 5), AtM(5, 1)}}});
    EXPECT_EQ(Mistakes(layout), (Lines{"Corner land 0 has a ring that isn't simple",
                                       "Corner land 1 has rings that aren't canonical"}));
}

TEST(LayoutCheck, FindsATreeOrAFootpathWithAPointOutsideTheGridLimit) {
    Layout layout = Example();
    layout.mTrees[1].mPlace.mNorth = -kGridLimitGu - 1;
    layout.mFootpaths[0].mCentreLine[1].mEast = kGridLimitGu + 1;
    EXPECT_EQ(Mistakes(layout), (Lines{"tree 1 reaches beyond the grid limit",
                                       "footpath 0 reaches beyond the grid limit"}));
}

TEST(LayoutCheck, FindsACentreOutsideTheGridLimitAndLetsItsEdgePass) {
    Layout layout = Example();
    layout.mCentre = {.mEast = kGridLimitGu, .mNorth = -kGridLimitGu};
    EXPECT_EQ(Mistakes(layout), Lines{});

    layout.mCentre.mEast = kGridLimitGu + 1;
    EXPECT_EQ(Mistakes(layout), Lines{"the Centre reaches beyond the grid limit"});
}

TEST(LayoutCheck, LetsAFootpathReachTheGridLimitWithItsLand) {
    // Unlike a street's, a footpath's land needn't fit: no check of the geometry uses it.
    Layout layout = Example();
    layout.mFootpaths[0].mCentreLine[2].mEast = kGridLimitGu;
    EXPECT_EQ(Mistakes(layout), Lines{});
}

TEST(LayoutCheck, FindsAFootpathsMistakesInItsData) {
    Layout layout = Example();
    Path line = layout.mFootpaths[0].mCentreLine;
    layout.mFootpaths[0].mCentreLine.resize(1);
    line.insert(line.begin() + 1, line[1]);
    layout.mFootpaths.push_back({.mCentreLine = line, .mHalfWidthGu = 1});
    layout.mFootpaths.push_back({.mCentreLine = {AtM(110, -10), AtM(120, -10)}, .mHalfWidthGu = 0});
    layout.mFootpaths.push_back(
        {.mCentreLine = {AtM(110, -10), AtM(120, -10)}, .mHalfWidthGu = -1});
    EXPECT_EQ(Mistakes(layout), (Lines{"footpath 0 has a centre line of fewer than two points",
                                       "footpath 1 has a point twice in a row on its centre line",
                                       "footpath 2 has a half width of 0 or less",
                                       "footpath 3 has a half width of 0 or less"}));
}

TEST(LayoutCheck, FindsACrownRadiusOutsideItsRangeAndLetsItsEdgesPass) {
    Layout layout = Example();
    const std::int64_t minGu = MetresToGu(kMinCrownRadiusM);
    const std::int64_t maxGu = MetresToGu(kMaxCrownRadiusM);
    layout.mTrees[0].mCrownRadiusGu = minGu;
    layout.mTrees[1].mCrownRadiusGu = maxGu;
    EXPECT_EQ(Mistakes(layout), Lines{});

    layout.mTrees[0].mCrownRadiusGu = minGu - 1;
    layout.mTrees[1].mCrownRadiusGu = maxGu + 1;
    EXPECT_EQ(Mistakes(layout), (Lines{"tree 0 has a crown radius outside 1.6 to 3.4 m",
                                       "tree 1 has a crown radius outside 1.6 to 3.4 m"}));
}

TEST(LayoutCheck, FindsPartnersThatDoNotNameEachOther) {
    Layout layout = Example();
    // Lot 1 names lot 0 back, but lot 2 now names lot 1, which doesn't name it.
    layout.mLots[2].mPartner = 1;
    layout.mLots[3].mPartner = 3;
    EXPECT_EQ(Mistakes(layout), (Lines{"Lot 3 is its own partner",
                                       "Lot 2 names Lot 1 as its partner, which doesn't name it "
                                       "back"}));
}

TEST(LayoutCheck, FindsAMainBuildingThatBelongsToAnotherOrOneThatIsNot) {
    Layout layout = Example();
    // Footprint 3 is a Main Building, and footprint 2 a rear building.
    layout.mFootprints[3].mMainBuilding = 0;
    layout.mFootprints[11].mMainBuilding = 2;
    EXPECT_EQ(Mistakes(layout),
              (Lines{"Footprint 3 is a Main Building but names a Main Building it belongs to",
                     "Footprint 11 names Footprint 2 as its Main Building, which isn't one"}));
}

TEST(LayoutCheck, FindsWallFacesOrNeighboursEavesNotOnePerEdge) {
    Layout layout = Example();
    layout.mFootprints[1].mFaces.pop_back();
    layout.mFootprints[5].mNeighbourEavesGu.push_back(std::nullopt);
    EXPECT_EQ(Mistakes(layout), (Lines{"Footprint 1 hasn't one wall face for each edge",
                                       "Footprint 5 hasn't one neighbour's eaves entry for each "
                                       "edge"}));
}

TEST(LayoutCheck, FindsOpenLandWhoseRingsAreNotCanonical) {
    Layout layout = Example();
    Ring& ring = layout.mOpenLand[2].mArea[0];
    std::reverse(ring.begin(), ring.end());
    layout.mOpenLand[3].mArea.clear();
    EXPECT_EQ(Mistakes(layout), (Lines{"open land 2 has rings that aren't canonical",
                                       "open land 3 has rings that aren't canonical"}));
}

TEST(LayoutCheck, FindsAWallLineOfFewerThanTwoPoints) {
    Layout layout = Example();
    layout.mWalls[1].mLine.pop_back();
    layout.mWalls[0].mLine[0].mNorth = kGridLimitGu + 1;
    EXPECT_EQ(Mistakes(layout), (Lines{"wall line 0 reaches beyond the grid limit",
                                       "wall line 1 has fewer than two points"}));
}

TEST(LayoutCheck, FindsOpenLandOrAWallLineWhoseLotIsInAnotherBlock) {
    Layout layout = Example();
    ASSERT_GE(layout.mBlocks.size(), 2U);
    // Lot 0 is in Block 0, which the first open land and wall line name.
    ASSERT_EQ(layout.mLots[0].mBlock, 0U);
    layout.mOpenLand[0].mBlock = 1;
    layout.mOpenLand[0].mLot = 0;
    layout.mWalls[0].mBlock = 1;
    layout.mWalls[0].mLot = 0;
    EXPECT_EQ(Mistakes(layout), (Lines{"open land 0 names Lot 0, which isn't in its Block",
                                       "wall line 0 names Lot 0, which isn't in its Block"}));
}

TEST(LayoutCheck, ChecksNoGeometryWhenTheDataHasMistakes) {
    Layout layout = Example();
    layout.mFootprints[1].mOutline = layout.mFootprints[0].mOutline;
    layout.mStreets.pop_back();
    layout.mFootprints[7].mStoreys = 0;
    EXPECT_EQ(Mistakes(layout), Lines{"Footprint 7 has fewer than one storey"});
}

TEST(LayoutCheck, FindsBuildingsThatOverlapBy1Cm) {
    Layout layout = Example();
    // Footprint 1's west wall moves 1 cm into footprint 0, its neighbour.
    Ring& outline = layout.mFootprints[1].mOutline;
    outline[0].mEast -= MetresToGu(0.01);
    outline[3].mEast -= MetresToGu(0.01);
    // It reaches into lot 0 as well.
    EXPECT_EQ(Mistakes(layout),
              (Lines{"Footprint 0 and Footprint 1 overlap", "Footprint 1 reaches outside Lot 1"}));
}

TEST(LayoutCheck, LetsNeighboursOverlapByFourGridUnitsAlongAStraightWall) {
    // Footprint 1's west wall moves into footprint 0, its neighbour.
    const auto overlapping = [](std::int64_t overlapGu) {
        Layout layout = Example();
        Ring& outline = layout.mFootprints[1].mOutline;
        outline[0].mEast -= overlapGu;
        outline[3].mEast -= overlapGu;
        return layout;
    };
    // Shrinking takes kRoundingGu from both sides of the overlap.
    EXPECT_EQ(Mistakes(overlapping(2 * kRoundingGu)), Lines{});
    // The wall reaches into lot 0 by as much, and FootprintOutsideLot has the same limit.
    EXPECT_EQ(Mistakes(overlapping((2 * kRoundingGu) + 1)),
              (Lines{"Footprint 0 and Footprint 1 overlap", "Footprint 1 reaches outside Lot 1"}));
}

TEST(LayoutCheck, MovesTheLimitOfAnOverlapWithTheSlantOfTheWall) {
    const Lines overlap{"Footprint 13 and Footprint 14 overlap"};
    // 25/5 and 26/5 grid units.
    EXPECT_EQ(Mistakes(WithNeighboursAlongASlantedWall(kSlant3To4, {-4, 3})), Lines{});
    EXPECT_EQ(Mistakes(WithNeighboursAlongASlantedWall(kSlant3To4, {-5, 2})), overlap);
    // 84/29 and 85/29 grid units.
    EXPECT_EQ(Mistakes(WithNeighboursAlongASlantedWall(kSlant20To21, {-4, 0})), Lines{});
    EXPECT_EQ(Mistakes(WithNeighboursAlongASlantedWall(kSlant20To21, {-5, -1})), overlap);
}

TEST(LayoutCheck, FindsABuildingInsideAnother) {
    Layout layout = Example();
    layout.mFootprints.push_back(
        FootprintOn(5, RectangleM(115, 15, 125, 25), 1, RoofType::Flat, BuildingPart::Shed, 6));
    EXPECT_EQ(Mistakes(layout), Lines{"Footprint 6 and Footprint 13 overlap"});
}

TEST(LayoutCheck, LetsNeighboursOverlapByRoundingAlongASlantedWall) {
    // Two neighbours on lot 3 share a slanted wall from (20, 50) to (23, 68), and the east one is
    // deeper. The west one's north-east corner lies on the wall at 21.83 m east, which isn't on the
    // grid: rounded the wrong way, 1 grid unit into its neighbour.
    // Footprint 4 moves to the far corner of lot 3, out of their way.
    Layout layout = Example();
    layout.mFootprints[4].mOutline = RectangleM(80, 80, 90, 90);
    const GridPoint wallCorner{.mEast = AtM(20, 0).mEast + ((MetresToGu(3.0) * 11) / 18) + 1,
                               .mNorth = AtM(0, 61).mNorth};
    Footprint west = FootprintOn(3, {AtM(8, 50), AtM(20, 50), wallCorner, AtM(8, 61)}, 2,
                                 RoofType::Gabled, kMain);
    west.mSharedWalls[1] = true;
    Footprint east = FootprintOn(3, {AtM(20, 50), AtM(34, 50), AtM(34, 68), AtM(23, 68)}, 3,
                                 RoofType::Gabled, kMain);
    east.mSharedWalls[3] = true;
    layout.mFootprints.push_back(west);
    layout.mFootprints.push_back(east);
    EXPECT_EQ(Mistakes(layout), Lines{});

    // 1 cm further east, the overlap counts.
    layout.mFootprints[layout.mFootprints.size() - 2].mOutline[2].mEast += MetresToGu(0.01);
    EXPECT_EQ(Mistakes(layout), Lines{"Footprint 13 and Footprint 14 overlap"});
}

TEST(LayoutCheck, LetsAFootprintReachFourGridUnitsOutsideItsLotAlongAStraightWall) {
    // Footprint 0's west wall, on the edge of lot 0, moves west, out of the Lot.
    const auto reaching = [](std::int64_t outsideGu) {
        Layout layout = Example();
        Ring& outline = layout.mFootprints[0].mOutline;
        outline[0].mEast -= outsideGu;
        outline[3].mEast -= outsideGu;
        return layout;
    };
    // Shrinking takes kRoundingGu from both sides of the part outside.
    EXPECT_EQ(Mistakes(reaching(2 * kRoundingGu)), Lines{});
    EXPECT_EQ(Mistakes(reaching((2 * kRoundingGu) + 1)),
              Lines{"Footprint 0 reaches outside Lot 0"});
}

TEST(LayoutCheck, FindsAFootprintOnAnotherLotThanItsOwn) {
    Layout layout = Example();
    layout.mFootprints[3].mLot = 0;
    EXPECT_EQ(Mistakes(layout), Lines{"Footprint 3 reaches outside Lot 0"});
}

TEST(LayoutCheck, LetsALotLieTwoGridUnitsAwayFromItsStreet) {
    EXPECT_EQ(Mistakes(WithLot4Away(kRoundingGu)), Lines{});
}

TEST(LayoutCheck, FindsALotFourGridUnitsAwayFromItsStreet) {
    EXPECT_EQ(Mistakes(WithLot4Away(kStreetReachGu - 1)), Lines{});
    EXPECT_EQ(Mistakes(WithLot4Away(kStreetReachGu)), Lines{"Lot 4 doesn't reach a street"});
}

// A churchyard on a green: the Lot of an Amenity that takes the whole Block of an Amenity is
// reached across the land around it. Without either Amenity, the Lot has to reach a street.
TEST(LayoutCheck, LetsTheLotOfAnAmenityThatTakesItsWholeBlockLieAwayFromTheStreets) {
    Layout layout = WithLot4Away(MetresToGu(0.1));
    Block& block = layout.mBlocks[layout.mLots[4].mBlock];
    block.mArea = layout.mLots[4].mArea;
    layout.mLots[4].mAmenity = AmenityKind::Church;
    EXPECT_EQ(Mistakes(layout), Lines{"Lot 4 doesn't reach a street"});
    block.mAmenity = AmenityKind::Church;
    EXPECT_EQ(Mistakes(layout), Lines{});
    layout.mLots[4].mAmenity.reset();
    EXPECT_EQ(Mistakes(layout), Lines{"Lot 4 doesn't reach a street"});
}

// A town hall takes only a part of its market square, so it has to stand at a street.
TEST(LayoutCheck, FindsATownHallAwayFromTheStreetsOnItsMarketSquare) {
    const auto withTownHall = [](std::int64_t gapGu) {
        Layout layout = WithLot4Away(gapGu);
        layout.mLots[4].mAmenity = AmenityKind::TownHall;
        layout.mBlocks[layout.mLots[4].mBlock].mAmenity = AmenityKind::MarketSquare;
        return layout;
    };
    EXPECT_EQ(Mistakes(withTownHall(kStreetReachGu - 1)), Lines{});
    EXPECT_EQ(Mistakes(withTownHall(kStreetReachGu)), Lines{"Lot 4 doesn't reach a street"});
}

TEST(LayoutCheck, MovesTheLimitOfAGapWithTheSlantOfTheStreet) {
    constexpr std::int64_t kFrontSteps = 5 * kGridUnitsPerMetre;
    const Lines away{"Lot 7 doesn't reach a street"};
    // 18/5 and 19/5 grid units.
    EXPECT_EQ(Mistakes(WithLot7AlongASlantedStreet(kSlant3To4, kFrontSteps, {3, -2})), Lines{});
    EXPECT_EQ(Mistakes(WithLot7AlongASlantedStreet(kSlant3To4, kFrontSteps, {4, -1})), away);
    // 43/13 and 44/13 grid units.
    EXPECT_EQ(Mistakes(WithLot7AlongASlantedStreet(kSlant5To12, kFrontSteps, {4, 1})), Lines{});
    EXPECT_EQ(Mistakes(WithLot7AlongASlantedStreet(kSlant5To12, kFrontSteps, {2, -4})), away);
}

TEST(LayoutCheck, FindsALot10CmAwayFromItsStreet) {
    EXPECT_EQ(Mistakes(WithLot4Away(MetresToGu(0.1))), Lines{"Lot 4 doesn't reach a street"});
}

TEST(LayoutCheck, FindsALotThatTouchesTheLandOfTheStreetsOnlyAtACorner) {
    Layout layout = Example();
    // Street 0 ends at 180 m east, and its land at 6 m north: the Lot touches its corner.
    layout.mLots[6].mArea = {RectangleM(180, 6, 200, 26)};
    // A Lot rotated by 45°, whose lowest corner touches the side of street 0's land.
    layout.mLots[7].mArea = {{AtM(-40, 6), AtM(-30, 16), AtM(-40, 26), AtM(-50, 16)}};
    RemoveFootprintsOn(layout, 7);
    RemoveFootprintsOn(layout, 6);
    EXPECT_EQ(Mistakes(layout),
              (Lines{"Lot 6 doesn't reach a street", "Lot 7 doesn't reach a street"}));
}

TEST(LayoutCheck, WantsAFrontOf1MAlongTheLandOfTheStreets) {
    // Lot 7 becomes a strip west of street 1's land, which it touches along its east edge.
    const auto withFront = [](std::int64_t frontGu) {
        Layout layout = Example();
        const GridPoint southEast = AtM(-6, 20);
        const GridPoint northEast{.mEast = southEast.mEast, .mNorth = southEast.mNorth + frontGu};
        layout.mLots[7].mArea = {{AtM(-40, 20),
                                  southEast,
                                  northEast,
                                  {.mEast = AtM(-40, 0).mEast, .mNorth = northEast.mNorth}}};
        RemoveFootprintsOn(layout, 7);
        return layout;
    };
    // The estimate of the front adds the reach, so the limit lies that much below 1 m.
    const std::int64_t shortestGu = MetresToGu(kMinStreetFrontM) - kStreetReachGu;
    EXPECT_EQ(Mistakes(withFront(shortestGu)), Lines{});
    EXPECT_EQ(Mistakes(withFront(shortestGu - 1)), Lines{"Lot 7 doesn't reach a street"});
}

TEST(LayoutCheck, WantsAFrontOf1MAlongTheLandOfASlantedStreet) {
    // 1020 and 1015 grid units.
    EXPECT_EQ(Mistakes(WithLot7AlongASlantedStreet(kSlant3To4, 204, {})), Lines{});
    EXPECT_EQ(Mistakes(WithLot7AlongASlantedStreet(kSlant3To4, 203, {})),
              Lines{"Lot 7 doesn't reach a street"});
}

TEST(LayoutCheck, FindsTwoStreetNetsWithoutAConnection) {
    Layout layout = Example();
    // Streets 3 and 4 meet at a corner, north-west of the others and apart from them.
    layout.mStreets.push_back({.mCentreLine = {AtM(-80, 160), AtM(-30, 160)},
                               .mHalfWidthGu = MetresToGu(4.0),
                               .mIsMainStreet = false});
    layout.mStreets.push_back({.mCentreLine = {AtM(-30, 160), AtM(-30, 120)},
                               .mHalfWidthGu = MetresToGu(4.0),
                               .mIsMainStreet = false});
    EXPECT_EQ(Mistakes(layout), Lines{"street 3 has no connection to street 0"});
}

TEST(LayoutCheck, FindsStreetsThatMeetWithoutASharedPoint) {
    Layout layout = Example();
    // Street 3 ends on street 0's centre line, at a point street 0 doesn't hold.
    layout.mStreets.push_back({.mCentreLine = {AtM(50, -60), AtM(50, 0)},
                               .mHalfWidthGu = MetresToGu(4.0),
                               .mIsMainStreet = false});
    // Street 4 holds the point where it crosses street 2, but street 2 doesn't.
    layout.mStreets.push_back({.mCentreLine = {AtM(100, 50), AtM(140, 50)},
                               .mHalfWidthGu = MetresToGu(4.0),
                               .mIsMainStreet = false});
    // Both cut through Blocks, which this check doesn't look at.
    EXPECT_EQ(Mistakes(layout), (Lines{"street 3 has no connection to street 0",
                                       "street 4 has no connection to street 0",
                                       "street 0 and street 3 meet without a shared point",
                                       "street 2 and street 4 meet without a shared point"}));
}

TEST(LayoutCheck, FindsStreetsThatCrossOrRunAlongEachOther) {
    Layout layout = Example();
    // Street 3 starts on street 1 and crosses street 2, both between their points. Street 4 starts
    // at a point streets 0 and 2 hold, then runs along street 0.
    layout.mStreets.push_back({.mCentreLine = {AtM(0, 50), AtM(140, 50)},
                               .mHalfWidthGu = MetresToGu(4.0),
                               .mIsMainStreet = false});
    layout.mStreets.push_back({.mCentreLine = {AtM(100, 0), AtM(120, 0)},
                               .mHalfWidthGu = MetresToGu(4.0),
                               .mIsMainStreet = false});
    EXPECT_EQ(Mistakes(layout),
              (Lines{"street 3 has no connection to street 0",
                     "street 0 and street 4 meet without a shared point",
                     "street 1 and street 3 meet without a shared point",
                     "street 2 and street 3 meet without a shared point",
                     "Footprint 4 covers more than 1 m² of the land of the streets"}));
}

TEST(LayoutCheck, FindsCornerLandThatOverlapsABlockAndCountsItAsLandOfTheStreets) {
    Layout layout = Example();
    // In the street south-west of Block 0, and then cut off its corner, under a building.
    layout.mCornerLand.push_back(
        {.mKind = CornerLandKind::CutOff, .mArea = {{AtM(1, 1), AtM(5, 1), AtM(1, 5)}}});
    EXPECT_EQ(Mistakes(layout), Lines{});
    layout.mCornerLand.push_back(
        {.mKind = CornerLandKind::CutOff, .mArea = {{AtM(6, 6), AtM(16, 6), AtM(6, 16)}}});
    EXPECT_EQ(Mistakes(layout),
              (Lines{"Footprint 0 covers more than 1 m² of the land of the streets",
                     "Corner land 1 and Block 0 overlap"}));
}

TEST(LayoutCheck, LetsCornerLandOverlapABlockByFourGridUnitsAlongAStraightEdge) {
    // Along the south edge of Block 1, in the street, then moved north into the Block.
    for (const std::int64_t intoGu : {0, 4, 5}) {
        SCOPED_TRACE(intoGu);
        Layout layout = Example();
        Ring land = RectangleM(20, -62, 30, -60);
        for (GridPoint& point : land) {
            point.mNorth += intoGu;
        }
        layout.mCornerLand.push_back({.mKind = CornerLandKind::CutOff, .mArea = {land}});
        const Lines expected = intoGu < 5 ? Lines{} : Lines{"Corner land 0 and Block 1 overlap"};
        EXPECT_EQ(Mistakes(layout), expected);
    }
}

TEST(LayoutCheck, ReportsItsMistakesInTheSameOrderWhateverTheOrderOfFinding) {
    Layout layout = Example();
    layout.mFootprints[8].mStoreys = 0;
    layout.mFootprints[0].mStoreys = 0;
    layout.mLots[0].mBlock = 7;
    const std::vector<LayoutMistake> found = CheckLayout(layout);
    ASSERT_EQ(found.size(), 3U);
    EXPECT_EQ(Describe(found[0]), "Lot 0 names Block 7, which isn't in the Layout");
    EXPECT_EQ(Describe(found[1]), "Footprint 0 has fewer than one storey");
    EXPECT_EQ(Describe(found[2]), "Footprint 8 has fewer than one storey");
    EXPECT_EQ(CheckLayout(layout), found);
}

TEST(LayoutCheck, LetsABuildingCover1SquareMetreOfAStreetButNoMore) {
    const Lines onStreet{"Footprint 13 covers more than 1 m² of the land of the streets"};
    // Exactly 1 m², and 1 m² and a grid unit wide strip more.
    EXPECT_EQ(Mistakes(WithAShedOnStreet0(kGridUnitsPerMetre)), Lines{});
    EXPECT_EQ(Mistakes(WithAShedOnStreet0(kGridUnitsPerMetre + 1)), onStreet);
    // 0.9 and 1.1 m², each rounded to the grid.
    EXPECT_EQ(Mistakes(WithAShedOnStreet0(MetresToGu(0.9))), Lines{});
    EXPECT_EQ(Mistakes(WithAShedOnStreet0(MetresToGu(1.1))), onStreet);
}

TEST(LayoutCheck, FindsABuildingInTheMiddleOfAStreet) {
    Layout layout = Example();
    layout.mLots[2].mArea = {RectangleM(66, -4, 96, 40)};
    layout.mFootprints.push_back(
        FootprintOn(2, RectangleM(70, -3, 80, 3), 1, RoofType::Flat, BuildingPart::Shed, 3));
    EXPECT_EQ(Mistakes(layout),
              Lines{"Footprint 13 covers more than 1 m² of the land of the streets"});
}

TEST(LayoutCheck, LetsABuildingCover1SquareMetreOfAnOlderPhasesLandButNoMore) {
    const Lines onOlderLand{"Footprint 13 covers more than 1 m² of District 0, which is older"};
    EXPECT_EQ(Mistakes(WithAShedOnDistrict0(kGridUnitsPerMetre)), Lines{});
    EXPECT_EQ(Mistakes(WithAShedOnDistrict0(kGridUnitsPerMetre + 1)), onOlderLand);
    EXPECT_EQ(Mistakes(WithAShedOnDistrict0(MetresToGu(0.9))), Lines{});
    EXPECT_EQ(Mistakes(WithAShedOnDistrict0(MetresToGu(1.1))), onOlderLand);
}

TEST(LayoutCheck, LetsABuildingStandOnTheLandOfANewerPhase) {
    // Phase 1 makes District 0 instead, so the shed of District 1 stands on newer land.
    Layout layout = WithAShedOnDistrict0(MetresToGu(5.0));
    std::swap(layout.mDistricts[0].mPhase, layout.mDistricts[1].mPhase);
    std::swap(layout.mDistricts[0].mEra, layout.mDistricts[1].mEra);
    EXPECT_EQ(Mistakes(layout), Lines{});
}

TEST(LayoutCheck, FindsLotsThatOverlapAndLetsThemOverlapByFourGridUnits) {
    // Lot 1's west edge moves into lot 0, its neighbour, and leaves footprint 1 on it.
    const auto overlapping = [](std::int64_t overlapGu) {
        Layout layout = Example();
        Ring& area = layout.mLots[1].mArea[0];
        area[0].mEast -= overlapGu;
        area[3].mEast -= overlapGu;
        return layout;
    };
    EXPECT_EQ(Mistakes(overlapping(2 * kRoundingGu)), Lines{});
    EXPECT_EQ(Mistakes(overlapping((2 * kRoundingGu) + 1)), Lines{"Lot 0 and Lot 1 overlap"});
    EXPECT_EQ(Mistakes(overlapping(MetresToGu(10.0))), Lines{"Lot 0 and Lot 1 overlap"});
}

TEST(LayoutCheck, FindsBlocksThatOverlapAndLetsThemOverlapByFourGridUnits) {
    // Block 1's east edge moves across street 0 to block 4, the green, and into it.
    const auto overlapping = [](std::int64_t overlapGu) {
        Layout layout = Example();
        Ring& area = layout.mBlocks[1].mArea[0];
        area[1].mEast = MetresToGu(104.0) + overlapGu;
        area[2].mEast = MetresToGu(104.0) + overlapGu;
        return layout;
    };
    EXPECT_EQ(Mistakes(overlapping(2 * kRoundingGu)), Lines{});
    EXPECT_EQ(Mistakes(overlapping((2 * kRoundingGu) + 1)), Lines{"Block 1 and Block 4 overlap"});
}

TEST(LayoutCheck, LetsADistrictTouchAnEarlierPhaseUpToTwoGridUnitsAway) {
    EXPECT_EQ(Mistakes(WithDistrict1East(0)), Lines{});
    EXPECT_EQ(Mistakes(WithDistrict1East(kRoundingGu)), Lines{});
    EXPECT_EQ(Mistakes(WithDistrict1East(kRoundingGu + 1)),
              Lines{"District 1 isn't connected to the Districts of the earlier Phases"});
    EXPECT_EQ(Mistakes(WithDistrict1East(MetresToGu(50.0))),
              Lines{"District 1 isn't connected to the Districts of the earlier Phases"});
}

TEST(LayoutCheck, LetsADistrictTouchAnEarlierPhaseAtAPoint) {
    Layout layout = Example();
    layout.mDistricts[1].mOutline = {RectangleM(100, 100, 180, 180)};
    EXPECT_EQ(Mistakes(layout), Lines{});
    // Moved 3 grid units north-east, it doesn't touch any more.
    layout.mDistricts[1].mOutline[0] = Moved(layout.mDistricts[1].mOutline[0], 3, 3);
    EXPECT_EQ(Mistakes(layout),
              Lines{"District 1 isn't connected to the Districts of the earlier Phases"});
}

TEST(LayoutCheck, LetsADistrictReachAnEarlierPhaseThroughOneOtherOfItsPhase) {
    // District 2 touches District 1, and District 3 only District 2.
    EXPECT_EQ(Mistakes(WithPhase2Districts({{180, 260}, {260, 340}})), Lines{});
    EXPECT_EQ(Mistakes(WithPhase2Districts({{260, 340}, {180, 260}})), Lines{});
}

TEST(LayoutCheck, LetsADistrictReachAnEarlierPhaseThroughTwoOthersOfItsPhaseInAnyOrder) {
    // Only the District from 180 m east touches District 1, and the others lie in a row beyond.
    std::vector<std::pair<std::int64_t, std::int64_t>> spans{{180, 260}, {260, 340}, {340, 420}};
    int orders = 0;
    do {
        EXPECT_EQ(Mistakes(WithPhase2Districts(spans)), Lines{});
        ++orders;
    } while (std::ranges::next_permutation(spans).found);
    EXPECT_EQ(orders, 6);
}

TEST(LayoutCheck, FindsOnlyTheDistrictOfAPhaseThatLiesApart) {
    // District 2 touches District 1, and District 3 lies 40 m beyond it.
    EXPECT_EQ(Mistakes(WithPhase2Districts({{180, 260}, {300, 380}})), Lines{Apart(3)});
    EXPECT_EQ(Mistakes(WithPhase2Districts({{300, 380}, {180, 260}})), Lines{Apart(2)});
}

TEST(LayoutCheck, FindsDistrictsThatTouchEachOtherButNothingOlder) {
    EXPECT_EQ(Mistakes(WithPhase2Districts({{300, 380}, {380, 460}})), (Lines{Apart(2), Apart(3)}));
}

TEST(LayoutCheck, FindsADistrictThatOnlyALaterPhaseConnects) {
    // District 2, of Phase 2, lies 80 m east of District 1. District 3, of Phase 3, fills the gap.
    Layout layout = WithPhase2Districts({{260, 340}});
    layout.mPhases.push_back({.mEra = "Contemporary", .mRank = "middle_sized_town"});
    layout.mDistricts.push_back({.mOutline = {RectangleM(180, 0, 260, 100)},
                                 .mEra = "Contemporary",
                                 .mDistrictKind = "Villas",
                                 .mPhase = 3});
    EXPECT_EQ(Mistakes(layout), Lines{Apart(2)});
}

TEST(LayoutCheck, LetsTwoDistrictsOfAPhaseTouchUpToTwoGridUnitsApart) {
    // District 2 touches District 1, and District 3's west edge moves `gapGu` east of District 2.
    const auto apart = [](std::int64_t gapGu) {
        Layout layout = WithPhase2Districts({{180, 260}, {260, 340}});
        Ring& outline = layout.mDistricts[3].mOutline[0];
        for (GridPoint& point : outline) {
            if (point.mEast == MetresToGu(260.0)) {
                point.mEast += gapGu;
            }
        }
        return layout;
    };
    EXPECT_EQ(Mistakes(apart(0)), Lines{});
    EXPECT_EQ(Mistakes(apart(kRoundingGu)), Lines{});
    EXPECT_EQ(Mistakes(apart(kRoundingGu + 1)), Lines{Apart(3)});
}

TEST(LayoutCheck, LetsTheFirstPhaseStandAlone) {
    // Only District 0 stays, made by Phase 0.
    Layout layout = Example();
    layout.mPhases.pop_back();
    layout.mDistricts.pop_back();
    for (Block& block : layout.mBlocks) {
        block.mDistrict = 0;
    }
    EXPECT_EQ(Mistakes(layout), Lines{});
}

TEST(LayoutCheck, FindsAPhaseWithoutADistrict) {
    Layout layout = Example();
    layout.mPhases.push_back({.mEra = "Contemporary", .mRank = "small_town"});
    EXPECT_EQ(Mistakes(layout), Lines{"Phase 2 has no District"});
}

TEST(LayoutCheck, LetsABlockBe5HaButNoMore) {
    const std::string tooLarge = std::format("Block 5 is larger than {} m²", kMaxBlockSquareM);
    EXPECT_EQ(Mistakes(WithA5HaBlock(0, std::nullopt)), Lines{});
    EXPECT_EQ(Mistakes(WithA5HaBlock(1, std::nullopt)), Lines{tooLarge});
    // A Block with an Amenity too.
    EXPECT_EQ(Mistakes(WithA5HaBlock(0, AmenityKind::Green)), Lines{});
    EXPECT_EQ(Mistakes(WithA5HaBlock(1, AmenityKind::Green)), Lines{tooLarge});
}

TEST(LayoutCheck, CountsTheHolesOfABlockAgainstItsSize) {
    // 10 m² larger than 5 ha, less a hole of 100 m².
    Layout layout = WithA5HaBlock(MetresToGu(10.0 / 200.0), std::nullopt);
    EXPECT_EQ(Mistakes(layout), Lines{"Block 5 is larger than 50000 m²"});
    layout.mBlocks[5].mArea.push_back(ExampleLayout::RectangleHoleM(300, 100, 310, 110));
    EXPECT_EQ(Mistakes(layout), Lines{});
}

TEST(OlderPhasesKept, FindsNothingWhenALaterPhaseOnlyAddsAtTheEnds) {
    const Layout before = Example();
    Layout after = before;
    after.mPhases.push_back({.mEra = "Contemporary", .mRank = "middle_sized_town"});
    after.mDistricts.push_back({.mOutline = {RectangleM(180, -80, 300, 180)},
                                .mEra = "Contemporary",
                                .mDistrictKind = "Apartments",
                                .mPhase = 2});
    after.mStreets.push_back({.mCentreLine = {AtM(180, 0), AtM(300, 0)},
                              .mHalfWidthGu = MetresToGu(5.0),
                              .mIsMainStreet = false});
    after.mBlocks.push_back({.mDistrict = 2, .mArea = {RectangleM(190, 10, 290, 90)}});
    after.mLots.push_back({.mBlock = 5, .mArea = {RectangleM(190, 10, 290, 90)}});
    after.mTrees.push_back(after.mTrees.front());
    EXPECT_EQ(Changes(before, after), Lines{});
    EXPECT_EQ(Changes(before, before), Lines{});
}

TEST(OlderPhasesKept, FindsAChangedElementInEveryList) {
    const Layout before = Example();
    Layout after = before;
    after.mDistricts[1].mDistrictKind = "Tenements";
    after.mStreets[2].mHalfWidthGu += 1;
    after.mBlocks[3].mArea[0][0].mEast += 1;
    after.mLots[0].mPartner.reset();
    after.mLots[1].mPartner.reset();
    after.mFootprints[3].mStoreys = 4;
    after.mOpenLand[2].mKind = CityGrammar::Detail::OpenLandKind::Green;
    after.mWalls[1].mLine.back().mEast += 1;
    after.mPhases[0].mRank = "small_town";
    after.mTrees[1].mModel = CityGrammar::Detail::TreeModel::Dark;
    after.mFootpaths[0].mHalfWidthGu += 1;
    after.mWater[0][0][0].mNorth -= 1;
    after.mCentre = AtM(0, 100);
    EXPECT_EQ(Changes(before, after),
              (Lines{"District 1 has changed", "street 2 has changed", "Block 3 has changed",
                     "Lot 0 has changed", "Lot 1 has changed", "Footprint 3 has changed",
                     "open land 2 has changed", "wall line 1 has changed", "Phase 0 has changed",
                     "tree 1 has changed", "footpath 0 has changed", "water 0 has changed",
                     "the Centre has changed"}));
}

TEST(OlderPhasesKept, FindsChangedAndMissingCornerLand) {
    Layout before = Example();
    before.mCornerLand.push_back(
        {.mKind = CornerLandKind::CutOff, .mArea = {{AtM(1, 1), AtM(5, 1), AtM(1, 5)}}});
    before.mCornerLand.push_back(before.mCornerLand.front());
    Layout after = before;
    after.mCornerLand[0].mKind = CornerLandKind::SmallSquare;
    after.mCornerLand.pop_back();
    EXPECT_EQ(Changes(before, after),
              (Lines{"Corner land 0 has changed", "Corner land 1 is missing"}));
    // Corner land that a later Phase adds is no mistake.
    after = before;
    after.mCornerLand.push_back(after.mCornerLand.front());
    EXPECT_EQ(Changes(before, after), Lines{});
}

TEST(OlderPhasesKept, FindsMissingElements) {
    const Layout before = Example();
    Layout after = before;
    after.mPhases.pop_back();
    after.mTrees.erase(after.mTrees.begin());
    after.mFootprints.clear();
    // The trees that moved up an index aren't the ones that were there.
    Lines expected{"tree 0 has changed", "tree 1 has changed"};
    for (std::size_t i = 0; i < before.mFootprints.size(); ++i) {
        expected.push_back(std::format("Footprint {} is missing", i));
    }
    expected.emplace_back("Phase 1 is missing");
    expected.emplace_back("tree 2 is missing");
    EXPECT_EQ(Changes(before, after), expected);
}

TEST(LayoutCheck, FindsNoMistakeInATownOfMoreThan5000Buildings) {
    // The pull request that added the check says how long it takes; no test depends on the time.
    const Layout town = TerracedTown(19);
    ASSERT_GE(town.mFootprints.size(), 5000U);
    EXPECT_EQ(Mistakes(town), Lines{});

    // A building at the far end of the town, 1 cm deeper into the neighbour on its west.
    Layout overlapping = town;
    const std::size_t last = overlapping.mFootprints.size() - 1;
    overlapping.mFootprints[last].mOutline[0].mEast -= MetresToGu(0.01);
    overlapping.mFootprints[last].mOutline[3].mEast -= MetresToGu(0.01);
    EXPECT_EQ(Mistakes(overlapping),
              (Lines{std::format("Footprint {} and Footprint {} overlap", last - 1, last),
                     std::format("Footprint {} reaches outside Lot {}", last, last)}));
}
