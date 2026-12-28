#include "Plan/PlanBuilder.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Grid.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>

#include <cstdint>
#include <span>

namespace CityGrammar::Detail {

void PlanBuilder::BeginShape(PlanLayer layer, ShapeKind kind, Rgb8 colour, double widthM) {
    mPlan.mShapes.push_back(
        Shape{.mKind = kind,
              .mColour = colour,
              .mWidthM = widthM,
              .mLines = {.mFirst = static_cast<std::uint32_t>(mPlan.mLines.size()), .mCount = 0},
              .mLayer = layer});
}

void PlanBuilder::AddRing(std::span<const GridPoint> ring) {
    CITY_GRAMMAR_ASSERT(!mPlan.mShapes.empty(), "a shape has begun");
    AddLine(ring, mPlan.mShapes.back().mKind == ShapeKind::Stroke);
}

void PlanBuilder::AddLine(std::span<const GridPoint> line, bool close) {
    const auto first = static_cast<std::uint32_t>(mPlan.mPoints.size());
    for (const GridPoint& point : line) {
        mPlan.mPoints.push_back(
            {.mEast = GuToMetres(point.mEast), .mNorth = GuToMetres(point.mNorth)});
    }
    if (close && !line.empty()) {
        mPlan.mPoints.push_back(mPlan.mPoints[first]);
    }
    EndLine(first);
}

void PlanBuilder::AddLine(std::span<const Point> line) {
    const auto first = static_cast<std::uint32_t>(mPlan.mPoints.size());
    mPlan.mPoints.insert(mPlan.mPoints.end(), line.begin(), line.end());
    EndLine(first);
}

void PlanBuilder::AddArea(PlanLayer layer, Rgb8 colour, std::span<const Ring> rings) {
    BeginShape(layer, ShapeKind::Area, colour, 0.0);
    for (const Ring& ring : rings) {
        AddRing(ring);
    }
}

void PlanBuilder::EndLine(std::uint32_t firstPoint) {
    CITY_GRAMMAR_ASSERT(!mPlan.mShapes.empty(), "a shape has begun");
    mPlan.mLines.push_back(
        {.mFirst = firstPoint,
         .mCount = static_cast<std::uint32_t>(mPlan.mPoints.size()) - firstPoint});
    ++mPlan.mShapes.back().mLines.mCount;
}

} // namespace CityGrammar::Detail
