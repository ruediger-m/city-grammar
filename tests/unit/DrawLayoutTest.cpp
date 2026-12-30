#include "Plan/DrawLayout.hpp"

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Plan/ScaleBar.hpp"
#include "Rules/Facts.hpp"
#include "unit/Layout/ExampleLayout.hpp"
#include "unit/XmlChecks.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

using CityGrammar::EncodeSvg;
using CityGrammar::LayerName;
using CityGrammar::Plan;
using CityGrammar::PlanArea;
using CityGrammar::PlanImage;
using CityGrammar::PlanLayer;
using CityGrammar::Point;
using CityGrammar::RasterisePlan;
using CityGrammar::Result;
using CityGrammar::Rgb8;
using CityGrammar::Rgba8;
using CityGrammar::Shape;
using CityGrammar::ShapeKind;
using CityGrammar::Span;
using CityGrammar::Detail::Block;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::District;
using CityGrammar::Detail::DrawLayout;
using CityGrammar::Detail::DrawOptions;
using CityGrammar::Detail::EraColours;
using CityGrammar::Detail::EraColoursOfDistricts;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::HexColour;
using CityGrammar::Detail::kColoursOfNamedEras;
using CityGrammar::Detail::kColoursOfOtherEras;
using CityGrammar::Detail::kLotBorderWidthM;
using CityGrammar::Detail::kWallWidthM;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::PlanStyle;
using CityGrammar::Detail::RoofType;
using CityGrammar::Detail::ScaleBarLengthM;
using ExampleLayout::Example;
using ExampleLayout::FootprintOn;
using ExampleLayout::RectangleHoleM;
using ExampleLayout::RectangleM;

namespace {

struct ExpectedShape {
    ShapeKind mKind;
    Rgb8 mColour;
    std::uint32_t mLineCount;
    PlanLayer mLayer;
};

constexpr DrawOptions kNoScaleBar{.mScaleBar = false};
constexpr PlanStyle kStyles[]{PlanStyle::Coloured, PlanStyle::BlackPlan, PlanStyle::ByEra};

// The colours of the spec, written out here so that the tests pin them.
constexpr Rgb8 kPaper = HexColour(0xdfe5c3);
constexpr Rgb8 kDistrict = HexColour(0xe6ead0);
constexpr Rgb8 kStreetLand = HexColour(0xffffff);
constexpr Rgb8 kBlock = HexColour(0xefe9dc);
constexpr Rgb8 kCourtyard = HexColour(0xe2dccb);
constexpr Rgb8 kGreen = HexColour(0xcfdcb4);
constexpr Rgb8 kPlayground = HexColour(0xe8cf94);
constexpr Rgb8 kLotBorder = HexColour(0xa99e86);
constexpr Rgb8 kWall = HexColour(0x7a6a58);
constexpr Rgb8 kMain = HexColour(0x8c3f2f);
constexpr Rgb8 kSideWing = HexColour(0xcf8a5b);
constexpr Rgb8 kRear = HexColour(0xe0b45a);
constexpr Rgb8 kGarageOrShed = HexColour(0xc9b99a);
constexpr Rgb8 kAmenity = HexColour(0x4c5b78);
constexpr Rgb8 kSquare = HexColour(0xe9e2d2);
constexpr Rgb8 kPark = HexColour(0xbcd19a);
constexpr Rgb8 kCemetery = HexColour(0xc9d3b8);
constexpr Rgb8 kFootpath = HexColour(0xf6f2e8);
constexpr Rgb8 kWater = HexColour(0xa9c7d8);
constexpr Rgb8 kTree = HexColour(0x8fae72);
constexpr Rgb8 kScaleBar = HexColour(0x1d1d1d);

// The colour of the pixel at a point in whole metres, in a picture with one pixel per metre.
Rgb8 ColourAt(const Plan& plan, const PlanImage& image, std::int64_t eastM, std::int64_t northM) {
    const auto column = static_cast<std::int32_t>(static_cast<double>(eastM) - plan.mArea.mEast);
    const auto row = static_cast<std::int32_t>(plan.mArea.mNorth + plan.mArea.mHeightM -
                                               static_cast<double>(northM)) -
                     1;
    const Rgba8 pixel = image.mPixels[static_cast<std::size_t>((row * image.mWidth) + column)];
    return {.mRed = pixel.mRed, .mGreen = pixel.mGreen, .mBlue = pixel.mBlue};
}

// The index in the example's Plan of the stroke with the Lots' outlines: after two Districts, the
// land of the streets, five Blocks, five pieces of open land and one footpath. The wall lines
// follow it, then the pond, then the Footprints.
constexpr std::size_t kLotsShape = 14;

// The index in the example's Plan of its first Footprint.
constexpr std::size_t kFirstFootprintShape = kLotsShape + 3;

// The layers of a Plan's shapes in their order, each run once.
std::vector<std::optional<PlanLayer>> LayerRuns(const Plan& plan) {
    std::vector<std::optional<PlanLayer>> runs;
    for (const Shape& shape : plan.mShapes) {
        if (runs.empty() || runs.back() != shape.mLayer) {
            runs.push_back(shape.mLayer);
        }
    }
    return runs;
}

// The shapes of a Plan in one layer.
std::vector<Shape> ShapesIn(const Plan& plan, PlanLayer layer) {
    std::vector<Shape> shapes;
    std::ranges::copy_if(plan.mShapes, std::back_inserter(shapes),
                         [&](const Shape& shape) { return shape.mLayer == layer; });
    return shapes;
}

// A Layout of one District, `widthGu` wide and 10 m high, from the origin east and north.
Layout LayoutOfWidth(std::int64_t widthGu) {
    const std::int64_t heightGu = MetresToGu(10.0);
    Layout layout;
    layout.mDistricts.push_back(District{.mOutline = {{{.mEast = 0, .mNorth = 0},
                                                       {.mEast = widthGu, .mNorth = 0},
                                                       {.mEast = widthGu, .mNorth = heightGu},
                                                       {.mEast = 0, .mNorth = heightGu}}}});
    return layout;
}

// The length of a Plan's scale bar in metres, from its first line; std::nullopt when it has none.
std::optional<double> ScaleBarOf(const Plan& plan) {
    const std::vector<Shape> shapes = ShapesIn(plan, PlanLayer::ScaleBar);
    if (shapes.empty()) {
        return std::nullopt;
    }
    const auto bar = Span(plan.mPoints, Span(plan.mLines, shapes.front().mLines).front());
    return bar.back().mEast - bar.front().mEast;
}

// A Layout of one District for each of `eras`, in this order, side by side and each 40 m wide,
// with a Block, a Lot and on it a Main Building and a side wing.
Layout LayoutOfEras(const std::vector<std::string>& eras) {
    Layout layout;
    for (std::size_t i = 0; i < eras.size(); ++i) {
        const auto index = static_cast<std::uint32_t>(i);
        const std::int64_t west = 40 * static_cast<std::int64_t>(i);
        layout.mDistricts.push_back(
            District{.mOutline = {RectangleM(west, 0, west + 40, 40)}, .mEra = eras[i]});
        layout.mBlocks.push_back(
            Block{.mDistrict = index, .mArea = {RectangleM(west + 2, 2, west + 38, 38)}});
        layout.mLots.push_back(
            Lot{.mBlock = index, .mArea = {RectangleM(west + 2, 2, west + 38, 38)}});
        layout.mFootprints.push_back(FootprintOn(index, RectangleM(west + 4, 4, west + 20, 12), 2,
                                                 RoofType::Flat, BuildingPart::MainBuilding));
        layout.mFootprints.push_back(FootprintOn(index, RectangleM(west + 4, 12, west + 8, 30), 1,
                                                 RoofType::Flat, BuildingPart::SideWing,
                                                 2 * index));
    }
    return layout;
}

} // namespace

TEST(DrawLayout, PinsEveryColourOfTheColouredStyle) {
    const Layout layout = Example();
    const Plan plan = DrawLayout(layout);
    using enum PlanLayer;
    const std::vector<ExpectedShape> expected{
        {.mKind = ShapeKind::Area, .mColour = kDistrict, .mLineCount = 1, .mLayer = Districts},
        // The District around the other one, with its hole.
        {.mKind = ShapeKind::Area, .mColour = kDistrict, .mLineCount = 2, .mLayer = Districts},
        // The land of all streets, with the older District's Block as its hole.
        {.mKind = ShapeKind::Area, .mColour = kStreetLand, .mLineCount = 2, .mLayer = Streets},
        {.mKind = ShapeKind::Area, .mColour = kBlock, .mLineCount = 1, .mLayer = Blocks},
        {.mKind = ShapeKind::Area, .mColour = kBlock, .mLineCount = 1, .mLayer = Blocks},
        {.mKind = ShapeKind::Area, .mColour = kBlock, .mLineCount = 1, .mLayer = Blocks},
        {.mKind = ShapeKind::Area, .mColour = kBlock, .mLineCount = 1, .mLayer = Blocks},
        // Block 4, a green.
        {.mKind = ShapeKind::Area, .mColour = kGreen, .mLineCount = 1, .mLayer = Blocks},
        // The open land, in the order of the Layout: a courtyard, a green, a garden that looks
        // like a green, a playground and a square.
        {.mKind = ShapeKind::Area, .mColour = kCourtyard, .mLineCount = 1, .mLayer = Blocks},
        {.mKind = ShapeKind::Area, .mColour = kGreen, .mLineCount = 1, .mLayer = Blocks},
        {.mKind = ShapeKind::Area, .mColour = kGreen, .mLineCount = 1, .mLayer = Blocks},
        {.mKind = ShapeKind::Area, .mColour = kPlayground, .mLineCount = 1, .mLayer = Blocks},
        {.mKind = ShapeKind::Area, .mColour = kSquare, .mLineCount = 1, .mLayer = Blocks},
        // The footpath.
        {.mKind = ShapeKind::Stroke, .mColour = kFootpath, .mLineCount = 1, .mLayer = Blocks},
        // All eight Lots in one stroke.
        {.mKind = ShapeKind::Stroke, .mColour = kLotBorder, .mLineCount = 8, .mLayer = Lots},
        // Both wall lines in one stroke.
        {.mKind = ShapeKind::Stroke, .mColour = kWall, .mLineCount = 2, .mLayer = Lots},
        // The pond.
        {.mKind = ShapeKind::Area, .mColour = kWater, .mLineCount = 1, .mLayer = WaterAndRailway},
        {.mKind = ShapeKind::Area, .mColour = kMain, .mLineCount = 1, .mLayer = Buildings},
        {.mKind = ShapeKind::Area, .mColour = kMain, .mLineCount = 1, .mLayer = Buildings},
        {.mKind = ShapeKind::Area, .mColour = kRear, .mLineCount = 1, .mLayer = Buildings},
        {.mKind = ShapeKind::Area, .mColour = kMain, .mLineCount = 1, .mLayer = Buildings},
        {.mKind = ShapeKind::Area, .mColour = kMain, .mLineCount = 1, .mLayer = Buildings},
        {.mKind = ShapeKind::Area, .mColour = kMain, .mLineCount = 1, .mLayer = Buildings},
        {.mKind = ShapeKind::Area, .mColour = kMain, .mLineCount = 1, .mLayer = Buildings},
        // The church, on the Lot with an Amenity.
        {.mKind = ShapeKind::Area, .mColour = kAmenity, .mLineCount = 1, .mLayer = Buildings},
        {.mKind = ShapeKind::Area, .mColour = kMain, .mLineCount = 1, .mLayer = Buildings},
        {.mKind = ShapeKind::Area, .mColour = kSideWing, .mLineCount = 1, .mLayer = Buildings},
        // The garage and the shed.
        {.mKind = ShapeKind::Area, .mColour = kGarageOrShed, .mLineCount = 1, .mLayer = Buildings},
        {.mKind = ShapeKind::Area, .mColour = kGarageOrShed, .mLineCount = 1, .mLayer = Buildings},
        // The bay, which looks like a side wing.
        {.mKind = ShapeKind::Area, .mColour = kSideWing, .mLineCount = 1, .mLayer = Buildings},
        // The three trees, each a dot of its own.
        {.mKind = ShapeKind::Stroke, .mColour = kTree, .mLineCount = 1, .mLayer = Trees},
        {.mKind = ShapeKind::Stroke, .mColour = kTree, .mLineCount = 1, .mLayer = Trees},
        {.mKind = ShapeKind::Stroke, .mColour = kTree, .mLineCount = 1, .mLayer = Trees},
    };
    // The scale bar follows, as one stroke.
    ASSERT_EQ(plan.mShapes.size(), expected.size() + 1);
    for (std::size_t i = 0; i < expected.size(); ++i) {
        SCOPED_TRACE(i);
        EXPECT_EQ(plan.mShapes[i].mKind, expected[i].mKind);
        EXPECT_EQ(plan.mShapes[i].mColour, expected[i].mColour);
        EXPECT_EQ(plan.mShapes[i].mLines.mCount, expected[i].mLineCount);
        EXPECT_EQ(plan.mShapes[i].mLayer, expected[i].mLayer);
    }
    EXPECT_EQ(plan.mShapes.back().mKind, ShapeKind::Stroke);
    EXPECT_EQ(plan.mShapes.back().mColour, kScaleBar);
    EXPECT_EQ(plan.mShapes.back().mLayer, ScaleBar);
    EXPECT_EQ(plan.mPaper, kPaper);
}

TEST(DrawLayout, DrawsOnlyTheBuildingsBlackOnWhiteInABlackPlan) {
    const Plan plan = DrawLayout(Example(), nullptr, {.mStyle = PlanStyle::BlackPlan});
    EXPECT_EQ(plan.mPaper, HexColour(0xffffff));
    ASSERT_EQ(ShapesIn(plan, PlanLayer::Buildings).size(), Example().mFootprints.size());
    ASSERT_EQ(ShapesIn(plan, PlanLayer::ScaleBar).size(), 1U);
    for (const Shape& shape : plan.mShapes) {
        EXPECT_TRUE(shape.mLayer == PlanLayer::Buildings || shape.mLayer == PlanLayer::ScaleBar);
        EXPECT_EQ(shape.mColour, HexColour(0x1d1d1d));
    }
}

TEST(DrawLayout, ColoursEachBuildingByTheEraOfItsDistrict) {
    const Layout layout = Example();
    const Plan plan = DrawLayout(layout, nullptr, {.mStyle = PlanStyle::ByEra});
    EXPECT_EQ(plan.mPaper, HexColour(0xe9e6df));
    EXPECT_EQ(LayerRuns(plan), (std::vector<std::optional<PlanLayer>>{
                                   PlanLayer::Streets, PlanLayer::Buildings, PlanLayer::ScaleBar}));
    ASSERT_EQ(plan.mShapes.size(), 1 + layout.mFootprints.size() + 1);
    EXPECT_EQ(plan.mShapes.front().mColour, HexColour(0xffffff));
    // Lots 0 to 3 lie in the Pre-industrial District, the others in the Gründerzeit one. The church
    // has no colour of its own.
    const std::vector<Rgb8> expected{HexColour(0x7d5a3c), HexColour(0x7d5a3c), HexColour(0xb99a78),
                                     HexColour(0x7d5a3c), HexColour(0x7d5a3c), HexColour(0xa33a2c),
                                     HexColour(0xa33a2c), HexColour(0xa33a2c), HexColour(0xa33a2c),
                                     HexColour(0xb99a78), HexColour(0xb99a78), HexColour(0xd99a86),
                                     HexColour(0xb99a78)};
    ASSERT_EQ(expected.size(), layout.mFootprints.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        SCOPED_TRACE(i);
        EXPECT_EQ(plan.mShapes[1 + i].mColour, expected[i]);
    }
}

TEST(DrawLayout, GivesOtherErasTheirColoursInTurnInTheOrderTheDistrictsNameThem) {
    // Eight Districts: the three Eras with colours of their own, four others, and one of the
    // others again.
    const Layout layout = LayoutOfEras({"Baroque", "Contemporary", "Medieval", "Pre-industrial",
                                        "Baroque", "Modernist", "Gründerzeit", "Postmodern"});
    const Plan plan = DrawLayout(layout, nullptr, {.mStyle = PlanStyle::ByEra});
    const std::vector<Shape> buildings = ShapesIn(plan, PlanLayer::Buildings);
    ASSERT_EQ(buildings.size(), 16U);
    const std::vector<std::pair<Rgb8, Rgb8>> expected{
        {HexColour(0x6b7f3a), HexColour(0xb9c49a)}, // Baroque, the first other Era
        {HexColour(0x2f6f8f), HexColour(0x9cc0cf)}, // Contemporary
        {HexColour(0x7a4a86), HexColour(0xc3a5cb)}, // Medieval, the second
        {HexColour(0x7d5a3c), HexColour(0xb99a78)}, // Pre-industrial
        {HexColour(0x6b7f3a), HexColour(0xb9c49a)}, // Baroque again
        {HexColour(0xc07a1e), HexColour(0xe6c391)}, // Modernist, the third
        {HexColour(0xa33a2c), HexColour(0xd99a86)}, // Gründerzeit
        {HexColour(0x6b7f3a), HexColour(0xb9c49a)}, // Postmodern, the fourth, as the first
    };
    for (std::size_t i = 0; i < expected.size(); ++i) {
        SCOPED_TRACE(i);
        EXPECT_EQ(buildings[2 * i].mColour, expected[i].first);
        EXPECT_EQ(buildings[(2 * i) + 1].mColour, expected[i].second);
    }
}

TEST(EraColoursOfDistricts, GivesEachDistrictTheColoursOfItsEraByItsIndex) {
    const Layout layout = LayoutOfEras({"Baroque", "Contemporary", "Medieval", "Pre-industrial",
                                        "Baroque", "Modernist", "Gründerzeit", "Postmodern"});
    const std::vector<EraColours> colours = EraColoursOfDistricts(layout);
    const std::vector<EraColours> expected{
        kColoursOfOtherEras[0], // Baroque, the first other Era
        kColoursOfNamedEras[2], // Contemporary
        kColoursOfOtherEras[1], // Medieval, the second
        kColoursOfNamedEras[0], // Pre-industrial
        kColoursOfOtherEras[0], // Baroque again
        kColoursOfOtherEras[2], // Modernist, the third
        kColoursOfNamedEras[1], // Gründerzeit
        kColoursOfOtherEras[0], // Postmodern, the fourth, as the first
    };
    ASSERT_EQ(colours.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        SCOPED_TRACE(i);
        EXPECT_EQ(colours[i].mMainBuilding, expected[i].mMainBuilding);
        EXPECT_EQ(colours[i].mBuilding, expected[i].mBuilding);
    }
}

TEST(EraColoursOfDistricts, GivesNoColoursToALayoutWithoutDistricts) {
    EXPECT_TRUE(EraColoursOfDistricts(Layout{}).empty());
}

TEST(DrawLayout, GivesEveryShapeALayerInTheirDrawingOrder) {
    for (const PlanStyle style : kStyles) {
        SCOPED_TRACE(static_cast<int>(style));
        const Plan plan = DrawLayout(Example(), nullptr, {.mStyle = style});
        ASSERT_FALSE(plan.mShapes.empty());
        for (std::size_t i = 0; i < plan.mShapes.size(); ++i) {
            ASSERT_TRUE(plan.mShapes[i].mLayer.has_value()) << i;
            if (i > 0) {
                EXPECT_LE(*plan.mShapes[i - 1].mLayer, *plan.mShapes[i].mLayer) << i;
            }
        }
    }
    using enum PlanLayer;
    EXPECT_EQ(LayerRuns(DrawLayout(Example())),
              (std::vector<std::optional<PlanLayer>>{Districts, Streets, Blocks, Lots,
                                                     WaterAndRailway, Buildings, Trees, ScaleBar}));
    // The names, in drawing order.
    std::vector<std::string> names;
    for (const PlanLayer layer : {Surroundings, Districts, Streets, Blocks, Lots, WaterAndRailway,
                                  Buildings, Trees, ScaleBar}) {
        names.emplace_back(LayerName(layer));
    }
    EXPECT_EQ(names,
              (std::vector<std::string>{"surroundings", "districts", "streets", "blocks", "lots",
                                        "water-and-railway", "buildings", "trees", "scale-bar"}));
    EXPECT_LT(Surroundings, Districts);
    EXPECT_LT(Districts, Streets);
    EXPECT_LT(Streets, Blocks);
    EXPECT_LT(Blocks, Lots);
    EXPECT_LT(Lots, WaterAndRailway);
    EXPECT_LT(WaterAndRailway, Buildings);
    EXPECT_LT(Buildings, Trees);
    EXPECT_LT(Trees, ScaleBar);
}

TEST(DrawLayout, ShowsTheSameAreaInEveryStyle) {
    const PlanArea coloured = DrawLayout(Example()).mArea;
    for (const PlanStyle style : kStyles) {
        EXPECT_EQ(DrawLayout(Example(), nullptr, {.mStyle = style}).mArea, coloured);
        EXPECT_EQ(DrawLayout(Example(), nullptr, {.mStyle = style, .mScaleBar = false}).mArea,
                  DrawLayout(Example(), nullptr, kNoScaleBar).mArea);
    }
}

TEST(DrawLayout, TakesTheLongestScaleBarOfAtMostAQuarterOfTheWidth) {
    // Each limit of width, with the margin of 10 m on each side, and the bar just under it and
    // just over it. The Layout is 20 m narrower, give or take a grid unit.
    struct Case {
        double mLimitM;
        std::optional<double> mUnderM;
        double mOverM;
    };
    const std::vector<Case> cases{{.mLimitM = 200.0, .mUnderM = std::nullopt, .mOverM = 50.0},
                                  {.mLimitM = 400.0, .mUnderM = 50.0, .mOverM = 100.0},
                                  {.mLimitM = 800.0, .mUnderM = 100.0, .mOverM = 200.0},
                                  {.mLimitM = 2000.0, .mUnderM = 200.0, .mOverM = 500.0},
                                  {.mLimitM = 4000.0, .mUnderM = 500.0, .mOverM = 1000.0}};
    for (const Case& limit : cases) {
        SCOPED_TRACE(limit.mLimitM);
        const std::int64_t widthGu = MetresToGu(limit.mLimitM - 20.0);
        const Plan under = DrawLayout(LayoutOfWidth(widthGu - 1));
        const Plan over = DrawLayout(LayoutOfWidth(widthGu + 1));
        EXPECT_LT(under.mArea.mWidthM, limit.mLimitM);
        EXPECT_GT(over.mArea.mWidthM, limit.mLimitM);
        EXPECT_EQ(ScaleBarOf(under), limit.mUnderM);
        EXPECT_EQ(ScaleBarOf(over), limit.mOverM);
        EXPECT_EQ(ScaleBarLengthM(limit.mLimitM), limit.mOverM);
    }
    // Wider than 4,000 m it stays at 1,000 m.
    EXPECT_EQ(ScaleBarOf(DrawLayout(LayoutOfWidth(MetresToGu(9000.0)))), 1000.0);
}

TEST(DrawLayout, PutsTheScaleBarInAStripBelowTheDrawing) {
    const Plan plain = DrawLayout(Example(), nullptr, kNoScaleBar);
    const Plan plan = DrawLayout(Example());
    // 280 m wide, so a 50 m bar in a strip 14 m high, its digits 280 / 60 m high.
    EXPECT_EQ(plan.mArea,
              (PlanArea{.mEast = -90.0, .mNorth = -104.0, .mWidthM = 280.0, .mHeightM = 294.0}));
    ASSERT_EQ(ScaleBarOf(plan), 50.0);
    const Shape& bar = plan.mShapes.back();
    const auto lines = Span(plan.mLines, bar.mLines);
    // The bar, two ticks, one line each for "5" and "0", and three for "m".
    ASSERT_EQ(lines.size(), 8U);
    const auto line = Span(plan.mPoints, lines[0]);
    EXPECT_EQ(line.front(), (Point{.mEast = -80.0, .mNorth = -97.0}));
    EXPECT_EQ(line.back(), (Point{.mEast = -30.0, .mNorth = -97.0}));
    // Everything lies in the strip, clear of its edges by more than half a stroke.
    const double digitM = 280.0 / 60.0;
    std::size_t points = 0;
    for (const Point& point :
         Span(plan.mPoints,
              {.mFirst = lines[0].mFirst,
               .mCount = static_cast<std::uint32_t>(plan.mPoints.size() - lines[0].mFirst)})) {
        EXPECT_GE(point.mNorth, -104.0 + (digitM / 2.0));
        EXPECT_LE(point.mNorth, -90.0 - (digitM / 2.0));
        EXPECT_GE(point.mEast, -80.0);
        EXPECT_LE(point.mEast, -80.0 + 50.0 + (4.0 * digitM));
        ++points;
    }
    EXPECT_GT(points, 20U);
    // The rest of the Plan is that of the drawing without the scale bar.
    EXPECT_EQ(std::vector<Shape>(plan.mShapes.begin(), plan.mShapes.end() - 1), plain.mShapes);
    EXPECT_EQ(std::vector<Point>(plan.mPoints.begin(),
                                 plan.mPoints.begin() +
                                     static_cast<std::ptrdiff_t>(plain.mPoints.size())),
              plain.mPoints);
}

TEST(DrawLayout, TheStripChangesNothingInThePictureAboveIt) {
    const Plan plain = DrawLayout(Example(), nullptr, kNoScaleBar);
    const Plan plan = DrawLayout(Example());
    // One pixel per metre in both: 280 by 280 pixels, and 280 by 294.
    const PlanImage above = RasterisePlan(plain, 280);
    const PlanImage whole = RasterisePlan(plan, 294);
    ASSERT_EQ(above.mWidth, 280);
    ASSERT_EQ(whole.mWidth, 280);
    ASSERT_EQ(whole.mHeight, 294);
    EXPECT_TRUE(std::equal(above.mPixels.begin(), above.mPixels.end(), whole.mPixels.begin()));
    // The strip holds the bar's strokes on the paper.
    const auto strip = std::span(whole.mPixels).subspan(above.mPixels.size());
    EXPECT_TRUE(std::ranges::any_of(strip, [](const Rgba8& pixel) {
        return pixel.mRed < 0x80 && pixel.mGreen < 0x80 && pixel.mBlue < 0x80;
    }));
}

TEST(DrawLayout, DrawsALotAsAClosedThinOutline) {
    const Layout layout = Example();
    const Plan plan = DrawLayout(layout);
    const Shape& lots = plan.mShapes[kLotsShape];
    ASSERT_EQ(lots.mColour, kLotBorder);
    EXPECT_EQ(lots.mWidthM, kLotBorderWidthM);
    const auto first = Span(plan.mPoints, Span(plan.mLines, lots.mLines)[0]);
    // Lot 0 runs from (6, 6) round to where it started.
    EXPECT_EQ(first.size(), 5U);
    EXPECT_EQ(first.front(), (Point{.mEast = 6.0, .mNorth = 6.0}));
    EXPECT_EQ(first.back(), first.front());
}

TEST(DrawLayout, DrawsAWallLineAsAStrokeThatStaysOpen) {
    const Plan plan = DrawLayout(Example());
    const Shape& walls = plan.mShapes[kLotsShape + 1];
    ASSERT_EQ(walls.mColour, kWall);
    EXPECT_EQ(walls.mKind, ShapeKind::Stroke);
    EXPECT_EQ(walls.mWidthM, kWallWidthM);
    const auto lines = Span(plan.mLines, walls.mLines);
    ASSERT_EQ(lines.size(), 2U);
    // The gate lies between the two lines, from 78 m to 82 m east.
    const auto west = Span(plan.mPoints, lines[0]);
    const auto east = Span(plan.mPoints, lines[1]);
    EXPECT_EQ(
        std::vector<Point>(west.begin(), west.end()),
        (std::vector<Point>{{.mEast = 66.0, .mNorth = 38.0}, {.mEast = 78.0, .mNorth = 38.0}}));
    EXPECT_EQ(
        std::vector<Point>(east.begin(), east.end()),
        (std::vector<Point>{{.mEast = 82.0, .mNorth = 38.0}, {.mEast = 96.0, .mNorth = 38.0}}));
}

TEST(DrawLayout, ShowsOpenLandInTheColourOfItsKindAboveTheBlock) {
    const Plan plan = DrawLayout(Example(), nullptr, kNoScaleBar);
    const PlanImage image = RasterisePlan(plan, 280);
    EXPECT_EQ(ColourAt(plan, image, 30, 30), kCourtyard);
    EXPECT_EQ(ColourAt(plan, image, 60, 80), kGreen);
    // A garden looks like a green.
    EXPECT_EQ(ColourAt(plan, image, 20, -50), kGreen);
    EXPECT_EQ(ColourAt(plan, image, -50, 60), kPlayground);
    // The rest of the Block, beside the green, and the paper outside the Districts.
    EXPECT_EQ(ColourAt(plan, image, 60, 50), kBlock);
    EXPECT_EQ(ColourAt(plan, image, -85, -85), kPaper);
}

TEST(DrawLayout, DrawsEachTreeAsADotAsWideAsItsCrown) {
    const Layout layout = Example();
    const Plan plan = DrawLayout(layout, nullptr, kNoScaleBar);
    const std::vector<Shape> trees = ShapesIn(plan, PlanLayer::Trees);
    ASSERT_EQ(trees.size(), layout.mTrees.size());
    for (std::size_t i = 0; i < trees.size(); ++i) {
        SCOPED_TRACE(i);
        EXPECT_EQ(trees[i].mKind, ShapeKind::Stroke);
        EXPECT_EQ(trees[i].mColour, kTree);
        EXPECT_EQ(trees[i].mWidthM, 2.0 * GuToMetres(layout.mTrees[i].mCrownRadiusGu));
        const auto lines = Span(plan.mLines, trees[i].mLines);
        ASSERT_EQ(lines.size(), 1U);
        const auto points = Span(plan.mPoints, lines[0]);
        ASSERT_EQ(points.size(), 1U);
        EXPECT_EQ(points[0], (Point{.mEast = GuToMetres(layout.mTrees[i].mPlace.mEast),
                                    .mNorth = GuToMetres(layout.mTrees[i].mPlace.mNorth)}));
    }
    // The first tree is 6 m across, at (114, -40).
    EXPECT_EQ(trees[0].mWidthM, 6.0);
}

TEST(DrawLayout, DrawsAFootpathAsAnOpenStrokeAsWideAsItOnTheBlocks) {
    const Layout layout = Example();
    const Plan plan = DrawLayout(layout, nullptr, kNoScaleBar);
    const Shape& footpath = plan.mShapes[kLotsShape - 1];
    ASSERT_EQ(footpath.mColour, kFootpath);
    EXPECT_EQ(footpath.mKind, ShapeKind::Stroke);
    EXPECT_EQ(footpath.mLayer, PlanLayer::Blocks);
    EXPECT_EQ(footpath.mWidthM, 2.0);
    const auto lines = Span(plan.mLines, footpath.mLines);
    ASSERT_EQ(lines.size(), 1U);
    const auto points = Span(plan.mPoints, lines[0]);
    EXPECT_EQ(std::vector<Point>(points.begin(), points.end()),
              (std::vector<Point>{{.mEast = 105.0, .mNorth = -14.0},
                                  {.mEast = 130.0, .mNorth = -24.0},
                                  {.mEast = 169.0, .mNorth = -24.0}}));
}

TEST(DrawLayout, ShowsWaterTreesFootpathsSquaresAndAGreenBlockInTheirColours) {
    const Plan plan = DrawLayout(Example(), nullptr, kNoScaleBar);
    const PlanImage image = RasterisePlan(plan, 280);
    // The middle of the pond, of a tree and of the footpath, the square in front of the church,
    // and the green of Block 4 beside them all.
    EXPECT_EQ(ColourAt(plan, image, 150, -44), kWater);
    EXPECT_EQ(ColourAt(plan, image, 114, -40), kTree);
    EXPECT_EQ(ColourAt(plan, image, 150, -24), kFootpath);
    EXPECT_EQ(ColourAt(plan, image, 150, 70), kSquare);
    EXPECT_EQ(ColourAt(plan, image, 165, -55), kGreen);
}

TEST(DrawLayout, GivesABlockTheColourOfItsAmenity) {
    using CityGrammar::Detail::AmenityKind;
    const std::vector<std::pair<AmenityKind, Rgb8>> expected{
        {AmenityKind::Green, kGreen},           {AmenityKind::MarketSquare, kSquare},
        {AmenityKind::Church, kCemetery},       {AmenityKind::TownHall, kSquare},
        {AmenityKind::Square, kSquare},         {AmenityKind::School, kSquare},
        {AmenityKind::Kindergarten, kSquare},   {AmenityKind::Park, kPark},
        {AmenityKind::Playground, kPlayground}, {AmenityKind::RainBasin, kGreen},
        {AmenityKind::Cemetery, kCemetery},     {AmenityKind::MarketHall, kSquare},
        {AmenityKind::Court, kSquare},          {AmenityKind::Station, kSquare},
    };
    // Every AmenityKind, each once.
    ASSERT_EQ(expected.size(), CityGrammar::Detail::AmenityNames().size());
    Layout layout = Example();
    for (const auto& [amenity, colour] : expected) {
        SCOPED_TRACE(static_cast<int>(amenity));
        layout.mBlocks[4].mAmenity = amenity;
        const Plan plan = DrawLayout(layout, nullptr, kNoScaleBar);
        // Block 4 follows the four Blocks without an Amenity.
        EXPECT_EQ(plan.mShapes[3 + 4].mColour, colour);
        EXPECT_EQ(plan.mShapes[3].mColour, kBlock);
    }
}

TEST(DrawLayout, ShowsTreesFootpathsAndWaterInTheAreaOfThePlan) {
    // A Layout of only a tree, only a footpath or only a pond shows it, with the margin around it.
    using CityGrammar::Detail::Footpath;
    using CityGrammar::Detail::Tree;
    Layout tree;
    tree.mTrees.push_back(Tree{.mPlace = ExampleLayout::AtM(500, 400), .mCrownRadiusGu = 2048});
    EXPECT_EQ(DrawLayout(tree, nullptr, kNoScaleBar).mArea,
              (PlanArea{.mEast = 490.0, .mNorth = 390.0, .mWidthM = 20.0, .mHeightM = 20.0}));
    Layout footpath;
    footpath.mFootpaths.push_back(
        Footpath{.mCentreLine = {ExampleLayout::AtM(-300, 0), ExampleLayout::AtM(-200, 50)},
                 .mHalfWidthGu = 1024});
    EXPECT_EQ(DrawLayout(footpath, nullptr, kNoScaleBar).mArea,
              (PlanArea{.mEast = -310.0, .mNorth = -10.0, .mWidthM = 120.0, .mHeightM = 70.0}));
    Layout pond;
    pond.mWater.push_back({RectangleM(40, 60, 70, 100)});
    EXPECT_EQ(DrawLayout(pond, nullptr, kNoScaleBar).mArea,
              (PlanArea{.mEast = 30.0, .mNorth = 50.0, .mWidthM = 50.0, .mHeightM = 60.0}));
}

TEST(DrawLayout, GivesOnlyAMainBuildingOnALotWithAnAmenityTheColourOfAnAmenity) {
    Layout layout = Example();
    // A shed by the church on lot 6, and an Amenity for lot 2, whose garage stays a garage and
    // whose bay stays a bay.
    layout.mFootprints.push_back(ExampleLayout::FootprintOn(6, RectangleM(150, 60, 154, 64), 1,
                                                            RoofType::Flat, BuildingPart::Shed, 7));
    layout.mLots[2].mAmenity = CityGrammar::Detail::AmenityKind::School;
    const Plan plan = DrawLayout(layout);
    const auto colourOfFootprint = [&](std::size_t footprint) {
        return plan.mShapes[kFirstFootprintShape + footprint].mColour;
    };
    EXPECT_EQ(colourOfFootprint(3), kAmenity);
    EXPECT_EQ(colourOfFootprint(7), kAmenity);
    EXPECT_EQ(colourOfFootprint(10), kGarageOrShed);
    EXPECT_EQ(colourOfFootprint(12), kSideWing);
    EXPECT_EQ(colourOfFootprint(13), kGarageOrShed);
    EXPECT_EQ(colourOfFootprint(0), kMain);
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
    EXPECT_EQ(ColourAt(plan, image, 50, 50), kDistrict);
    EXPECT_EQ(ColourAt(plan, image, 20, 20), kBlock);
    EXPECT_EQ(ColourAt(plan, image, 5, 5), kDistrict);
    EXPECT_EQ(ColourAt(plan, image, -5, -5), kPaper);
}

TEST(DrawLayout, ShowsTheWholeLayoutWithTenMetresAroundIt) {
    const Plan plan = DrawLayout(Example(), nullptr, kNoScaleBar);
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

TEST(DrawLayout, WritesOneGroupForEachLayerThatHasShapesInTheSvg) {
    const std::vector<std::pair<PlanStyle, std::vector<std::string>>> cases{
        {PlanStyle::Coloured,
         {"districts", "streets", "blocks", "lots", "water-and-railway", "buildings", "trees",
          "scale-bar"}},
        {PlanStyle::BlackPlan, {"buildings", "scale-bar"}},
        {PlanStyle::ByEra, {"streets", "buildings", "scale-bar"}}};
    for (const auto& [style, layers] : cases) {
        SCOPED_TRACE(static_cast<int>(style));
        const Result<std::vector<std::uint8_t>> svg =
            EncodeSvg(DrawLayout(Example(), nullptr, {.mStyle = style}), 512);
        ASSERT_TRUE(svg) << svg.error().mMessage;
        const std::string text(svg->begin(), svg->end());
        EXPECT_EQ(XmlChecks::XmlProblem(text), std::nullopt);
        // The groups, in this order and each once, and nothing outside them.
        std::vector<std::string> groups;
        for (std::size_t at = text.find("<g id=\""); at != std::string::npos;
             at = text.find("<g id=\"", at + 1)) {
            const std::size_t first = at + 7;
            const std::string name = text.substr(first, text.find('"', first) - first);
            EXPECT_NE(
                text.find(std::format(
                    R"(<g id="{}" inkscape:groupmode="layer" inkscape:label="{}">)", name, name)),
                std::string::npos);
            groups.push_back(name);
        }
        EXPECT_EQ(groups, layers);
        const std::size_t paperEnd = text.find("/>\n", text.find("<rect ")) + 3;
        EXPECT_EQ(text.compare(paperEnd, 7, "<g id=\""), 0);
        std::size_t joins = 0;
        for (std::size_t at = text.find("</g>\n<g id="); at != std::string::npos;
             at = text.find("</g>\n<g id=", at + 1)) {
            ++joins;
        }
        EXPECT_EQ(joins + 1, layers.size());
        EXPECT_TRUE(text.ends_with("</g>\n</svg>\n"));
    }
}

TEST(DrawLayout, ThePictureDoesntDependOnTheLayers) {
    const Plan plan = DrawLayout(Example());
    Plan plain = plan;
    for (Shape& shape : plain.mShapes) {
        shape.mLayer = std::nullopt;
    }
    EXPECT_EQ(RasterisePlan(plan, 300), RasterisePlan(plain, 300));
}

TEST(DrawLayout, DrawsACutOffCornerAsStreetAndASmallSquareInTheColourOfASquare) {
    using CityGrammar::Detail::CornerLandKind;
    Layout layout;
    layout.mDistricts.push_back(District{.mOutline = {RectangleM(0, 0, 100, 100)}});
    layout.mBlocks.push_back(Block{.mArea = {RectangleM(10, 10, 90, 90)}});
    // Over the Block's corners, so that each shows which colour it was drawn in.
    layout.mCornerLand.push_back({.mKind = CornerLandKind::CutOff,
                                  .mArea = {{ExampleLayout::AtM(10, 10), ExampleLayout::AtM(40, 10),
                                             ExampleLayout::AtM(10, 40)}}});
    layout.mCornerLand.push_back({.mKind = CornerLandKind::SmallSquare,
                                  .mArea = {{ExampleLayout::AtM(90, 60), ExampleLayout::AtM(90, 90),
                                             ExampleLayout::AtM(60, 90)}}});
    const Plan plan = DrawLayout(layout, nullptr, kNoScaleBar);
    const PlanImage image = RasterisePlan(plan, 120);
    // The Block lies over the land of the streets; the small square over the Block.
    EXPECT_EQ(ColourAt(plan, image, 85, 85), kSquare);
    EXPECT_EQ(ColourAt(plan, image, 50, 50), kBlock);
    EXPECT_EQ(ColourAt(plan, image, 15, 15), kBlock);
    layout.mBlocks.front().mArea = {{ExampleLayout::AtM(40, 10), ExampleLayout::AtM(90, 10),
                                     ExampleLayout::AtM(90, 90), ExampleLayout::AtM(10, 90),
                                     ExampleLayout::AtM(10, 40)}};
    const Plan cut = DrawLayout(layout, nullptr, kNoScaleBar);
    EXPECT_EQ(ColourAt(cut, RasterisePlan(cut, 120), 15, 15), kStreetLand);
    // The Plan by Era draws no open land: both are streets there.
    const Plan byEra =
        DrawLayout(layout, nullptr, {.mStyle = PlanStyle::ByEra, .mScaleBar = false});
    const PlanImage byEraImage = RasterisePlan(byEra, 120);
    EXPECT_EQ(ColourAt(byEra, byEraImage, 15, 15), CityGrammar::Detail::kByEraStreetLand);
    EXPECT_EQ(ColourAt(byEra, byEraImage, 85, 85), CityGrammar::Detail::kByEraStreetLand);
}
