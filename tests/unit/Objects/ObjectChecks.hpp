#pragma once

#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Rules/Colours.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Objects/WholeDistricts.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// What the tests of the buildings of a whole Layout in 3D check on the objects that
// MakeBuildingObjects makes: whether each building is closed, whether its walls stand on its
// outline, and which colours it has.
namespace ObjectChecks {

using CityGrammar::Detail::BuildingObject;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::RuleFile;
using WholeDistricts::Space;

/// MakeBuildingObjects of `layout` with `files`, in `detail`.
inline CityGrammar::Result<std::vector<BuildingObject>>
Objects(const Layout& layout, std::span<const RuleFile> files, LevelOfDetail detail,
        CityGrammar::Executor* executor = nullptr, CityGrammar::LogSink* sink = nullptr,
        std::uint64_t seed = WholeDistricts::kSeed) {
    return CityGrammar::Detail::MakeBuildingObjects(
        layout,
        {.mFiles = files, .mSeed = seed, .mRegion = CityGrammar::Region::North, .mDetail = detail},
        executor, sink);
}

/// The index in Colours() of the colour `name`.
inline std::size_t ColourOf(std::string_view name) {
    const auto colours = CityGrammar::Detail::Colours();
    for (std::size_t i = 0; i < colours.size(); ++i) {
        if (colours[i].mName == name) {
            return i;
        }
    }
    return colours.size();
}

/// Whether `mesh` has a part of the colour `name`.
inline bool HasColour(const FacadeMesh& mesh, std::string_view name) {
    return std::ranges::any_of(mesh.mParts, [&](const CityGrammar::Detail::FacadePart& part) {
        return part.mColour == ColourOf(name);
    });
}

/// The highest point of the parts of `mesh` of the colour `name`, in metres up, or none.
inline std::optional<double> HighestOf(const FacadeMesh& mesh, std::string_view name) {
    std::optional<double> highest;
    for (const CityGrammar::Detail::FacadePart& part : mesh.mParts) {
        if (part.mColour != ColourOf(name)) {
            continue;
        }
        for (std::size_t i = part.mFirstPoint; i < part.mFirstPoint + part.mPointCount; ++i) {
            const auto up = static_cast<double>(mesh.mPoints[i].mPosition[1]);
            highest = std::max(highest.value_or(up), up);
        }
    }
    return highest;
}

using Key = std::array<std::int64_t, 3>;

// A position to a tenth of a millimetre, so that the same corner of two faces is one key.
inline Key KeyOf(const std::array<float, 3>& position) {
    return {std::llround(static_cast<double>(position[0]) * 1e4),
            std::llround(static_cast<double>(position[1]) * 1e4),
            std::llround(static_cast<double>(position[2]) * 1e4)};
}

// Whether the point `point` lies on the triangle `triangle` of `mesh`, to `toleranceM`.
inline bool OnTriangle(const FacadeMesh& mesh, const std::array<std::uint32_t, 3>& triangle,
                       const Space& point, double toleranceM) {
    std::array<Space, 3> corners{};
    for (std::size_t k = 0; k < 3; ++k) {
        const auto& position = mesh.mPoints[triangle.at(k)].mPosition;
        corners.at(k) = {static_cast<double>(position[0]), static_cast<double>(position[1]),
                         static_cast<double>(position[2])};
    }
    const auto minus = [](const Space& a, const Space& b) {
        return Space{a[0] - b[0], a[1] - b[1], a[2] - b[2]};
    };
    const auto cross = [](const Space& a, const Space& b) {
        return Space{(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]),
                     (a[0] * b[1]) - (a[1] * b[0])};
    };
    const auto dot = [](const Space& a, const Space& b) {
        return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]);
    };
    const Space normal = cross(minus(corners[1], corners[0]), minus(corners[2], corners[0]));
    const double length = std::sqrt(dot(normal, normal));
    if (!(length > 0.0)) {
        return false;
    }
    if (std::abs(dot(normal, minus(point, corners[0]))) / length > toleranceM) {
        return false;
    }
    // On the inner side of each edge, or within the tolerance of it.
    for (std::size_t k = 0; k < 3; ++k) {
        const Space edge = minus(corners.at((k + 1) % 3), corners.at(k));
        const double edgeLength = std::sqrt(dot(edge, edge));
        const double side = dot(cross(edge, minus(point, corners.at(k))), normal) / length;
        if (edgeLength > 0.0 && side / edgeLength < -toleranceM) {
            return false;
        }
    }
    return true;
}

/// What is wrong with `mesh` of the level WallsAndRoofs as closed from outside, or nothing.
/// Triangles that share a corner belong to one body. Within each body, every side of a triangle
/// is the side of another the other way round, unless nobody can look inside through it: it lies
/// level at the body's lowest height and its triangle lies above it, the open bottom of walls that
/// stand on the ground or of a turret that stands in its roof; or it lies on another triangle of
/// the mesh, to 1 mm, at its ends, its middle and its quarters, as the top of the walls of a floor
/// that is set back does on the slab above them. Each body has a volume above 0, with its bottom
/// closed, so its faces look outwards.
inline std::string ClosedFaultOf(const FacadeMesh& mesh) {
    const std::size_t count = mesh.mTriangles.size();
    std::map<Key, std::size_t> firstWith;
    std::vector<std::size_t> parent(count);
    std::iota(parent.begin(), parent.end(), std::size_t{0});
    const auto root = [&](std::size_t at) {
        while (parent[at] != at) {
            parent[at] = parent[parent[at]];
            at = parent[at];
        }
        return at;
    };
    for (std::size_t t = 0; t < count; ++t) {
        for (const std::uint32_t index : mesh.mTriangles[t]) {
            const auto [found, added] = firstWith.emplace(KeyOf(mesh.mPoints[index].mPosition), t);
            if (!added) {
                parent[root(t)] = root(found->second);
            }
        }
    }
    std::map<std::size_t, double> lowest;
    std::map<std::pair<Key, Key>, int> sides;
    for (std::size_t t = 0; t < count; ++t) {
        const auto& triangle = mesh.mTriangles[t];
        double& low =
            lowest.try_emplace(root(t), std::numeric_limits<double>::infinity()).first->second;
        for (std::size_t k = 0; k < 3; ++k) {
            low = std::min(low, static_cast<double>(mesh.mPoints[triangle.at(k)].mPosition[1]));
            sides[{KeyOf(mesh.mPoints[triangle.at(k)].mPosition),
                   KeyOf(mesh.mPoints[triangle.at((k + 1) % 3)].mPosition)}] += 1;
        }
    }
    std::map<std::size_t, double> sixVolume;
    for (std::size_t t = 0; t < count; ++t) {
        const auto& triangle = mesh.mTriangles[t];
        const double bottom = lowest[root(t)];
        std::array<Space, 3> corners{};
        for (std::size_t k = 0; k < 3; ++k) {
            const auto& position = mesh.mPoints[triangle.at(k)].mPosition;
            corners.at(k) = {static_cast<double>(position[0]),
                             static_cast<double>(position[1]) - bottom,
                             static_cast<double>(position[2])};
        }
        const auto& [a, b, c] = corners;
        // x east, y up and z south turn as a right-handed frame.
        sixVolume[root(t)] += (a[0] * ((b[1] * c[2]) - (b[2] * c[1]))) -
                              (a[1] * ((b[0] * c[2]) - (b[2] * c[0]))) +
                              (a[2] * ((b[0] * c[1]) - (b[1] * c[0])));
        for (std::size_t k = 0; k < 3; ++k) {
            const auto& from = mesh.mPoints[triangle.at(k)].mPosition;
            const auto& to = mesh.mPoints[triangle.at((k + 1) % 3)].mPosition;
            const auto& other = mesh.mPoints[triangle.at((k + 2) % 3)].mPosition;
            const int there = sides[{KeyOf(from), KeyOf(to)}];
            const int back = sides[{KeyOf(to), KeyOf(from)}];
            if (there == back) {
                continue;
            }
            const auto atBottom = [&](const std::array<float, 3>& position) {
                return std::abs(static_cast<double>(position[1]) - bottom) < 1e-4;
            };
            if (back == 0 && atBottom(from) && atBottom(to) &&
                static_cast<double>(other[1]) > bottom) {
                continue;
            }
            const auto spaceOf = [](const std::array<float, 3>& position) {
                return Space{static_cast<double>(position[0]), static_cast<double>(position[1]),
                             static_cast<double>(position[2])};
            };
            const Space start = spaceOf(from);
            const Space end = spaceOf(to);
            // Points along the side, each on some other triangle.
            bool covered = true;
            for (int step = 0; step <= 4 && covered; ++step) {
                const double share = static_cast<double>(step) / 4.0;
                const Space at{start[0] + (share * (end[0] - start[0])),
                               start[1] + (share * (end[1] - start[1])),
                               start[2] + (share * (end[2] - start[2]))};
                covered = std::ranges::any_of(
                    std::span(mesh.mTriangles).first(count), [&](const auto& coverer) {
                        return &coverer != &triangle && OnTriangle(mesh, coverer, at, 1e-3);
                    });
            }
            if (covered) {
                continue;
            }
            return "a side from " + std::to_string(to[0]) + ", " + std::to_string(to[1]) + ", " +
                   std::to_string(to[2]) + " at " + std::to_string(from[0]) + ", " +
                   std::to_string(from[1]) + ", " + std::to_string(from[2]) + " has no partner";
        }
    }
    for (const auto& [body, volume] : sixVolume) {
        if (!(volume > 0.0)) {
            return "a body looks inwards";
        }
    }
    return "";
}

// The distance from (east, south) to the segment from a to b, on the ground, in metres.
inline double DistanceToSegment(double east, double south, const Space& a, const Space& b) {
    const double alongEast = b[0] - a[0];
    const double alongSouth = b[2] - a[2];
    const double squared = (alongEast * alongEast) + (alongSouth * alongSouth);
    double share = squared > 0.0
                       ? (((east - a[0]) * alongEast) + ((south - a[2]) * alongSouth)) / squared
                       : 0.0;
    share = std::clamp(share, 0.0, 1.0);
    const double dEast = east - (a[0] + (share * alongEast));
    const double dSouth = south - (a[2] + (share * alongSouth));
    return std::sqrt((dEast * dEast) + (dSouth * dSouth));
}

/// What is wrong with where the walls of `object`, made in the level WallsAndRoofs, stand, once
/// its zero point and turn are taken back, or nothing: every corner of each of its Footprints lies
/// within `toleranceM` of the bottom side of a triangle of the mesh, at the bottom of its walls,
/// which is the ground but for a Bay whose `bayBottomsM` say otherwise; and every point of the mesh
/// on the ground lies within `toleranceM` of an edge of one of its Footprints. A corner needn't be
/// one of the mesh, as where the arms of a church run through its nave.
inline std::string WallsFaultOf(const Layout& layout, const BuildingObject& object,
                                double toleranceM,
                                const std::map<std::uint32_t, double>& bayBottomsM = {}) {
    std::vector<Space> points;
    points.reserve(object.mMesh.mPoints.size());
    for (const auto& point : object.mMesh.mPoints) {
        points.push_back(WholeDistricts::InPlace(object, point.mPosition));
    }
    std::vector<std::pair<Space, Space>> edges;
    for (const std::uint32_t index : object.mFootprints) {
        const CityGrammar::Detail::Ring& outline = layout.mFootprints[index].mOutline;
        const auto found = bayBottomsM.find(index);
        const double bottomM = found != bayBottomsM.end() ? found->second : 0.0;
        // The sides of triangles at that height.
        std::vector<std::pair<Space, Space>> bottoms;
        for (const auto& triangle : object.mMesh.mTriangles) {
            for (std::size_t k = 0; k < 3; ++k) {
                const Space& from = points[triangle.at(k)];
                const Space& to = points[triangle.at((k + 1) % 3)];
                if (std::abs(from[1] - bottomM) <= 1e-4 && std::abs(to[1] - bottomM) <= 1e-4) {
                    bottoms.emplace_back(from, to);
                }
            }
        }
        for (std::size_t i = 0; i < outline.size(); ++i) {
            const auto& next = outline[(i + 1) % outline.size()];
            const Space corner{CityGrammar::Detail::GuToMetres(outline[i].mEast), bottomM,
                               -CityGrammar::Detail::GuToMetres(outline[i].mNorth)};
            edges.emplace_back(corner, Space{CityGrammar::Detail::GuToMetres(next.mEast), bottomM,
                                             -CityGrammar::Detail::GuToMetres(next.mNorth)});
            const bool near = std::ranges::any_of(bottoms, [&](const auto& bottom) {
                return DistanceToSegment(corner[0], corner[2], bottom.first, bottom.second) <=
                       toleranceM;
            });
            if (!near) {
                return "no wall stands on corner " + std::to_string(i) + " of Footprint " +
                       std::to_string(index);
            }
        }
    }
    for (const Space& point : points) {
        if (std::abs(point[1]) > 1e-4) {
            continue;
        }
        const bool onEdge = std::ranges::any_of(edges, [&](const auto& edge) {
            return DistanceToSegment(point[0], point[2], edge.first, edge.second) <= toleranceM;
        });
        if (!onEdge) {
            return "a point on the ground at " + std::to_string(point[0]) + ", " +
                   std::to_string(-point[2]) + " lies on no wall";
        }
    }
    return "";
}

} // namespace ObjectChecks
