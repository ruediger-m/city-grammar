#include "Placement/LotFrame.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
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

// The squared distance from `point` to the segment from `from` to `to`, in square metres.
double SquaredDistanceToSegmentM(const GridPoint& point, const GridPoint& from,
                                 const GridPoint& to) noexcept {
    const double segmentEast = GuToMetres(to.mEast - from.mEast);
    const double segmentNorth = GuToMetres(to.mNorth - from.mNorth);
    const double pointEast = GuToMetres(point.mEast - from.mEast);
    const double pointNorth = GuToMetres(point.mNorth - from.mNorth);
    const double lengthSquared = (segmentEast * segmentEast) + (segmentNorth * segmentNorth);
    double along = 0.0;
    if (lengthSquared > 0.0) {
        along = std::clamp(
            ((pointEast * segmentEast) + (pointNorth * segmentNorth)) / lengthSquared, 0.0, 1.0);
    }
    const double east = pointEast - (along * segmentEast);
    const double north = pointNorth - (along * segmentNorth);
    return (east * east) + (north * north);
}

// Whether the middle of the edge from `from` to `to` lies on the area `rings`, on its edges when
// `withEdges`. Counting the outer rings that hold the middle against the holes that hold it also
// gets an island in a hole right.
bool MiddleOnArea(std::span<const Ring> rings, const GridPoint& from, const GridPoint& to,
                  bool withEdges) noexcept {
    std::int64_t outer = 0;
    std::int64_t holes = 0;
    for (const Ring& ring : rings) {
        const RingSide side = LocateMiddle(ring, from, to);
        const bool inside = side == RingSide::Inside;
        const bool onEdge = side == RingSide::OnEdge;
        if (TwiceSignedArea(ring).Sign() > 0) {
            outer += inside || (withEdges && onEdge) ? 1 : 0;
        } else {
            holes += inside || (!withEdges && onEdge) ? 1 : 0;
        }
    }
    return outer > holes;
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

} // namespace

std::uint64_t SquaredLength(const GridPoint& from, const GridPoint& to) noexcept {
    // Each difference is at most 2^31 (kGridLimitGu), so each square is at most 2^62 and their sum
    // fits in 64 bits without a sign.
    const auto east = static_cast<std::uint64_t>(std::abs(to.mEast - from.mEast));
    const auto north = static_cast<std::uint64_t>(std::abs(to.mNorth - from.mNorth));
    return (east * east) + (north * north);
}

std::size_t LongestEdge(const Ring& ring) noexcept {
    std::size_t longest = 0;
    for (std::size_t i = 1; i < ring.size(); ++i) {
        if (SquaredLength(ring[i], ring[(i + 1) % ring.size()]) >
            SquaredLength(ring[longest], ring[(longest + 1) % ring.size()])) {
            longest = i;
        }
    }
    return longest;
}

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

std::optional<Rings> StreetReach(const Layout& layout) noexcept {
    const std::optional<Rings> land = StreetLand(layout.mStreets);
    if (!land.has_value()) {
        return std::nullopt;
    }
    if (land->empty()) {
        return Rings{};
    }
    return OffsetRings(*land, kStreetReachGu, OffsetJoin::Mitre);
}

Rings GrownByRounding(const Ring& outline) {
    return OffsetRings(std::span(&outline, 1), kRoundingGu, OffsetJoin::Mitre)
        .value_or(Rings{outline});
}

bool MiddleOnLand(std::span<const Ring> reach, const GridPoint& from,
                  const GridPoint& to) noexcept {
    return MiddleOnArea(reach, from, to, true);
}

bool MiddleInsideLand(std::span<const Ring> land, const GridPoint& from,
                      const GridPoint& to) noexcept {
    return MiddleOnArea(land, from, to, false);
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
    // The test compares the edges as they are, not as unit vectors: both sides scale by the product
    // of their lengths, so the answer is the same, and exact (ADR 0001). Each difference is at most
    // 2^31, so each product fits in Int128.
    const auto direction = [&](std::size_t edge) {
        const GridPoint& from = outline[edge];
        const GridPoint& to = outline[(edge + 1) % outline.size()];
        return GridPoint{.mEast = to.mEast - from.mEast, .mNorth = to.mNorth - from.mNorth};
    };
    const auto turns = [&](std::size_t first, std::size_t second) {
        const GridPoint a = direction(first);
        const GridPoint b = direction(second);
        Int128 cross = Multiply(a.mEast, b.mNorth) - Multiply(a.mNorth, b.mEast);
        if (cross.Sign() < 0) {
            cross = -cross;
        }
        return cross > Multiply(a.mEast, b.mEast) + Multiply(a.mNorth, b.mNorth);
    };
    // The nearest edges first, so that the two found are those where the front turns, and never the
    // opposite sides of a front that goes round three sides of the Lot.
    for (std::size_t steps = 1; steps < edges.size(); ++steps) {
        for (std::size_t i = 0; i < edges.size(); ++i) {
            const std::size_t first = edges[i];
            const std::size_t second = edges[(i + steps) % edges.size()];
            // As many steps apart round the ring as in `edges`: every edge between is at a street.
            const bool oneFront = (second + outline.size() - first) % outline.size() == steps;
            if (oneFront && turns(first, second)) {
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

std::optional<LotFrame> FrameOfLot(const Ring& outline,
                                   std::span<const std::size_t> streetEdges) noexcept {
    std::optional<std::size_t> front;
    std::uint64_t frontLength = 0;
    for (const std::size_t edge : streetEdges) {
        CITY_GRAMMAR_ASSERT(edge < outline.size(), "the edge is one of the ring's");
        const std::uint64_t length =
            SquaredLength(outline[edge], outline[(edge + 1) % outline.size()]);
        if (length > frontLength) {
            front = edge;
            frontLength = length;
        }
    }
    if (!front.has_value()) {
        return std::nullopt;
    }
    return FrameOfEdge(outline, *front);
}

std::optional<std::size_t> NearestStreet(std::span<const Street> streets,
                                         const GridPoint& point) noexcept {
    std::optional<std::size_t> nearest;
    double nearestDistance = std::numeric_limits<double>::infinity();
    for (std::size_t street = 0; street < streets.size(); ++street) {
        const Path& line = streets[street].mCentreLine;
        for (std::size_t i = 0; i + 1 < line.size(); ++i) {
            const double distance = SquaredDistanceToSegmentM(point, line[i], line[i + 1]);
            if (distance < nearestDistance) {
                nearest = street;
                nearestDistance = distance;
            }
        }
    }
    return nearest;
}

double BlockDepthM(const Ring& outline) noexcept {
    if (outline.size() < 2) {
        return 0.0;
    }
    const std::size_t longest = LongestEdge(outline);
    const GridPoint& from = outline[longest];
    const GridPoint& to = outline[(longest + 1) % outline.size()];
    const double east = GuToMetres(to.mEast - from.mEast);
    const double north = GuToMetres(to.mNorth - from.mNorth);
    const double length = std::sqrt((east * east) + (north * north));
    double lowest = 0.0;
    double highest = 0.0;
    for (const GridPoint& point : outline) {
        const double pointEast = GuToMetres(point.mEast - from.mEast);
        const double pointNorth = GuToMetres(point.mNorth - from.mNorth);
        const double across = ((east * pointNorth) - (north * pointEast)) / length;
        lowest = std::min(lowest, across);
        highest = std::max(highest, across);
    }
    return highest - lowest;
}

double DistanceM(const GridPoint& a, const GridPoint& b) noexcept {
    const double east = GuToMetres(b.mEast - a.mEast);
    const double north = GuToMetres(b.mNorth - a.mNorth);
    return std::sqrt((east * east) + (north * north));
}

} // namespace CityGrammar::Detail
