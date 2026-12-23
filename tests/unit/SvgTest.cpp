#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

using CityGrammar::EncodeSvg;
using CityGrammar::ErrorCode;
using CityGrammar::kMaxPlanSidePx;
using CityGrammar::Plan;
using CityGrammar::Point;
using CityGrammar::Result;
using CityGrammar::Shape;
using CityGrammar::ShapeKind;

namespace {

std::string Text(const std::vector<std::uint8_t>& bytes) {
    return {bytes.begin(), bytes.end()};
}

// A Plan of a 200 m by 100 m area with its south-west corner at (-100, -50): a red triangle,
// then a stroke of two lines, one of them a dot.
Plan SamplePlan() {
    Plan plan{
        .mArea = {.mEast = -100.0, .mNorth = -50.0, .mWidthM = 200.0, .mHeightM = 100.0},
        .mPaper = {.mRed = 0xf7, .mGreen = 0xf4, .mBlue = 0xec},
    };
    plan.mPoints = {{0.0, 0.0}, {10.0, 0.0}, {0.0, 10.0}, {1.0, 2.0}, {3.0, 4.0}, {5.0, 5.0}};
    plan.mLines = {
        {.mFirst = 0, .mCount = 3}, {.mFirst = 3, .mCount = 2}, {.mFirst = 5, .mCount = 1}};
    plan.mShapes = {
        Shape{.mKind = ShapeKind::Area,
              .mColour = {.mRed = 0xff, .mGreen = 0x00, .mBlue = 0x00},
              .mLines = {.mFirst = 0, .mCount = 1}},
        Shape{.mKind = ShapeKind::Stroke,
              .mColour = {.mRed = 0x12, .mGreen = 0x34, .mBlue = 0x56},
              .mWidthM = 1.5,
              .mLines = {.mFirst = 1, .mCount = 2}},
    };
    return plan;
}

} // namespace

TEST(Svg, HasAViewBoxInMetresNorthUpAndThePngsSize) {
    const Result<std::vector<std::uint8_t>> svg = EncodeSvg(SamplePlan(), 64);
    ASSERT_TRUE(svg) << svg.error().mMessage;
    const std::string text = Text(*svg);
    EXPECT_TRUE(text.starts_with("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<svg "));
    // 200 m by 100 m at 64 pixels: 3.125 m pixels, 64 by 32 of them. SVG's y runs south, so the
    // northern edge, 50 m north, is y = -50.
    EXPECT_NE(text.find("width=\"64\" height=\"32\" viewBox=\"-100 -50 200 100\""),
              std::string::npos)
        << text;
    EXPECT_NE(
        text.find("<rect x=\"-100\" y=\"-50\" width=\"200\" height=\"100\" fill=\"#f7f4ec\"/>"),
        std::string::npos)
        << text;
    EXPECT_NE(
        text.find("<path fill=\"#ff0000\" fill-rule=\"evenodd\" d=\"M 0 0 L 10 0 L 0 -10 Z\"/>"),
        std::string::npos)
        << text;
    // The stroke's lines, the dot drawn as a segment of no length.
    EXPECT_NE(text.find("<path fill=\"none\" stroke=\"#123456\" stroke-width=\"1.5\" "
                        "stroke-linecap=\"round\" stroke-linejoin=\"round\" "
                        "d=\"M 1 -2 L 3 -4 M 5 -5 L 5 -5\"/>"),
              std::string::npos)
        << text;
    EXPECT_TRUE(text.ends_with("</svg>\n"));
}

TEST(Svg, WritesEveryNumberExactly) {
    Plan plan = SamplePlan();
    plan.mPoints[0] = Point{.mEast = 0.1, .mNorth = 1.0 / 1024.0};
    const Result<std::vector<std::uint8_t>> svg = EncodeSvg(plan, 64);
    ASSERT_TRUE(svg);
    EXPECT_NE(Text(*svg).find("d=\"M 0.1 -0.0009765625 L 10 0"), std::string::npos) << Text(*svg);
}

TEST(Svg, WritesAnOpacityOnlyBelowOne) {
    const Result<std::vector<std::uint8_t>> opaque = EncodeSvg(SamplePlan(), 64);
    ASSERT_TRUE(opaque);
    EXPECT_EQ(Text(*opaque).find("opacity"), std::string::npos) << Text(*opaque);

    Plan plan = SamplePlan();
    plan.mShapes[0].mOpacity = 0.5;
    plan.mShapes[1].mOpacity = 0.25;
    const Result<std::vector<std::uint8_t>> svg = EncodeSvg(plan, 64);
    ASSERT_TRUE(svg) << svg.error().mMessage;
    const std::string text = Text(*svg);
    EXPECT_NE(text.find("<path fill=\"#ff0000\" fill-rule=\"evenodd\" fill-opacity=\"0.5\" "
                        "d=\"M 0 0 L 10 0 L 0 -10 Z\"/>"),
              std::string::npos)
        << text;
    EXPECT_NE(text.find("<path fill=\"none\" stroke=\"#123456\" stroke-width=\"1.5\" "
                        "stroke-opacity=\"0.25\" stroke-linecap=\"round\""),
              std::string::npos)
        << text;
}

TEST(Svg, RefusesAPlanThatCantBeRasterised) {
    const auto refuses = [](const Plan& plan, std::int32_t sizePx) {
        const Result<std::vector<std::uint8_t>> svg = EncodeSvg(plan, sizePx);
        ASSERT_FALSE(svg);
        EXPECT_EQ(svg.error().mCode, ErrorCode::FileWriteFailed);
    };
    refuses(SamplePlan(), 0);
    refuses(SamplePlan(), kMaxPlanSidePx + 1);

    Plan flat = SamplePlan();
    flat.mArea.mHeightM = 0.0;
    refuses(flat, 64);

    Plan tooFewLines = SamplePlan();
    tooFewLines.mShapes[1].mLines.mCount = 3;
    refuses(tooFewLines, 64);

    Plan tooFewPoints = SamplePlan();
    tooFewPoints.mLines[2].mCount = 2;
    refuses(tooFewPoints, 64);

    Plan notFinite = SamplePlan();
    notFinite.mPoints[4].mNorth = std::numeric_limits<double>::infinity();
    refuses(notFinite, 64);

    Plan negativeWidth = SamplePlan();
    negativeWidth.mShapes[1].mWidthM = -1.0;
    refuses(negativeWidth, 64);

    for (const double opacity : {-0.1, 1.5, std::numeric_limits<double>::quiet_NaN()}) {
        Plan badOpacity = SamplePlan();
        badOpacity.mShapes[0].mOpacity = opacity;
        refuses(badOpacity, 64);
    }
}
