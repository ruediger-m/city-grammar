#include "Layout/Passages.hpp"

#include "ExampleLayout.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/LayoutHash.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The river and the railway in a Layout made by hand: how they look by the Rank, where streets
// cross them, how the check finds what stands on their land, and how the hash and the check of
// older Phases see them.

using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::CheckOlderPhasesKept;
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::FindPassages;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::HashLayout;
using CityGrammar::Detail::kEmbankmentWidthM;
using CityGrammar::Detail::kMaxBlockOnLinesSquareM;
using CityGrammar::Detail::kRailwayOnGroundWidthM;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::LineKind;
using CityGrammar::Detail::LinesLook;
using CityGrammar::Detail::LookOfLines;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Passage;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::Railway;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::River;
using CityGrammar::Detail::Street;
using ExampleLayout::AtM;
using ExampleLayout::Example;
using ExampleLayout::RectangleM;

namespace {

// The water of the rivers made here, and their Bank on each side, in metres.
constexpr double kWaterWidthM = 20.0;
constexpr double kBankM = 34.0;

// The region within `halfWidthM` of `line`, with mitred corners and flat ends.
Rings Widened(const Path& line, double halfWidthM) {
    const std::optional<Rings> widened = CityGrammar::Detail::WidenPaths(
        std::span<const Path>(&line, 1), MetresToGu(halfWidthM),
        CityGrammar::Detail::OffsetJoin::Mitre, CityGrammar::Detail::PathCap::Butt);
    EXPECT_TRUE(widened.has_value());
    return widened.value_or(Rings{});
}

// A river along `line`, with kWaterWidthM of water and kBankM of Bank on each side.
River RiverAlong(const Path& line) {
    return {.mCentreLine = line,
            .mWaterWidthGu = MetresToGu(kWaterWidthM),
            .mWater = Widened(line, kWaterWidthM / 2.0),
            .mLand = Widened(line, (kWaterWidthM / 2.0) + kBankM)};
}

// A railway along `line`, with 16 m of land on each side.
Railway RailwayAlong(const Path& line) {
    return {.mCentreLine = line, .mLand = Widened(line, 16.0)};
}

// A river from south to north along 100 m east.
River StraightRiver() {
    return RiverAlong({AtM(100, -500), AtM(100, 500)});
}

// A Layout of one Phase of `rank` with `streets`, each 10 m wide, and a river.
Layout WithStreets(const std::vector<Path>& streets, const River& river,
                   const std::string& rank = "village") {
    Layout layout;
    layout.mPhases.push_back({.mEra = "Pre-industrial", .mRank = rank});
    for (const Path& line : streets) {
        layout.mStreets.push_back({.mCentreLine = line, .mHalfWidthGu = MetresToGu(5.0)});
    }
    layout.mRiver = river;
    return layout;
}

std::vector<Passage> Passages(const Layout& layout) {
    const std::optional<std::vector<Passage>> passages = FindPassages(layout);
    EXPECT_TRUE(passages.has_value());
    return passages.value_or(std::vector<Passage>{});
}

double AreaSquareM(const Rings& area) {
    return CityGrammar::Detail::TwiceAreaToSquareMetres(
        CityGrammar::Detail::TwiceSignedArea(std::span<const Ring>(area)));
}

// What CheckLayout finds, as lines of text.
std::vector<std::string> Mistakes(const Layout& layout) {
    std::vector<std::string> lines;
    for (const LayoutMistake& mistake : CheckLayout(layout)) {
        lines.push_back(Describe(mistake));
    }
    return lines;
}

// What CheckOlderPhasesKept finds, as lines of text.
std::vector<std::string> Changes(const Layout& before, const Layout& after) {
    std::vector<std::string> lines;
    for (const LayoutMistake& mistake : CheckOlderPhasesKept(before, after)) {
        lines.push_back(Describe(mistake));
    }
    return lines;
}

using Lines = std::vector<std::string>;

// The example with the land of a river east of footprint 6, which stands from 110 to 130 m east
// and from 10 to 30 m north on block 2, reaching `overlapGu` grid units into the footprint. The
// land is 1 m wide besides, so it takes 20 m² of the block and more, less than
// kMaxBlockOnLinesSquareM.
Layout WithRiverOnFootprint6(std::int64_t overlapGu) {
    Layout layout = Example();
    const std::int64_t westGu = MetresToGu(130.0) - overlapGu;
    River river = RiverAlong({AtM(131, 10), AtM(131, 30)});
    river.mLand = {{{.mEast = westGu, .mNorth = MetresToGu(10.0)},
                    AtM(131, 10),
                    AtM(131, 30),
                    {.mEast = westGu, .mNorth = MetresToGu(30.0)}}};
    river.mWater = river.mLand;
    layout.mRiver = river;
    return layout;
}

// The example with the land of a railway east of block 2, which reaches 170 m east, from 6 to
// 56 m north, reaching 1 m and `moreGu` grid units into the block: 50 m² and more.
Layout WithRailwayOnBlock2(std::int64_t moreGu) {
    Layout layout = Example();
    const std::int64_t westGu = MetresToGu(169.0) - moreGu;
    layout.mRailway = Railway{.mCentreLine = {AtM(175, 6), AtM(175, 56)},
                              .mLand = {{{.mEast = westGu, .mNorth = MetresToGu(6.0)},
                                         AtM(178, 6),
                                         AtM(178, 56),
                                         {.mEast = westGu, .mNorth = MetresToGu(56.0)}}}};
    return layout;
}

} // namespace

// ---- How they look

TEST(LinesLook, AVillageAndASmallTownHaveAGreenBankAndTheRailwayOnTheGround) {
    for (const char* rank : {"village", "small_town"}) {
        SCOPED_TRACE(rank);
        Layout layout;
        layout.mPhases.push_back({.mEra = "Gründerzeit", .mRank = "big_city"});
        layout.mPhases.push_back({.mEra = "Pre-industrial", .mRank = rank});
        EXPECT_EQ(LookOfLines(layout),
                  (LinesLook{.mQuay = false,
                             .mEmbankment = false,
                             .mRailwayWidthGu = MetresToGu(kRailwayOnGroundWidthM)}));
    }
    EXPECT_EQ(LookOfLines(Layout{}).mRailwayWidthGu, MetresToGu(12.0));
}

TEST(LinesLook, FromAMiddleSizedTownOnAndInEveryBoroughTheyLookLikeACitys) {
    const LinesLook city{
        .mQuay = true, .mEmbankment = true, .mRailwayWidthGu = MetresToGu(kEmbankmentWidthM)};
    for (const char* rank : {"middle_sized_town", "big_city"}) {
        SCOPED_TRACE(rank);
        Layout layout;
        layout.mPhases.push_back({.mEra = "Pre-industrial", .mRank = rank});
        EXPECT_EQ(LookOfLines(layout), city);
    }
    // A Borough whose only Phase is Pre-industrial can have a lower Rank.
    Layout borough;
    borough.mPhases.push_back({.mEra = "Pre-industrial", .mRank = "village"});
    borough.mLinesInBorough = true;
    EXPECT_EQ(LookOfLines(borough), city);
    EXPECT_EQ(MetresToGu(kEmbankmentWidthM), MetresToGu(26.0));
}

// ---- Passages

TEST(Passages, AStreetAtRightAnglesCrossesTheWaterOnce) {
    const Layout layout = WithStreets({{AtM(0, 0), AtM(200, 0)}}, StraightRiver());
    const std::vector<Passage> passages = Passages(layout);
    ASSERT_EQ(passages.size(), 1U);
    EXPECT_EQ(passages[0].mStreet, 0U);
    EXPECT_EQ(passages[0].mLine, LineKind::River);
    // The water, 20 m wide, times the street, 10 m wide.
    EXPECT_EQ(passages[0].mArea, (Rings{RectangleM(90, -5, 110, 5)}));
}

TEST(Passages, AStreetAtASlantCrossesTheWaterOnALongerPiece) {
    // Up 1 for every 2 east: the street's land is 10 m across, so sqrt(1.25) times 10 m from south
    // to north, over the 20 m of water, to the rounding of its slanted edges to the grid.
    const Layout layout = WithStreets({{AtM(0, -50), AtM(100, 0), AtM(200, 50)}}, StraightRiver());
    const std::vector<Passage> passages = Passages(layout);
    ASSERT_EQ(passages.size(), 1U);
    EXPECT_NEAR(AreaSquareM(passages[0].mArea), 20.0 * 10.0 * 1.118033988749895, 0.05);
}

TEST(Passages, AStreetThatCrossesABendTwiceGivesTwoPassages) {
    // The river runs north, east along 100 m north and south again; the street crosses both of its
    // arms along 0 m north.
    const River river = RiverAlong({AtM(100, -500), AtM(100, 100), AtM(200, 100), AtM(200, -500)});
    const Layout layout = WithStreets({{AtM(0, 0), AtM(300, 0)}}, river);
    const std::vector<Passage> passages = Passages(layout);
    ASSERT_EQ(passages.size(), 2U);
    for (const Passage& passage : passages) {
        EXPECT_EQ(passage.mStreet, 0U);
        EXPECT_NEAR(AreaSquareM(passage.mArea), 200.0, 0.01);
    }
    EXPECT_NE(passages[0].mArea, passages[1].mArea);
}

TEST(Passages, AStreetThatOnlyTouchesTheWaterOrEndsOnTheBankGivesNone) {
    // The first runs along the water, its land from 80 to 90 m east; the second ends on the Bank,
    // its land 4 m from the water; the third ends at the edge of the water.
    const Layout layout = WithStreets(
        {{AtM(85, -100), AtM(85, 100)}, {AtM(0, 200), AtM(86, 200)}, {AtM(0, 300), AtM(90, 300)}},
        StraightRiver());
    EXPECT_TRUE(Passages(layout).empty());
    // One grid unit further, it crosses.
    Layout further = layout;
    further.mStreets[2].mCentreLine[1].mEast += 1;
    const std::vector<Passage> passages = Passages(further);
    ASSERT_EQ(passages.size(), 1U);
    EXPECT_EQ(passages[0].mStreet, 2U);
}

// The Passage of the railway is the same at every Rank, so a later Phase that raises the Rank
// neither changes one nor finds another at the same place.
TEST(Passages, AStreetCrossesTheRailwayOverTheWidthOfTheEmbankmentAtEveryRank) {
    for (const char* rank : {"village", "big_city"}) {
        SCOPED_TRACE(rank);
        Layout layout = WithStreets({{AtM(-200, 0), AtM(200, 0)}, {AtM(18, -200), AtM(18, 200)}},
                                    StraightRiver(), rank);
        layout.mRailway = RailwayAlong({AtM(0, -500), AtM(0, 500)});
        const std::vector<Passage> passages = Passages(layout);
        // Street 1 runs beside the railway, its land from 13 m east of it: on the railway's land,
        // but it only touches the embankment.
        ASSERT_EQ(passages.size(), 2U);
        EXPECT_EQ(passages[0].mStreet, 0U);
        EXPECT_EQ(passages[0].mLine, LineKind::River);
        EXPECT_EQ(passages[1].mStreet, 0U);
        EXPECT_EQ(passages[1].mLine, LineKind::Railway);
        EXPECT_EQ(passages[1].mArea, (Rings{RectangleM(-13, -5, 13, 5)}));
    }
}

TEST(Passages, ALayoutWithoutTheLinesHasNone) {
    EXPECT_TRUE(Passages(Example()).empty());
}

// ---- The check

TEST(LinesCheck, FindsNoMistakeInLinesBesideTheExample) {
    Layout layout = Example();
    layout.mRiver = RiverAlong({AtM(300, -500), AtM(300, 500)});
    layout.mRailway = RailwayAlong({AtM(-500, -200), AtM(500, -200)});
    const std::optional<std::vector<Passage>> passages = FindPassages(layout);
    ASSERT_TRUE(passages.has_value());
    EXPECT_TRUE(passages->empty());
    EXPECT_EQ(Mistakes(layout), Lines{});
}

TEST(LinesCheck, LetsABuildingOverlapTheLandOfTheRiverByFourGridUnitsButNotFive) {
    EXPECT_EQ(Mistakes(WithRiverOnFootprint6(4)), Lines{});
    EXPECT_EQ(Mistakes(WithRiverOnFootprint6(5)),
              Lines{"Footprint 6 stands on the land of the river"});
}

TEST(LinesCheck, LetsABlockReach50SquareMetresIntoTheLandOfTheRailwayButNoMore) {
    EXPECT_EQ(kMaxBlockOnLinesSquareM, 50);
    EXPECT_EQ(Mistakes(WithRailwayOnBlock2(0)), Lines{});
    EXPECT_EQ(Mistakes(WithRailwayOnBlock2(1)),
              Lines{"Block 2 reaches into the land of the railway by more than 50 m²"});
}

TEST(LinesCheck, FindsMistakesInTheDataOfTheLinesAndThePassages) {
    Layout layout = Example();
    layout.mRiver = RiverAlong({AtM(300, -500), AtM(300, 500)});
    layout.mRiver->mCentreLine = {AtM(300, 0)};
    layout.mRiver->mWaterWidthGu = 0;
    std::ranges::reverse(layout.mRiver->mLand.front());
    layout.mRailway = RailwayAlong({AtM(-500, -200), AtM(500, -200)});
    layout.mRailway->mCentreLine.insert(layout.mRailway->mCentreLine.begin(), AtM(-500, -200));
    layout.mPassages.push_back(
        {.mStreet = 3, .mLine = LineKind::River, .mArea = {RectangleM(0, 0, 1, 1)}});
    layout.mPassages.push_back({.mStreet = 0, .mLine = LineKind::Railway, .mArea = {}});
    EXPECT_EQ(Mistakes(layout), (Lines{
                                    "Passage 0 names street 3, which isn't in the Layout",
                                    "the river has rings that aren't canonical",
                                    "Passage 1 has rings that aren't canonical",
                                    "the river has a centre line of fewer than two points",
                                    "the railway has a point twice in a row on its centre line",
                                    "the river has water of a width of 0 or less",
                                }));
    // A Passage over a line that isn't there.
    Layout without = Example();
    without.mPassages.push_back(
        {.mStreet = 0, .mLine = LineKind::Railway, .mArea = {RectangleM(0, 0, 1, 1)}});
    EXPECT_EQ(Mistakes(without), Lines{"Passage 0 names the railway, which isn't in the Layout"});
    // A point beyond the grid limit.
    Layout far = Example();
    far.mRailway = RailwayAlong({AtM(-500, -200), AtM(500, -200)});
    far.mRailway->mCentreLine.push_back(
        {.mEast = CityGrammar::Detail::kGridLimitGu + 1, .mNorth = 0});
    EXPECT_EQ(Mistakes(far), Lines{"the railway reaches beyond the grid limit"});
}

TEST(LinesCheck, TheRailwaysBandHasToFitWithinTheGridLimitAsAStreetsLandDoes) {
    // A mitred corner of the embankment reaches up to its whole width from the centre line.
    const std::int64_t limitGu = CityGrammar::Detail::kGridLimitGu - MetresToGu(kEmbankmentWidthM);
    for (const std::int64_t eastGu : {limitGu, limitGu + 1}) {
        SCOPED_TRACE(eastGu - limitGu);
        Layout layout = Example();
        layout.mRailway = RailwayAlong({AtM(-500, -200), AtM(500, -200)});
        layout.mRailway->mCentreLine.push_back({.mEast = eastGu, .mNorth = 0});
        EXPECT_EQ(Mistakes(layout),
                  eastGu == limitGu ? Lines{} : Lines{"the railway reaches beyond the grid limit"});
    }
}

// ---- The hash

TEST(LinesHash, CountsTheLinesOnlyWhenThereAreAny) {
    const Layout example = Example();
    Layout inBorough = example;
    // Whether the lines lie in a Borough means nothing without them.
    inBorough.mLinesInBorough = true;
    EXPECT_EQ(HashLayout(inBorough), HashLayout(example));

    Layout river = example;
    river.mRiver = RiverAlong({AtM(300, -500), AtM(300, 500)});
    Layout railway = example;
    railway.mRailway = RailwayAlong({AtM(300, -500), AtM(300, 500)});
    Layout passage = example;
    passage.mPassages.push_back(
        {.mStreet = 0, .mLine = LineKind::River, .mArea = {RectangleM(0, 0, 1, 1)}});
    Layout riverInBorough = river;
    riverInBorough.mLinesInBorough = true;
    Layout wider = river;
    wider.mRiver->mWaterWidthGu += 1;
    const std::vector<std::uint64_t> hashes{HashLayout(example),        HashLayout(river),
                                            HashLayout(railway),        HashLayout(passage),
                                            HashLayout(riverInBorough), HashLayout(wider)};
    for (std::size_t i = 0; i < hashes.size(); ++i) {
        for (std::size_t j = i + 1; j < hashes.size(); ++j) {
            EXPECT_NE(hashes[i], hashes[j]) << i << " and " << j;
        }
    }
    EXPECT_EQ(CityGrammar::Detail::LayoutDifferences(river, riverInBorough).size(), 2U);
}

// ---- Older Phases

TEST(LinesKept, ALaterPhaseMayAddARailwayAndPassagesAtTheEnd) {
    Layout before = Example();
    before.mRiver = RiverAlong({AtM(300, -500), AtM(300, 500)});
    before.mPassages.push_back(
        {.mStreet = 0, .mLine = LineKind::River, .mArea = {RectangleM(0, 0, 1, 1)}});
    Layout after = before;
    after.mRailway = RailwayAlong({AtM(-500, -200), AtM(500, -200)});
    after.mPassages.push_back(
        {.mStreet = 1, .mLine = LineKind::Railway, .mArea = {RectangleM(0, 0, 2, 2)}});
    EXPECT_EQ(Changes(before, after), Lines{});
    EXPECT_EQ(Changes(Example(), after), Lines{"the river was added by a later Phase"});
}

TEST(LinesKept, FindsARiverOrARailwayOrAPassageThatChangesOrGoes) {
    Layout before = Example();
    before.mRiver = RiverAlong({AtM(300, -500), AtM(300, 500)});
    before.mRailway = RailwayAlong({AtM(-500, -200), AtM(500, -200)});
    before.mPassages.push_back(
        {.mStreet = 0, .mLine = LineKind::River, .mArea = {RectangleM(0, 0, 1, 1)}});
    before.mPassages.push_back(
        {.mStreet = 1, .mLine = LineKind::Railway, .mArea = {RectangleM(0, 0, 2, 2)}});

    Layout changed = before;
    changed.mRiver->mWaterWidthGu += 1;
    changed.mRailway->mCentreLine.back().mEast += 1;
    changed.mPassages[0].mStreet = 1;
    EXPECT_EQ(Changes(before, changed),
              (Lines{"the river has changed", "the railway has changed", "Passage 0 has changed"}));

    Layout gone = before;
    gone.mRiver.reset();
    gone.mRailway.reset();
    gone.mPassages.pop_back();
    EXPECT_EQ(Changes(before, gone),
              (Lines{"the river is missing", "the railway is missing", "Passage 1 is missing"}));

    Layout borough = before;
    borough.mLinesInBorough = true;
    EXPECT_EQ(Changes(before, borough),
              (Lines{"the river has changed", "the railway has changed"}));
}
