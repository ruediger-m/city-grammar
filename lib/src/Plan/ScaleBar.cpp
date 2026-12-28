#include "Plan/ScaleBar.hpp"

#include "Basics/Assert.hpp"
#include "Plan/PlanBuilder.hpp"

#include <CityGrammar/Plan.hpp>

#include <array>
#include <cmath>
#include <format>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// A point of a glyph, in digit heights east and north of its south-west corner.
struct GlyphPoint {
    double mEast = 0.0;
    double mNorth = 0.0;
};

// Lifts the pen between two lines of a glyph.
constexpr GlyphPoint kPenUp{.mEast = -1.0, .mNorth = -1.0};

// The glyphs, each its lines one after the other, with kPenUp between them. A digit is half a digit
// height wide; the letter `m` too, and lower.
constexpr std::array<GlyphPoint, 9> kZero{{{0.1, 0.0},
                                           {0.4, 0.0},
                                           {0.5, 0.15},
                                           {0.5, 0.85},
                                           {0.4, 1.0},
                                           {0.1, 1.0},
                                           {0.0, 0.85},
                                           {0.0, 0.15},
                                           {0.1, 0.0}}};
constexpr std::array<GlyphPoint, 6> kOne{
    {{0.1, 0.8}, {0.3, 1.0}, {0.3, 0.0}, kPenUp, {0.1, 0.0}, {0.5, 0.0}}};
constexpr std::array<GlyphPoint, 7> kTwo{
    {{0.0, 0.85}, {0.15, 1.0}, {0.35, 1.0}, {0.5, 0.85}, {0.5, 0.65}, {0.0, 0.0}, {0.5, 0.0}}};
constexpr std::array<GlyphPoint, 9> kFive{{{0.5, 1.0},
                                           {0.0, 1.0},
                                           {0.0, 0.55},
                                           {0.35, 0.6},
                                           {0.5, 0.45},
                                           {0.5, 0.15},
                                           {0.35, 0.0},
                                           {0.1, 0.0},
                                           {0.0, 0.1}}};
constexpr std::array<GlyphPoint, 14> kM{{{0.0, 0.0},
                                         {0.0, 0.6},
                                         kPenUp,
                                         {0.0, 0.45},
                                         {0.1, 0.6},
                                         {0.2, 0.6},
                                         {0.25, 0.5},
                                         {0.25, 0.0},
                                         kPenUp,
                                         {0.25, 0.5},
                                         {0.3, 0.6},
                                         {0.4, 0.6},
                                         {0.5, 0.5},
                                         {0.5, 0.0}}};

constexpr double kGlyphAdvance = 0.75;
constexpr double kSpaceAdvance = 0.5;
// The width of the strokes, in digit heights.
constexpr double kStrokeWidth = 0.125;

// The glyph of a character of a scale bar's label; none for any other.
std::span<const GlyphPoint> GlyphOf(char character) noexcept {
    switch (character) {
    case '0':
        return kZero;
    case '1':
        return kOne;
    case '2':
        return kTwo;
    case '5':
        return kFive;
    case 'm':
        return kM;
    default:
        return {};
    }
}

} // namespace

std::optional<double> ScaleBarLengthM(double widthM) noexcept {
    std::optional<double> length;
    for (const double candidate : kScaleBarLengthsM) {
        if (candidate * 4.0 <= widthM) {
            length = candidate;
        }
    }
    return length;
}

void AddScaleBar(Plan& plan) {
    CITY_GRAMMAR_ASSERT(std::isfinite(plan.mArea.mWidthM) && plan.mArea.mWidthM > 0.0,
                        "the Plan's area has a width");
    const std::optional<double> lengthM = ScaleBarLengthM(plan.mArea.mWidthM);
    if (!lengthM) {
        return;
    }
    const double stripM = plan.mArea.mWidthM / 20.0;
    const double digitM = plan.mArea.mWidthM / 60.0;
    plan.mArea.mNorth -= stripM;
    plan.mArea.mHeightM += stripM;

    PlanBuilder builder(plan);
    builder.BeginShape(PlanLayer::ScaleBar, ShapeKind::Stroke, kScaleBarColour,
                       kStrokeWidth * digitM);

    const double westM = plan.mArea.mEast + kScaleBarInsetM;
    const double eastM = westM + *lengthM;
    const double middleM = plan.mArea.mNorth + (stripM / 2.0);
    const double tickM = digitM / 4.0;
    builder.AddLine(std::array<Point, 2>{Point{.mEast = westM, .mNorth = middleM},
                                         Point{.mEast = eastM, .mNorth = middleM}});
    for (const double tickEastM : {westM, eastM}) {
        builder.AddLine(std::array<Point, 2>{Point{.mEast = tickEastM, .mNorth = middleM - tickM},
                                             Point{.mEast = tickEastM, .mNorth = middleM + tickM}});
    }

    // The length beside the bar, centred on its height.
    const std::string label = std::format("{} m", *lengthM);
    double glyphWestM = eastM + (digitM / 2.0);
    const double baselineM = middleM - (digitM / 2.0);
    std::vector<Point> line;
    for (const char character : label) {
        if (character == ' ') {
            glyphWestM += kSpaceAdvance * digitM;
            continue;
        }
        for (const GlyphPoint& point : GlyphOf(character)) {
            if (point.mEast < 0.0) {
                builder.AddLine(line);
                line.clear();
                continue;
            }
            line.push_back({.mEast = glyphWestM + (point.mEast * digitM),
                            .mNorth = baselineM + (point.mNorth * digitM)});
        }
        builder.AddLine(line);
        line.clear();
        glyphWestM += kGlyphAdvance * digitM;
    }
}

} // namespace CityGrammar::Detail
