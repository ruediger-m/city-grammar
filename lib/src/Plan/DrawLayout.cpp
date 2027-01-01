#include "Plan/DrawLayout.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Logging.hpp"
#include "Basics/Stop.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Layout/Bank.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Passages.hpp"
#include "Layout/StreetLand.hpp"
#include "Plan/DrawSurroundings.hpp"
#include "Plan/PlanBuilder.hpp"
#include "Plan/Platforms.hpp"
#include "Plan/ScaleBar.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// How many shapes of one kind DrawLayout adds between two looks at the flag `stop`: often enough
// to stop soon, also for a Plan of 5,000 Main Buildings, and seldom enough to cost nothing.
constexpr std::size_t kShapesBetweenStops = 256;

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

    // The extent of every point, the origin when there was none, with the margin around it, as a
    // canonical ring on the grid.
    [[nodiscard]] Ring AreaRing() const {
        const std::int64_t marginGu = MetresToGu(kLayoutMarginM);
        const std::int64_t west = mLow.mEast - marginGu;
        const std::int64_t south = mLow.mNorth - marginGu;
        const std::int64_t east = mHigh.mEast + marginGu;
        const std::int64_t north = mHigh.mNorth + marginGu;
        return {{.mEast = west, .mNorth = south},
                {.mEast = east, .mNorth = south},
                {.mEast = east, .mNorth = north},
                {.mEast = west, .mNorth = north}};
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

// The extent of every point of the Layout and of its streets' land. A street's centre line counts
// even if its land were left out. The river, the railway and the Passages don't count.
Extent ExtentOf(const Layout& layout, const std::optional<Rings>& streetLand) noexcept {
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
    return extent;
}

// The extent of ExtentOf, and of `surroundings`, the rectangle round what a Plan shows of them.
Extent ExtentOf(const Layout& layout, const std::optional<Rings>& streetLand,
                const std::optional<Bounds>& surroundings) noexcept {
    Extent extent = ExtentOf(layout, streetLand);
    if (surroundings.has_value()) {
        extent.Include({.mEast = surroundings->mWest, .mNorth = surroundings->mSouth});
        extent.Include({.mEast = surroundings->mEast, .mNorth = surroundings->mNorth});
    }
    return extent;
}

// A rectangle, in metres.
struct Box {
    double mWest = 0.0;
    double mSouth = 0.0;
    double mEast = 0.0;
    double mNorth = 0.0;
};

// The rectangle `ring` stands for, less `insetM` on every side: a ring of Extent::AreaRing, whose
// first corner is the south-west one and whose third the north-east one.
Box BoxOf(const Ring& ring, double insetM) noexcept {
    return {.mWest = GuToMetres(ring[0].mEast) + insetM,
            .mSouth = GuToMetres(ring[0].mNorth) + insetM,
            .mEast = GuToMetres(ring[2].mEast) - insetM,
            .mNorth = GuToMetres(ring[2].mNorth) - insetM};
}

Point ToPoint(const GridPoint& point) noexcept {
    return {.mEast = GuToMetres(point.mEast), .mNorth = GuToMetres(point.mNorth)};
}

Point Lerp(const Point& a, const Point& b, double share) noexcept {
    return {.mEast = a.mEast + ((b.mEast - a.mEast) * share),
            .mNorth = a.mNorth + ((b.mNorth - a.mNorth) * share)};
}

// Adds the parts of `line` within `box` to `out`, each a line of two points or more (Liang and
// Barsky, segment by segment).
void AddClipped(std::span<const Point> line, const Box& box, std::vector<PlanLine>& out) {
    PlanLine current;
    const auto flush = [&] {
        if (current.size() >= 2) {
            out.push_back(std::move(current));
        }
        current.clear();
    };
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        const Point& a = line[i];
        const Point& b = line[i + 1];
        const double dEast = b.mEast - a.mEast;
        const double dNorth = b.mNorth - a.mNorth;
        double from = 0.0;
        double to = 1.0;
        bool inside = true;
        // Each pair: how fast the segment moves towards the inside of an edge, and how far inside
        // of it the segment starts.
        for (const auto& [towards, startsInside] :
             {std::pair{dEast, a.mEast - box.mWest}, std::pair{-dEast, box.mEast - a.mEast},
              std::pair{dNorth, a.mNorth - box.mSouth},
              std::pair{-dNorth, box.mNorth - a.mNorth}}) {
            if (towards == 0.0) {
                inside = inside && startsInside >= 0.0;
                continue;
            }
            const double at = -startsInside / towards;
            if (towards > 0.0) {
                from = std::max(from, at);
            } else {
                to = std::min(to, at);
            }
        }
        if (!inside || from > to) {
            flush();
            continue;
        }
        if (current.empty() || from > 0.0) {
            flush();
            current.push_back(Lerp(a, b, from));
        }
        current.push_back(Lerp(a, b, to));
        if (to < 1.0) {
            flush();
        }
    }
    flush();
}

// `line` moved `byM` metres to its left, each corner mitred. The line is smooth, so no corner is
// sharp enough to need a limit.
PlanLine Beside(std::span<const GridPoint> line, double byM) {
    std::vector<Point> normals;
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        const Point a = ToPoint(line[i]);
        const Point b = ToPoint(line[i + 1]);
        const double east = b.mEast - a.mEast;
        const double north = b.mNorth - a.mNorth;
        const double lengthM = std::sqrt((east * east) + (north * north));
        normals.push_back({.mEast = -north / lengthM, .mNorth = east / lengthM});
    }
    PlanLine beside;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const Point& before = normals[i == 0 ? 0 : i - 1];
        const Point& after = normals[std::min(i, normals.size() - 1)];
        const Point sum{.mEast = before.mEast + after.mEast,
                        .mNorth = before.mNorth + after.mNorth};
        // The mitre reaches byM from both segments: along the sum, by byM over its cosine to each.
        const double dot = (sum.mEast * after.mEast) + (sum.mNorth * after.mNorth);
        const Point at = ToPoint(line[i]);
        beside.push_back({.mEast = at.mEast + (sum.mEast * byM / dot),
                          .mNorth = at.mNorth + (sum.mNorth * byM / dot)});
    }
    return beside;
}

// Adds the dashes along the edge from `from` to `to` to `out`, within `box`.
void AddDashes(const GridPoint& from, const GridPoint& to, const Box& box,
               std::vector<PlanLine>& out) {
    const Point a = ToPoint(from);
    const Point b = ToPoint(to);
    const double east = b.mEast - a.mEast;
    const double north = b.mNorth - a.mNorth;
    const double lengthM = std::sqrt((east * east) + (north * north));
    for (int dash = 0; static_cast<double>(dash) * (kDashM + kDashGapM) < lengthM; ++dash) {
        const double startM = static_cast<double>(dash) * (kDashM + kDashGapM);
        const std::array<Point, 2> piece{Lerp(a, b, startM / lengthM),
                                         Lerp(a, b, std::min(startM + kDashM, lengthM) / lengthM)};
        AddClipped(piece, box, out);
    }
}

// What a Plan shows of the river and the railway of `layout`, cut off at `areaRing`, with
// `streetLand` the land of its streets.
std::optional<LinesOnPlan> LinesWithin(const Layout& layout, const Rings& streetLand,
                                       const Ring& areaRing) {
    LinesOnPlan lines;
    const std::span<const Ring> area(&areaRing, 1);
    const LinesLook look = LookOfLines(layout);
    // Each step may fail only when Clipper2 does, which is our bug.
    bool failed = false;
    const auto boolean = [&](BooleanOperation operation, std::span<const Ring> a,
                             std::span<const Ring> b) {
        std::optional<Rings> result = Boolean(operation, a, b);
        failed = failed || !result.has_value();
        return std::move(result).value_or(Rings{});
    };
    const auto within = [&](std::span<const Ring> rings) {
        return boolean(BooleanOperation::Intersection, rings, area);
    };
    if (layout.mRiver.has_value()) {
        const River& river = *layout.mRiver;
        const double halfLandM =
            RiverValues(layout.mLinesInBorough, GuToMetres(river.mWaterWidthGu)).mHalfLandM;
        std::optional<Bank> bank = BankOf(layout, streetLand, halfLandM, area);
        failed = failed || !bank.has_value();
        if (bank.has_value()) {
            lines.mBank = std::move(bank->mGreen);
            lines.mQuay = std::move(bank->mQuay);
        }
        lines.mWater = within(river.mWater);
    }
    if (layout.mRailway.has_value()) {
        const Railway& railway = *layout.mRailway;
        lines.mRailwayLand =
            within(boolean(BooleanOperation::Difference, railway.mLand, streetLand));
        const std::optional<Rings> visible = VisibleRailway(layout);
        failed = failed || !visible.has_value();
        const std::optional<std::vector<Rings>> platforms = PlatformsOf(layout);
        failed = failed || !platforms.has_value();
        for (const Rings& platform : platforms.value_or(std::vector<Rings>{})) {
            if (Rings shown = within(platform); !shown.empty()) {
                lines.mPlatforms.push_back(std::move(shown));
            }
        }
        if (look.mEmbankment) {
            lines.mEmbankment = within(visible.value_or(Rings{}));
            const double halfM = GuToMetres(look.mRailwayWidthGu) / 2.0;
            for (const double sideM : {halfM, -halfM}) {
                AddClipped(Beside(railway.mCentreLine, sideM),
                           BoxOf(areaRing, kEmbankmentEdgeWidthM / 2.0), lines.mEmbankmentEdges);
            }
        }
        for (const double sideM : {kTracksApartM / 2.0, -kTracksApartM / 2.0}) {
            AddClipped(Beside(railway.mCentreLine, sideM), BoxOf(areaRing, kTrackWidthM / 2.0),
                       lines.mTracks);
        }
        // An edge of a Passage runs across the visible railway, along a side of its street, where
        // its middle lies well inside it: one along the edge of the visible railway doesn't.
        const std::optional<Rings> inner =
            look.mEmbankment
                ? OffsetRings(visible.value_or(Rings{}), -MetresToGu(kStreetSideWithinEmbankmentM),
                              OffsetJoin::Mitre)
                : std::optional<Rings>(Rings{});
        failed = failed || !inner.has_value();
        const Box dashBox = BoxOf(areaRing, kStreetSideWidthM / 2.0);
        for (const Passage& passage : layout.mPassages) {
            if (passage.mLine != LineKind::Railway) {
                continue;
            }
            if (!look.mEmbankment) {
                // The Passage is as wide as the embankment, and the railway narrower here.
                Rings onGround = within(boolean(BooleanOperation::Intersection, passage.mArea,
                                                visible.value_or(Rings{})));
                if (!onGround.empty()) {
                    lines.mRailwayPassagesOnGround.push_back(std::move(onGround));
                }
                continue;
            }
            for (const Ring& ring : passage.mArea) {
                for (std::size_t i = 0; i < ring.size(); ++i) {
                    const GridPoint& from = ring[i];
                    const GridPoint& to = ring[(i + 1) % ring.size()];
                    if (MiddleInsideLand(inner.value_or(Rings{}), from, to)) {
                        AddDashes(from, to, dashBox, lines.mStreetSides);
                    }
                }
            }
        }
    }
    for (const Passage& passage : layout.mPassages) {
        if (passage.mLine == LineKind::River) {
            if (Rings bridge = within(passage.mArea); !bridge.empty()) {
                lines.mBridges.push_back(std::move(bridge));
            }
        }
    }
    if (failed) {
        return std::nullopt;
    }
    return lines;
}

// What a Plan shows of the river and the railway of `layout`, cut off at the area DrawLayout shows,
// with `streetLand` the land of its streets: std::nullopt without streets, and when StreetLandOf
// failed. In the second case this is std::nullopt too, because the area isn't known then.
// `surroundings` is the rectangle round what the Plan shows of the Surroundings, if any.
std::optional<LinesOnPlan> LinesOnPlanWith(const Layout& layout,
                                           const std::optional<Rings>& streetLand,
                                           const std::optional<Bounds>& surroundings) {
    if (!streetLand.has_value() && HasStreetLand(layout)) {
        return std::nullopt;
    }
    return LinesWithin(layout, streetLand.value_or(Rings{}),
                       ExtentOf(layout, streetLand, surroundings).AreaRing());
}

// Whether `layout` has anything of the river and the railway to draw.
bool HasLines(const Layout& layout) noexcept {
    return layout.mRiver.has_value() || layout.mRailway.has_value() || !layout.mPassages.empty();
}

// Adds what a Plan shows of the river and the railway, in the layer `water-and-railway`, the
// platforms in `platformColour`.
void AddLines(PlanBuilder& builder, const LinesOnPlan& lines, Rgb8 platformColour) {
    constexpr PlanLayer kLayer = PlanLayer::WaterAndRailway;
    const auto area = [&](Rgb8 colour, const Rings& rings) {
        if (!rings.empty()) {
            builder.AddArea(kLayer, colour, rings);
        }
    };
    const auto stroke = [&](Rgb8 colour, double widthM, const std::vector<PlanLine>& strokes) {
        if (strokes.empty()) {
            return;
        }
        builder.BeginShape(kLayer, ShapeKind::Stroke, colour, widthM);
        for (const PlanLine& line : strokes) {
            builder.AddLine(line);
        }
    };
    area(kLineColours.mBank, lines.mBank);
    area(kLineColours.mQuay, lines.mQuay);
    area(kColoured.mWater, lines.mWater);
    area(kLineColours.mRailwayLand, lines.mRailwayLand);
    area(kLineColours.mEmbankment, lines.mEmbankment);
    for (const Rings& platform : lines.mPlatforms) {
        area(platformColour, platform);
    }
    stroke(kLineColours.mEmbankmentEdge, kEmbankmentEdgeWidthM, lines.mEmbankmentEdges);
    // Each area by itself, so that two that overlap don't cancel each other.
    for (const Rings& onGround : lines.mRailwayPassagesOnGround) {
        area(kColoured.mStreetLand, onGround);
    }
    stroke(kLineColours.mTrack, kTrackWidthM, lines.mTracks);
    stroke(kColoured.mStreetLand, kStreetSideWidthM, lines.mStreetSides);
    for (const Rings& bridge : lines.mBridges) {
        area(kColoured.mStreetLand, bridge);
    }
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

std::optional<LinesOnPlan> LinesOnPlanOf(const Layout& layout,
                                         const Surroundings* surroundings) noexcept {
    if (!HasLines(layout)) {
        return LinesOnPlan{};
    }
    std::optional<Bounds> drawn;
    if (surroundings != nullptr) {
        drawn = StrengthsOf(layout, *surroundings).mDrawn;
    }
    return LinesOnPlanWith(
        layout, HasStreetLand(layout) ? StreetLandOf(layout) : std::optional<Rings>(), drawn);
}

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

Plan DrawLayout(const Layout& layout, LogSink* logSink, const DrawOptions& options,
                const std::atomic<bool>* stop, const Surroundings* surroundings) noexcept {
    Plan plan;
    // Whether the host has stopped the work, looked at for every kShapesBetweenStops-th shape of a
    // kind: the shape with the index `index`, 0 between two kinds.
    const auto stopped = [stop](std::size_t index = 0) {
        return index % kShapesBetweenStops == 0 && IsStopped(stop);
    };
    if (stopped()) {
        return plan;
    }
    std::optional<Rings> streetLand;
    if (HasStreetLand(layout)) {
        streetLand = StreetLandOf(layout);
        // The land of the streets is one call to Clipper2, so the flag waits for its end.
        if (stopped()) {
            return plan;
        }
        if (!streetLand) {
            Log(logSink, LogLevel::Error, LogSource::Plan,
                "The land of {} streets and {} pieces of Corner land could not be worked out, so "
                "the Plan leaves it out.",
                layout.mStreets.size(), layout.mCornerLand.size());
        }
    }

    const PlanStyle style = options.mStyle;
    const bool coloured = style == PlanStyle::Coloured;
    plan.mPaper = PaperOf(style);
    PlanBuilder builder(plan);

    // What the Plan shows of the Surroundings, at the very bottom; the black plan leaves them out.
    std::optional<Bounds> surroundingsDrawn;
    if (surroundings != nullptr && style != PlanStyle::BlackPlan) {
        const std::optional<SurroundingsOnPlan> shown =
            SurroundingsOnPlanOf(layout, *surroundings, stop);
        if (stopped()) {
            return plan;
        }
        if (shown.has_value()) {
            if (coloured) {
                plan.mPaper = kSurroundingsColours.mPaper;
            }
            AddSurroundings(builder, plan, *shown);
            surroundingsDrawn = shown->mDrawn;
        } else {
            Log(logSink, LogLevel::Error, LogSource::Plan,
                "What the Plan shows of the Surroundings could not be worked out, so it leaves "
                "them out.");
        }
    }

    if (coloured) {
        for (std::size_t i = 0; i < layout.mDistricts.size(); ++i) {
            if (stopped(i)) {
                return plan;
            }
            builder.AddArea(PlanLayer::Districts, kColoured.mDistrict,
                            layout.mDistricts[i].mOutline);
        }
    }

    if (streetLand && style != PlanStyle::BlackPlan) {
        builder.AddArea(PlanLayer::Streets, coloured ? kColoured.mStreetLand : kByEraStreetLand,
                        *streetLand);
    }

    if (coloured) {
        for (std::size_t i = 0; i < layout.mBlocks.size(); ++i) {
            if (stopped(i)) {
                return plan;
            }
            const Block& block = layout.mBlocks[i];
            builder.AddArea(PlanLayer::Blocks, ColouredColourOf(block), block.mArea);
        }
        for (std::size_t i = 0; i < layout.mOpenLand.size(); ++i) {
            if (stopped(i)) {
                return plan;
            }
            const OpenLand& land = layout.mOpenLand[i];
            builder.AddArea(PlanLayer::Blocks, ColouredColourOf(land.mKind), land.mArea);
        }
        for (std::size_t i = 0; i < layout.mCornerLand.size(); ++i) {
            if (stopped(i)) {
                return plan;
            }
            const CornerLand& land = layout.mCornerLand[i];
            if (const std::optional<Rgb8> colour = ColouredColourOf(land.mKind)) {
                builder.AddArea(PlanLayer::Blocks, *colour, land.mArea);
            }
        }
        // Each footpath has a width of its own, and a stroke has one width, so each is a shape.
        for (std::size_t i = 0; i < layout.mFootpaths.size(); ++i) {
            if (stopped(i)) {
                return plan;
            }
            const Footpath& footpath = layout.mFootpaths[i];
            builder.BeginShape(PlanLayer::Blocks, ShapeKind::Stroke, kColoured.mFootpath,
                               2.0 * GuToMetres(footpath.mHalfWidthGu));
            builder.AddLine(footpath.mCentreLine, false);
        }
        if (!layout.mLots.empty()) {
            builder.BeginShape(PlanLayer::Lots, ShapeKind::Stroke, kColoured.mLotBorder,
                               kLotBorderWidthM);
            // One shape, but as many rings as a shape of each Lot would have.
            for (std::size_t i = 0; i < layout.mLots.size(); ++i) {
                if (stopped(i)) {
                    return plan;
                }
                for (const Ring& ring : layout.mLots[i].mArea) {
                    builder.AddRing(ring);
                }
            }
        }
        if (!layout.mWalls.empty()) {
            builder.BeginShape(PlanLayer::Lots, ShapeKind::Stroke, kColoured.mWall, kWallWidthM);
            for (std::size_t i = 0; i < layout.mWalls.size(); ++i) {
                if (stopped(i)) {
                    return plan;
                }
                builder.AddLine(layout.mWalls[i].mLine, false);
            }
        }
        for (const Rings& water : layout.mWater) {
            builder.AddArea(PlanLayer::WaterAndRailway, kColoured.mWater, water);
        }
        if (HasLines(layout)) {
            if (stopped()) {
                return plan;
            }
            const std::optional<LinesOnPlan> lines =
                LinesOnPlanWith(layout, streetLand, surroundingsDrawn);
            if (stopped()) {
                return plan;
            }
            if (lines.has_value()) {
                AddLines(builder, *lines, PlatformColourOf(LookOfLines(layout)));
            } else {
                Log(logSink, LogLevel::Error, LogSource::Plan,
                    "What the Plan shows of the river and the railway could not be worked out, so "
                    "it leaves them out.");
            }
        }
    }

    const std::vector<EraColours> eraColours =
        style == PlanStyle::ByEra ? EraColoursOfDistricts(layout) : std::vector<EraColours>{};
    for (std::size_t i = 0; i < layout.mFootprints.size(); ++i) {
        if (stopped(i)) {
            return plan;
        }
        const Footprint& footprint = layout.mFootprints[i];
        Rgb8 colour = kBlackPlanBuilding;
        if (style == PlanStyle::Coloured) {
            colour = ColouredColourOf(layout, footprint);
        } else if (style == PlanStyle::ByEra) {
            colour = ByEraColourOf(layout, eraColours, footprint);
        }
        builder.AddArea(PlanLayer::Buildings, colour, std::span(&footprint.mOutline, 1));
    }

    if (coloured) {
        for (std::size_t i = 0; i < layout.mTrees.size(); ++i) {
            if (stopped(i)) {
                return plan;
            }
            const Tree& tree = layout.mTrees[i];
            builder.BeginShape(PlanLayer::Trees, ShapeKind::Stroke, kColoured.mTree,
                               2.0 * GuToMetres(tree.mCrownRadiusGu));
            builder.AddLine(std::span(&tree.mPlace, 1), false);
        }
    }

    if (stopped()) {
        return plan;
    }
    plan.mArea = ExtentOf(layout, streetLand, surroundingsDrawn).Area();
    if (options.mScaleBar) {
        AddScaleBar(plan);
    }
    return plan;
}

} // namespace CityGrammar::Detail
