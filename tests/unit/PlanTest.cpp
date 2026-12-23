#include "Basics/Hash.hpp"
#include "Plan/Raster.hpp"
#include "fakes/FakeExecutors.hpp"
#include "fakes/RecordingLogSink.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include <lodepng.h>

using CityGrammar::EncodePng;
using CityGrammar::ErrorCode;
using CityGrammar::Executor;
using CityGrammar::LogLevel;
using CityGrammar::LogSource;
using CityGrammar::Plan;
using CityGrammar::PlanArea;
using CityGrammar::PlanGrid;
using CityGrammar::PlanGridOf;
using CityGrammar::PlanImage;
using CityGrammar::Point;
using CityGrammar::Range;
using CityGrammar::RasterisePlan;
using CityGrammar::Result;
using CityGrammar::Rgb8;
using CityGrammar::Rgba8;
using CityGrammar::Shape;
using CityGrammar::ShapeKind;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::kRowsPerBand;
using CityGrammar::Detail::MixBits;
using CityGrammar::Testing::RecordingExecutor;
using CityGrammar::Testing::RecordingLogSink;
using CityGrammar::Testing::ReverseExecutor;
using CityGrammar::Testing::ShuffledExecutor;

namespace {

constexpr Rgb8 kWhite{.mRed = 255, .mGreen = 255, .mBlue = 255};
constexpr Rgb8 kBlack{.mRed = 0, .mGreen = 0, .mBlue = 0};
constexpr Rgb8 kRed{.mRed = 255, .mGreen = 0, .mBlue = 0};
constexpr Rgb8 kGreen{.mRed = 0, .mGreen = 255, .mBlue = 0};
constexpr Rgb8 kBlue{.mRed = 0, .mGreen = 0, .mBlue = 255};
constexpr Rgb8 kMagenta{.mRed = 255, .mGreen = 0, .mBlue = 255};

// Appends a shape of these lines to a plan.
void AddShape(Plan& plan, ShapeKind kind, Rgb8 colour, double widthM,
              std::initializer_list<std::vector<Point>> lines, double opacity = 1.0) {
    const auto firstLine = static_cast<std::uint32_t>(plan.mLines.size());
    for (const std::vector<Point>& line : lines) {
        const auto firstPoint = static_cast<std::uint32_t>(plan.mPoints.size());
        plan.mPoints.insert(plan.mPoints.end(), line.begin(), line.end());
        plan.mLines.push_back(
            Range{.mFirst = firstPoint, .mCount = static_cast<std::uint32_t>(line.size())});
    }
    plan.mShapes.push_back(Shape{
        .mKind = kind,
        .mColour = colour,
        .mWidthM = widthM,
        .mLines = {.mFirst = firstLine, .mCount = static_cast<std::uint32_t>(lines.size())},
        .mOpacity = opacity,
    });
}

// A small Plan with one of everything: a block with a courtyard, two lots that share an edge, a
// street with a bend, thin lines, a dot, and shapes that let what lies below show through. Few of
// its points lie on a sample.
Plan SamplePlan() {
    Plan plan{.mArea = {.mEast = -20.0, .mNorth = -10.0, .mWidthM = 120.0, .mHeightM = 90.0},
              .mPaper = {.mRed = 246, .mGreen = 243, .mBlue = 235}};
    AddShape(plan, ShapeKind::Area, {.mRed = 214, .mGreen = 205, .mBlue = 190}, 0.0,
             {{{3.7, 2.9}, {71.3, -4.1}, {78.9, 55.2}, {9.4, 61.7}},
              {{22.1, 18.3}, {24.6, 44.8}, {60.2, 41.9}, {57.4, 14.6}}});
    AddShape(plan, ShapeKind::Area, {.mRed = 196, .mGreen = 120, .mBlue = 96}, 0.0,
             {{{5.1, 4.4}, {36.7, 1.3}, {38.2, 15.9}, {6.6, 18.1}}});
    AddShape(plan, ShapeKind::Area, {.mRed = 170, .mGreen = 98, .mBlue = 80}, 0.0,
             {{{38.2, 15.9}, {36.7, 1.3}, {69.8, -2.2}, {71.6, 13.7}}}, 0.7);
    AddShape(plan, ShapeKind::Stroke, {.mRed = 255, .mGreen = 255, .mBlue = 255}, 7.3,
             {{{-25.0, 66.1}, {31.9, 68.8}, {88.4, 49.7}, {104.0, 12.2}}});
    AddShape(plan, ShapeKind::Stroke, {.mRed = 60, .mGreen = 52, .mBlue = 44}, 0.21,
             {{{3.7, 2.9}, {71.3, -4.1}, {78.9, 55.2}, {9.4, 61.7}, {3.7, 2.9}}});
    AddShape(plan, ShapeKind::Stroke, {.mRed = 78, .mGreen = 122, .mBlue = 70}, 5.7,
             {{{41.3, 29.6}}, {{44.9, 31.2}}}, 0.45);
    return plan;
}

// The pixel in column `column` of row `row`, row 0 the northern one.
Rgba8 PixelAt(const PlanImage& image, std::int32_t column, std::int32_t row) {
    return image.mPixels[(static_cast<std::size_t>(row) * static_cast<std::size_t>(image.mWidth)) +
                         static_cast<std::size_t>(column)];
}

bool IsColour(const Rgba8& pixel, Rgb8 colour) {
    return pixel.mRed == colour.mRed && pixel.mGreen == colour.mGreen &&
           pixel.mBlue == colour.mBlue && pixel.mAlpha == 255;
}

// How many pixels show any of the paper's green, in pictures where no shape has any.
std::size_t PixelsWithGreen(const PlanImage& image) {
    return static_cast<std::size_t>(
        std::ranges::count_if(image.mPixels, [](const Rgba8& pixel) { return pixel.mGreen != 0; }));
}

} // namespace

TEST(Plan, TheLongerSideGetsTheSizeAndTheShorterItsShareCentredOnTheArea) {
    const PlanGrid wide =
        PlanGridOf(PlanArea{.mEast = 0.0, .mNorth = 0.0, .mWidthM = 200.0, .mHeightM = 100.0}, 64);
    EXPECT_EQ(wide.mWidth, 64);
    EXPECT_EQ(wide.mHeight, 32);
    EXPECT_EQ(wide.mPixelM, 3.125);
    EXPECT_EQ(wide.mShown,
              (PlanArea{.mEast = 0.0, .mNorth = 0.0, .mWidthM = 200.0, .mHeightM = 100.0}));

    // 33 m is 3.3 pixels of 10 m: 3 of them, with the 3 m left over split between the two ends.
    const PlanGrid tall =
        PlanGridOf(PlanArea{.mEast = 10.0, .mNorth = 20.0, .mWidthM = 33.0, .mHeightM = 100.0}, 10);
    EXPECT_EQ(tall.mWidth, 3);
    EXPECT_EQ(tall.mHeight, 10);
    EXPECT_EQ(tall.mPixelM, 10.0);
    EXPECT_EQ(tall.mShown,
              (PlanArea{.mEast = 11.5, .mNorth = 20.0, .mWidthM = 30.0, .mHeightM = 100.0}));

    // A sliver still gets a row of pixels.
    const PlanGrid sliver = PlanGridOf(
        PlanArea{.mEast = 0.0, .mNorth = 0.0, .mWidthM = 1000.0, .mHeightM = 0.001}, 100);
    EXPECT_EQ(sliver.mWidth, 100);
    EXPECT_EQ(sliver.mHeight, 1);
}

TEST(Plan, RasterisesTheSamePixelsOnAnyNumberOfThreadsInAnyOrder) {
    const Plan plan = SamplePlan();
    // 301 pixels: the last band holds fewer rows than the others.
    constexpr std::int32_t kSize = 301;
    const PlanImage reference = RasterisePlan(plan, kSize);
    ASSERT_EQ(std::max(reference.mWidth, reference.mHeight), kSize);
    ASSERT_NE(reference.mHeight % kRowsPerBand, 0);
    ASSERT_EQ(reference.mPixels.size(), static_cast<std::size_t>(reference.mWidth) *
                                            static_cast<std::size_t>(reference.mHeight));
    // The picture holds the paper, the block, the lots and the lines.
    std::set<std::tuple<int, int, int>> colours;
    for (const Rgba8& pixel : reference.mPixels) {
        colours.emplace(pixel.mRed, pixel.mGreen, pixel.mBlue);
        ASSERT_EQ(pixel.mAlpha, 255);
    }
    EXPECT_GT(colours.size(), 3U);

    ThreadPool one(1);
    ThreadPool four(4);
    ThreadPool seven(7);
    ReverseExecutor reverse;
    ShuffledExecutor shuffled(5);
    for (Executor* executor :
         std::initializer_list<Executor*>{&one, &four, &seven, &reverse, &shuffled}) {
        const PlanImage image = RasterisePlan(plan, kSize, executor);
        EXPECT_TRUE(image == reference);
    }

    // One task per band of rows, never one per thread, and every task once.
    RecordingExecutor recording(four);
    EXPECT_TRUE(RasterisePlan(plan, kSize, &recording) == reference);
    const std::vector<RecordingExecutor::Batch> batches = recording.Batches();
    ASSERT_EQ(batches.size(), 1U);
    EXPECT_EQ(batches[0].mTaskCount,
              static_cast<std::size_t>((reference.mHeight + kRowsPerBand - 1) / kRowsPerBand));
    EXPECT_TRUE(batches[0].mEveryTaskRanOnce);
    EXPECT_FALSE(batches[0].mFromInsideATask);
}

TEST(Plan, TwoAreasThatShareAnEdgeLeaveNoSeam) {
    // A slanted edge, given one way round by the western area and the other way by the eastern
    // one. The paper is green and neither area is, so any green shows a seam.
    Plan plan{.mArea = {.mEast = 0.0, .mNorth = 0.0, .mWidthM = 10.0, .mHeightM = 10.0},
              .mPaper = kGreen};
    AddShape(plan, ShapeKind::Area, kRed, 0.0,
             {{{-1.0, -1.0}, {4.3, -1.0}, {6.7, 11.0}, {-1.0, 11.0}}});
    AddShape(plan, ShapeKind::Area, kBlue, 0.0,
             {{{6.7, 11.0}, {4.3, -1.0}, {11.0, -1.0}, {11.0, 11.0}}});
    for (const std::int32_t size : {7, 64, 97, 256}) {
        EXPECT_EQ(PixelsWithGreen(RasterisePlan(plan, size)), 0U) << size << " pixels";
    }

    // In one colour, the two areas are one: every pixel is exactly that colour.
    plan.mShapes[1].mColour = kRed;
    const PlanImage same = RasterisePlan(plan, 97);
    EXPECT_TRUE(std::ranges::all_of(same.mPixels,
                                    [](const Rgba8& pixel) { return IsColour(pixel, kRed); }));
}

TEST(Plan, FourAreasAroundOnePointLeaveNoSeam) {
    // Four quadrilaterals meet at a point that lies on no sample, along edges in four directions.
    Plan plan{.mArea = {.mEast = 0.0, .mNorth = 0.0, .mWidthM = 10.0, .mHeightM = 10.0},
              .mPaper = kGreen};
    const Point centre{4.37, 5.91};
    const Point south{5.2, -1.0};
    const Point east{11.0, 4.8};
    const Point north{6.1, 11.0};
    const Point west{-1.0, 6.4};
    AddShape(plan, ShapeKind::Area, kRed, 0.0, {{{-1.0, -1.0}, south, centre, west}});
    AddShape(plan, ShapeKind::Area, kBlue, 0.0, {{south, {11.0, -1.0}, east, centre}});
    AddShape(plan, ShapeKind::Area, kBlack, 0.0, {{centre, east, {11.0, 11.0}, north}});
    AddShape(plan, ShapeKind::Area, kMagenta, 0.0, {{west, centre, north, {-1.0, 11.0}}});
    for (const std::int32_t size : {9, 50, 123}) {
        EXPECT_EQ(PixelsWithGreen(RasterisePlan(plan, size)), 0U) << size << " pixels";
    }
}

TEST(Plan, ASampleOnASharedEdgeBelongsToTheAreaWestOrSouthOfIt) {
    // 1 m pixels, so the samples lie 0.25 m apart, from 0.125 m in: 2.375 m east is a column of
    // samples and 9.625 m north a row of them.
    Plan plan{.mArea = {.mEast = 0.0, .mNorth = 0.0, .mWidthM = 10.0, .mHeightM = 10.0},
              .mPaper = kGreen};
    AddShape(plan, ShapeKind::Area, kRed, 0.0,
             {{{-1.0, -1.0}, {2.375, -1.0}, {2.375, 11.0}, {-1.0, 11.0}}});
    AddShape(plan, ShapeKind::Area, kBlue, 0.0,
             {{{2.375, -1.0}, {11.0, -1.0}, {11.0, 11.0}, {2.375, 11.0}}});
    const PlanImage across = RasterisePlan(plan, 10);
    EXPECT_EQ(PixelsWithGreen(across), 0U);
    // Pixel column 2 holds samples at 2.125, 2.375, 2.625 and 2.875 m east: the two western ones
    // are red, so it is half and half.
    for (std::int32_t row = 0; row < across.mHeight; ++row) {
        const Rgba8 pixel = PixelAt(across, 2, row);
        EXPECT_EQ(pixel.mRed, 128) << "row " << row;
        EXPECT_EQ(pixel.mBlue, 128) << "row " << row;
    }

    plan.mShapes.clear();
    plan.mLines.clear();
    plan.mPoints.clear();
    AddShape(plan, ShapeKind::Area, kRed, 0.0,
             {{{-1.0, 9.625}, {11.0, 9.625}, {11.0, 11.0}, {-1.0, 11.0}}});
    AddShape(plan, ShapeKind::Area, kBlue, 0.0,
             {{{-1.0, -1.0}, {11.0, -1.0}, {11.0, 9.625}, {-1.0, 9.625}}});
    const PlanImage down = RasterisePlan(plan, 10);
    EXPECT_EQ(PixelsWithGreen(down), 0U);
    // Row 0 holds samples at 9.875, 9.625, 9.375 and 9.125 m north: only the first is red.
    for (std::int32_t column = 0; column < down.mWidth; ++column) {
        const Rgba8 pixel = PixelAt(down, column, 0);
        EXPECT_EQ(pixel.mRed, 64) << "column " << column;
        EXPECT_EQ(pixel.mBlue, 191) << "column " << column;
    }
}

TEST(Plan, NorthIsUpAndEastIsRight) {
    Plan plan{.mArea = {.mEast = 100.0, .mNorth = 200.0, .mWidthM = 10.0, .mHeightM = 10.0},
              .mPaper = kWhite};
    // The north-east quarter.
    AddShape(plan, ShapeKind::Area, kRed, 0.0,
             {{{105.0, 205.0}, {110.0, 205.0}, {110.0, 210.0}, {105.0, 210.0}}});
    const PlanImage image = RasterisePlan(plan, 10);
    EXPECT_TRUE(IsColour(PixelAt(image, 9, 0), kRed));
    EXPECT_TRUE(IsColour(PixelAt(image, 5, 4), kRed));
    EXPECT_TRUE(IsColour(PixelAt(image, 4, 4), kWhite));
    EXPECT_TRUE(IsColour(PixelAt(image, 9, 5), kWhite));
    EXPECT_TRUE(IsColour(PixelAt(image, 0, 9), kWhite));
}

TEST(Plan, AStrokeThinnerThanASampleFadesInsteadOfBreakingUp) {
    // 1 m pixels, so 0.25 m between samples; the line is 0.05 m wide, a fifth of that.
    const auto draw = [](double widthM) {
        Plan plan{.mArea = {.mEast = 0.0, .mNorth = 0.0, .mWidthM = 100.0, .mHeightM = 100.0},
                  .mPaper = kWhite};
        AddShape(plan, ShapeKind::Stroke, kBlack, widthM, {{{0.0, 13.3}, {100.0, 71.9}}});
        return RasterisePlan(plan, 100);
    };
    const PlanImage thin = draw(0.05);
    std::int64_t thinTotal = 0;
    for (std::int32_t column = 0; column < thin.mWidth; ++column) {
        std::int64_t darkness = 0;
        for (std::int32_t row = 0; row < thin.mHeight; ++row) {
            const Rgba8 pixel = PixelAt(thin, column, row);
            EXPECT_GT(pixel.mRed, 0) << "a fifth of a sample wide is never solid black";
            darkness += 255 - pixel.mRed;
        }
        // Every column the line crosses is tinted: it doesn't break into dashes.
        EXPECT_GT(darkness, 0) << "column " << column;
        thinTotal += darkness;
    }

    // Twice as wide is about twice as dark.
    const PlanImage wider = draw(0.1);
    std::int64_t widerTotal = 0;
    for (const Rgba8& pixel : wider.mPixels) {
        widerTotal += 255 - pixel.mRed;
    }
    EXPECT_GT(widerTotal, thinTotal * 18 / 10);
    EXPECT_LT(widerTotal, thinTotal * 22 / 10);
}

TEST(Plan, AStrokeCoversEachSampleOnce) {
    // A faded stroke would darken wherever it was drawn twice; drawn twice in one stroke, the same
    // line gives the same pixels as drawn once, joints and the closing point included.
    const std::vector<Point> outline{{1.3, 1.1}, {8.7, 2.2}, {6.1, 8.9}, {1.3, 1.1}};
    Plan once{.mArea = {.mEast = 0.0, .mNorth = 0.0, .mWidthM = 10.0, .mHeightM = 10.0},
              .mPaper = kWhite};
    Plan twice = once;
    AddShape(once, ShapeKind::Stroke, kBlack, 0.01, {outline});
    AddShape(twice, ShapeKind::Stroke, kBlack, 0.01, {outline, outline});
    const PlanImage onceImage = RasterisePlan(once, 40);
    EXPECT_TRUE(RasterisePlan(twice, 40) == onceImage);
    EXPECT_TRUE(std::ranges::any_of(onceImage.mPixels,
                                    [](const Rgba8& pixel) { return pixel.mRed < 255; }));
}

TEST(Plan, ALineOfOnePointIsARoundDot) {
    // 1 m pixels; a dot 4 m across at (10, 10), a corner of four pixels.
    Plan plan{.mArea = {.mEast = 0.0, .mNorth = 0.0, .mWidthM = 20.0, .mHeightM = 20.0},
              .mPaper = kWhite};
    AddShape(plan, ShapeKind::Stroke, kBlack, 4.0, {{{10.0, 10.0}}});
    const PlanImage image = RasterisePlan(plan, 20);
    // Row 9 runs from 11 m north down to 10 m, column 10 from 10 m east to 11 m: inside the dot.
    EXPECT_TRUE(IsColour(PixelAt(image, 10, 9), kBlack));
    EXPECT_TRUE(IsColour(PixelAt(image, 9, 10), kBlack));
    // Three metres away is paper.
    EXPECT_TRUE(IsColour(PixelAt(image, 13, 9), kWhite));
    // The pixel at 11–12 m east and north lies at the dot's corner box, so a square dot would
    // cover it all; a round one covers only part.
    const Rgba8 corner = PixelAt(image, 11, 8);
    EXPECT_GT(corner.mRed, 0);
    EXPECT_LT(corner.mRed, 255);
}

TEST(Plan, AShapeCoversItsOpacitysShareOfWhatLiesBelowItOnce) {
    // 1 m pixels. The western half is black at half opacity; in the east, two strokes 3 m wide
    // cross, black at a quarter, their round ends clear of the western half.
    Plan plan{.mArea = {.mEast = 0.0, .mNorth = 0.0, .mWidthM = 10.0, .mHeightM = 10.0},
              .mPaper = kWhite};
    AddShape(plan, ShapeKind::Area, kBlack, 0.0,
             {{{-1.0, -1.0}, {5.0, -1.0}, {5.0, 11.0}, {-1.0, 11.0}}}, 0.5);
    AddShape(plan, ShapeKind::Stroke, kBlack, 3.0,
             {{{6.5, 7.5}, {11.0, 7.5}}, {{7.5, 5.0}, {7.5, 11.0}}}, 0.25);
    const PlanImage image = RasterisePlan(plan, 10);
    // Half of white is 127.5, which rounds up.
    constexpr Rgb8 kHalf{.mRed = 128, .mGreen = 128, .mBlue = 128};
    for (std::int32_t row = 0; row < image.mHeight; ++row) {
        for (std::int32_t column = 0; column < 5; ++column) {
            EXPECT_TRUE(IsColour(PixelAt(image, column, row), kHalf)) << column << ", " << row;
        }
    }
    // Where the strokes cross, the same as along either one alone: three quarters of white.
    constexpr Rgb8 kQuarter{.mRed = 191, .mGreen = 191, .mBlue = 191};
    EXPECT_TRUE(IsColour(PixelAt(image, 7, 2), kQuarter));
    EXPECT_TRUE(IsColour(PixelAt(image, 9, 2), kQuarter));
    EXPECT_TRUE(IsColour(PixelAt(image, 7, 0), kQuarter));
    EXPECT_TRUE(IsColour(PixelAt(image, 9, 9), kWhite));

    // At no opacity, a shape leaves what lies below it as it is.
    plan.mShapes[0].mOpacity = 0.0;
    EXPECT_TRUE(IsColour(PixelAt(RasterisePlan(plan, 10), 2, 5), kWhite));
}

TEST(Plan, HasTheSamePixelsOnEverySystem) {
    // Drawing uses only arithmetic that rounds the same on every system (ADR 0001), so a Plan has
    // the same pixels with every compiler. This hash of a picture says so. It changes only when the
    // rasteriser or the sample Plan does: then put the new value here, once every system gives it.
    std::uint64_t hash = 0;
    for (const Rgba8& pixel : RasterisePlan(SamplePlan(), 480).mPixels) {
        hash = MixBits(hash ^ ((std::uint64_t{pixel.mRed} << 16U) |
                               (std::uint64_t{pixel.mGreen} << 8U) | pixel.mBlue));
    }
    EXPECT_EQ(hash, 12237192413002432602U);
}

TEST(Plan, LogsThePictureUnderItsOwnSource) {
    RecordingLogSink sink;
    const PlanImage image = RasterisePlan(SamplePlan(), 64, nullptr, &sink);
    const std::vector<RecordingLogSink::Record> records = sink.RecordsFrom(LogSource::Plan);
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].mLevel, LogLevel::Info);
    EXPECT_TRUE(records[0].mMessage.starts_with("Drew a Plan of 64 by 48 pixels"))
        << records[0].mMessage;

    // Without a sink, nothing is logged and the pixels are the same.
    EXPECT_TRUE(RasterisePlan(SamplePlan(), 64) == image);
}

TEST(Plan, ThePngIsEightBitRgbWithNoPhysicalSize) {
    PlanImage image{.mWidth = 3, .mHeight = 2};
    for (std::uint8_t i = 0; i < 6; ++i) {
        image.mPixels.push_back(Rgba8{.mRed = static_cast<std::uint8_t>(i * 40),
                                      .mGreen = static_cast<std::uint8_t>(250 - i),
                                      .mBlue = 7,
                                      .mAlpha = 255});
    }
    const Result<std::vector<std::uint8_t>> png = EncodePng(image);
    ASSERT_TRUE(png) << png.error().mMessage;

    lodepng::State state;
    state.info_raw.colortype = LCT_RGB;
    state.info_raw.bitdepth = 8;
    std::vector<unsigned char> decoded;
    unsigned width = 0;
    unsigned height = 0;
    ASSERT_EQ(lodepng::decode(decoded, width, height, state, *png), 0U);
    EXPECT_EQ(width, 3U);
    EXPECT_EQ(height, 2U);
    EXPECT_EQ(state.info_png.color.colortype, LCT_RGB);
    EXPECT_EQ(state.info_png.color.bitdepth, 8U);
    EXPECT_EQ(state.info_png.phys_defined, 0U);
    ASSERT_EQ(decoded.size(), 18U);
    for (std::size_t i = 0; i < image.mPixels.size(); ++i) {
        EXPECT_EQ(decoded[(i * 3) + 0], image.mPixels[i].mRed);
        EXPECT_EQ(decoded[(i * 3) + 1], image.mPixels[i].mGreen);
        EXPECT_EQ(decoded[(i * 3) + 2], image.mPixels[i].mBlue);
    }
}

TEST(Plan, APngNeedsAWholePicture) {
    const Result<std::vector<std::uint8_t>> empty = EncodePng(PlanImage{});
    ASSERT_FALSE(empty);
    EXPECT_EQ(empty.error().mCode, ErrorCode::FileWriteFailed);

    PlanImage shortImage{.mWidth = 2, .mHeight = 2};
    shortImage.mPixels.resize(3);
    const Result<std::vector<std::uint8_t>> missing = EncodePng(shortImage);
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().mCode, ErrorCode::FileWriteFailed);
    EXPECT_NE(missing.error().mMessage.find("holds 3"), std::string::npos)
        << missing.error().mMessage;
}
