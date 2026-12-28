#include "Plan/ScaleBar.hpp"

#include "Basics/Assert.hpp"

#include <CityGrammar/Plan.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>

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

// Adds a line of points to the last shape of `plan`.
void AddLine(Plan& plan, std::initializer_list<Point> points) {
    const auto first = static_cast<std::uint32_t>(plan.mPoints.size());
    plan.mPoints.insert(plan.mPoints.end(), points.begin(), points.end());
    plan.mLines.push_back({.mFirst = first, .mCount = static_cast<std::uint32_t>(points.size())});
    ++plan.mShapes.back().mLines.mCount;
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

    plan.mShapes.push_back(
        Shape{.mKind = ShapeKind::Stroke,
              .mColour = kScaleBarColour,
              .mWidthM = kStrokeWidth * digitM,
              .mLines = {.mFirst = static_cast<std::uint32_t>(plan.mLines.size()), .mCount = 0},
              .mLayer = PlanLayer::ScaleBar});

    const double west = plan.mArea.mEast + kScaleBarInsetM;
    const double east = west + *lengthM;
    const double middle = plan.mArea.mNorth + (stripM / 2.0);
    const double tickM = digitM / 4.0;
    AddLine(plan, {{.mEast = west, .mNorth = middle}, {.mEast = east, .mNorth = middle}});
    AddLine(plan,
            {{.mEast = west, .mNorth = middle - tickM}, {.mEast = west, .mNorth = middle + tickM}});
    AddLine(plan,
            {{.mEast = east, .mNorth = middle - tickM}, {.mEast = east, .mNorth = middle + tickM}});

    // The length beside the bar, centred on its height.
    const std::string label = std::format("{} m", *lengthM);
    double glyphWest = east + (digitM / 2.0);
    const double baseline = middle - (digitM / 2.0);
    for (const char character : label) {
        if (character == ' ') {
            glyphWest += kSpaceAdvance * digitM;
            continue;
        }
        std::uint32_t first = static_cast<std::uint32_t>(plan.mPoints.size());
        const auto endLine = [&] {
            const auto end = static_cast<std::uint32_t>(plan.mPoints.size());
            plan.mLines.push_back({.mFirst = first, .mCount = end - first});
            ++plan.mShapes.back().mLines.mCount;
            first = end;
        };
        for (const GlyphPoint& point : GlyphOf(character)) {
            if (point.mEast < 0.0) {
                endLine();
                continue;
            }
            plan.mPoints.push_back({.mEast = glyphWest + (point.mEast * digitM),
                                    .mNorth = baseline + (point.mNorth * digitM)});
        }
        endLine();
        glyphWest += kGlyphAdvance * digitM;
    }
}

} // namespace CityGrammar::Detail
