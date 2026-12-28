#include "Ground/FlatArea.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"

// GCC sees a null pointer that earcut can't reach: its list of nodes is never empty there.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wnull-dereference"
#endif
#include <mapbox/earcut.hpp>
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

using Triangle = std::array<std::uint32_t, 3>;

// How often ResolveAndCut tries again. Where rings cross for real, Clipper2 rounds the crossing to
// the grid, and that can make rings cross by rounding once more.
constexpr int kMostResolves = 8;

// Rings, and the triangles between their points that cover them.
struct CutArea {
    Rings mRings;
    std::vector<Triangle> mTriangles;
};

// Cuts an area into triangles with earcut, or returns nothing when they don't cover it exactly.
// Each point is given in whole grid units from the mesh's zero point.
std::optional<std::vector<Triangle>> Cut(std::span<const Ring> area) {
    // Within kFlatAreaReachGu of the zero point, points and their differences, at most 2^25, are
    // exact as `double`, and so are the products of two differences.
    std::vector<std::vector<std::array<double, 2>>> rings;
    for (const Ring& ring : area) {
        auto& earcutRing = rings.emplace_back();
        for (const GridPoint& point : ring) {
            earcutRing.push_back(
                {static_cast<double>(point.mEast), static_cast<double>(point.mNorth)});
        }
    }
    // earcut's triangles run the way it turns the outer ring, which in east and north is
    // counter-clockwise. Above 80 points it sorts them along a curve and leaves ties to std::sort,
    // which differs between systems. That never shows (ADR 0001): it only asks whether any point
    // of a stretch of the curve lies in a triangle, and it looks at the whole stretch, ties
    // included.
    const std::vector<std::uint32_t> indices = mapbox::earcut<std::uint32_t>(rings);
    std::vector<Triangle> triangles;
    triangles.reserve(indices.size() / 3);
    for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
        triangles.push_back({indices[i], indices[i + 1], indices[i + 2]});
    }
    if (triangles.empty() || TrianglesCoverArea(area, triangles).has_value()) {
        return std::nullopt;
    }
    return triangles;
}

// Whether `point` lies beside the side from `from` to `to`, between its ends and less than a grid
// unit away, or on it. Exact: within 2^25 grid units a squared length is at most 2^51, and twice a
// triangle's area too, whose square Int128 holds.
bool IsBeside(const GridPoint& from, const GridPoint& to, const GridPoint& point) {
    const std::int64_t east = to.mEast - from.mEast;
    const std::int64_t north = to.mNorth - from.mNorth;
    const std::int64_t squaredLength = (east * east) + (north * north);
    const std::int64_t along =
        ((point.mEast - from.mEast) * east) + ((point.mNorth - from.mNorth) * north);
    if (along <= 0 || along >= squaredLength) {
        return false;
    }
    // The distance is twice the area over the length.
    const std::int64_t twice = TwiceSignedArea(from, to, point);
    return (Multiply(twice, twice) - Int128(squaredLength)).Sign() < 0;
}

// Leads every side of an area through the points that lie less than a grid unit beside it. Where a
// corner of one ring reached through a side of another by rounding, both then hold the corner.
Rings BendThroughPoints(const Rings& area) {
    std::vector<GridPoint> points;
    for (const Ring& ring : area) {
        points.insert(points.end(), ring.begin(), ring.end());
    }
    std::ranges::sort(points);
    const auto [repeated, end] = std::ranges::unique(points);
    points.erase(repeated, end);
    Rings bent;
    bent.reserve(area.size());
    for (const Ring& ring : area) {
        Ring& through = bent.emplace_back();
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const GridPoint& from = ring[i];
            const GridPoint& to = ring[(i + 1) % ring.size()];
            through.push_back(from);
            const std::size_t first = through.size();
            // Points are sorted by north, so only those between the side's ends are tried.
            const std::int64_t highest = std::max(from.mNorth, to.mNorth) + 1;
            for (auto point = std::ranges::lower_bound(points, std::min(from.mNorth, to.mNorth) - 1,
                                                       {}, &GridPoint::mNorth);
                 point != points.end() && point->mNorth <= highest; ++point) {
                if (IsBeside(from, to, *point)) {
                    through.push_back(*point);
                }
            }
            // In the order the side meets them; ties keep the grid's order.
            std::ranges::stable_sort(
                through.begin() + static_cast<std::ptrdiff_t>(first), through.end(), {},
                [&](const GridPoint& point) {
                    return ((point.mEast - from.mEast) * (to.mEast - from.mEast)) +
                           ((point.mNorth - from.mNorth) * (to.mNorth - from.mNorth));
                });
        }
    }
    return bent;
}

// Cuts an area that earcut can't cut as it is, because its rings cross by rounding, as Clipper2
// can leave them: leads the sides through the points beside them, takes the holes out of the outer
// ring again, and cuts each piece that gives. Clipper2 alone isn't enough, because it rounds a
// crossing beside a corner back to that corner. The result covers the area but for a strip along
// its rings about a grid unit wide. Returns nothing when a piece can't be cut in the end.
std::optional<std::vector<CutArea>> ResolveAndCut(const Rings& area) {
    std::vector<CutArea> cut;
    std::vector<Rings> left{area};
    for (int i = 0; i < kMostResolves && !left.empty(); ++i) {
        std::vector<Rings> stillLeft;
        for (const Rings& each : left) {
            const Rings bent = BendThroughPoints(each);
            const std::span<const Ring> rings(bent);
            std::optional<std::vector<Rings>> pieces =
                BooleanAreas(BooleanOperation::Difference, rings.first(1), rings.subspan(1));
            if (!pieces.has_value()) {
                return std::nullopt;
            }
            for (Rings& piece : *pieces) {
                if (std::optional<std::vector<Triangle>> triangles = Cut(piece)) {
                    cut.push_back(
                        {.mRings = std::move(piece), .mTriangles = std::move(*triangles)});
                } else {
                    stillLeft.push_back(std::move(piece));
                }
            }
        }
        left = std::move(stillLeft);
    }
    if (!left.empty() || cut.empty()) {
        return std::nullopt;
    }
    return cut;
}

// Adds the triangles to the mesh, with only the points that a triangle uses, in the order of the
// rings.
void AddTo(GroundMesh& mesh, const CutArea& cut, float upM) {
    constexpr std::uint32_t kUnused = std::numeric_limits<std::uint32_t>::max();
    std::size_t pointCount = 0;
    for (const Ring& ring : cut.mRings) {
        pointCount += ring.size();
    }
    std::vector<std::uint32_t> newIndex(pointCount, kUnused);
    for (const Triangle& triangle : cut.mTriangles) {
        for (const std::uint32_t index : triangle) {
            newIndex[index] = 0;
        }
    }
    std::size_t index = 0;
    for (const Ring& ring : cut.mRings) {
        for (const GridPoint& point : ring) {
            if (newIndex[index] != kUnused) {
                newIndex[index] = static_cast<std::uint32_t>(mesh.mPoints.size());
                // Within kFlatAreaReachGu a grid unit count has at most 24 bits, and 1/1024 m is a
                // power of two, so each value is exact as a `float`.
                mesh.mPoints.push_back(
                    {.mPosition = {static_cast<float>(GuToMetres(point.mEast)), upM,
                                   static_cast<float>(GuToMetres(-point.mNorth))},
                     .mNormal = {0.0F, 1.0F, 0.0F}});
            }
            ++index;
        }
    }
    mesh.mTriangles.reserve(mesh.mTriangles.size() + cut.mTriangles.size());
    for (const Triangle& triangle : cut.mTriangles) {
        mesh.mTriangles.push_back(
            {newIndex[triangle[0]], newIndex[triangle[1]], newIndex[triangle[2]]});
    }
}

} // namespace

std::optional<CoverFault>
TrianglesCoverArea(std::span<const Ring> area,
                   std::span<const std::array<std::uint32_t, 3>> triangles) {
    std::vector<GridPoint> points;
    for (const Ring& ring : area) {
        points.insert(points.end(), ring.begin(), ring.end());
    }
    for (const auto& triangle : triangles) {
        for (const std::uint32_t index : triangle) {
            if (index >= points.size()) {
                return CoverFault::IndexOutside;
            }
        }
    }
    Int128 twiceSquareGu;
    for (const auto& triangle : triangles) {
        const std::int64_t twice =
            TwiceSignedArea(points[triangle[0]], points[triangle[1]], points[triangle[2]]);
        if (twice <= 0) {
            return CoverFault::NoArea;
        }
        // Each triangle's area is at most 2^62, and there are fewer than 2^32 of them.
        twiceSquareGu = twiceSquareGu + Int128{twice};
    }
    if (twiceSquareGu != TwiceSignedArea(area)) {
        return CoverFault::WrongArea;
    }
    return std::nullopt;
}

std::optional<GroundMesh> MakeFlatAreaMesh(std::span<const Ring> area, double heightM,
                                           const GridPoint& zero) {
    CITY_GRAMMAR_ASSERT(!area.empty(), "a flat area needs its outer ring");
    // Everything below works on differences to the zero point, so its decisions don't depend on
    // where the area lies.
    Rings fromZero;
    fromZero.reserve(area.size());
    std::size_t pointCount = 0;
    for (const Ring& ring : area) {
        Ring& moved = fromZero.emplace_back();
        moved.reserve(ring.size());
        for (const GridPoint& point : ring) {
            const GridPoint offset{.mEast = point.mEast - zero.mEast,
                                   .mNorth = point.mNorth - zero.mNorth};
            CITY_GRAMMAR_ASSERT(
                offset.mEast >= -kFlatAreaReachGu && offset.mEast <= kFlatAreaReachGu &&
                    offset.mNorth >= -kFlatAreaReachGu && offset.mNorth <= kFlatAreaReachGu,
                "a point of a flat area lies too far from its zero point");
            moved.push_back(offset);
        }
        pointCount += ring.size();
    }
    CITY_GRAMMAR_ASSERT(pointCount <= std::numeric_limits<std::uint32_t>::max(),
                        "a flat area has too many points");

    std::optional<std::vector<CutArea>> cut;
    if (std::optional<std::vector<Triangle>> triangles = Cut(fromZero)) {
        cut.emplace().push_back(
            {.mRings = std::move(fromZero), .mTriangles = std::move(*triangles)});
    } else {
        cut = ResolveAndCut(fromZero);
    }
    if (!cut.has_value()) {
        return std::nullopt;
    }
    GroundMesh mesh;
    for (const CutArea& each : *cut) {
        AddTo(mesh, each, static_cast<float>(heightM));
    }
    return mesh;
}

} // namespace CityGrammar::Detail
