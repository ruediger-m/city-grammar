#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Surroundings.hpp"
#include "Plan/DrawLayout.hpp"
#include "Plan/DrawSurroundings.hpp"
#include "Plan/Legend.hpp"
#include "unit/Surroundings/SurroundingsLayouts.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The Surroundings of a Borough on a Plan (#364): pale, at the very bottom, and paler the further
// they lie from the Districts.

namespace {

using CityGrammar::Plan;
using CityGrammar::PlanLayer;
using CityGrammar::PlanStyle;
using CityGrammar::Point;
using CityGrammar::Rgb8;
using CityGrammar::Shape;
using CityGrammar::Detail::DrawLayout;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::HexColour;
using CityGrammar::Detail::kSurroundingsColours;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LegendLine;
using CityGrammar::Detail::LegendOf;
using CityGrammar::Detail::StrengthAt;
using CityGrammar::Detail::Surroundings;
using SurroundingsLayouts::At;

const Layout& TheBorough() {
    static const Layout sLayout = SurroundingsLayouts::Borough();
    return sLayout;
}

const Surroundings& TheSurroundings() {
    static const Surroundings sSurroundings = SurroundingsLayouts::AroundBorough();
    return sSurroundings;
}

Plan PlanOf(PlanStyle style, const Surroundings* surroundings) {
    return DrawLayout(TheBorough(), nullptr, {.mStyle = style}, nullptr, surroundings);
}

// A shape with its points, so that two Plans can be compared shape by shape.
struct DrawnShape {
    Shape mShape;
    std::vector<std::vector<Point>> mLines;

    friend bool operator==(const DrawnShape& a, const DrawnShape& b) {
        return a.mShape.mKind == b.mShape.mKind && a.mShape.mColour == b.mShape.mColour &&
               a.mShape.mWidthM == b.mShape.mWidthM && a.mShape.mOpacity == b.mShape.mOpacity &&
               a.mShape.mLayer == b.mShape.mLayer && a.mLines == b.mLines;
    }
};

// The shapes of `plan` in `layer`, or in every layer but those of `except` when `layer` is none.
std::vector<DrawnShape> ShapesOf(const Plan& plan, std::optional<PlanLayer> layer,
                                 std::span<const PlanLayer> except = {}) {
    std::vector<DrawnShape> shapes;
    for (const Shape& shape : plan.mShapes) {
        if (layer.has_value() ? shape.mLayer != layer
                              : std::ranges::find(except, shape.mLayer) != except.end()) {
            continue;
        }
        DrawnShape drawn{.mShape = shape, .mLines = {}};
        for (const CityGrammar::Range& line : CityGrammar::Span(plan.mLines, shape.mLines)) {
            const std::span<const Point> points = CityGrammar::Span(plan.mPoints, line);
            drawn.mLines.emplace_back(points.begin(), points.end());
        }
        shapes.push_back(std::move(drawn));
    }
    return shapes;
}

// The points of `shape` of `plan`.
std::vector<Point> PointsOf(const Plan& plan, const Shape& shape) {
    std::vector<Point> points;
    for (const CityGrammar::Range& line : CityGrammar::Span(plan.mLines, shape.mLines)) {
        const std::span<const Point> each = CityGrammar::Span(plan.mPoints, line);
        points.insert(points.end(), each.begin(), each.end());
    }
    return points;
}

bool Holds(const CityGrammar::PlanArea& area, const Point& point) {
    return point.mEast >= area.mEast && point.mEast <= area.mEast + area.mWidthM &&
           point.mNorth >= area.mNorth && point.mNorth <= area.mNorth + area.mHeightM;
}

} // namespace

TEST(Surroundings, HaveTheStrengthOfTheSpec) {
    EXPECT_EQ(StrengthAt(0.0), 1.0);
    // 1.12 − 26 / 218 is a little above 1, so it is still 1 at 26 m.
    EXPECT_EQ(StrengthAt(26.0), 1.0);
    EXPECT_LT(StrengthAt(26.2), 1.0);
    EXPECT_NEAR(StrengthAt(135.0), 1.12 - (135.0 / 218.0), 1e-12);
    EXPECT_NEAR(StrengthAt(135.0), 0.5007, 0.0001);
    EXPECT_EQ(StrengthAt(250.0), 0.0);
    EXPECT_GT(StrengthAt(244.0), 0.0);
    EXPECT_EQ(StrengthAt(244.2), 0.0);
    EXPECT_NEAR(CityGrammar::Detail::DistanceOfStrengthM(0.5), 135.16, 1e-9);
}

TEST(Surroundings, MeasureTheDistanceToTheNearestOutlineOfADistrict) {
    const CityGrammar::Detail::DistrictDistance distance(TheBorough());
    const double eastM = SurroundingsLayouts::kDistrictsEastM;
    for (const double awayM : {0.0, 26.0, 135.0, 250.0}) {
        SCOPED_TRACE(awayM);
        EXPECT_DOUBLE_EQ(distance.DistanceM(At(eastM + awayM, 10.0)), awayM);
        EXPECT_DOUBLE_EQ(
            distance.DistanceM(At(-20.0, SurroundingsLayouts::kDistrictsNorthM + awayM)), awayM);
        EXPECT_DOUBLE_EQ(StrengthAt(distance.DistanceM(At(eastM + awayM, 10.0))),
                         StrengthAt(awayM));
    }
    // Off a corner, the distance is to the corner.
    EXPECT_DOUBLE_EQ(
        distance.DistanceM(At(eastM + 30.0, SurroundingsLayouts::kDistrictsNorthM + 40.0)), 50.0);
}

TEST(Surroundings, AreAroundABoroughWithTwoDistrictsARiverAndARailway) {
    const Layout& layout = TheBorough();
    const Surroundings& surroundings = TheSurroundings();
    EXPECT_EQ(layout.mDistricts.size(), 2U);
    EXPECT_TRUE(layout.mRiver.has_value());
    EXPECT_TRUE(layout.mRailway.has_value());
    const std::vector<double> blocks = CityGrammar::Detail::StrengthsOfBlocks(layout, surroundings);
    const std::vector<double> buildings =
        CityGrammar::Detail::StrengthsOfBuildings(layout, surroundings);
    EXPECT_GE(std::ranges::count_if(blocks, [](double strength) { return strength > 0.0; }), 20);
    EXPECT_GE(std::ranges::count_if(buildings, [](double strength) { return strength > 0.0; }), 60);
    // Some lie so far out that they aren't drawn, the far Block among them.
    EXPECT_GT(std::ranges::count(blocks, 0.0), 1);
    EXPECT_EQ(blocks.back(), 0.0);
    // A street runs on from the Borough's main street, as wide as it is.
    EXPECT_TRUE(std::ranges::any_of(surroundings.mStreets, [&](const auto& street) {
        return street.mCentreLine.front().mNorth == 0 &&
               street.mHalfWidthGu == layout.mStreets.front().mHalfWidthGu;
    }));
}

TEST(Surroundings, AreDrawnAtTheBottomInTheOrderColoursAndOpacitiesOfTheSpec) {
    const Surroundings& surroundings = TheSurroundings();
    const Plan plan = PlanOf(PlanStyle::Coloured, &surroundings);
    EXPECT_EQ(plan.mPaper, HexColour(0xe4e2da));
    const std::vector<double> blockStrengths =
        CityGrammar::Detail::StrengthsOfBlocks(TheBorough(), surroundings);
    const std::vector<double> buildingStrengths =
        CityGrammar::Detail::StrengthsOfBuildings(TheBorough(), surroundings);

    // What the spec asks for, in its order: the land, the pieces of the land of the streets, one
    // for each 20 m that has a strength above 0 in its middle, the Blocks and the buildings.
    struct Expected {
        Rgb8 mColour;
        double mOpacity;
    };
    std::vector<Expected> expected{{.mColour = HexColour(0xf1efe9), .mOpacity = 0.75}};
    for (int band = 0; band < 12; ++band) {
        expected.push_back(
            {.mColour = HexColour(0xffffff), .mOpacity = StrengthAt((band * 20.0) + 10.0)});
    }
    EXPECT_EQ(StrengthAt((12 * 20.0) + 10.0), 0.0);
    for (std::size_t i = 0; i < surroundings.mBlocks.size(); ++i) {
        if (blockStrengths[i] > 0.0) {
            expected.push_back({.mColour = surroundings.mBlocks[i].mOpenLand ? HexColour(0xdfe3d2)
                                                                             : HexColour(0xdcd8cf),
                                .mOpacity = blockStrengths[i]});
        }
    }
    for (const double strength : buildingStrengths) {
        if (strength > 0.0) {
            expected.push_back({.mColour = HexColour(0xbdb6aa), .mOpacity = strength});
        }
    }
    ASSERT_GT(plan.mShapes.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        SCOPED_TRACE(i);
        const Shape& shape = plan.mShapes[i];
        EXPECT_EQ(shape.mLayer, PlanLayer::Surroundings);
        EXPECT_EQ(shape.mKind, CityGrammar::ShapeKind::Area);
        EXPECT_EQ(shape.mColour, expected[i].mColour);
        EXPECT_DOUBLE_EQ(shape.mOpacity, expected[i].mOpacity);
    }
    // Nothing else is in the layer of the Surroundings, and it comes first.
    EXPECT_NE(plan.mShapes[expected.size()].mLayer, PlanLayer::Surroundings);
    EXPECT_EQ(plan.mShapes[expected.size()].mLayer, PlanLayer::Districts);
    EXPECT_EQ(
        std::ranges::count(plan.mShapes, std::optional(PlanLayer::Surroundings), &Shape::mLayer),
        static_cast<std::ptrdiff_t>(expected.size()));
    // A Block far outside isn't drawn: no shape but the land and the streets reaches it.
    for (std::size_t i = 13; i < expected.size(); ++i) {
        for (const Point& point : PointsOf(plan, plan.mShapes[i])) {
            EXPECT_LT(point.mEast, SurroundingsLayouts::kFarBlockEastM);
        }
    }
}

TEST(Surroundings, CutTheLandOfTheStreetsEvery20MOfDistance) {
    const Plan plan = PlanOf(PlanStyle::Coloured, &TheSurroundings());
    const CityGrammar::Detail::DistrictDistance distance(TheBorough());
    // Every point of a piece lies within its 20 m, up to the corners that the square joins cut
    // off, and outside the Districts.
    std::size_t checked = 0;
    for (std::size_t band = 0; band < 12; ++band) {
        const Shape& piece = plan.mShapes.at(1 + band);
        ASSERT_EQ(piece.mColour, HexColour(0xffffff));
        for (const Point& point : PointsOf(plan, piece)) {
            const double awayM =
                distance.DistanceM({.mEast = CityGrammar::Detail::MetresToGu(point.mEast),
                                    .mNorth = CityGrammar::Detail::MetresToGu(point.mNorth)});
            EXPECT_GE(awayM, (static_cast<double>(band) * 20.0) - 0.01) << band;
            EXPECT_LE(awayM, (static_cast<double>(band + 1) * 20.0 * 1.09) + 0.01) << band;
            ++checked;
        }
    }
    EXPECT_GT(checked, 100U);
}

TEST(Surroundings, LeaveEverythingOfTheLayoutAsItIsInItsOwnLayers) {
    for (const PlanStyle style : {PlanStyle::Coloured, PlanStyle::ByEra}) {
        SCOPED_TRACE(static_cast<int>(style));
        const Plan without = PlanOf(style, nullptr);
        const Plan with = PlanOf(style, &TheSurroundings());
        // The river and the railway run on to the edge of the larger area, and the scale bar
        // stands below it, so only they differ.
        const std::vector<PlanLayer> grown{PlanLayer::Surroundings, PlanLayer::WaterAndRailway,
                                           PlanLayer::ScaleBar};
        const std::vector<DrawnShape> layout = ShapesOf(without, std::nullopt, grown);
        EXPECT_GE(layout.size(), 5U);
        EXPECT_EQ(ShapesOf(with, std::nullopt, grown), layout);
        EXPECT_TRUE(ShapesOf(without, PlanLayer::Surroundings).empty());
        EXPECT_FALSE(ShapesOf(with, PlanLayer::Surroundings).empty());
    }
    EXPECT_EQ(PlanOf(PlanStyle::ByEra, &TheSurroundings()).mPaper,
              CityGrammar::Detail::kByEraPaper);
    EXPECT_EQ(PlanOf(PlanStyle::Coloured, nullptr).mPaper, CityGrammar::Detail::kColoured.mPaper);
}

TEST(Surroundings, DrawTheSameInTheColouredPlanAndThePlanByEra) {
    EXPECT_EQ(ShapesOf(PlanOf(PlanStyle::ByEra, &TheSurroundings()), PlanLayer::Surroundings),
              ShapesOf(PlanOf(PlanStyle::Coloured, &TheSurroundings()), PlanLayer::Surroundings));
}

TEST(Surroundings, GrowTheAreaToHoldEveryBlockAndBuildingWithAStrength) {
    const Surroundings& surroundings = TheSurroundings();
    // Without the scale bar, which stands below the area.
    const Plan without = DrawLayout(TheBorough(), nullptr, {.mScaleBar = false});
    const Plan with =
        DrawLayout(TheBorough(), nullptr, {.mScaleBar = false}, nullptr, &surroundings);
    EXPECT_GT(with.mArea.mWidthM, without.mArea.mWidthM + 200.0);
    EXPECT_GT(with.mArea.mHeightM, without.mArea.mHeightM + 200.0);
    const std::optional<CityGrammar::Detail::Bounds> drawn = CityGrammar::Detail::DrawnBoundsOf(
        surroundings, CityGrammar::Detail::StrengthsOfBlocks(TheBorough(), surroundings),
        CityGrammar::Detail::StrengthsOfBuildings(TheBorough(), surroundings));
    ASSERT_TRUE(drawn.has_value());
    EXPECT_DOUBLE_EQ(with.mArea.mEast, CityGrammar::Detail::GuToMetres(drawn->mWest) - 10.0);
    EXPECT_DOUBLE_EQ(with.mArea.mNorth, CityGrammar::Detail::GuToMetres(drawn->mSouth) - 10.0);
    EXPECT_LT(with.mArea.mEast + with.mArea.mWidthM, SurroundingsLayouts::kFarBlockEastM);
    std::size_t held = 0;
    for (const Shape& shape : with.mShapes) {
        if (shape.mLayer == PlanLayer::Surroundings &&
            (shape.mColour == kSurroundingsColours.mBlock ||
             shape.mColour == kSurroundingsColours.mOpenLand ||
             shape.mColour == kSurroundingsColours.mBuilding)) {
            for (const Point& point : PointsOf(with, shape)) {
                EXPECT_TRUE(Holds(with.mArea, point));
                ++held;
            }
        }
    }
    EXPECT_GT(held, 300U);
    // The river runs on to the edge of the area, in the south and in the north.
    double southM = 1e9;
    double northM = -1e9;
    for (const Shape& shape : with.mShapes) {
        if (shape.mLayer == PlanLayer::WaterAndRailway &&
            shape.mColour == CityGrammar::Detail::kColoured.mWater) {
            for (const Point& point : PointsOf(with, shape)) {
                southM = std::min(southM, point.mNorth);
                northM = std::max(northM, point.mNorth);
            }
        }
    }
    EXPECT_DOUBLE_EQ(southM, with.mArea.mNorth);
    EXPECT_DOUBLE_EQ(northM, with.mArea.mNorth + with.mArea.mHeightM);
}

TEST(Surroundings, AreLeftOutOfTheBlackPlan) {
    EXPECT_EQ(PlanOf(PlanStyle::BlackPlan, &TheSurroundings()),
              PlanOf(PlanStyle::BlackPlan, nullptr));
    EXPECT_EQ(LegendOf(TheBorough(), PlanStyle::BlackPlan, &TheSurroundings()),
              LegendOf(TheBorough(), PlanStyle::BlackPlan));
}

TEST(Surroundings, HaveALineInTheLegendInsteadOfTheFields) {
    // The names of `lines` but those of the river and the railway, which the larger area of a
    // Plan with Surroundings reaches.
    const auto names = [](const std::vector<LegendLine>& lines) {
        std::vector<std::string> each;
        for (const LegendLine& line : lines) {
            const std::vector<std::string> ofLines{
                "Water", "Bank", "Quay", "Land of the railway", "Embankment", "Track"};
            if (std::ranges::find(ofLines, line.mName) == ofLines.end()) {
                each.push_back(line.mName);
            }
        }
        return each;
    };
    const std::vector<LegendLine> without = LegendOf(TheBorough(), PlanStyle::Coloured);
    const std::vector<LegendLine> with =
        LegendOf(TheBorough(), PlanStyle::Coloured, &TheSurroundings());
    EXPECT_EQ(names(without).size(), without.size());
    EXPECT_GT(with.size(), names(with).size());
    std::vector<std::string> expected = names(without);
    const auto fields = std::ranges::find(expected, "Fields");
    ASSERT_NE(fields, expected.end());
    *fields = "Surroundings";
    EXPECT_EQ(names(with), expected);
    const auto line = std::ranges::find(with, std::string("Surroundings"), &LegendLine::mName);
    ASSERT_NE(line, with.end());
    EXPECT_EQ(line->mColour, HexColour(0xbdb6aa));
    EXPECT_EQ(line->mMark, CityGrammar::Detail::LegendMark::Area);

    const std::vector<LegendLine> byEra =
        LegendOf(TheBorough(), PlanStyle::ByEra, &TheSurroundings());
    std::vector<LegendLine> byEraExpected = LegendOf(TheBorough(), PlanStyle::ByEra);
    byEraExpected.push_back({.mName = "Surroundings", .mColour = HexColour(0xbdb6aa)});
    EXPECT_EQ(byEra, byEraExpected);
}

TEST(Surroundings, GiveTheSamePlanSvgAndPixelsOnOneThreadAndOnMany) {
    const Plan plan = PlanOf(PlanStyle::Coloured, &TheSurroundings());
    EXPECT_EQ(PlanOf(PlanStyle::Coloured, &TheSurroundings()), plan);
    const CityGrammar::Result<std::vector<std::uint8_t>> svg = CityGrammar::EncodeSvg(plan, 800);
    ASSERT_TRUE(svg.has_value());
    const CityGrammar::Result<std::vector<std::uint8_t>> again = CityGrammar::EncodeSvg(plan, 800);
    ASSERT_TRUE(again.has_value());
    EXPECT_EQ(*again, *svg);
    CityGrammar::ThreadPool pool(8);
    const CityGrammar::PlanImage alone = CityGrammar::RasterisePlan(plan, 800);
    EXPECT_EQ(CityGrammar::RasterisePlan(plan, 800, &pool), alone);
    EXPECT_FALSE(alone.mPixels.empty());
}

TEST(Surroundings, StopDrawingWhenTheFlagIsSet) {
    const std::atomic<bool> stop = true;
    const Plan plan = DrawLayout(TheBorough(), nullptr, {}, &stop, &TheSurroundings());
    EXPECT_TRUE(plan.mShapes.empty());
    const std::atomic<bool> going = false;
    EXPECT_EQ(DrawLayout(TheBorough(), nullptr, {}, &going, &TheSurroundings()),
              PlanOf(PlanStyle::Coloured, &TheSurroundings()));
}
