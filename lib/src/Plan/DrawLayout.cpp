#include "Plan/DrawLayout.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Logging.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Builds a Plan shape by shape, and keeps the extent of every point it is given.
class PlanBuilder final {
public:
    explicit PlanBuilder(Plan& plan) noexcept : mPlan(plan) {}

    // Starts a shape, to which the lines that follow belong.
    void BeginShape(ShapeKind kind, Rgb8 colour, double widthM) {
        mPlan.mShapes.push_back(CityGrammar::Shape{
            .mKind = kind,
            .mColour = colour,
            .mWidthM = widthM,
            .mLines = {.mFirst = static_cast<std::uint32_t>(mPlan.mLines.size()), .mCount = 0}});
    }

    // Adds a ring to the current shape, its first point repeated at its end for a stroke.
    void AddRing(std::span<const GridPoint> ring) {
        AddLine(ring, mPlan.mShapes.back().mKind == ShapeKind::Stroke);
    }

    // Adds a line to the current shape, its first point repeated at its end when `close`.
    void AddLine(std::span<const GridPoint> line, bool close) {
        CityGrammar::Shape& shape = mPlan.mShapes.back();
        const auto first = static_cast<std::uint32_t>(mPlan.mPoints.size());
        for (const GridPoint& point : line) {
            AddPoint(point);
        }
        if (close && !line.empty()) {
            AddPoint(line.front());
        }
        mPlan.mLines.push_back(
            {.mFirst = first, .mCount = static_cast<std::uint32_t>(mPlan.mPoints.size()) - first});
        ++shape.mLines.mCount;
    }

    // Adds an area of rings as one shape.
    void AddArea(Rgb8 colour, std::span<const Ring> rings) {
        BeginShape(ShapeKind::Area, colour, 0.0);
        for (const Ring& ring : rings) {
            AddRing(ring);
        }
    }

    // Takes a point into the extent without drawing it.
    void Include(const GridPoint& point) noexcept {
        if (!mHasPoints) {
            mLow = point;
            mHigh = point;
            mHasPoints = true;
            return;
        }
        mLow = {.mEast = std::min(mLow.mEast, point.mEast),
                .mNorth = std::min(mLow.mNorth, point.mNorth)};
        mHigh = {.mEast = std::max(mHigh.mEast, point.mEast),
                 .mNorth = std::max(mHigh.mNorth, point.mNorth)};
    }

    // The extent of every point, the origin when there was none, with the margin around it.
    [[nodiscard]] PlanArea Area() const noexcept {
        const double west = GuToMetres(mLow.mEast) - kLayoutMarginM;
        const double south = GuToMetres(mLow.mNorth) - kLayoutMarginM;
        return {.mEast = west,
                .mNorth = south,
                .mWidthM = GuToMetres(mHigh.mEast - mLow.mEast) + (2.0 * kLayoutMarginM),
                .mHeightM = GuToMetres(mHigh.mNorth - mLow.mNorth) + (2.0 * kLayoutMarginM)};
    }

private:
    void AddPoint(const GridPoint& point) {
        Include(point);
        mPlan.mPoints.push_back(
            {.mEast = GuToMetres(point.mEast), .mNorth = GuToMetres(point.mNorth)});
    }

    Plan& mPlan;
    GridPoint mLow = {};
    GridPoint mHigh = {};
    bool mHasPoints = false;
};

Rgb8 ColourOf(OpenLandKind kind) noexcept {
    switch (kind) {
    case OpenLandKind::Green:
        return kLayoutColours.mGreen;
    case OpenLandKind::Courtyard:
        return kLayoutColours.mCourtyard;
    case OpenLandKind::Playground:
        return kLayoutColours.mPlayground;
    case OpenLandKind::Garden:
        return kLayoutColours.mGarden;
    }
    return kLayoutColours.mGreen;
}

Rgb8 ColourOf(const Layout& layout, const Footprint& footprint) noexcept {
    if (footprint.mPart != BuildingPart::MainBuilding) {
        return kLayoutColours.mBuilding;
    }
    CITY_GRAMMAR_ASSERT(footprint.mLot < layout.mLots.size(), "A Footprint names its Lot");
    return layout.mLots[footprint.mLot].mAmenity.has_value() ? kLayoutColours.mAmenityBuilding
                                                             : kLayoutColours.mMainBuilding;
}

} // namespace

Plan DrawLayout(const Layout& layout, LogSink* logSink) noexcept {
    Plan plan;
    plan.mPaper = kLayoutColours.mPaper;
    PlanBuilder builder(plan);

    for (const District& district : layout.mDistricts) {
        builder.AddArea(kLayoutColours.mDistrict, district.mOutline);
    }

    // A street's centre line counts towards the extent even if its land were left out.
    for (const Street& street : layout.mStreets) {
        for (const GridPoint& point : street.mCentreLine) {
            builder.Include(point);
        }
    }
    if (!layout.mStreets.empty()) {
        if (const std::optional<Rings> land = StreetLand(layout.mStreets)) {
            builder.AddArea(kLayoutColours.mStreetLand, *land);
        } else {
            Log(logSink, LogLevel::Error, LogSource::Plan,
                "The land of {} streets could not be worked out, so the Plan leaves it out.",
                layout.mStreets.size());
        }
    }

    for (const Block& block : layout.mBlocks) {
        builder.AddArea(kLayoutColours.mBlock, block.mArea);
    }

    for (const OpenLand& land : layout.mOpenLand) {
        builder.AddArea(ColourOf(land.mKind), land.mArea);
    }

    if (!layout.mLots.empty()) {
        builder.BeginShape(ShapeKind::Stroke, kLayoutColours.mLotOutline, kLotOutlineWidthM);
        for (const Lot& lot : layout.mLots) {
            for (const Ring& ring : lot.mArea) {
                builder.AddRing(ring);
            }
        }
    }

    if (!layout.mWalls.empty()) {
        builder.BeginShape(ShapeKind::Stroke, kLayoutColours.mWall, kWallWidthM);
        for (const WallLine& wall : layout.mWalls) {
            builder.AddLine(wall.mLine, false);
        }
    }

    for (const Footprint& footprint : layout.mFootprints) {
        builder.AddArea(ColourOf(layout, footprint), std::span(&footprint.mOutline, 1));
    }

    plan.mArea = builder.Area();
    return plan;
}

} // namespace CityGrammar::Detail
