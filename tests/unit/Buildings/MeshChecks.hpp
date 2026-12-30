#pragma once

#include "Buildings/BuildingMesh.hpp"
#include "Geometry/Grid.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

// The tests' own check of a building's mesh, apart from the library's code: closed except at the
// bottom of its walls, no triangle with two corners at one point, normals that point outwards,
// and a roof that covers the outline exactly once as seen from above. Also the volume of a mesh
// with its bottom closed.
namespace MeshChecks {

using CityGrammar::Detail::Building;
using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;

using Position = std::array<float, 3>;

struct Vector3 {
    double mX = 0.0;
    double mY = 0.0;
    double mZ = 0.0;
};

inline Vector3 Minus(const Position& a, const Position& b) {
    return {.mX = static_cast<double>(a[0]) - static_cast<double>(b[0]),
            .mY = static_cast<double>(a[1]) - static_cast<double>(b[1]),
            .mZ = static_cast<double>(a[2]) - static_cast<double>(b[2])};
}

inline Vector3 CrossOf(const Vector3& a, const Vector3& b) {
    return {.mX = (a.mY * b.mZ) - (a.mZ * b.mY),
            .mY = (a.mZ * b.mX) - (a.mX * b.mZ),
            .mZ = (a.mX * b.mY) - (a.mY * b.mX)};
}

inline double DotOf(const Vector3& a, const Vector3& b) {
    return (a.mX * b.mX) + (a.mY * b.mY) + (a.mZ * b.mZ);
}

/// A point on the ground in metres east and north of the building's zero point.
struct GroundPoint {
    double mEast = 0.0;
    double mNorth = 0.0;
};

inline GroundPoint GroundOf(const Position& position) {
    return {.mEast = static_cast<double>(position[0]), .mNorth = -static_cast<double>(position[2])};
}

/// The building's outline in metres from its zero point.
inline std::vector<GroundPoint> OutlineOf(const Building& building) {
    std::vector<GroundPoint> outline;
    for (const GridPoint& point : building.mOutline) {
        outline.push_back({.mEast = GuToMetres(point.mEast - building.mZero.mEast),
                           .mNorth = GuToMetres(point.mNorth - building.mZero.mNorth)});
    }
    return outline;
}

inline double TwiceArea(const GroundPoint& a, const GroundPoint& b, const GroundPoint& c) {
    return ((b.mEast - a.mEast) * (c.mNorth - a.mNorth)) -
           ((b.mNorth - a.mNorth) * (c.mEast - a.mEast));
}

/// The area of the outline in square metres.
inline double AreaOf(const std::vector<GroundPoint>& outline) {
    double twice = 0.0;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const GroundPoint& a = outline[i];
        const GroundPoint& b = outline[(i + 1) % outline.size()];
        twice += (a.mEast * b.mNorth) - (b.mEast * a.mNorth);
    }
    return twice / 2.0;
}

/// The volume of the mesh in cubic metres, with its bottom closed by the outline at the height
/// where its walls begin.
inline double VolumeOf(const BuildingMesh& mesh, const Building& building) {
    double sixTimes = 0.0;
    for (const auto& triangle : mesh.mTriangles) {
        const Position& a = mesh.mPoints[triangle[0]].mPosition;
        const Position& b = mesh.mPoints[triangle[1]].mPosition;
        const Position& c = mesh.mPoints[triangle[2]].mPosition;
        const Vector3 origin{.mX = static_cast<double>(a[0]),
                             .mY = static_cast<double>(a[1]),
                             .mZ = static_cast<double>(a[2])};
        sixTimes += DotOf(origin, CrossOf(Minus(b, a), Minus(c, a)));
    }
    // The bottom faces down at its height: a third of its height times its area, taken away.
    return (sixTimes / 6.0) - (building.mWallBottomM * AreaOf(OutlineOf(building)) / 3.0);
}

// A triangle side by the positions of its ends, from and to.
using Side = std::pair<Position, Position>;

/// Whether the point lies inside the outline, by the crossings of a ray to the east.
inline bool Inside(const std::vector<GroundPoint>& outline, const GroundPoint& point) {
    bool inside = false;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const GroundPoint& a = outline[i];
        const GroundPoint& b = outline[(i + 1) % outline.size()];
        if ((a.mNorth > point.mNorth) != (b.mNorth > point.mNorth) &&
            point.mEast < a.mEast + ((point.mNorth - a.mNorth) * (b.mEast - a.mEast) /
                                     (b.mNorth - a.mNorth))) {
            inside = !inside;
        }
    }
    return inside;
}

/// The distance from a point to a segment, seen from above.
inline double DistanceToSegment(const GroundPoint& p, const GroundPoint& a, const GroundPoint& b) {
    const double eastM = b.mEast - a.mEast;
    const double northM = b.mNorth - a.mNorth;
    const double squared = (eastM * eastM) + (northM * northM);
    double t = squared > 0.0
                   ? (((p.mEast - a.mEast) * eastM) + ((p.mNorth - a.mNorth) * northM)) / squared
                   : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    const double dEast = p.mEast - (a.mEast + (t * eastM));
    const double dNorth = p.mNorth - (a.mNorth + (t * northM));
    return std::sqrt((dEast * dEast) + (dNorth * dNorth));
}

/// How far a point lies from the outline, seen from above, in metres: 0 for one inside it, else
/// the distance to its nearest edge.
inline double DistanceToOutlineM(const std::vector<GroundPoint>& outline,
                                 const GroundPoint& point) {
    if (Inside(outline, point)) {
        return 0.0;
    }
    double nearestM = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < outline.size(); ++i) {
        nearestM = std::min(
            nearestM, DistanceToSegment(point, outline[i], outline[(i + 1) % outline.size()]));
    }
    return nearestM;
}

/// Sample points that the coverage check tries: a lattice over the outline's box, moved by an
/// odd fraction so that it rarely meets a side.
constexpr int kLattice = 41;

/// Points nearer than this to a side of a triangle or the outline, seen from above, aren't tried,
/// in metres: there a `float` can't say on which side they lie.
constexpr double kNearSideM = 1e-4;

/// Normals within this of unit length, and triangles whose normal times twice their area is
/// smaller than this, in square metres, don't count for the normals' direction: too thin to have a
/// direction a `float` can tell.
constexpr double kUnitTolerance = 1e-5;
constexpr double kThinSquareM = 1e-9;

/// Sample point (i, j) of the coverage check, for i and j from 0 to kLattice: from a little
/// outside the outline's box to a little beyond it.
inline GroundPoint LatticePoint(const std::vector<GroundPoint>& outline, int i, int j) {
    double lowEast = std::numeric_limits<double>::infinity();
    double highEast = -lowEast;
    double lowNorth = lowEast;
    double highNorth = -lowEast;
    for (const GroundPoint& point : outline) {
        lowEast = std::min(lowEast, point.mEast);
        highEast = std::max(highEast, point.mEast);
        lowNorth = std::min(lowNorth, point.mNorth);
        highNorth = std::max(highNorth, point.mNorth);
    }
    return {.mEast = lowEast + ((highEast - lowEast) * ((i - 0.4142) / (kLattice - 2.0))),
            .mNorth = lowNorth + ((highNorth - lowNorth) * ((j - 0.7321) / (kLattice - 2.0)))};
}

/// What is wrong with a building's mesh, the first fault found, or nothing:
/// - an index outside the points;
/// - a triangle with two corners at one point;
/// - a side of a triangle that isn't the side of exactly one other triangle the other way round,
///   unless it lies along the bottom of the walls, where it is the side of none;
/// - a normal that isn't of unit length, or points into the building, or a volume not above zero;
/// - a point inside the outline that the roof doesn't cover exactly once from above, or one
///   outside it that it covers at all.
inline std::string FaultOf(const BuildingMesh& mesh, const Building& building) {
    for (const auto& triangle : mesh.mTriangles) {
        for (const std::uint32_t index : triangle) {
            if (index >= mesh.mPoints.size()) {
                return "an index outside the points";
            }
        }
    }
    std::map<Side, int> sides;
    for (std::size_t t = 0; t < mesh.mTriangles.size(); ++t) {
        const auto& triangle = mesh.mTriangles[t];
        for (std::size_t i = 0; i < 3; ++i) {
            const Position& from = mesh.mPoints[triangle[i]].mPosition;
            const Position& to = mesh.mPoints[triangle[(i + 1) % 3]].mPosition;
            if (from == to) {
                return "triangle " + std::to_string(t) + " has two corners at one point";
            }
            ++sides[{from, to}];
        }
    }
    const auto bottom = static_cast<float>(building.mWallBottomM);
    for (const auto& [side, count] : sides) {
        const auto back = sides.find({side.second, side.first});
        const int backCount = back == sides.end() ? 0 : back->second;
        const bool atBottom = side.first[1] == bottom && side.second[1] == bottom;
        const auto where = [&side] {
            return " from (" + std::to_string(side.first[0]) + ", " +
                   std::to_string(side.first[1]) + ", " + std::to_string(side.first[2]) + ") to (" +
                   std::to_string(side.second[0]) + ", " + std::to_string(side.second[1]) + ", " +
                   std::to_string(side.second[2]) + ")";
        };
        if (count != 1) {
            return "not closed: a side runs " + std::to_string(count) + " times the same way" +
                   where();
        }
        if (backCount != (atBottom ? 0 : 1)) {
            return "not closed: a side has " + std::to_string(backCount) + " sides back" + where();
        }
    }
    for (std::size_t t = 0; t < mesh.mTriangles.size(); ++t) {
        const auto& triangle = mesh.mTriangles[t];
        const Position& a = mesh.mPoints[triangle[0]].mPosition;
        const Vector3 face = CrossOf(Minus(mesh.mPoints[triangle[1]].mPosition, a),
                                     Minus(mesh.mPoints[triangle[2]].mPosition, a));
        const double twiceArea = std::sqrt(DotOf(face, face));
        for (const std::uint32_t index : triangle) {
            const std::array<float, 3>& n = mesh.mPoints[index].mNormal;
            const Vector3 normal{.mX = static_cast<double>(n[0]),
                                 .mY = static_cast<double>(n[1]),
                                 .mZ = static_cast<double>(n[2])};
            if (std::fabs(std::sqrt(DotOf(normal, normal)) - 1.0) > kUnitTolerance) {
                return "a normal isn't of unit length";
            }
            if (twiceArea > kThinSquareM && !(DotOf(normal, face) > 0.0)) {
                return "triangle " + std::to_string(t) + " has a normal that points inwards";
            }
        }
    }
    if (!(VolumeOf(mesh, building) > 0.0)) {
        return "the normals point inwards: the volume isn't above zero";
    }
    const std::vector<GroundPoint> outline = OutlineOf(building);
    // The triangles that face up or down, seen from above, with their boxes.
    struct Flat {
        std::array<GroundPoint, 3> mCorners;
        double mTwiceArea = 0.0;
        GroundPoint mLow;
        GroundPoint mHigh;
    };
    std::vector<Flat> flats;
    for (const auto& triangle : mesh.mTriangles) {
        Flat flat;
        for (std::size_t k = 0; k < 3; ++k) {
            flat.mCorners[k] = GroundOf(mesh.mPoints[triangle[k]].mPosition);
        }
        flat.mTwiceArea = TwiceArea(flat.mCorners[0], flat.mCorners[1], flat.mCorners[2]);
        if (std::fabs(flat.mTwiceArea) <= kThinSquareM) {
            continue;
        }
        flat.mLow = flat.mCorners[0];
        flat.mHigh = flat.mCorners[0];
        for (const GroundPoint& corner : flat.mCorners) {
            flat.mLow = {.mEast = std::min(flat.mLow.mEast, corner.mEast - kNearSideM),
                         .mNorth = std::min(flat.mLow.mNorth, corner.mNorth - kNearSideM)};
            flat.mHigh = {.mEast = std::max(flat.mHigh.mEast, corner.mEast + kNearSideM),
                          .mNorth = std::max(flat.mHigh.mNorth, corner.mNorth + kNearSideM)};
        }
        flats.push_back(flat);
    }
    int tried = 0;
    for (int i = 0; i <= kLattice; ++i) {
        for (int j = 0; j <= kLattice; ++j) {
            const GroundPoint point = LatticePoint(outline, i, j);
            bool nearSide = false;
            for (std::size_t k = 0; k < outline.size() && !nearSide; ++k) {
                nearSide = DistanceToSegment(point, outline[k], outline[(k + 1) % outline.size()]) <
                           kNearSideM;
            }
            int up = 0;
            int down = 0;
            for (const Flat& flat : flats) {
                if (nearSide) {
                    break;
                }
                if (point.mEast < flat.mLow.mEast || point.mEast > flat.mHigh.mEast ||
                    point.mNorth < flat.mLow.mNorth || point.mNorth > flat.mHigh.mNorth) {
                    continue;
                }
                bool inside = true;
                for (std::size_t k = 0; k < 3; ++k) {
                    const GroundPoint& from = flat.mCorners[k];
                    const GroundPoint& to = flat.mCorners[(k + 1) % 3];
                    if (DistanceToSegment(point, from, to) < kNearSideM) {
                        nearSide = true;
                    }
                    inside = inside && TwiceArea(from, to, point) * flat.mTwiceArea > 0.0;
                }
                if (inside) {
                    ++(flat.mTwiceArea > 0.0 ? up : down);
                }
            }
            if (nearSide) {
                continue;
            }
            ++tried;
            const bool within = Inside(outline, point);
            if (down != 0 || up != (within ? 1 : 0)) {
                return "the roof covers (" + std::to_string(point.mEast) + ", " +
                       std::to_string(point.mNorth) + ") " + std::to_string(up) +
                       " times facing up and " + std::to_string(down) + " times facing down";
            }
        }
    }
    if (tried < kLattice * kLattice / 2) {
        return "the coverage was tried at only " + std::to_string(tried) + " points";
    }
    return "";
}

} // namespace MeshChecks
