#include "Plan/DrawLayout.hpp"

#include "Layout/Layout.hpp"
#include "unit/Layout/ExampleLayout.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <vector>

using CityGrammar::Plan;
using CityGrammar::PlanArea;
using CityGrammar::PlanImage;
using CityGrammar::Point;
using CityGrammar::RasterisePlan;
using CityGrammar::Rgb8;
using CityGrammar::Rgba8;
using CityGrammar::Shape;
using CityGrammar::ShapeKind;
using CityGrammar::Span;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::District;
using CityGrammar::Detail::DrawLayout;
using CityGrammar::Detail::kLayoutColours;
using CityGrammar::Detail::kLotOutlineWidthM;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Lot;
using ExampleLayout::Example;
using ExampleLayout::RectangleHoleM;
using ExampleLayout::RectangleM;

namespace {

struct ExpectedShape {
    ShapeKind mKind;
    Rgb8 mColour;
    std::uint32_t mLineCount;
};

// The colour of the pixel at a point in whole metres, in a picture with one pixel per metre.
Rgb8 ColourAt(const Plan& plan, const PlanImage& image, std::int64_t eastM, std::int64_t northM) {
    const auto column = static_cast<std::int32_t>(static_cast<double>(eastM) - plan.mArea.mEast);
    const auto row = static_cast<std::int32_t>(plan.mArea.mNorth + plan.mArea.mHeightM -
                                               static_cast<double>(northM)) -
                     1;
    const Rgba8 pixel = image.mPixels[static_cast<std::size_t>((row * image.mWidth) + column)];
    return {.mRed = pixel.mRed, .mGreen = pixel.mGreen, .mBlue = pixel.mBlue};
}

// The sum of a colour's channels, a rough measure of how light it is.
int Lightness(Rgb8 colour) {
    return colour.mRed + colour.mGreen + colour.mBlue;
}

} // namespace

TEST(DrawLayout, DrawsFromTheDistrictsUpToTheFootprints) {
    const Layout layout = Example();
    const Plan plan = DrawLayout(layout);
    const Rgb8 main = kLayoutColours.mMainBuilding;
    const Rgb8 other = kLayoutColours.mBuilding;
    const std::vector<ExpectedShape> expected{
        {.mKind = ShapeKind::Area, .mColour = kLayoutColours.mDistrict, .mLineCount = 1},
        // The District around the other one, with its hole.
        {.mKind = ShapeKind::Area, .mColour = kLayoutColours.mDistrict, .mLineCount = 2},
        // The land of all streets, with the older District's Block as its hole.
        {.mKind = ShapeKind::Area, .mColour = kLayoutColours.mStreetLand, .mLineCount = 2},
        {.mKind = ShapeKind::Area, .mColour = kLayoutColours.mBlock, .mLineCount = 1},
        {.mKind = ShapeKind::Area, .mColour = kLayoutColours.mBlock, .mLineCount = 1},
        {.mKind = ShapeKind::Area, .mColour = kLayoutColours.mBlock, .mLineCount = 1},
        {.mKind = ShapeKind::Area, .mColour = kLayoutColours.mBlock, .mLineCount = 1},
        // All eight Lots in one stroke.
        {.mKind = ShapeKind::Stroke, .mColour = kLayoutColours.mLotOutline, .mLineCount = 8},
        {.mKind = ShapeKind::Area, .mColour = main, .mLineCount = 1},
        {.mKind = ShapeKind::Area, .mColour = main, .mLineCount = 1},
        // The rear building.
        {.mKind = ShapeKind::Area, .mColour = other, .mLineCount = 1},
        {.mKind = ShapeKind::Area, .mColour = main, .mLineCount = 1},
        {.mKind = ShapeKind::Area, .mColour = main, .mLineCount = 1},
        {.mKind = ShapeKind::Area, .mColour = main, .mLineCount = 1},
        {.mKind = ShapeKind::Area, .mColour = main, .mLineCount = 1},
        {.mKind = ShapeKind::Area, .mColour = main, .mLineCount = 1},
        {.mKind = ShapeKind::Area, .mColour = main, .mLineCount = 1},
    };
    ASSERT_EQ(plan.mShapes.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        SCOPED_TRACE(i);
        EXPECT_EQ(plan.mShapes[i].mKind, expected[i].mKind);
        EXPECT_EQ(plan.mShapes[i].mColour, expected[i].mColour);
        EXPECT_EQ(plan.mShapes[i].mLines.mCount, expected[i].mLineCount);
    }
    EXPECT_EQ(plan.mPaper, kLayoutColours.mPaper);
    EXPECT_LT(Lightness(main), Lightness(other));
}

TEST(DrawLayout, DrawsALotAsAClosedThinOutline) {
    const Layout layout = Example();
    const Plan plan = DrawLayout(layout);
    const Shape& lots = plan.mShapes[7];
    EXPECT_EQ(lots.mWidthM, kLotOutlineWidthM);
    const auto first = Span(plan.mPoints, Span(plan.mLines, lots.mLines)[0]);
    // Lot 0 runs from (6, 6) round to where it started.
    EXPECT_EQ(first.size(), 5U);
    EXPECT_EQ(first.front(), (Point{.mEast = 6.0, .mNorth = 6.0}));
    EXPECT_EQ(first.back(), first.front());
}

TEST(DrawLayout, ShowsWhatLiesBelowTheHoleOfAnArea) {
    Layout layout;
    layout.mDistricts.push_back(District{.mOutline = {RectangleM(0, 0, 100, 100)}});
    layout.mBlocks.push_back(
        Block{.mArea = {RectangleM(10, 10, 90, 90), RectangleHoleM(40, 40, 60, 60)}});
    const Plan plan = DrawLayout(layout);
    ASSERT_EQ(plan.mArea,
              (PlanArea{.mEast = -10.0, .mNorth = -10.0, .mWidthM = 120.0, .mHeightM = 120.0}));
    const PlanImage image = RasterisePlan(plan, 120);
    EXPECT_EQ(ColourAt(plan, image, 50, 50), kLayoutColours.mDistrict);
    EXPECT_EQ(ColourAt(plan, image, 20, 20), kLayoutColours.mBlock);
    EXPECT_EQ(ColourAt(plan, image, 5, 5), kLayoutColours.mDistrict);
    EXPECT_EQ(ColourAt(plan, image, -5, -5), kLayoutColours.mPaper);
}

TEST(DrawLayout, ShowsTheWholeLayoutWithTenMetresAroundIt) {
    const Plan plan = DrawLayout(Example());
    // The outer District reaches from (-80, -80) to (180, 180).
    EXPECT_EQ(plan.mArea,
              (PlanArea{.mEast = -90.0, .mNorth = -90.0, .mWidthM = 280.0, .mHeightM = 280.0}));
}

TEST(DrawLayout, ShowsTheLandOfAStreetThatReachesBeyondEverythingElse) {
    Layout layout;
    layout.mStreets.push_back({.mCentreLine = {ExampleLayout::AtM(0, 0), ExampleLayout::AtM(50, 0)},
                               .mHalfWidthGu = CityGrammar::Detail::MetresToGu(4.0)});
    const Plan plan = DrawLayout(layout);
    EXPECT_EQ(plan.mArea,
              (PlanArea{.mEast = -10.0, .mNorth = -14.0, .mWidthM = 70.0, .mHeightM = 28.0}));
}

TEST(DrawLayout, DrawsNoShapesOfAnEmptyLayoutAndShowsTwentyMetresAroundTheOrigin) {
    const Plan plan = DrawLayout(Layout{});
    EXPECT_TRUE(plan.mShapes.empty());
    EXPECT_TRUE(plan.mLines.empty());
    EXPECT_TRUE(plan.mPoints.empty());
    EXPECT_EQ(plan.mArea,
              (PlanArea{.mEast = -10.0, .mNorth = -10.0, .mWidthM = 20.0, .mHeightM = 20.0}));
}
