#include "Plan/DrawLayout.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Logging.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Plan/ScaleBar.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Builds a Plan shape by shape.
class PlanBuilder final {
public:
    explicit PlanBuilder(Plan& plan) noexcept : mPlan(plan) {}

    // Starts a shape in `layer`, to which the lines that follow belong.
    void BeginShape(PlanLayer layer, ShapeKind kind, Rgb8 colour, double widthM) {
        mPlan.mShapes.push_back(CityGrammar::Shape{
            .mKind = kind,
            .mColour = colour,
            .mWidthM = widthM,
            .mLines = {.mFirst = static_cast<std::uint32_t>(mPlan.mLines.size()), .mCount = 0},
            .mLayer = layer});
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

    // Adds an area of rings as one shape in `layer`.
    void AddArea(PlanLayer layer, Rgb8 colour, std::span<const Ring> rings) {
        BeginShape(layer, ShapeKind::Area, colour, 0.0);
        for (const Ring& ring : rings) {
            AddRing(ring);
        }
    }

private:
    void AddPoint(const GridPoint& point) {
        mPlan.mPoints.push_back(
            {.mEast = GuToMetres(point.mEast), .mNorth = GuToMetres(point.mNorth)});
    }

    Plan& mPlan;
};

// The extent of the points it is given, so that every style shows the same area, whatever it
// draws.
class Extent final {
public:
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

    void Include(std::span<const GridPoint> points) noexcept {
        for (const GridPoint& point : points) {
            Include(point);
        }
    }

    void Include(std::span<const Ring> rings) noexcept {
        for (const Ring& ring : rings) {
            Include(ring);
        }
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
    GridPoint mLow = {};
    GridPoint mHigh = {};
    bool mHasPoints = false;
};

// The area a Plan of the Layout shows: every point of it and of its streets' land, with the
// margin. A street's centre line counts even if its land were left out.
PlanArea AreaOf(const Layout& layout, const std::optional<Rings>& streetLand) noexcept {
    Extent extent;
    for (const District& district : layout.mDistricts) {
        extent.Include(district.mOutline);
    }
    for (const Street& street : layout.mStreets) {
        extent.Include(street.mCentreLine);
    }
    if (streetLand) {
        extent.Include(*streetLand);
    }
    for (const Block& block : layout.mBlocks) {
        extent.Include(block.mArea);
    }
    for (const OpenLand& land : layout.mOpenLand) {
        extent.Include(land.mArea);
    }
    for (const Lot& lot : layout.mLots) {
        extent.Include(lot.mArea);
    }
    for (const WallLine& wall : layout.mWalls) {
        extent.Include(wall.mLine);
    }
    for (const Footprint& footprint : layout.mFootprints) {
        extent.Include(footprint.mOutline);
    }
    return extent.Area();
}

Rgb8 ColourOf(OpenLandKind kind) noexcept {
    switch (kind) {
    case OpenLandKind::Green:
    // The spec has no colour of its own for a garden.
    case OpenLandKind::Garden:
        return kColoured.mGreen;
    case OpenLandKind::Courtyard:
        return kColoured.mCourtyard;
    case OpenLandKind::Playground:
        return kColoured.mPlayground;
    }
    return kColoured.mGreen;
}

// A Footprint's colour in the style PlanStyle::Coloured.
Rgb8 ColouredColourOf(const Layout& layout, const Footprint& footprint) noexcept {
    switch (footprint.mPart) {
    case BuildingPart::MainBuilding:
        break;
    case BuildingPart::SideWing:
        return kColoured.mSideWing;
    case BuildingPart::RearBuilding:
        return kColoured.mRearBuilding;
    case BuildingPart::Garage:
    case BuildingPart::Shed:
        return kColoured.mGarageOrShed;
    }
    CITY_GRAMMAR_ASSERT(footprint.mLot < layout.mLots.size(), "A Footprint names its Lot");
    return layout.mLots[footprint.mLot].mAmenity.has_value() ? kColoured.mAmenityBuilding
                                                             : kColoured.mMainBuilding;
}

// The colours of each District's Era in the style PlanStyle::ByEra, by the District's index. Eras
// without colours of their own take the other colours in turn, in the order in which the Districts
// first name them.
std::vector<EraColours> EraColoursOfDistricts(const Layout& layout) {
    std::vector<EraColours> colours;
    colours.reserve(layout.mDistricts.size());
    std::vector<std::string_view> otherEras;
    for (const District& district : layout.mDistricts) {
        const auto* const named = std::ranges::find(kErasWithColours, district.mEra);
        if (named != kErasWithColours.end()) {
            colours.push_back(
                kColoursOfNamedEras.at(static_cast<std::size_t>(named - kErasWithColours.begin())));
            continue;
        }
        auto other = std::ranges::find(otherEras, district.mEra);
        if (other == otherEras.end()) {
            otherEras.emplace_back(district.mEra);
            other = otherEras.end() - 1;
        }
        const auto index = static_cast<std::size_t>(other - otherEras.begin());
        colours.push_back(kColoursOfOtherEras.at(index % kColoursOfOtherEras.size()));
    }
    return colours;
}

// A Footprint's colour in the style PlanStyle::ByEra: that of the Era of its Lot's District.
Rgb8 ByEraColourOf(const Layout& layout, const std::vector<EraColours>& eraColours,
                   const Footprint& footprint) noexcept {
    CITY_GRAMMAR_ASSERT(footprint.mLot < layout.mLots.size(), "A Footprint names its Lot");
    const std::uint32_t block = layout.mLots[footprint.mLot].mBlock;
    CITY_GRAMMAR_ASSERT(block < layout.mBlocks.size(), "A Lot names its Block");
    const std::uint32_t district = layout.mBlocks[block].mDistrict;
    CITY_GRAMMAR_ASSERT(district < eraColours.size(), "A Block names its District");
    const EraColours& colours = eraColours[district];
    return footprint.mPart == BuildingPart::MainBuilding ? colours.mMainBuilding
                                                         : colours.mBuilding;
}

Rgb8 PaperOf(PlanStyle style) noexcept {
    switch (style) {
    case PlanStyle::Coloured:
        return kColoured.mPaper;
    case PlanStyle::BlackPlan:
        return kBlackPlanPaper;
    case PlanStyle::ByEra:
        return kByEraPaper;
    }
    return kColoured.mPaper;
}

} // namespace

Plan DrawLayout(const Layout& layout, LogSink* logSink, const DrawOptions& options) noexcept {
    std::optional<Rings> streetLand;
    if (!layout.mStreets.empty()) {
        streetLand = StreetLand(layout.mStreets);
        if (!streetLand) {
            Log(logSink, LogLevel::Error, LogSource::Plan,
                "The land of {} streets could not be worked out, so the Plan leaves it out.",
                layout.mStreets.size());
        }
    }

    const PlanStyle style = options.mStyle;
    const bool coloured = style == PlanStyle::Coloured;
    Plan plan;
    plan.mPaper = PaperOf(style);
    PlanBuilder builder(plan);

    if (coloured) {
        for (const District& district : layout.mDistricts) {
            builder.AddArea(PlanLayer::Districts, kColoured.mDistrict, district.mOutline);
        }
    }

    if (streetLand && style != PlanStyle::BlackPlan) {
        builder.AddArea(PlanLayer::Streets, coloured ? kColoured.mStreetLand : kByEraStreetLand,
                        *streetLand);
    }

    if (coloured) {
        for (const Block& block : layout.mBlocks) {
            builder.AddArea(PlanLayer::Blocks, kColoured.mBlock, block.mArea);
        }
        for (const OpenLand& land : layout.mOpenLand) {
            builder.AddArea(PlanLayer::Blocks, ColourOf(land.mKind), land.mArea);
        }
        if (!layout.mLots.empty()) {
            builder.BeginShape(PlanLayer::Lots, ShapeKind::Stroke, kColoured.mLotBorder,
                               kLotOutlineWidthM);
            for (const Lot& lot : layout.mLots) {
                for (const Ring& ring : lot.mArea) {
                    builder.AddRing(ring);
                }
            }
        }
        if (!layout.mWalls.empty()) {
            builder.BeginShape(PlanLayer::Lots, ShapeKind::Stroke, kColoured.mWall, kWallWidthM);
            for (const WallLine& wall : layout.mWalls) {
                builder.AddLine(wall.mLine, false);
            }
        }
    }

    const std::vector<EraColours> eraColours =
        style == PlanStyle::ByEra ? EraColoursOfDistricts(layout) : std::vector<EraColours>{};
    for (const Footprint& footprint : layout.mFootprints) {
        Rgb8 colour = kBlackPlanBuilding;
        if (style == PlanStyle::Coloured) {
            colour = ColouredColourOf(layout, footprint);
        } else if (style == PlanStyle::ByEra) {
            colour = ByEraColourOf(layout, eraColours, footprint);
        }
        builder.AddArea(PlanLayer::Buildings, colour, std::span(&footprint.mOutline, 1));
    }

    plan.mArea = AreaOf(layout, streetLand);
    if (options.mScaleBar) {
        AddScaleBar(plan);
    }
    return plan;
}

} // namespace CityGrammar::Detail
