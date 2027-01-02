#pragma once

#include "Facades/Facade.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Objects/GroundObjects.hpp"
#include "Rules/Colours.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The tests' own checks of the ground and the walls on open land, apart from the library's code:
// what each colour at each height shows of a Layout, by the tables of the ticket (#237); triangles
// that face up and have an area; flat areas of one height that don't overlap; ground under the
// buildings; and walls closed but at the bottom. The ground's points are on the grid, as `float`s
// in metres within 2^24 grid units of the zero point, so the checks turn them back into grid
// points exactly and work in whole numbers. Nothing here needs gtest.
namespace GroundChecks {

using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Int128;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::OpenLandKind;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;

/// A layer of the ground: a colour's name and a height in millimetres.
struct Layer {
    std::string mColour;
    std::int64_t mUpMm = 0;

    friend auto operator<=>(const Layer&, const Layer&) = default;
};

/// The height of a layer, in millimetres, from metres.
inline std::int64_t MillimetresOf(double upM) {
    return static_cast<std::int64_t>(std::llround(upM * 1000.0));
}

/// What each layer shows of a Layout, by the tables of the ticket: its flat areas, each an outer
/// ring then its holes.
inline std::map<Layer, std::vector<Rings>> ExpectedLayers(const Layout& layout) {
    std::map<Layer, std::vector<Rings>> layers;
    const auto add = [&](std::string_view colour, double upM, const Rings& area) {
        if (!area.empty()) {
            layers[Layer{.mColour = std::string(colour), .mUpMm = MillimetresOf(upM)}].push_back(
                area);
        }
    };
    std::vector<Rings> streets;
    if (CityGrammar::Detail::HasStreetLand(layout)) {
        const std::optional<Rings> land = CityGrammar::Detail::StreetLandOf(layout);
        if (land.has_value()) {
            streets = CityGrammar::Detail::BooleanAreas(
                          CityGrammar::Detail::BooleanOperation::Union, *land, {})
                          .value_or(std::vector<Rings>{});
        }
    }
    std::vector<GridPoint> points;
    for (const auto& district : layout.mDistricts) {
        for (const Ring& ring : district.mOutline) {
            points.insert(points.end(), ring.begin(), ring.end());
        }
    }
    for (const Rings& piece : streets) {
        for (const Ring& ring : piece) {
            points.insert(points.end(), ring.begin(), ring.end());
        }
    }
    if (!points.empty()) {
        const std::int64_t beyond = CityGrammar::Detail::MetresToGu(150.0);
        const auto [west, east] = std::ranges::minmax(points, {}, &GridPoint::mEast);
        const auto [south, north] = std::ranges::minmax(points, {}, &GridPoint::mNorth);
        add("field", -0.06,
            {{{west.mEast - beyond, south.mNorth - beyond},
              {east.mEast + beyond, south.mNorth - beyond},
              {east.mEast + beyond, north.mNorth + beyond},
              {west.mEast - beyond, north.mNorth + beyond}}});
    }
    for (const auto& district : layout.mDistricts) {
        add("land", -0.03, district.mOutline);
    }
    for (const Rings& piece : streets) {
        add("street", 0.0, piece);
    }
    for (const auto& block : layout.mBlocks) {
        std::string_view colour = "land";
        if (block.mAmenity.has_value()) {
            switch (*block.mAmenity) {
            case AmenityKind::Green:
            case AmenityKind::Park:
            case AmenityKind::Cemetery:
            case AmenityKind::Church:
            case AmenityKind::RainBasin:
                colour = "park";
                break;
            case AmenityKind::Playground:
                colour = "path";
                break;
            default:
                colour = "square";
                break;
            }
        }
        add(colour, 0.03, block.mArea);
    }
    for (const auto& land : layout.mCornerLand) {
        if (land.mKind == CityGrammar::Detail::CornerLandKind::SmallSquare) {
            add("square", 0.03, land.mArea);
        }
    }
    for (const auto& land : layout.mOpenLand) {
        std::string_view colour = "garden";
        switch (land.mKind) {
        case OpenLandKind::Green:
            colour =
                layout.mBlocks[land.mBlock].mAmenity.has_value() ||
                        (land.mLot.has_value() && layout.mLots[*land.mLot].mAmenity.has_value())
                    ? "park"
                    : "garden";
            break;
        case OpenLandKind::Garden:
            colour = "garden";
            break;
        case OpenLandKind::Courtyard:
            colour = "courtyard";
            break;
        case OpenLandKind::Playground:
            colour = "path";
            break;
        case OpenLandKind::Square:
            colour = "square";
            break;
        }
        add(colour, 0.06, land.mArea);
    }
    for (const Rings& water : layout.mWater) {
        add("water", 0.06, water);
    }
    Rings footpaths;
    for (const auto& footpath : layout.mFootpaths) {
        const std::optional<Rings> widened = CityGrammar::Detail::WidenPaths(
            std::span(&footpath.mCentreLine, 1), footpath.mHalfWidthGu,
            CityGrammar::Detail::OffsetJoin::Mitre, CityGrammar::Detail::PathCap::Butt);
        if (widened.has_value()) {
            footpaths.insert(footpaths.end(), widened->begin(), widened->end());
        }
    }
    if (!footpaths.empty()) {
        for (const Rings& piece : CityGrammar::Detail::BooleanAreas(
                                      CityGrammar::Detail::BooleanOperation::Union, footpaths, {})
                                      .value_or(std::vector<Rings>{})) {
            add("path", 0.09, piece);
        }
    }
    return layers;
}

/// The area of `areas` together, each counted once, in square metres.
inline double SquareMetresOf(const std::vector<Rings>& areas) {
    Int128 twice{0};
    for (const Rings& area : areas) {
        twice = twice + CityGrammar::Detail::TwiceSignedArea(area);
    }
    return CityGrammar::Detail::TwiceAreaToSquareMetres(twice);
}

/// A triangle of the ground, its corners on the grid, counter-clockwise from above when it faces
/// up.
using GridTriangle = std::array<GridPoint, 3>;

/// The grid point under a position of a mesh measured from `zero`.
inline GridPoint GridOf(const std::array<float, 3>& position, const GridPoint& zero) {
    return {.mEast = zero.mEast + CityGrammar::Detail::MetresToGu(static_cast<double>(position[0])),
            .mNorth =
                zero.mNorth - CityGrammar::Detail::MetresToGu(static_cast<double>(position[2]))};
}

/// Twice the signed area of a triangle on the grid, positive when it runs counter-clockwise.
inline std::int64_t TwiceArea(const GridTriangle& triangle) {
    const auto& [a, b, c] = triangle;
    return ((b.mEast - a.mEast) * (c.mNorth - a.mNorth)) -
           ((b.mNorth - a.mNorth) * (c.mEast - a.mEast));
}

/// The ground's triangles, by the layer each lies in, and the first fault: a triangle whose
/// corners don't lie at one height, whose normal doesn't point straight up, whose position isn't
/// a grid point, or that doesn't have an area above zero counter-clockwise from above; or a part
/// whose colour isn't one of the ground's, or whose triangles name points outside it.
struct GroundLayers {
    std::map<Layer, std::vector<GridTriangle>> mTriangles;
    std::string mFault;
};

inline GroundLayers LayersOf(const FacadeMesh& ground, const GridPoint& zero) {
    GroundLayers layers;
    const auto colours = CityGrammar::Detail::Colours();
    for (const auto& part : ground.mParts) {
        if (part.mColour >= colours.size() ||
            colours[part.mColour].mUse != CityGrammar::Detail::ColourUse::Ground) {
            layers.mFault = std::format("part of colour {} isn't one of the ground", part.mColour);
            return layers;
        }
        for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
             ++t) {
            const auto& indices = ground.mTriangles[t];
            GridTriangle triangle{};
            float upM = 0.0F;
            for (std::size_t k = 0; k < 3; ++k) {
                const std::uint32_t index = indices.at(k);
                if (index < part.mFirstPoint || index >= part.mFirstPoint + part.mPointCount) {
                    layers.mFault = std::format("triangle {} names a point outside its part", t);
                    return layers;
                }
                const auto& point = ground.mPoints[index];
                if (point.mNormal != std::array{0.0F, 1.0F, 0.0F}) {
                    layers.mFault = std::format("triangle {} doesn't face straight up", t);
                    return layers;
                }
                if (k == 0) {
                    upM = point.mPosition[1];
                } else if (point.mPosition[1] != upM) {
                    layers.mFault = std::format("triangle {} isn't flat", t);
                    return layers;
                }
                triangle.at(k) = GridOf(point.mPosition, zero);
                for (const std::size_t axis : {std::size_t{0}, std::size_t{2}}) {
                    const double back =
                        CityGrammar::Detail::GuToMetres(CityGrammar::Detail::MetresToGu(
                            static_cast<double>(point.mPosition.at(axis))));
                    if (back != static_cast<double>(point.mPosition.at(axis))) {
                        layers.mFault = std::format("triangle {} has a point off the grid", t);
                        return layers;
                    }
                }
            }
            if (TwiceArea(triangle) <= 0) {
                layers.mFault = std::format("triangle {} has no area from above", t);
                return layers;
            }
            layers
                .mTriangles[Layer{.mColour = std::string(colours[part.mColour].mName),
                                  .mUpMm = MillimetresOf(static_cast<double>(upM))}]
                .push_back(triangle);
        }
    }
    return layers;
}

/// The area of `triangles` together, each counted by itself, in square metres.
inline double SquareMetresOf(const std::vector<GridTriangle>& triangles) {
    Int128 twice{0};
    for (const GridTriangle& triangle : triangles) {
        twice = twice + Int128{TwiceArea(triangle)};
    }
    return CityGrammar::Detail::TwiceAreaToSquareMetres(twice);
}

/// The triangles as rings, counter-clockwise.
inline Rings RingsOf(const std::vector<GridTriangle>& triangles) {
    Rings rings;
    rings.reserve(triangles.size());
    for (const GridTriangle& triangle : triangles) {
        rings.push_back({triangle[0], triangle[1], triangle[2]});
    }
    return rings;
}

/// The overlaps of the flat areas `areas`, two at a time: the area that each pair whose
/// rectangles touch shares, in square metres, those above 0 only.
inline std::vector<double> PairOverlapsSquareMetres(const std::vector<Rings>& areas) {
    std::vector<CityGrammar::Detail::Bounds> bounds;
    bounds.reserve(areas.size());
    for (const Rings& area : areas) {
        bounds.push_back(CityGrammar::Detail::BoundsOf(area.front()));
    }
    std::vector<double> overlaps;
    for (const auto& [a, b] : CityGrammar::Detail::TouchingPairs(bounds)) {
        const std::optional<Rings> shared = CityGrammar::Detail::Boolean(
            CityGrammar::Detail::BooleanOperation::Intersection, areas[a], areas[b]);
        const double squareM = shared.has_value()
                                   ? CityGrammar::Detail::TwiceAreaToSquareMetres(
                                         CityGrammar::Detail::TwiceSignedArea(*shared))
                                   : 0.0;
        if (squareM > 0.0) {
            overlaps.push_back(squareM);
        }
    }
    return overlaps;
}

/// The length of a ring's sides, in metres.
inline double PerimeterM(const Ring& ring) {
    double lengthM = 0.0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        lengthM += CityGrammar::Detail::DistanceM(ring[i], ring[(i + 1) % ring.size()]);
    }
    return lengthM;
}

/// The pieces of `outlines` that no ring of `covering` covers, each an outer ring then its holes;
/// none when Clipper2 fails.
inline std::optional<std::vector<Rings>> Uncovered(const Rings& outlines, const Rings& covering) {
    return CityGrammar::Detail::BooleanAreas(CityGrammar::Detail::BooleanOperation::Difference,
                                             outlines, covering);
}

/// A position of a mesh.
using Position = std::array<float, 3>;

/// The first fault of a mesh of walls, or nothing:
/// - an index outside the points;
/// - a triangle whose twice area is below 1e-6 m², or whose normal isn't of unit length or doesn't
///   point the way its corners turn;
/// - a side of a triangle that isn't the side of exactly one other triangle the other way round,
///   unless both its ends lie at `bottomM`, where it is the side of none.
inline std::string WallFault(const FacadeMesh& walls, double bottomM) {
    std::map<std::pair<Position, Position>, int> sides;
    for (std::size_t t = 0; t < walls.mTriangles.size(); ++t) {
        const auto& indices = walls.mTriangles[t];
        if (std::ranges::any_of(
                indices, [&](std::uint32_t index) { return index >= walls.mPoints.size(); })) {
            return std::format("triangle {} names a point that isn't there", t);
        }
        const Position& a = walls.mPoints[indices[0]].mPosition;
        const Position& b = walls.mPoints[indices[1]].mPosition;
        const Position& c = walls.mPoints[indices[2]].mPosition;
        std::array<double, 3> ab{};
        std::array<double, 3> ac{};
        for (std::size_t axis = 0; axis < 3; ++axis) {
            ab.at(axis) = static_cast<double>(b.at(axis)) - static_cast<double>(a.at(axis));
            ac.at(axis) = static_cast<double>(c.at(axis)) - static_cast<double>(a.at(axis));
        }
        const std::array<double, 3> cross{(ab[1] * ac[2]) - (ab[2] * ac[1]),
                                          (ab[2] * ac[0]) - (ab[0] * ac[2]),
                                          (ab[0] * ac[1]) - (ab[1] * ac[0])};
        const double twiceArea =
            std::sqrt((cross[0] * cross[0]) + (cross[1] * cross[1]) + (cross[2] * cross[2]));
        if (twiceArea < 1e-6) {
            return std::format("triangle {} has no area", t);
        }
        const auto& normal = walls.mPoints[indices[0]].mNormal;
        double length = 0.0;
        double along = 0.0;
        for (std::size_t axis = 0; axis < 3; ++axis) {
            length += static_cast<double>(normal.at(axis)) * static_cast<double>(normal.at(axis));
            along += static_cast<double>(normal.at(axis)) * cross.at(axis) / twiceArea;
        }
        if (std::abs(length - 1.0) > 1e-5 || along < 0.999) {
            return std::format("triangle {} has a normal that doesn't point outwards", t);
        }
        for (std::size_t k = 0; k < 3; ++k) {
            const Position& from = walls.mPoints[indices.at(k)].mPosition;
            const Position& to = walls.mPoints[indices.at((k + 1) % 3)].mPosition;
            ++sides[{from, to}];
        }
    }
    for (const auto& [side, count] : sides) {
        const auto& [from, to] = side;
        const auto back = sides.find({to, from});
        const int backCount = back == sides.end() ? 0 : back->second;
        const auto bottomAsFloat = static_cast<float>(bottomM);
        const bool bottom = from[1] == bottomAsFloat && to[1] == bottomAsFloat;
        if (count != 1 || backCount != (bottom ? 0 : 1)) {
            return std::format("the side from ({}, {}, {}) to ({}, {}, {}) is open", from[0],
                               from[1], from[2], to[0], to[1], to[2]);
        }
    }
    return {};
}

/// The area of the triangles of `mesh` that face straight up, in square metres.
inline double UpwardSquareMetres(const FacadeMesh& mesh) {
    double twice = 0.0;
    for (const auto& indices : mesh.mTriangles) {
        if (mesh.mPoints[indices[0]].mNormal != std::array{0.0F, 1.0F, 0.0F}) {
            continue;
        }
        const Position& a = mesh.mPoints[indices[0]].mPosition;
        const Position& b = mesh.mPoints[indices[1]].mPosition;
        const Position& c = mesh.mPoints[indices[2]].mPosition;
        // From above, x to the east and -z to the north.
        const double abEast = static_cast<double>(b[0]) - static_cast<double>(a[0]);
        const double abNorth = static_cast<double>(a[2]) - static_cast<double>(b[2]);
        const double acEast = static_cast<double>(c[0]) - static_cast<double>(a[0]);
        const double acNorth = static_cast<double>(a[2]) - static_cast<double>(c[2]);
        twice += (abEast * acNorth) - (abNorth * acEast);
    }
    return twice / 2.0;
}

/// Whether `a` and `b` are the same mesh, point for point and part for part.
inline bool SameMesh(const FacadeMesh& a, const FacadeMesh& b) {
    if (a.mPoints.size() != b.mPoints.size() || a.mTriangles != b.mTriangles ||
        a.mParts.size() != b.mParts.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.mPoints.size(); ++i) {
        if (a.mPoints[i].mPosition != b.mPoints[i].mPosition ||
            a.mPoints[i].mNormal != b.mPoints[i].mNormal) {
            return false;
        }
    }
    for (std::size_t i = 0; i < a.mParts.size(); ++i) {
        const auto& p = a.mParts[i];
        const auto& q = b.mParts[i];
        if (p.mColour != q.mColour || p.mFirstPoint != q.mFirstPoint ||
            p.mPointCount != q.mPointCount || p.mFirstTriangle != q.mFirstTriangle ||
            p.mTriangleCount != q.mTriangleCount) {
            return false;
        }
    }
    return true;
}

} // namespace GroundChecks
