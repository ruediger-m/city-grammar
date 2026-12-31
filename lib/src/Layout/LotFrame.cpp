#include "Layout/LotFrame.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// How long an edge of a Lot has to be to say which way its street runs, in metres, as in the
// fronts of `nearest_front` (Lots/Lots.hpp). Rounding leaves jogs of a grid unit.
constexpr double kShortestCornerEdgeM = 0.25;

// The extent along `back` of the outer ring at the `across` position `acrossM`: from the lowest to
// the highest point where the line there meets the ring.
double ExtentAt(const LotFrame& frame, const Ring& outline, double acrossM) noexcept {
    double lowest = std::numeric_limits<double>::infinity();
    double highest = -std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const GridPoint& from = outline[i];
        const GridPoint& to = outline[(i + 1) % outline.size()];
        const double fromAcross = frame.AcrossOf(from);
        const double toAcross = frame.AcrossOf(to);
        const double fromBack = frame.BackOf(from);
        const double toBack = frame.BackOf(to);
        if (fromAcross == acrossM) {
            lowest = std::min(lowest, fromBack);
            highest = std::max(highest, fromBack);
        }
        if ((fromAcross < acrossM && acrossM < toAcross) ||
            (toAcross < acrossM && acrossM < fromAcross)) {
            const double back =
                fromBack + ((toBack - fromBack) * (acrossM - fromAcross) / (toAcross - fromAcross));
            lowest = std::min(lowest, back);
            highest = std::max(highest, back);
        }
    }
    return highest > lowest ? highest - lowest : 0.0;
}

// LotFrame::mDepthM of the Lot with the outer ring `outline`, from the other values of `frame`.
double DepthOf(const LotFrame& frame, const Ring& outline) noexcept {
    // Corners this near an end lie at it, up to the rounding to the grid.
    const double insetM = GuToMetres(2 * kRoundingGu);
    const double leftM = frame.mLeftM + insetM;
    const double rightM = frame.mRightM - insetM;
    if (leftM >= rightM) {
        return ExtentAt(frame, outline, (frame.mLeftM + frame.mRightM) / 2.0);
    }
    std::size_t atLeft = 0;
    std::size_t atRight = 0;
    double depthM = std::numeric_limits<double>::infinity();
    for (const GridPoint& point : outline) {
        const double acrossM = frame.AcrossOf(point);
        if (acrossM < leftM) {
            ++atLeft;
        } else if (acrossM > rightM) {
            ++atRight;
        } else {
            depthM = std::min(depthM, ExtentAt(frame, outline, acrossM));
        }
    }
    // Two corners at an end have a side between them that runs along `back`. A single one is the
    // tip of a leaning side, where every Lot has a depth of 0, so it says nothing about this one.
    // Not both ends can be tips with no corner between them, so some depth is always found.
    if (atLeft > 1) {
        depthM = std::min(depthM, ExtentAt(frame, outline, leftM));
    }
    if (atRight > 1) {
        depthM = std::min(depthM, ExtentAt(frame, outline, rightM));
    }
    return depthM;
}

// The line from the middle of a wall, outwards at right angles to it.
struct Outlook {
    // Twice the wall's middle, because the middle needn't lie on the grid.
    GridPoint mTwiceMiddle = {};
    // The direction outwards, as long as the wall.
    GridPoint mOutwards = {};
};

Int128 Cross(const GridPoint& a, const GridPoint& b) noexcept {
    return Multiply(a.mEast, b.mNorth) - Multiply(a.mNorth, b.mEast);
}

// How far along `outlook` the segment from `a` to `b` meets it, in half lengths of the wall;
// std::nullopt when it doesn't, or only where the line starts. Of two edges that share a point on
// the line, exactly one meets it when the ring crosses the line there. Doubled, every difference
// lies within 2^32 and every product within 2^64, which Int128 holds.
std::optional<double> MeetsAt(const Outlook& outlook, const GridPoint& a,
                              const GridPoint& b) noexcept {
    const auto fromMiddle = [&](const GridPoint& point) {
        return GridPoint{.mEast = (2 * point.mEast) - outlook.mTwiceMiddle.mEast,
                         .mNorth = (2 * point.mNorth) - outlook.mTwiceMiddle.mNorth};
    };
    const GridPoint toA = fromMiddle(a);
    const bool aIsRight = Cross(outlook.mOutwards, toA).Sign() < 0;
    const bool bIsRight = Cross(outlook.mOutwards, fromMiddle(b)).Sign() < 0;
    if (aIsRight == bIsRight) {
        return std::nullopt;
    }
    const GridPoint along{.mEast = b.mEast - a.mEast, .mNorth = b.mNorth - a.mNorth};
    const Int128 distance = Cross(toA, along);
    const Int128 scale = Cross(outlook.mOutwards, along);
    if (distance.Sign() * scale.Sign() <= 0) {
        return std::nullopt;
    }
    return ToDouble(distance) / ToDouble(scale);
}

// The direction of the edge `edge` of `outline`, from its start to its end, in grid units.
GridPoint EdgeDirection(const Ring& outline, std::size_t edge) noexcept {
    const GridPoint& from = outline[edge];
    const GridPoint& to = outline[(edge + 1) % outline.size()];
    return GridPoint{.mEast = to.mEast - from.mEast, .mNorth = to.mNorth - from.mNorth};
}

} // namespace

GridPoint LotFrame::ToGrid(double acrossM, double backM) const noexcept {
    // From the origin, so that two points the same distance from it round alike, as the two
    // partners of a Pair need.
    const double eastM = (mAcrossEast * acrossM) - (mAcrossNorth * backM);
    const double northM = (mAcrossNorth * acrossM) + (mAcrossEast * backM);
    return {.mEast = mOrigin.mEast + MetresToGu(eastM),
            .mNorth = mOrigin.mNorth + MetresToGu(northM)};
}

double LotFrame::AcrossOf(const GridPoint& point) const noexcept {
    const double east = GuToMetres(point.mEast - mOrigin.mEast);
    const double north = GuToMetres(point.mNorth - mOrigin.mNorth);
    return (east * mAcrossEast) + (north * mAcrossNorth);
}

double LotFrame::BackOf(const GridPoint& point) const noexcept {
    const double east = GuToMetres(point.mEast - mOrigin.mEast);
    const double north = GuToMetres(point.mNorth - mOrigin.mNorth);
    return (north * mAcrossEast) - (east * mAcrossNorth);
}

Rings GrownByRounding(const Ring& outline) {
    return OffsetRings(std::span(&outline, 1), kRoundingGu, OffsetJoin::Mitre)
        .value_or(Rings{outline});
}

bool LooksAtStreet(const GridPoint& from, const GridPoint& to, std::span<const Ring> lot,
                   std::span<const Footprint> buildings, std::span<const Ring> reach) noexcept {
    CITY_GRAMMAR_ASSERT(from != to, "the wall has a direction");
    // Counter-clockwise, outwards is to the right of the edge.
    const Outlook outlook{
        .mTwiceMiddle = {.mEast = from.mEast + to.mEast, .mNorth = from.mNorth + to.mNorth},
        .mOutwards = {.mEast = to.mNorth - from.mNorth, .mNorth = from.mEast - to.mEast}};
    double nearest = std::numeric_limits<double>::infinity();
    std::optional<std::pair<GridPoint, GridPoint>> leaves;
    for (const Ring& ring : lot) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const GridPoint& next = ring[(i + 1) % ring.size()];
            const std::optional<double> at = MeetsAt(outlook, ring[i], next);
            if (at.has_value() && *at < nearest) {
                nearest = *at;
                leaves = std::pair{ring[i], next};
            }
        }
    }
    if (!leaves.has_value()) {
        return false;
    }
    for (const Footprint& building : buildings) {
        if (building.mPart == BuildingPart::Bay) {
            continue;
        }
        const Ring& outline = building.mOutline;
        for (std::size_t i = 0; i < outline.size(); ++i) {
            const std::optional<double> at =
                MeetsAt(outlook, outline[i], outline[(i + 1) % outline.size()]);
            if (at.has_value() && *at < nearest) {
                return false;
            }
        }
    }
    return MiddleOnLand(reach, leaves->first, leaves->second);
}

LotFrame FrameOfLine(const GridPoint& from, const GridPoint& to, const Ring& outline) noexcept {
    CITY_GRAMMAR_ASSERT(from != to, "the line has a direction");
    LotFrame frame;
    frame.mOrigin = from;
    const double east = GuToMetres(to.mEast - from.mEast);
    const double north = GuToMetres(to.mNorth - from.mNorth);
    const double length = std::sqrt((east * east) + (north * north));
    frame.mAcrossEast = east / length;
    frame.mAcrossNorth = north / length;
    frame.mLeftM = std::numeric_limits<double>::infinity();
    frame.mRightM = -std::numeric_limits<double>::infinity();
    frame.mFrontM = std::numeric_limits<double>::infinity();
    frame.mBackM = -std::numeric_limits<double>::infinity();
    for (const GridPoint& point : outline) {
        frame.mLeftM = std::min(frame.mLeftM, frame.AcrossOf(point));
        frame.mRightM = std::max(frame.mRightM, frame.AcrossOf(point));
        frame.mFrontM = std::min(frame.mFrontM, frame.BackOf(point));
        frame.mBackM = std::max(frame.mBackM, frame.BackOf(point));
    }
    frame.mDepthM = DepthOf(frame, outline);
    return frame;
}

LotFrame FrameOfEdge(const Ring& outline, std::size_t edge) noexcept {
    CITY_GRAMMAR_ASSERT(edge < outline.size(), "the edge is one of the ring's");
    LotFrame frame = FrameOfLine(outline[edge], outline[(edge + 1) % outline.size()], outline);
    frame.mFrontEdge = edge;
    return frame;
}

std::vector<std::size_t> StreetEdges(const Ring& outline, std::span<const Ring> reach) {
    std::vector<std::size_t> edges;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        if (MiddleOnLand(reach, outline[i], outline[(i + 1) % outline.size()])) {
            edges.push_back(i);
        }
    }
    return edges;
}

std::optional<std::pair<std::size_t, std::size_t>>
CornerEdges(const Ring& outline, std::span<const std::size_t> edges) noexcept {
    const auto turns = [&](std::size_t first, std::size_t second) {
        // To either side, and straight back too.
        return TurnsSharply(EdgeDirection(outline, first), EdgeDirection(outline, second)) !=
               SharpTurn::None;
    };
    const auto longEnough = [&](std::size_t edge) {
        return DistanceM(outline[edge], outline[(edge + 1) % outline.size()]) >=
               kShortestCornerEdgeM;
    };
    // The nearest edges first, so that the two found are those where the front turns, and never the
    // opposite sides of a front that goes round three sides of the Lot.
    for (std::size_t steps = 1; steps < edges.size(); ++steps) {
        for (std::size_t i = 0; i < edges.size(); ++i) {
            const std::size_t first = edges[i];
            const std::size_t second = edges[(i + steps) % edges.size()];
            // As many steps apart round the ring as in `edges`: every edge between is at a street.
            const bool oneFront = (second + outline.size() - first) % outline.size() == steps;
            if (oneFront && longEnough(first) && longEnough(second) && turns(first, second)) {
                return std::pair{first, second};
            }
        }
    }
    return std::nullopt;
}

std::vector<std::size_t> StreetFront(const Ring& outline, std::span<const std::size_t> edges,
                                     std::size_t edge) {
    CITY_GRAMMAR_ASSERT(std::ranges::find(edges, edge) != edges.end(), "the edge is at a street");
    if (edges.size() == outline.size()) {
        return {edges.begin(), edges.end()};
    }
    std::vector<bool> atStreet(outline.size(), false);
    for (const std::size_t each : edges) {
        CITY_GRAMMAR_ASSERT(each < outline.size(), "the edge is one of the ring's");
        atStreet[each] = true;
    }
    const auto previous = [&](std::size_t each) {
        return (each + outline.size() - 1) % outline.size();
    };
    // Some edge isn't at a street, so both walks end.
    std::size_t first = edge;
    while (atStreet[previous(first)]) {
        first = previous(first);
    }
    std::vector<std::size_t> front;
    for (std::size_t each = first; atStreet[each]; each = (each + 1) % outline.size()) {
        front.push_back(each);
    }
    return front;
}

std::optional<LotFrame> FrameOfLot(const Ring& outline, std::span<const std::size_t> streetEdges,
                                   const std::optional<GridPoint>& facing) noexcept {
    CITY_GRAMMAR_ASSERT(!facing.has_value() || *facing != GridPoint{},
                        "the Lot faces some way (LotDraw::mFacing)");
    // The longest of the edges that `faces` lets count, the first of them when two are as long.
    const auto longest = [&](auto faces) {
        std::optional<std::size_t> front;
        std::uint64_t frontLength = 0;
        for (const std::size_t edge : streetEdges) {
            CITY_GRAMMAR_ASSERT(edge < outline.size(), "the edge is one of the ring's");
            const std::uint64_t length =
                SquaredLength(outline[edge], outline[(edge + 1) % outline.size()]);
            if (length > frontLength && faces(edge)) {
                front = edge;
                frontLength = length;
            }
        }
        return front;
    };
    std::optional<std::size_t> front;
    if (facing.has_value()) {
        // The street that the Lot was cut for, even where an edge at another street is longer, as
        // at the end of a row (#233).
        front = longest([&](std::size_t edge) {
            return TurnsSharply(*facing, EdgeDirection(outline, edge)) == SharpTurn::None;
        });
    }
    if (!front.has_value()) {
        front = longest([](std::size_t) { return true; });
    }
    if (!front.has_value()) {
        return std::nullopt;
    }
    return FrameOfEdge(outline, *front);
}

AcrossSpan FrontAcrossM(const Ring& outline, const LotFrame& frame,
                        std::span<const std::size_t> streetEdges) noexcept {
    const GridPoint along = EdgeDirection(outline, frame.mFrontEdge);
    double leftM = std::numeric_limits<double>::infinity();
    double rightM = -std::numeric_limits<double>::infinity();
    for (const std::size_t edge : streetEdges) {
        CITY_GRAMMAR_ASSERT(edge < outline.size(), "the edge is one of the ring's");
        if (TurnsSharply(along, EdgeDirection(outline, edge)) != SharpTurn::None) {
            continue;
        }
        for (const GridPoint& point : {outline[edge], outline[(edge + 1) % outline.size()]}) {
            leftM = std::min(leftM, frame.AcrossOf(point));
            rightM = std::max(rightM, frame.AcrossOf(point));
        }
    }
    if (!(leftM < rightM)) {
        return {.mLeftM = frame.mLeftM, .mRightM = frame.mRightM};
    }
    // Where the frame reaches only a little beyond the front, as where rounding to the grid or a
    // slightly leaning side moves a corner, the side of the frame stays, so that a building at it
    // still meets that of a neighbour.
    return {.mLeftM = leftM - frame.mLeftM > kBeyondFrontM ? leftM : frame.mLeftM,
            .mRightM = frame.mRightM - rightM > kBeyondFrontM ? rightM : frame.mRightM};
}

double DepthAtM(const LotFrame& frame, const Ring& outline, double acrossM) noexcept {
    return ExtentAt(frame, outline, acrossM);
}

LotFront FrontOfLot(const Lot& lot, const Block& block, std::span<const Ring> reach) {
    CITY_GRAMMAR_ASSERT(!lot.mArea.empty(), "the Lot has an area");
    const Ring& outline = lot.mArea.front();
    LotFront front;
    front.mStreets = StreetEdges(outline, reach);
    front.mCorner = CornerEdges(outline, front.mStreets);
    // On a corner Lot only the street front that turns gives the front edge and measures `back`:
    // another street, such as one at the back, changes nothing, as on a Lot with streets at its
    // front and back alone.
    front.mFront = front.mCorner.has_value()
                       ? StreetFront(outline, front.mStreets, front.mCorner->first)
                       : front.mStreets;
    front.mWholeBlock = TwiceSignedArea(lot.mArea) == TwiceSignedArea(block.mArea);
    front.mFrame =
        front.mWholeBlock && (!front.mStreets.empty() || lot.mAmenity.has_value())
            ? FrameOfEdge(outline, LongestEdge(outline))
            : FrameOfLot(outline, front.mFront,
                         lot.mDraw.has_value() ? std::optional<GridPoint>(lot.mDraw->mFacing)
                                               : std::nullopt);
    return front;
}

AcrossSpan RulesAcrossM(const Lot& lot, const LotFront& front) noexcept {
    CITY_GRAMMAR_ASSERT(front.mFrame.has_value(), "the Lot has a frame");
    CITY_GRAMMAR_ASSERT(!lot.mArea.empty(), "the Lot has an area");
    const LotFrame& frame = *front.mFrame;
    // Other Lots keep their whole frame: the street front that their Districts lay out counts on
    // the buildings that frame gives.
    if (!lot.mDraw.has_value() || front.mCorner.has_value() || front.mWholeBlock) {
        return {.mLeftM = frame.mLeftM, .mRightM = frame.mRightM};
    }
    return FrontAcrossM(lot.mArea.front(), frame, front.mFront);
}

} // namespace CityGrammar::Detail
