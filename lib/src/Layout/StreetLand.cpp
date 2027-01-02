#include "Layout/StreetLand.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace CityGrammar::Detail {

namespace {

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

// The length of the rings' edges, in grid units. Rounded, but the same on every system: sqrt is
// exact to the last bit, and the edges are summed in the rings' canonical order.
double PerimeterGu(std::span<const Ring> rings) {
    double lengthGu = 0.0;
    for (const Ring& ring : rings) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const GridPoint& from = ring[i];
            const GridPoint& to = ring[(i + 1) % ring.size()];
            const auto eastGu = static_cast<double>(to.mEast - from.mEast);
            const auto northGu = static_cast<double>(to.mNorth - from.mNorth);
            lengthGu += std::sqrt((eastGu * eastGu) + (northGu * northGu));
        }
    }
    return lengthGu;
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

// One point of one street's centre line.
struct CentreLinePoint {
    GridPoint mPoint = {};
    std::size_t mStreet = 0;
    std::size_t mIndex = 0;
};

// The points next to point `index` of a centre line: the far ends of the segments that meet there.
std::vector<GridPoint> Neighbours(const Path& centreLine, std::size_t index) {
    std::vector<GridPoint> neighbours;
    if (index > 0) {
        neighbours.push_back(centreLine[index - 1]);
    }
    if (index + 1 < centreLine.size()) {
        neighbours.push_back(centreLine[index + 1]);
    }
    return neighbours;
}

// Appends the rings of `paths` widened by `halfWidthGu` to `rings`, or returns false when Clipper2
// fails.
bool AppendWidened(std::span<const Path> paths, std::int64_t halfWidthGu, Rings& rings) {
    std::optional<Rings> widened = WidenPaths(paths, halfWidthGu, OffsetJoin::Mitre, PathCap::Butt);
    if (!widened) {
        return false;
    }
    rings.insert(rings.end(), widened->begin(), widened->end());
    return true;
}

// Appends the corners where streets share a point, given every centre line point there, to
// `rings`: for every two segments of different streets that meet there, the path made of both,
// widened by the smaller of their half widths. Returns false when Clipper2 fails.
bool AppendCorners(std::span<const Street> streets, std::span<const CentreLinePoint> atPoint,
                   Rings& rings) {
    for (std::size_t a = 0; a < atPoint.size(); ++a) {
        for (std::size_t b = a + 1; b < atPoint.size(); ++b) {
            if (atPoint[a].mStreet == atPoint[b].mStreet) {
                continue;
            }
            const Street& streetA = streets[atPoint[a].mStreet];
            const Street& streetB = streets[atPoint[b].mStreet];
            const std::int64_t halfWidthGu = std::min(streetA.mHalfWidthGu, streetB.mHalfWidthGu);
            for (const GridPoint& farA : Neighbours(streetA.mCentreLine, atPoint[a].mIndex)) {
                for (const GridPoint& farB : Neighbours(streetB.mCentreLine, atPoint[b].mIndex)) {
                    const Path corner{farA, atPoint[a].mPoint, farB};
                    if (!AppendWidened(std::span(&corner, 1), halfWidthGu, rings)) {
                        return false;
                    }
                }
            }
        }
    }
    return true;
}

} // namespace

std::optional<Rings> StreetLand(std::span<const Street> streets) {
    Rings pieces;
    std::vector<CentreLinePoint> points;
    for (std::size_t street = 0; street < streets.size(); ++street) {
        const Street& each = streets[street];
        CITY_GRAMMAR_ASSERT(each.mCentreLine.size() >= 2,
                            "a street's centre line has at least two points");
        CITY_GRAMMAR_ASSERT(each.mHalfWidthGu > 0, "a street has a half width above 0");
        if (!AppendWidened(std::span(&each.mCentreLine, 1), each.mHalfWidthGu, pieces)) {
            return std::nullopt;
        }
        for (std::size_t index = 0; index < each.mCentreLine.size(); ++index) {
            points.push_back(
                {.mPoint = each.mCentreLine[index], .mStreet = street, .mIndex = index});
        }
    }
    // Sorted by point, so the streets that share one lie together. Ties go by street and index,
    // a total order (ADR 0001), though the union below doesn't depend on it.
    std::ranges::sort(points, [](const CentreLinePoint& a, const CentreLinePoint& b) {
        if (a.mPoint != b.mPoint) {
            return a.mPoint < b.mPoint;
        }
        if (a.mStreet != b.mStreet) {
            return a.mStreet < b.mStreet;
        }
        return a.mIndex < b.mIndex;
    });
    for (std::size_t first = 0; first < points.size();) {
        std::size_t end = first + 1;
        while (end < points.size() && points[end].mPoint == points[first].mPoint) {
            ++end;
        }
        if (!AppendCorners(streets, std::span(points).subspan(first, end - first), pieces)) {
            return std::nullopt;
        }
        first = end;
    }
    std::optional<Rings> land = Boolean(BooleanOperation::Union, pieces, {});
    if (land) {
        for (Ring& ring : *land) {
            // Clipper2 keeps the points where the pieces' edges met, which would show how the
            // land was cut up, and so the order of the streets.
            DropStraightPoints(ring);
        }
        MakeCanonical(*land);
    }
    return land;
}

std::optional<Rings> StreetLandOf(const Layout& layout) {
    std::optional<Rings> land = StreetLand(layout.mStreets);
    if (!land.has_value() || layout.mCornerLand.empty()) {
        return land;
    }
    // A hole of a piece, read with the non-zero fill rule, takes off only what its own outer ring
    // adds.
    std::vector<Ring> corners;
    for (const CornerLand& piece : layout.mCornerLand) {
        corners.insert(corners.end(), piece.mArea.begin(), piece.mArea.end());
    }
    land = Boolean(BooleanOperation::Union, *land, corners);
    if (land) {
        for (Ring& ring : *land) {
            // As in StreetLand, so that how the land was joined doesn't show.
            DropStraightPoints(ring);
        }
        MakeCanonical(*land);
    }
    return land;
}

std::optional<Int128> TwiceSquareGuOnLand(const Ring& outline, std::span<const Ring> land) {
    const std::optional<Rings> common =
        Boolean(BooleanOperation::Intersection, std::span(&outline, 1), land);
    if (!common.has_value()) {
        return std::nullopt;
    }
    return TwiceSignedArea(std::span<const Ring>(*common));
}

std::optional<bool> StreetsCoverABuilding(std::span<const Street> streets,
                                          std::span<const Footprint> buildings) {
    const std::optional<Rings> land = StreetLand(streets);
    if (!land.has_value()) {
        return std::nullopt;
    }
    if (land->empty()) {
        return false;
    }
    Bounds reach = BoundsOf(land->front());
    for (const Ring& ring : *land) {
        const Bounds each = BoundsOf(ring);
        reach = {.mWest = std::min(reach.mWest, each.mWest),
                 .mSouth = std::min(reach.mSouth, each.mSouth),
                 .mEast = std::max(reach.mEast, each.mEast),
                 .mNorth = std::max(reach.mNorth, each.mNorth)};
    }
    for (const Footprint& building : buildings) {
        if (!Touch(BoundsOf(building.mOutline), reach)) {
            continue;
        }
        const std::optional<Int128> common = TwiceSquareGuOnLand(building.mOutline, *land);
        if (!common.has_value()) {
            return std::nullopt;
        }
        if (SquareMetresToTwiceArea(kMaxBuildingOnLandSquareM) < *common) {
            return true;
        }
    }
    return false;
}

bool HasStreetLand(const Layout& layout) noexcept {
    return !layout.mStreets.empty() || !layout.mCornerLand.empty();
}

std::optional<Rings> StreetReach(const Layout& layout) {
    const std::optional<Rings> land = StreetLandOf(layout);
    if (!land.has_value()) {
        return std::nullopt;
    }
    if (land->empty()) {
        return Rings{};
    }
    return OffsetRings(*land, kStreetReachGu, OffsetJoin::Mitre);
}

bool MiddleOnLand(std::span<const Ring> reach, const GridPoint& from,
                  const GridPoint& to) noexcept {
    return MiddleOnArea(reach, from, to, true);
}

double StreetFrontM(std::span<const Ring> area, std::span<const Ring> reach) noexcept {
    double frontM = 0.0;
    for (const Ring& ring : area) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const GridPoint& from = ring[i];
            const GridPoint& to = ring[(i + 1) % ring.size()];
            if (MiddleOnLand(reach, from, to)) {
                frontM += DistanceM(from, to);
            }
        }
    }
    return frontM;
}

std::optional<bool> ReachesStreet(std::span<const Ring> area, std::span<const Ring> reach,
                                  double leastM) {
    const std::optional<Rings> band = Boolean(BooleanOperation::Intersection, area, reach);
    if (!band.has_value()) {
        return std::nullopt;
    }
    // A band of width w along a front of length l has a perimeter of 2 * (l + w), and w is at most
    // kStreetReachGu.
    return PerimeterGu(*band) / 2.0 >= static_cast<double>(MetresToGu(leastM));
}

bool MiddleInsideLand(std::span<const Ring> land, const GridPoint& from,
                      const GridPoint& to) noexcept {
    return MiddleOnArea(land, from, to, false);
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

} // namespace CityGrammar::Detail
