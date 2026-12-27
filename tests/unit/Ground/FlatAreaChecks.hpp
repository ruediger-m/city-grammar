#pragma once

#include "Basics/Hash.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Ground/GroundMesh.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <set>
#include <span>
#include <string>
#include <vector>

// The tests' own check of a flat area's mesh, apart from the library's: every point at the height,
// facing up, and on a point of the area; every triangle counter-clockwise from above; and points of
// their own, inside the area, covered exactly once, and outside it not at all. All in whole
// numbers.
namespace FlatAreaChecks {

using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GroundMesh;
using CityGrammar::Detail::kGridUnitsPerMetre;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RingSide;

/// The checks work six times finer than the grid. Then a triangle's centroid lies on the finer
/// grid, and so does every sample point, a little off the lines of the grid: no point of a ring
/// can be one.
constexpr std::int64_t kFiner = 6;

/// Twice the signed area of a triangle. On the finer grid, within 2^24 grid units of the zero
/// point, differences stay below 2^28 and products below 2^56.
inline std::int64_t TwiceArea(const GridPoint& a, const GridPoint& b, const GridPoint& c) {
    return ((b.mEast - a.mEast) * (c.mNorth - a.mNorth)) -
           ((b.mNorth - a.mNorth) * (c.mEast - a.mEast));
}

/// How many times the area covers a point of the finer grid, counting its outer ring once and
/// each hole minus once, or -1 when the point lies on one of its rings.
inline int AreaCount(const std::vector<Ring>& finerArea, const GridPoint& point) {
    int count = 0;
    for (std::size_t r = 0; r < finerArea.size(); ++r) {
        const RingSide side = CityGrammar::Detail::Locate(finerArea[r], point);
        if (side == RingSide::OnEdge) {
            return -1;
        }
        if (side == RingSide::Inside) {
            count += r == 0 ? 1 : -1;
        }
    }
    return count;
}

/// Whether the point lies on the segment from `from` to `to`, between its ends, not at them.
inline bool StrictlyOn(const GridPoint& from, const GridPoint& to, const GridPoint& point) {
    return TwiceArea(from, to, point) == 0 && point != from && point != to &&
           std::min(from.mEast, to.mEast) <= point.mEast &&
           point.mEast <= std::max(from.mEast, to.mEast) &&
           std::min(from.mNorth, to.mNorth) <= point.mNorth &&
           point.mNorth <= std::max(from.mNorth, to.mNorth);
}

/// Whether the rings of an area cross each other or themselves, or run along each other for more
/// than a point. Clipper2 rounds the points where it cuts to the grid, which can make its rings
/// cross by less than a grid unit, and a Layout keeps such rings. Rings that touch at a single
/// point don't cross. Products stay below 2^63 within 2^30 grid units of each other.
inline bool Crosses(std::span<const Ring> area) {
    struct Side {
        GridPoint mFrom;
        GridPoint mTo;
        // The points of its ring before mFrom and after mTo.
        GridPoint mBefore;
        GridPoint mAfter;
    };
    std::vector<Side> sides;
    for (const Ring& ring : area) {
        const std::size_t n = ring.size();
        for (std::size_t i = 0; i < n; ++i) {
            sides.push_back({.mFrom = ring[i],
                             .mTo = ring[(i + 1) % n],
                             .mBefore = ring[(i + n - 1) % n],
                             .mAfter = ring[(i + 2) % n]});
        }
    }
    const auto sign = [](std::int64_t value) {
        return (value > 0) - (value < 0);
    };
    for (const Side& a : sides) {
        for (const Side& b : sides) {
            const int fromSide = sign(TwiceArea(a.mFrom, a.mTo, b.mFrom));
            const int toSide = sign(TwiceArea(a.mFrom, a.mTo, b.mTo));
            const int otherFromSide = sign(TwiceArea(b.mFrom, b.mTo, a.mFrom));
            const int otherToSide = sign(TwiceArea(b.mFrom, b.mTo, a.mTo));
            if (fromSide * toSide < 0 && otherFromSide * otherToSide < 0) {
                return true;
            }
            // b's end lies inside a, and the sides before and after it lie on both sides of a.
            if (StrictlyOn(a.mFrom, a.mTo, b.mTo) &&
                sign(TwiceArea(a.mFrom, a.mTo, b.mFrom)) *
                        sign(TwiceArea(a.mFrom, a.mTo, b.mAfter)) <
                    0) {
                return true;
            }
            // b runs along a for more than a point.
            if (fromSide == 0 && toSide == 0 &&
                (StrictlyOn(a.mFrom, a.mTo, b.mFrom) || StrictlyOn(a.mFrom, a.mTo, b.mTo) ||
                 StrictlyOn(b.mFrom, b.mTo, a.mFrom) || (a.mFrom == b.mFrom && a.mTo == b.mTo) ||
                 (a.mFrom == b.mTo && a.mTo == b.mFrom)) &&
                &a != &b) {
                return true;
            }
        }
    }
    return false;
}

/// How far from its rings the mesh of an area whose rings cross may differ from it, in grid units.
inline constexpr std::int64_t kCrossingMarginGu = 2;

/// Whether the point lies less than `margin` from the segment from `from` to `to`.
inline bool IsNear(const GridPoint& from, const GridPoint& to, const GridPoint& point,
                   double margin) {
    const auto east = static_cast<double>(to.mEast - from.mEast);
    const auto north = static_cast<double>(to.mNorth - from.mNorth);
    const auto pointEast = static_cast<double>(point.mEast - from.mEast);
    const auto pointNorth = static_cast<double>(point.mNorth - from.mNorth);
    const double along = std::clamp(
        ((pointEast * east) + (pointNorth * north)) / ((east * east) + (north * north)), 0.0, 1.0);
    return std::hypot(pointEast - (along * east), pointNorth - (along * north)) < margin;
}

/// Whether the point lies less than `margin` from a side of a ring.
inline bool IsNearRings(const std::vector<Ring>& rings, const GridPoint& point, double margin) {
    for (const Ring& ring : rings) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            if (IsNear(ring[i], ring[(i + 1) % ring.size()], point, margin)) {
                return true;
            }
        }
    }
    return false;
}

/// What is wrong with the mesh of a flat area made with this height and zero point, the first
/// fault found, or nothing. `samples` random points are tried within the area's box, besides the
/// centroid of every triangle.
///
/// With a `marginGu` above 0, for an area whose rings cross, the mesh may differ from the area that
/// far from its rings: its points needn't be points of the area, points nearer to a ring aren't
/// tried, and the areas may differ by a strip that wide along all rings.
inline std::string FaultOf(std::span<const Ring> area, double heightM, const GridPoint& zero,
                           const GroundMesh& mesh, std::uint64_t samples = 200,
                           std::int64_t marginGu = 0) {
    // The area's points as offsets from the zero point, on the finer grid.
    std::vector<Ring> finerArea;
    std::set<std::array<std::int64_t, 2>> areaPoints;
    GridPoint low{.mEast = INT64_MAX, .mNorth = INT64_MAX};
    GridPoint high{.mEast = INT64_MIN, .mNorth = INT64_MIN};
    for (const Ring& ring : area) {
        Ring& finer = finerArea.emplace_back();
        for (const GridPoint& point : ring) {
            const GridPoint offset{.mEast = point.mEast - zero.mEast,
                                   .mNorth = point.mNorth - zero.mNorth};
            areaPoints.insert({offset.mEast, offset.mNorth});
            finer.push_back({.mEast = offset.mEast * kFiner, .mNorth = offset.mNorth * kFiner});
            low = {.mEast = std::min(low.mEast, finer.back().mEast),
                   .mNorth = std::min(low.mNorth, finer.back().mNorth)};
            high = {.mEast = std::max(high.mEast, finer.back().mEast),
                    .mNorth = std::max(high.mNorth, finer.back().mNorth)};
        }
    }
    const auto upM = static_cast<float>(heightM);
    std::vector<GridPoint> finerPoints;
    for (const auto& point : mesh.mPoints) {
        if (point.mPosition[1] != upM) {
            return "a point isn't at the height";
        }
        if (point.mNormal != std::array<float, 3>{0.0F, 1.0F, 0.0F}) {
            return "a normal doesn't point straight up";
        }
        // Positions in metres times 1024 are whole grid units again, exactly.
        const auto east = static_cast<std::int64_t>(point.mPosition[0] * kGridUnitsPerMetre);
        const auto north = static_cast<std::int64_t>(-point.mPosition[2] * kGridUnitsPerMetre);
        if (static_cast<float>(east) != point.mPosition[0] * kGridUnitsPerMetre ||
            static_cast<float>(north) != -point.mPosition[2] * kGridUnitsPerMetre ||
            (marginGu == 0 && !areaPoints.contains({east, north}))) {
            return "a point isn't a point of the area";
        }
        finerPoints.push_back({.mEast = east * kFiner, .mNorth = north * kFiner});
    }
    struct Triangle {
        std::array<GridPoint, 3> mCorners;
        GridPoint mLow;
        GridPoint mHigh;
    };
    std::vector<Triangle> triangles;
    double twiceArea = 0.0;
    for (const auto& indices : mesh.mTriangles) {
        Triangle triangle;
        for (std::size_t k = 0; k < 3; ++k) {
            if (indices[k] >= finerPoints.size()) {
                return "an index outside the points";
            }
            triangle.mCorners[k] = finerPoints[indices[k]];
        }
        const auto& [a, b, c] = triangle.mCorners;
        if (TwiceArea(a, b, c) <= 0) {
            return "a triangle isn't counter-clockwise from above";
        }
        twiceArea += static_cast<double>(TwiceArea(a, b, c));
        triangle.mLow = {.mEast = std::min({a.mEast, b.mEast, c.mEast}),
                         .mNorth = std::min({a.mNorth, b.mNorth, c.mNorth})};
        triangle.mHigh = {.mEast = std::max({a.mEast, b.mEast, c.mEast}),
                          .mNorth = std::max({a.mNorth, b.mNorth, c.mNorth})};
        triangles.push_back(triangle);
    }
    if (marginGu > 0) {
        double length = 0.0;
        for (const Ring& ring : finerArea) {
            for (std::size_t i = 0; i < ring.size(); ++i) {
                const GridPoint& next = ring[(i + 1) % ring.size()];
                length += std::hypot(static_cast<double>(next.mEast - ring[i].mEast),
                                     static_cast<double>(next.mNorth - ring[i].mNorth));
            }
        }
        const double twiceRings =
            CityGrammar::Detail::ToDouble(CityGrammar::Detail::TwiceSignedArea(finerArea));
        if (std::abs(twiceArea - twiceRings) >
            2.0 * length * static_cast<double>(marginGu * kFiner)) {
            return "the area is off by more than a strip along the rings";
        }
    }
    // The centroids of the triangles, which a gap can't hide from, and points spread over the box.
    std::vector<GridPoint> tries;
    for (const Triangle& triangle : triangles) {
        const auto& [a, b, c] = triangle.mCorners;
        tries.push_back({.mEast = (a.mEast + b.mEast + c.mEast) / 3,
                         .mNorth = (a.mNorth + b.mNorth + c.mNorth) / 3});
    }
    const auto spanEast = static_cast<std::uint64_t>((high.mEast - low.mEast) / kFiner) + 1;
    const auto spanNorth = static_cast<std::uint64_t>((high.mNorth - low.mNorth) / kFiner) + 1;
    for (std::uint64_t i = 0; i < samples; ++i) {
        const std::uint64_t draw =
            CityGrammar::Detail::MixBits(i * CityGrammar::Detail::kGoldenGamma);
        tries.push_back(
            {.mEast = low.mEast + (static_cast<std::int64_t>(draw % spanEast) * kFiner) + 1,
             .mNorth =
                 low.mNorth + (static_cast<std::int64_t>((draw >> 32) % spanNorth) * kFiner) + 5});
    }
    std::size_t tried = 0;
    for (const GridPoint& point : tries) {
        if (marginGu > 0 && IsNearRings(finerArea, point, static_cast<double>(marginGu * kFiner))) {
            continue;
        }
        const int inArea = AreaCount(finerArea, point);
        if (inArea < 0) {
            continue;
        }
        int covered = 0;
        bool onSide = false;
        for (const Triangle& triangle : triangles) {
            if (point.mEast < triangle.mLow.mEast || point.mEast > triangle.mHigh.mEast ||
                point.mNorth < triangle.mLow.mNorth || point.mNorth > triangle.mHigh.mNorth) {
                continue;
            }
            bool inside = true;
            for (std::size_t k = 0; k < 3; ++k) {
                const std::int64_t side =
                    TwiceArea(triangle.mCorners[k], triangle.mCorners[(k + 1) % 3], point);
                onSide = onSide || side == 0;
                inside = inside && side > 0;
            }
            covered += inside ? 1 : 0;
        }
        if (onSide) {
            continue;
        }
        ++tried;
        if (covered != inArea) {
            return "the point (" + std::to_string(point.mEast) + ", " +
                   std::to_string(point.mNorth) + ")/6 is covered " + std::to_string(covered) +
                   " times, and lies " + std::to_string(inArea) + " times in the area";
        }
    }
    if (tried * 2 < tries.size()) {
        return "only " + std::to_string(tried) + " of " + std::to_string(tries.size()) +
               " points could be tried";
    }
    return "";
}

} // namespace FlatAreaChecks
