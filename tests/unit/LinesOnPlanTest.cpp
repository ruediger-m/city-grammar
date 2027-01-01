#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Passages.hpp"
#include "Plan/DrawLayout.hpp"
#include "unit/Layout/ExampleLayout.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// How a Plan shows the river and the railway of a Layout made by hand: what the layer
// `water-and-railway` draws and in which order, where the Bank is a quay, the dashes under the
// embankment, and the styles that leave them out.

using CityGrammar::Plan;
using CityGrammar::PlanLayer;
using CityGrammar::Point;
using CityGrammar::Range;
using CityGrammar::Rgb8;
using CityGrammar::Shape;
using CityGrammar::ShapeKind;
using CityGrammar::Span;
using CityGrammar::Detail::DrawLayout;
using CityGrammar::Detail::HexColour;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LinesOnPlan;
using CityGrammar::Detail::LinesOnPlanOf;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PlanStyle;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using ExampleLayout::AtM;
using ExampleLayout::RectangleM;

namespace {

// The colours of the ticket (#290), written out here so that the tests pin them.
constexpr Rgb8 kBank = HexColour(0xd3dfb4);
constexpr Rgb8 kQuay = HexColour(0xe9e2d2);
constexpr Rgb8 kWater = HexColour(0xa9c7d8);
constexpr Rgb8 kRailwayLand = HexColour(0xd9dcc0);
constexpr Rgb8 kEmbankment = HexColour(0xcfc7b8);
constexpr Rgb8 kEmbankmentEdge = HexColour(0x8d8471);
constexpr Rgb8 kTrack = HexColour(0x4f4a42);
constexpr Rgb8 kStreetLand = HexColour(0xffffff);

// A shape of the layer, without its lines: what it is, its colour and its width.
struct Drawn {
    ShapeKind mKind = ShapeKind::Area;
    Rgb8 mColour = {};
    double mWidthM = 0.0;
    std::uint32_t mLineCount = 0;

    friend bool operator==(const Drawn&, const Drawn&) = default;
};

std::vector<Drawn> DrawnLines(const Plan& plan) {
    std::vector<Drawn> drawn;
    for (const Shape& shape : plan.mShapes) {
        if (shape.mLayer == PlanLayer::WaterAndRailway) {
            drawn.push_back({.mKind = shape.mKind,
                             .mColour = shape.mColour,
                             .mWidthM = shape.mWidthM,
                             .mLineCount = shape.mLines.mCount});
        }
    }
    return drawn;
}

// The region within `halfWidthM` of `line`, with mitred corners and flat ends.
Rings Widened(const Path& line, double halfWidthM) {
    const std::optional<Rings> widened = CityGrammar::Detail::WidenPaths(
        std::span<const Path>(&line, 1), MetresToGu(halfWidthM),
        CityGrammar::Detail::OffsetJoin::Mitre, CityGrammar::Detail::PathCap::Butt);
    EXPECT_TRUE(widened.has_value());
    return widened.value_or(Rings{});
}

// A Layout whose last Phase has `rank`, with a railway along 0 m east, and a river along 100 m
// east with 20 m of water and 34 m of Bank on each side, so its land starts 56 m east. A street,
// 10 m wide, crosses both along 0 m north, and a District reaches from 50 m west to
// `districtEastGu`. The Plan shows 60 m west to 210 m east and 60 m south to 60 m north.
Layout WithBothLines(const std::string& rank, std::int64_t districtEastGu) {
    Layout layout;
    layout.mPhases.push_back({.mEra = "Pre-industrial", .mRank = rank});
    Ring outline = RectangleM(-50, -50, 0, 50);
    outline[1].mEast = districtEastGu;
    outline[2].mEast = districtEastGu;
    layout.mDistricts.push_back(
        {.mOutline = {outline}, .mEra = "Pre-industrial", .mDistrictKind = "village"});
    layout.mStreets.push_back(
        {.mCentreLine = {AtM(-50, 0), AtM(200, 0)}, .mHalfWidthGu = MetresToGu(5.0)});
    const Path river{AtM(100, -500), AtM(100, 500)};
    layout.mRiver = {.mCentreLine = river,
                     .mWaterWidthGu = MetresToGu(20.0),
                     .mWater = Widened(river, 10.0),
                     .mLand = Widened(river, 44.0)};
    const Path railway{AtM(0, -500), AtM(0, 500)};
    layout.mRailway = {.mCentreLine = railway, .mLand = Widened(railway, 16.0)};
    const auto passages = CityGrammar::Detail::FindPassages(layout);
    EXPECT_TRUE(passages.has_value());
    if (passages.has_value()) {
        layout.mPassages = *passages;
    }
    EXPECT_EQ(layout.mPassages.size(), 2U);
    return layout;
}

} // namespace

TEST(LinesOnPlan, AVillageDrawsTheBankWaterRailwayLandPassageTracksAndBridgeInThisOrder) {
    const Plan plan = DrawLayout(WithBothLines("village", MetresToGu(20.0)));
    EXPECT_EQ(DrawnLines(plan),
              (std::vector<Drawn>{
                  // On both sides of the water, north and south of the street.
                  {.mColour = kBank, .mLineCount = 4},
                  {.mColour = kWater, .mLineCount = 1},
                  {.mColour = kRailwayLand, .mLineCount = 2},
                  {.mColour = kStreetLand, .mLineCount = 1},
                  {.mKind = ShapeKind::Stroke, .mColour = kTrack, .mWidthM = 1.3, .mLineCount = 2},
                  {.mColour = kStreetLand, .mLineCount = 1},
              }));
}

TEST(LinesOnPlan, ABigCityDrawsAQuayAnEmbankmentWithItsEdgesAndTheStreetUnderItDashed) {
    const Plan plan = DrawLayout(WithBothLines("big_city", MetresToGu(20.0)));
    EXPECT_EQ(
        DrawnLines(plan),
        (std::vector<Drawn>{
            {.mColour = kBank, .mLineCount = 4},
            // West of the water only, north and south of the street.
            {.mColour = kQuay, .mLineCount = 2},
            {.mColour = kWater, .mLineCount = 1},
            {.mColour = kRailwayLand, .mLineCount = 2},
            {.mColour = kEmbankment, .mLineCount = 1},
            {.mKind = ShapeKind::Stroke,
             .mColour = kEmbankmentEdge,
             .mWidthM = 0.8,
             .mLineCount = 2},
            {.mKind = ShapeKind::Stroke, .mColour = kTrack, .mWidthM = 1.3, .mLineCount = 2},
            // Each side runs 26 m under the embankment: a dash every 5 m, six of them.
            {.mKind = ShapeKind::Stroke, .mColour = kStreetLand, .mWidthM = 0.8, .mLineCount = 12},
            {.mColour = kStreetLand, .mLineCount = 1},
        }));
}

TEST(LinesOnPlan, TheTracksLieFourAndAHalfMetresApartAndTheEdgesAlongTheEmbankment) {
    const std::optional<LinesOnPlan> lines =
        LinesOnPlanOf(WithBothLines("big_city", MetresToGu(20.0)));
    ASSERT_TRUE(lines.has_value());
    const auto eastOf = [](const std::vector<CityGrammar::Detail::PlanLine>& strokes) {
        std::vector<double> east;
        for (const CityGrammar::Detail::PlanLine& stroke : strokes) {
            for (const Point& point : stroke) {
                EXPECT_EQ(point.mEast, stroke.front().mEast);
            }
            east.push_back(stroke.front().mEast);
        }
        std::ranges::sort(east);
        return east;
    };
    EXPECT_EQ(eastOf(lines->mTracks), (std::vector<double>{-2.25, 2.25}));
    EXPECT_EQ(eastOf(lines->mEmbankmentEdges), (std::vector<double>{-13.0, 13.0}));
}

TEST(LinesOnPlan, EachDashUnderTheEmbankmentIsAtMostThreeMetresLongAndLiesOnASideOfTheStreet) {
    const std::optional<LinesOnPlan> lines =
        LinesOnPlanOf(WithBothLines("big_city", MetresToGu(20.0)));
    ASSERT_TRUE(lines.has_value());
    double dashedM = 0.0;
    for (const CityGrammar::Detail::PlanLine& dash : lines->mStreetSides) {
        ASSERT_EQ(dash.size(), 2U);
        for (const Point& point : dash) {
            EXPECT_NEAR(std::abs(point.mNorth), 5.0, 1e-9);
            EXPECT_LE(std::abs(point.mEast), 13.0 + 1e-9);
        }
        const double lengthM = std::abs(dash[1].mEast - dash[0].mEast);
        EXPECT_LE(lengthM, 3.0 + 1e-9);
        dashedM += lengthM;
    }
    // On each side five dashes of 3 m, and the last one of the 1 m that is left.
    EXPECT_NEAR(dashedM, 2.0 * 16.0, 1e-6);
}

// The Layout keeps the Passage as wide as the embankment. On the ground the Plan shows only what
// lies on the railway there, 12 m wide.
TEST(LinesOnPlan, OnTheGroundAPassageShowsOnlyOnTheVisibleRailway) {
    Layout layout = WithBothLines("village", MetresToGu(20.0));
    const std::optional<LinesOnPlan> crossing = LinesOnPlanOf(layout);
    ASSERT_TRUE(crossing.has_value());
    EXPECT_EQ(crossing->mRailwayPassagesOnGround, (std::vector<Rings>{{RectangleM(-6, -5, 6, 5)}}));
    // A street that ends 6 m from the middle of the railway reaches the embankment, but not the
    // railway on the ground: nothing of its Passage shows until the Rank rises.
    layout.mStreets.front().mCentreLine.front() = AtM(6, 0);
    const auto passages = CityGrammar::Detail::FindPassages(layout);
    ASSERT_TRUE(passages.has_value());
    layout.mPassages = *passages;
    ASSERT_EQ(layout.mPassages.size(), 2U);
    const std::optional<LinesOnPlan> ending = LinesOnPlanOf(layout);
    ASSERT_TRUE(ending.has_value());
    EXPECT_TRUE(ending->mRailwayPassagesOnGround.empty());
    layout.mPhases.back().mRank = "big_city";
    const std::optional<LinesOnPlan> city = LinesOnPlanOf(layout);
    ASSERT_TRUE(city.has_value());
    EXPECT_FALSE(city->mStreetSides.empty());
}

// The Bank is a quay within the half width of the river's land, 44 m, plus 4 m of a District. The
// land starts 56 m east, so a District that ends 8 m east just doesn't reach it.
TEST(LinesOnPlan, TheBankIsAQuayOnlyWithinTheHalfWidthOfTheLandPlusFourMetresOfADistrict) {
    const std::int64_t limitGu = MetresToGu(8.0);
    const std::optional<LinesOnPlan> beyond = LinesOnPlanOf(WithBothLines("big_city", limitGu));
    ASSERT_TRUE(beyond.has_value());
    EXPECT_TRUE(beyond->mQuay.empty());
    EXPECT_FALSE(beyond->mBank.empty());
    const std::optional<LinesOnPlan> within = LinesOnPlanOf(WithBothLines("big_city", limitGu + 1));
    ASSERT_TRUE(within.has_value());
    EXPECT_FALSE(within->mQuay.empty());
    // Below the Rank middle-sized town it is a green strip however near the District is.
    const std::optional<LinesOnPlan> town =
        LinesOnPlanOf(WithBothLines("small_town", MetresToGu(50.0)));
    ASSERT_TRUE(town.has_value());
    EXPECT_TRUE(town->mQuay.empty());
    EXPECT_FALSE(town->mBank.empty());
}

TEST(LinesOnPlan, TheBlackPlanAndTheErasStayAsTheyAreWithoutTheLines) {
    const Layout with = WithBothLines("big_city", MetresToGu(20.0));
    Layout without = with;
    without.mRiver.reset();
    without.mRailway.reset();
    without.mPassages.clear();
    for (const PlanStyle style : {PlanStyle::BlackPlan, PlanStyle::ByEra}) {
        EXPECT_EQ(DrawLayout(with, nullptr, {.mStyle = style}),
                  DrawLayout(without, nullptr, {.mStyle = style}));
    }
    EXPECT_NE(DrawLayout(with), DrawLayout(without));
}

TEST(LinesOnPlan, ALayoutWithoutTheLinesHasNothingToShow) {
    const std::optional<LinesOnPlan> lines = LinesOnPlanOf(ExampleLayout::Example());
    ASSERT_TRUE(lines.has_value());
    EXPECT_TRUE(lines->mBank.empty() && lines->mWater.empty() && lines->mRailwayLand.empty());
    EXPECT_TRUE(lines->mTracks.empty() && lines->mBridges.empty());
}
