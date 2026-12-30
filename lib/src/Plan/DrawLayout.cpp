#include "Plan/DrawLayout.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Logging.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Plan/PlanBuilder.hpp"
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
    for (const Tree& tree : layout.mTrees) {
        extent.Include(tree.mPlace);
    }
    for (const Footpath& footpath : layout.mFootpaths) {
        extent.Include(footpath.mCentreLine);
    }
    for (const Rings& water : layout.mWater) {
        extent.Include(water);
    }
    for (const Footprint& footprint : layout.mFootprints) {
        extent.Include(footprint.mOutline);
    }
    return extent.Area();
}

// A Footprint's colour in the style PlanStyle::Coloured.
Rgb8 ColouredColourOf(const Layout& layout, const Footprint& footprint) noexcept {
    switch (footprint.mPart) {
    case BuildingPart::MainBuilding:
        break;
    case BuildingPart::SideWing:
    // The spec has no colour of its own for a bay.
    case BuildingPart::Bay:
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

std::vector<EraColours> EraColoursOfDistricts(const Layout& layout) {
    std::vector<EraColours> colours;
    colours.reserve(layout.mDistricts.size());
    std::vector<std::string_view> otherEras;
    for (const District& district : layout.mDistricts) {
        const auto named = static_cast<std::size_t>(std::ranges::distance(
            kErasWithColours.begin(), std::ranges::find(kErasWithColours, district.mEra)));
        if (named < kErasWithColours.size()) {
            colours.push_back(kColoursOfNamedEras.at(named));
            continue;
        }
        const auto index = static_cast<std::size_t>(
            std::ranges::distance(otherEras.begin(), std::ranges::find(otherEras, district.mEra)));
        if (index == otherEras.size()) {
            otherEras.emplace_back(district.mEra);
        }
        colours.push_back(kColoursOfOtherEras.at(index % kColoursOfOtherEras.size()));
    }
    return colours;
}

Rgb8 ColouredColourOf(OpenLandKind kind) noexcept {
    switch (kind) {
    case OpenLandKind::Green:
    // The spec has no colour of its own for a garden.
    case OpenLandKind::Garden:
        return kColoured.mGreen;
    case OpenLandKind::Courtyard:
        return kColoured.mCourtyard;
    case OpenLandKind::Playground:
        return kColoured.mPlayground;
    case OpenLandKind::Square:
        return kColoured.mSquare;
    }
    return kColoured.mGreen;
}

std::optional<Rgb8> ColouredColourOf(CornerLandKind kind) noexcept {
    switch (kind) {
    case CornerLandKind::SmallSquare:
        return ColouredColourOf(OpenLandKind::Square);
    case CornerLandKind::CutOff:
        return std::nullopt;
    }
    return std::nullopt;
}

Rgb8 ColouredColourOf(const Block& block) noexcept {
    if (!block.mAmenity.has_value()) {
        return kColoured.mBlock;
    }
    switch (*block.mAmenity) {
    case AmenityKind::Green:
    // A rain basin is a grassy hollow most of the time.
    case AmenityKind::RainBasin:
        return kColoured.mGreen;
    case AmenityKind::Park:
        return kColoured.mPark;
    // A churchyard is where the church stands among graves.
    case AmenityKind::Church:
    case AmenityKind::Cemetery:
        return kColoured.mCemetery;
    case AmenityKind::Playground:
        return kColoured.mPlayground;
    // The spec has no colours of its own for these, and the land of a public building is paved.
    case AmenityKind::MarketSquare:
    case AmenityKind::TownHall:
    case AmenityKind::Square:
    case AmenityKind::School:
    case AmenityKind::Kindergarten:
    case AmenityKind::MarketHall:
    case AmenityKind::Court:
    case AmenityKind::Station:
        return kColoured.mSquare;
    }
    return kColoured.mSquare;
}

Plan DrawLayout(const Layout& layout, LogSink* logSink, const DrawOptions& options) noexcept {
    std::optional<Rings> streetLand;
    if (HasStreetLand(layout)) {
        streetLand = StreetLandOf(layout);
        if (!streetLand) {
            Log(logSink, LogLevel::Error, LogSource::Plan,
                "The land of {} streets and {} pieces of Corner land could not be worked out, so "
                "the Plan leaves it out.",
                layout.mStreets.size(), layout.mCornerLand.size());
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
            builder.AddArea(PlanLayer::Blocks, ColouredColourOf(block), block.mArea);
        }
        for (const OpenLand& land : layout.mOpenLand) {
            builder.AddArea(PlanLayer::Blocks, ColouredColourOf(land.mKind), land.mArea);
        }
        for (const CornerLand& land : layout.mCornerLand) {
            if (const std::optional<Rgb8> colour = ColouredColourOf(land.mKind)) {
                builder.AddArea(PlanLayer::Blocks, *colour, land.mArea);
            }
        }
        // Each footpath has a width of its own, and a stroke has one width, so each is a shape.
        for (const Footpath& footpath : layout.mFootpaths) {
            builder.BeginShape(PlanLayer::Blocks, ShapeKind::Stroke, kColoured.mFootpath,
                               2.0 * GuToMetres(footpath.mHalfWidthGu));
            builder.AddLine(footpath.mCentreLine, false);
        }
        if (!layout.mLots.empty()) {
            builder.BeginShape(PlanLayer::Lots, ShapeKind::Stroke, kColoured.mLotBorder,
                               kLotBorderWidthM);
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
        for (const Rings& water : layout.mWater) {
            builder.AddArea(PlanLayer::WaterAndRailway, kColoured.mWater, water);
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

    if (coloured) {
        for (const Tree& tree : layout.mTrees) {
            builder.BeginShape(PlanLayer::Trees, ShapeKind::Stroke, kColoured.mTree,
                               2.0 * GuToMetres(tree.mCrownRadiusGu));
            builder.AddLine(std::span(&tree.mPlace, 1), false);
        }
    }

    plan.mArea = AreaOf(layout, streetLand);
    if (options.mScaleBar) {
        AddScaleBar(plan);
    }
    return plan;
}

} // namespace CityGrammar::Detail
