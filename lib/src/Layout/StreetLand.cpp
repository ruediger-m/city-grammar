#include "Layout/StreetLand.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace CityGrammar::Detail {

namespace {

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

// Drops the points where a ring runs straight on. Clipper2 keeps them where the pieces' edges met,
// so they would show how the land was cut up, and so the order of the streets.
void DropStraightPoints(Ring& ring) {
    for (bool dropped = true; dropped && ring.size() >= 3;) {
        dropped = false;
        for (std::size_t i = 0; i < ring.size() && ring.size() >= 3; ++i) {
            const GridPoint& before = ring[(i + ring.size() - 1) % ring.size()];
            const GridPoint& after = ring[(i + 1) % ring.size()];
            if (TwiceSignedArea(before, ring[i], after) == 0) {
                ring.erase(ring.begin() + static_cast<std::ptrdiff_t>(i));
                dropped = true;
            }
        }
    }
}

} // namespace

std::optional<Rings> StreetLand(std::span<const Street> streets) noexcept {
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
            DropStraightPoints(ring);
        }
        MakeCanonical(*land);
    }
    return land;
}

} // namespace CityGrammar::Detail
