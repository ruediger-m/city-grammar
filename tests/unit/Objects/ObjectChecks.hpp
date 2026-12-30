#pragma once

#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Rules/Colours.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Buildings/MeshChecks.hpp"
#include "unit/Facades/LookChecks.hpp"
#include "unit/Objects/WholeDistricts.hpp"
#include "unit/SpaceVectors.hpp"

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
using LookChecks::Colour;
using LookChecks::HasColour;
using SpaceVectors::CrossOf;
using SpaceVectors::DotOf;
using SpaceVectors::Minus;
using SpaceVectors::Space;
using SpaceVectors::SpaceOf;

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

/// The highest point of the parts of `mesh` of the colour `name`, in metres up, or none.
inline std::optional<double> HighestOf(const FacadeMesh& mesh, std::string_view name) {
    std::optional<double> highest;
    for (const CityGrammar::Detail::FacadePart& part : mesh.mParts) {
        if (part.mColour != Colour(name)) {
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
        corners.at(k) = SpaceOf(mesh.mPoints[triangle.at(k)].mPosition);
    }
    const Space normal = CrossOf(Minus(corners[1], corners[0]), Minus(corners[2], corners[0]));
    const double length = std::sqrt(DotOf(normal, normal));
    if (!(length > 0.0)) {
        return false;
    }
    if (std::abs(DotOf(normal, Minus(point, corners[0]))) / length > toleranceM) {
        return false;
    }
    // On the inner side of each edge, or within the tolerance of it.
    for (std::size_t k = 0; k < 3; ++k) {
        const Space edge = Minus(corners.at((k + 1) % 3), corners.at(k));
        const double edgeLength = std::sqrt(DotOf(edge, edge));
        const double side = DotOf(CrossOf(edge, Minus(point, corners.at(k))), normal) / length;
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
            const Space start = SpaceOf(from);
            const Space end = SpaceOf(to);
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

/// The distance from `point` to the segment from `a` to `b`, seen from above, in metres.
inline double DistanceOnGround(const Space& point, const Space& a, const Space& b) {
    const auto ground = [](const Space& at) {
        return MeshChecks::GroundPoint{.mEast = at[0], .mNorth = -at[2]};
    };
    return MeshChecks::DistanceToSegment(ground(point), ground(a), ground(b));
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
                return DistanceOnGround(corner, bottom.first, bottom.second) <= toleranceM;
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
            return DistanceOnGround(point, edge.first, edge.second) <= toleranceM;
        });
        if (!onEdge) {
            return "a point on the ground at " + std::to_string(point[0]) + ", " +
                   std::to_string(-point[2]) + " lies on no wall";
        }
    }
    return "";
}

/// The outlines of the Footprints of `object`, in the order it lists them, in metres east and north
/// of the grid's origin.
inline std::vector<std::vector<MeshChecks::GroundPoint>> OutlinesOf(const Layout& layout,
                                                                    const BuildingObject& object) {
    std::vector<std::vector<MeshChecks::GroundPoint>> outlines;
    for (const std::uint32_t index : object.mFootprints) {
        std::vector<MeshChecks::GroundPoint>& outline = outlines.emplace_back();
        for (const CityGrammar::Detail::GridPoint& corner : layout.mFootprints[index].mOutline) {
            outline.push_back({.mEast = CityGrammar::Detail::GuToMetres(corner.mEast),
                               .mNorth = CityGrammar::Detail::GuToMetres(corner.mNorth)});
        }
    }
    return outlines;
}

/// How far a point lies from the outlines of an object, seen from above, and where it is.
struct Reach {
    /// 0 for a point inside one of its Footprints, else the distance to the nearest edge of one,
    /// in metres.
    double mDistanceM = 0.0;
    /// Where the point is, in metres east and north of the grid's origin.
    MeshChecks::GroundPoint mPoint;
};

/// The point of `object`'s mesh furthest from its outlines, once its zero point and turn are taken
/// back, the first of equally far ones.
inline Reach ReachOf(const Layout& layout, const BuildingObject& object) {
    const std::vector<std::vector<MeshChecks::GroundPoint>> outlines = OutlinesOf(layout, object);
    Reach furthest;
    for (const auto& meshPoint : object.mMesh.mPoints) {
        const Space place = WholeDistricts::InPlace(object, meshPoint.mPosition);
        const MeshChecks::GroundPoint point{.mEast = place[0], .mNorth = -place[2]};
        double distanceM = std::numeric_limits<double>::infinity();
        for (const std::vector<MeshChecks::GroundPoint>& outline : outlines) {
            distanceM = std::min(distanceM, MeshChecks::DistanceToOutlineM(outline, point));
        }
        if (distanceM > furthest.mDistanceM) {
            furthest = {.mDistanceM = distanceM, .mPoint = point};
        }
    }
    return furthest;
}

/// What is wrong with how far `object` reaches, or nothing: every point of its mesh, seen from
/// above once its zero point and turn are taken back, lies inside one of its Footprints or at most
/// `mostM` from an edge of one.
inline std::string ReachFaultOf(const Layout& layout, const BuildingObject& object, double mostM) {
    const Reach reach = ReachOf(layout, object);
    if (!(reach.mDistanceM > mostM)) {
        return "";
    }
    return "a point at " + std::to_string(reach.mPoint.mEast) + ", " +
           std::to_string(reach.mPoint.mNorth) + " lies " + std::to_string(reach.mDistanceM) +
           " m from the outline";
}

/// How far out of the lines of two edges the corner check looks, in metres: beyond the plinth, and
/// so near that both of its points lie less than 0.12 m from the corner, the narrowest eaves of the
/// shipped Rule Files. So eaves that a strip on a diagonal tiny edge cuts off there cover them.
constexpr double kCornerOutM = 0.07;
/// How far back along each edge from the corner the corner check looks whether that edge has
/// eaves there, in metres: beyond where they are cut off at the corner, and short of the next one.
constexpr double kCornerBackM = 0.5;
/// The tiny edges of the corner check are shorter than this, in metres: 3 grid units, longer than
/// the edges of 1 or 2 grid units that rounding to the grid leaves at a corner.
constexpr double kCornerEdgeM = 3.0 / static_cast<double>(CityGrammar::Detail::kGridUnitsPerMetre);
/// The corner check takes corners that turn by 60° to 120° over their tiny edge, as the cosine of
/// the turn.
constexpr double kCornerMostCos = 0.5;
/// How far beside a triangle a point still counts as covered, in metres: meshes match to 1 mm
/// (ADR 0001), and two strips may leave a slit less wide than that between them.
constexpr double kCoverSlackM = 0.001;

/// The up-facing triangles of an object's mesh, seen from above once its zero point and turn are
/// taken back, in metres east and north of the grid's origin.
struct TopView {
    std::vector<std::array<MeshChecks::GroundPoint, 3>> mTriangles;

    /// Whether `point` lies on one of the triangles, or at most kCoverSlackM out of its sides.
    [[nodiscard]] bool Covers(const MeshChecks::GroundPoint& point) const {
        return std::ranges::any_of(mTriangles, [&](const auto& triangle) {
            for (std::size_t k = 0; k < 3; ++k) {
                const MeshChecks::GroundPoint& from = triangle.at(k);
                const MeshChecks::GroundPoint& to = triangle.at((k + 1) % 3);
                const double sideM = std::hypot(to.mEast - from.mEast, to.mNorth - from.mNorth);
                if (MeshChecks::TwiceArea(from, to, point) < -kCoverSlackM * sideM) {
                    return false;
                }
            }
            return true;
        });
    }
};

/// The TopView of `object`.
inline TopView TopViewOf(const BuildingObject& object) {
    TopView view;
    for (const auto& triangle : object.mMesh.mTriangles) {
        std::array<MeshChecks::GroundPoint, 3> corners{};
        for (std::size_t k = 0; k < 3; ++k) {
            const Space place =
                WholeDistricts::InPlace(object, object.mMesh.mPoints[triangle.at(k)].mPosition);
            corners.at(k) = {.mEast = place[0], .mNorth = -place[2]};
        }
        if (MeshChecks::TwiceArea(corners[0], corners[1], corners[2]) > 0.0) {
            view.mTriangles.push_back(corners);
        }
    }
    return view;
}

/// An edge of an outline seen from above: its start, its length in metres, and its direction and
/// the way out of the outline, to its right, both of unit length.
struct OutlineEdge {
    MeshChecks::GroundPoint mStart;
    double mLengthM = 0.0;
    MeshChecks::GroundPoint mAlong;
    MeshChecks::GroundPoint mOut;
};

/// The edges of `outline`, in metres, counter-clockwise.
inline std::vector<OutlineEdge> EdgesOf(const std::vector<MeshChecks::GroundPoint>& outline) {
    std::vector<OutlineEdge> edges;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const MeshChecks::GroundPoint& start = outline[i];
        const MeshChecks::GroundPoint& end = outline[(i + 1) % outline.size()];
        const double lengthM = std::hypot(end.mEast - start.mEast, end.mNorth - start.mNorth);
        const MeshChecks::GroundPoint along{.mEast = (end.mEast - start.mEast) / lengthM,
                                            .mNorth = (end.mNorth - start.mNorth) / lengthM};
        edges.push_back({.mStart = start,
                         .mLengthM = lengthM,
                         .mAlong = along,
                         .mOut = {.mEast = along.mNorth, .mNorth = -along.mEast}});
    }
    return edges;
}

/// What is wrong with the corners of the eaves of `object`, or nothing.
///
/// It looks at the corners where a Footprint of the object has one edge or more in a row, each
/// shorter than kCornerEdgeM and none a shared wall, between two edges at least kCornerBackM long
/// whose directions turn by 60° to 120° (kCornerMostCos). Where the mesh covers, seen from above,
/// the points kCornerOutM out of each long edge, kCornerBackM back from where their lines meet, and
/// outside every Footprint of the object, it also covers the points kCornerOutM out of one line and
/// 0.8 times that out of the other: the strips of eaves beside the tiny edges meet, or those on the
/// tiny edges close the corner. The two points lie off the line from the corner to where strips of
/// equal width, or those of eaves 0.35 m and a gable 0.22 m wide, meet. Adds the number of corners
/// it looked at so to `checked`.
inline std::string CornerFaultOf(const Layout& layout, const BuildingObject& object,
                                 std::size_t& checked) {
    using MeshChecks::GroundPoint;
    const TopView view = TopViewOf(object);
    const auto plus = [](const GroundPoint& a, const GroundPoint& b, double times) {
        return GroundPoint{.mEast = a.mEast + (times * b.mEast),
                           .mNorth = a.mNorth + (times * b.mNorth)};
    };
    const auto dot = [](const GroundPoint& a, const GroundPoint& b) {
        return (a.mEast * b.mEast) + (a.mNorth * b.mNorth);
    };
    const std::vector<std::vector<GroundPoint>> outlines = OutlinesOf(layout, object);
    const auto eavesAt = [&](const GroundPoint& point) {
        return view.Covers(point) &&
               std::ranges::none_of(outlines, [&](const std::vector<GroundPoint>& outline) {
                   return MeshChecks::Inside(outline, point);
               });
    };
    for (std::size_t index = 0; index < outlines.size(); ++index) {
        const CityGrammar::Detail::Footprint& footprint =
            layout.mFootprints[object.mFootprints[index]];
        const std::vector<OutlineEdge> edges = EdgesOf(outlines[index]);
        const std::size_t count = edges.size();
        const auto isTiny = [&](std::size_t edge) {
            return edges[edge].mLengthM < kCornerEdgeM && !footprint.mSharedWalls[edge];
        };
        for (std::size_t tiny = 0; tiny < count; ++tiny) {
            const std::size_t last = (tiny + count - 1) % count;
            if (!isTiny(tiny) || isTiny(last)) {
                continue;
            }
            // The first edge after the run of tiny ones that starts here. The run ends, because the
            // edge before it isn't tiny.
            std::size_t next = (tiny + 1) % count;
            while (isTiny(next)) {
                next = (next + 1) % count;
            }
            const OutlineEdge& before = edges[last];
            const OutlineEdge& after = edges[next];
            if (before.mLengthM < kCornerBackM || after.mLengthM < kCornerBackM ||
                std::abs(dot(before.mAlong, after.mAlong)) > kCornerMostCos) {
                continue;
            }
            // The point `beforeM` out of the line of `before` and `afterM` out of that of `after`.
            const double turn =
                (before.mOut.mEast * after.mOut.mNorth) - (before.mOut.mNorth * after.mOut.mEast);
            const auto outOfBoth = [&](double beforeM, double afterM) {
                const double fromStartM =
                    afterM - dot(after.mOut, plus(before.mStart, after.mStart, -1.0));
                return plus(
                    before.mStart,
                    {.mEast =
                         ((beforeM * after.mOut.mNorth) - (fromStartM * before.mOut.mNorth)) / turn,
                     .mNorth =
                         ((before.mOut.mEast * fromStartM) - (after.mOut.mEast * beforeM)) / turn},
                    1.0);
            };
            const GroundPoint corner = outOfBoth(0.0, 0.0);
            if (!eavesAt(
                    plus(plus(corner, before.mAlong, -kCornerBackM), before.mOut, kCornerOutM)) ||
                !eavesAt(plus(plus(corner, after.mAlong, kCornerBackM), after.mOut, kCornerOutM))) {
                continue;
            }
            ++checked;
            for (const auto& [beforeM, afterM] : {std::pair{kCornerOutM, 0.8 * kCornerOutM},
                                                  std::pair{0.8 * kCornerOutM, kCornerOutM}}) {
                const GroundPoint point = outOfBoth(beforeM, afterM);
                if (!view.Covers(point)) {
                    return "nothing covers " + std::to_string(point.mEast) + ", " +
                           std::to_string(point.mNorth) + " beside edge " + std::to_string(tiny) +
                           " of Footprint " + std::to_string(object.mFootprints[index]);
                }
            }
        }
    }
    return "";
}

} // namespace ObjectChecks
