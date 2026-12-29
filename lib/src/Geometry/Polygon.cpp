#include "Geometry/Polygon.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace CityGrammar::Detail {

namespace {

// Whether p lies in the box that a and b span, its sides included.
bool InBox(const GridPoint& a, const GridPoint& b, const GridPoint& p) noexcept {
    return p.mEast >= std::min(a.mEast, b.mEast) && p.mEast <= std::max(a.mEast, b.mEast) &&
           p.mNorth >= std::min(a.mNorth, b.mNorth) && p.mNorth <= std::max(a.mNorth, b.mNorth);
}

// Whether the boxes that p-q and r-s span share a point.
bool BoxesMeet(const GridPoint& p, const GridPoint& q, const GridPoint& r,
               const GridPoint& s) noexcept {
    return std::max(p.mEast, q.mEast) >= std::min(r.mEast, s.mEast) &&
           std::max(r.mEast, s.mEast) >= std::min(p.mEast, q.mEast) &&
           std::max(p.mNorth, q.mNorth) >= std::min(r.mNorth, s.mNorth) &&
           std::max(r.mNorth, s.mNorth) >= std::min(p.mNorth, q.mNorth);
}

// The orientation of a, b, c for coordinates within ±2^60: the differences stay within 2^61 and
// their products within 2^122, so Int128 holds the determinant exactly.
int WideOrientation(const GridPoint& a, const GridPoint& b, const GridPoint& c) noexcept {
    const Int128 determinant = Multiply(b.mEast - a.mEast, c.mNorth - a.mNorth) -
                               Multiply(b.mNorth - a.mNorth, c.mEast - a.mEast);
    return determinant.Sign();
}

// Whether segments p-q and r-s share any point, for coordinates within ±2^60.
bool SegmentsMeet(const GridPoint& p, const GridPoint& q, const GridPoint& r,
                  const GridPoint& s) noexcept {
    if (!BoxesMeet(p, q, r, s)) {
        return false;
    }
    const int pqr = WideOrientation(p, q, r);
    const int pqs = WideOrientation(p, q, s);
    const int rsp = WideOrientation(r, s, p);
    const int rsq = WideOrientation(r, s, q);
    if (pqr * pqs < 0 && rsp * rsq < 0) {
        return true;
    }
    return (pqr == 0 && InBox(p, q, r)) || (pqs == 0 && InBox(p, q, s)) ||
           (rsp == 0 && InBox(r, s, p)) || (rsq == 0 && InBox(r, s, q));
}

// Whether neighbouring edges a-b and b-c share more than b: two segments with a common end meet
// elsewhere only when they are collinear and c lies back towards a.
bool NeighboursFold(const GridPoint& a, const GridPoint& b, const GridPoint& c) noexcept {
    if (WideOrientation(a, b, c) != 0) {
        return false;
    }
    const Int128 dot = Multiply(a.mEast - b.mEast, c.mEast - b.mEast) +
                       Multiply(a.mNorth - b.mNorth, c.mNorth - b.mNorth);
    return dot.Sign() > 0;
}

// Whether `point` lies less than `distanceGu` from the segment from `from` to `to`, exactly. Each
// difference is at most 2^31, so each square and dot product is at most 2^63, the cross product at
// most 2^63 and its square at most 2^126, and the square of the distance, at most 2^62, times the
// squared length, at most 2^63, at most 2^125: all within Int128.
bool PointNearerSegment(const GridPoint& point, const GridPoint& from, const GridPoint& to,
                        std::int64_t distanceGu) noexcept {
    const std::int64_t alongEast = to.mEast - from.mEast;
    const std::int64_t alongNorth = to.mNorth - from.mNorth;
    const std::int64_t pointEast = point.mEast - from.mEast;
    const std::int64_t pointNorth = point.mNorth - from.mNorth;
    const Int128 squaredDistance = Multiply(distanceGu, distanceGu);
    const Int128 dot = Multiply(pointEast, alongEast) + Multiply(pointNorth, alongNorth);
    const Int128 squaredLength = Multiply(alongEast, alongEast) + Multiply(alongNorth, alongNorth);
    if (dot.Sign() <= 0 || squaredLength.Sign() == 0) {
        return Multiply(pointEast, pointEast) + Multiply(pointNorth, pointNorth) < squaredDistance;
    }
    if (dot >= squaredLength) {
        const std::int64_t east = point.mEast - to.mEast;
        const std::int64_t north = point.mNorth - to.mNorth;
        return Multiply(east, east) + Multiply(north, north) < squaredDistance;
    }
    const Int128 cross = Multiply(alongEast, pointNorth) - Multiply(alongNorth, pointEast);
    return cross * cross < squaredDistance * squaredLength;
}

} // namespace

RingSide Locate(std::span<const GridPoint> ring, const GridPoint& point) noexcept {
    // The winding number, counted from the edges that cross the horizontal line through the point:
    // upwards with the point on their left, downwards with it on their right.
    int winding = 0;
    const std::size_t size = ring.size();
    for (std::size_t i = 0; i < size; ++i) {
        const GridPoint& a = ring[i];
        const GridPoint& b = ring[(i + 1) % size];
        const std::int64_t side = TwiceSignedArea(a, b, point);
        if (side == 0 && InBox(a, b, point)) {
            return RingSide::OnEdge;
        }
        if (a.mNorth <= point.mNorth) {
            if (b.mNorth > point.mNorth && side > 0) {
                ++winding;
            }
        } else if (b.mNorth <= point.mNorth && side < 0) {
            --winding;
        }
    }
    return winding != 0 ? RingSide::Inside : RingSide::Outside;
}

RingSide LocateMiddle(std::span<const GridPoint> ring, const GridPoint& from,
                      const GridPoint& to) noexcept {
    // Locate's winding number, with the ring doubled and the middle as the sum of the ends.
    const GridPoint middle{.mEast = from.mEast + to.mEast, .mNorth = from.mNorth + to.mNorth};
    int winding = 0;
    const std::size_t size = ring.size();
    for (std::size_t i = 0; i < size; ++i) {
        const GridPoint a{.mEast = 2 * ring[i].mEast, .mNorth = 2 * ring[i].mNorth};
        const GridPoint& next = ring[(i + 1) % size];
        const GridPoint b{.mEast = 2 * next.mEast, .mNorth = 2 * next.mNorth};
        const int side = WideOrientation(a, b, middle);
        if (side == 0 && InBox(a, b, middle)) {
            return RingSide::OnEdge;
        }
        if (a.mNorth <= middle.mNorth) {
            if (b.mNorth > middle.mNorth && side > 0) {
                ++winding;
            }
        } else if (b.mNorth <= middle.mNorth && side < 0) {
            --winding;
        }
    }
    return winding != 0 ? RingSide::Inside : RingSide::Outside;
}

Int128 TwiceSignedArea(std::span<const Ring> rings) noexcept {
    Int128 twiceAreaSquareGu;
    for (const Ring& ring : rings) {
        twiceAreaSquareGu = twiceAreaSquareGu + TwiceSignedArea(ring);
    }
    return twiceAreaSquareGu;
}

std::optional<GridPoint> Centroid(std::span<const Ring> rings) noexcept {
    // Each ring as a fan of triangles from its first point: a triangle's centroid is its corners'
    // mean, weighted by its signed area, so holes subtract.
    Int128 twiceAreaSquareGu;
    Int128 sumEast;
    Int128 sumNorth;
    for (const Ring& ring : rings) {
        if (ring.size() < 3) {
            continue;
        }
        const GridPoint& first = ring.front();
        for (std::size_t i = 1; i + 1 < ring.size(); ++i) {
            const GridPoint& b = ring[i];
            const GridPoint& c = ring[i + 1];
            const std::int64_t triangle = TwiceSignedArea(first, b, c);
            twiceAreaSquareGu = twiceAreaSquareGu + Int128(triangle);
            sumEast = sumEast + Multiply(first.mEast + b.mEast + c.mEast, triangle);
            sumNorth = sumNorth + Multiply(first.mNorth + b.mNorth + c.mNorth, triangle);
        }
    }
    if (twiceAreaSquareGu.Sign() <= 0) {
        return std::nullopt;
    }
    const Int128 denominator = Int128(3) * twiceAreaSquareGu;
    return GridPoint{.mEast = RoundedQuotient(sumEast, denominator),
                     .mNorth = RoundedQuotient(sumNorth, denominator)};
}

std::optional<RingDefect> FindDefect(std::span<const GridPoint> ring) noexcept {
    const std::size_t size = ring.size();
    for (std::size_t i = 0; i < size; ++i) {
        if (ring[i] == ring[(i + 1) % size]) {
            return RingDefect{.mKind = RingDefect::Kind::RepeatedPoint, .mFirst = i, .mSecond = i};
        }
    }
    const auto at = [&ring, size](std::size_t index) -> const GridPoint& {
        return ring[index % size];
    };
    for (std::size_t first = 0; first < size; ++first) {
        for (std::size_t second = first + 1; second < size; ++second) {
            bool meet = false;
            if (second == first + 1) {
                meet = NeighboursFold(at(first), at(second), at(second + 1));
            } else if (first == 0 && second == size - 1) {
                meet = NeighboursFold(at(second), at(0), at(1));
            } else {
                meet = SegmentsMeet(at(first), at(first + 1), at(second), at(second + 1));
            }
            if (meet) {
                return RingDefect{
                    .mKind = RingDefect::Kind::EdgesMeet, .mFirst = first, .mSecond = second};
            }
        }
    }
    return std::nullopt;
}

bool RingsNearer(std::span<const GridPoint> a, std::span<const GridPoint> b,
                 std::int64_t distanceGu) noexcept {
    CITY_GRAMMAR_ASSERT(a.size() >= 3 && b.size() >= 3, "each ring has at least three points");
    CITY_GRAMMAR_ASSERT(distanceGu >= 0 && distanceGu <= std::int64_t{1} << 31,
                        "the distance lies within the grid");
    if (Locate(a, b.front()) != RingSide::Outside || Locate(b, a.front()) != RingSide::Outside) {
        return distanceGu > 0;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const GridPoint& p = a[i];
        const GridPoint& q = a[(i + 1) % a.size()];
        for (std::size_t j = 0; j < b.size(); ++j) {
            const GridPoint& r = b[j];
            const GridPoint& s = b[(j + 1) % b.size()];
            // Two segments that don't meet are nearest at an end of one of them.
            if ((SegmentsMeet(p, q, r, s) && distanceGu > 0) ||
                PointNearerSegment(p, r, s, distanceGu) ||
                PointNearerSegment(q, r, s, distanceGu) ||
                PointNearerSegment(r, p, q, distanceGu) ||
                PointNearerSegment(s, p, q, distanceGu)) {
                return true;
            }
        }
    }
    return false;
}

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
