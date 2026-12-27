#include "Ground/FlatArea.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"

// GCC sees a null pointer that earcut can't reach: its list of nodes is never empty there.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wnull-dereference"
#endif
#include <mapbox/earcut.hpp>
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

#include <cstddef>
#include <limits>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Twice the signed area of a triangle, in square grid units. Within the grid limit, differences
// stay below 2^31 and products below 2^62, which Int128 holds with room to spare.
Int128 TwiceTriangleArea(const GridPoint& a, const GridPoint& b, const GridPoint& c) noexcept {
    return Multiply(b.mEast - a.mEast, c.mNorth - a.mNorth) -
           Multiply(b.mNorth - a.mNorth, c.mEast - a.mEast);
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
        const Int128 twice =
            TwiceTriangleArea(points[triangle[0]], points[triangle[1]], points[triangle[2]]);
        if (twice <= Int128{}) {
            return CoverFault::NoArea;
        }
        // Each triangle's area is at most 2^62, and there are fewer than 2^32 of them.
        twiceSquareGu = twiceSquareGu + twice;
    }
    if (twiceSquareGu != TwiceSignedArea(area)) {
        return CoverFault::WrongArea;
    }
    return std::nullopt;
}

std::optional<GroundMesh> MakeFlatAreaMesh(std::span<const Ring> area, double heightM,
                                           const GridPoint& zero) {
    CITY_GRAMMAR_ASSERT(!area.empty(), "a flat area needs its outer ring");
    // earcut gets each point's difference to the zero point in whole grid units, below 2^25. Those
    // are exact as `double`, and so are the products of two differences, so its decisions don't
    // depend on where the area lies.
    using EarcutPoint = std::array<double, 2>;
    std::vector<std::vector<EarcutPoint>> rings;
    std::size_t pointCount = 0;
    for (const Ring& ring : area) {
        std::vector<EarcutPoint>& earcutRing = rings.emplace_back();
        for (const GridPoint& point : ring) {
            CITY_GRAMMAR_ASSERT(point.mEast - zero.mEast >= -kFlatAreaReachGu &&
                                    point.mEast - zero.mEast <= kFlatAreaReachGu &&
                                    point.mNorth - zero.mNorth >= -kFlatAreaReachGu &&
                                    point.mNorth - zero.mNorth <= kFlatAreaReachGu,
                                "a point of a flat area lies too far from its zero point");
            earcutRing.push_back({static_cast<double>(point.mEast - zero.mEast),
                                  static_cast<double>(point.mNorth - zero.mNorth)});
        }
        pointCount += ring.size();
    }
    CITY_GRAMMAR_ASSERT(pointCount <= std::numeric_limits<std::uint32_t>::max(),
                        "a flat area has too many points");
    // earcut's triangles run the way it turns the outer ring, which in east and north is
    // counter-clockwise. Above 80 points it sorts by a z-order without breaking ties, so Windows
    // and Linux may cut an area differently. The triangles cover the same area either way, and a
    // mesh only has to match to about 1 mm (ADR 0001).
    const std::vector<std::uint32_t> indices = mapbox::earcut<std::uint32_t>(rings);
    std::vector<std::array<std::uint32_t, 3>> triangles;
    triangles.reserve(indices.size() / 3);
    for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
        triangles.push_back({indices[i], indices[i + 1], indices[i + 2]});
    }
    if (triangles.empty() || TrianglesCoverArea(area, triangles).has_value()) {
        return std::nullopt;
    }

    // Only the points that a triangle uses, in the order of the rings.
    constexpr std::uint32_t kUnused = std::numeric_limits<std::uint32_t>::max();
    std::vector<std::uint32_t> newIndex(pointCount, kUnused);
    for (const auto& triangle : triangles) {
        for (const std::uint32_t index : triangle) {
            newIndex[index] = 0;
        }
    }
    GroundMesh mesh;
    const auto upM = static_cast<float>(heightM);
    std::size_t index = 0;
    for (const Ring& ring : area) {
        for (const GridPoint& point : ring) {
            if (newIndex[index] != kUnused) {
                newIndex[index] = static_cast<std::uint32_t>(mesh.mPoints.size());
                // Within kFlatAreaReachGu a grid unit count has at most 24 bits, and 1/1024 m is a
                // power of two, so each value is exact as a `float`.
                mesh.mPoints.push_back(
                    {.mPosition = {static_cast<float>(GuToMetres(point.mEast - zero.mEast)), upM,
                                   static_cast<float>(GuToMetres(zero.mNorth - point.mNorth))},
                     .mNormal = {0.0F, 1.0F, 0.0F}});
            }
            ++index;
        }
    }
    mesh.mTriangles.reserve(triangles.size());
    for (const auto& triangle : triangles) {
        mesh.mTriangles.push_back(
            {newIndex[triangle[0]], newIndex[triangle[1]], newIndex[triangle[2]]});
    }
    return mesh;
}

} // namespace CityGrammar::Detail
