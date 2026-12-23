#pragma once

#include "Geometry/Grid.hpp"
#include "Roofs/StraightSkeleton.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numeric>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

// What every straight skeleton must be, checked for the corpus's tests and for the property tests
// over random outlines. It is the tests' own account of a closed roof, written apart from the
// library's CheckRoof, so that a roof the library lets through is checked again.
namespace SkeletonChecks {

using CityGrammar::Detail::EdgeSpeed;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::SkeletonArc;
using CityGrammar::Detail::SkeletonNode;
using CityGrammar::Detail::StraightSkeleton;

/// Heights are compared within this times the outline's extent, and areas within this times the
/// outline's area: rounding is far smaller.
inline constexpr double kRelativeTolerance = 1e-10;

/// Nodes nearer than this times the outline's extent are taken as one when a face is checked
/// simple. Nodes carry rounding, so a face can only be simple above some scale: events that nearly
/// coincide, as on outlines turned and rounded to the grid, can leave arcs only this long, whose
/// ends rounding may put in any order.
inline constexpr double kTouchRelative = 1e-12;

inline double EastM(const GridPoint& point) {
    return GuToMetres(point.mEast);
}

inline double NorthM(const GridPoint& point) {
    return GuToMetres(point.mNorth);
}

/// The outline's points in grid units, for a failure's message, written so that they can be
/// copied into a test as a Ring.
inline std::string Describe(const Ring& outline) {
    std::ostringstream text;
    text << "{";
    for (std::size_t i = 0; i < outline.size(); ++i) {
        text << (i == 0 ? "" : ", ") << "{" << outline[i].mEast << ", " << outline[i].mNorth << "}";
    }
    text << "}";
    return text.str();
}

/// The outline and its Vertical edges, for a failure's message.
inline std::string Describe(const Ring& outline, const std::vector<EdgeSpeed>& speeds) {
    std::string text = Describe(outline) + ", Vertical edges {";
    bool first = true;
    for (std::size_t edge = 0; edge < speeds.size(); ++edge) {
        if (speeds[edge] == EdgeSpeed::Vertical) {
            text += (first ? "" : ", ") + std::to_string(edge);
            first = false;
        }
    }
    return text + "}";
}

/// The outline's extent in metres: how far its furthest point lies from its first along either
/// axis, and at least one metre.
inline double ExtentM(const Ring& outline) {
    double extentM = 1.0;
    for (const GridPoint& point : outline) {
        extentM = std::max({extentM, std::fabs(EastM(point) - EastM(outline.front())),
                            std::fabs(NorthM(point) - NorthM(outline.front()))});
    }
    return extentM;
}

namespace Internal {

// A point in a face's own plane: east and north for a sloping face, and for a vertical one,
// metres along its edge and up.
struct FacePoint {
    double mX = 0.0;
    double mY = 0.0;
};

// The signed distance in metres from a node to the line through an outline edge, positive on its
// left, inside a counter-clockwise outline.
inline double DistanceFromEdge(const Ring& outline, std::size_t edge, const SkeletonNode& node) {
    const GridPoint& from = outline[edge];
    const GridPoint& to = outline[(edge + 1) % outline.size()];
    const double eastM = EastM(to) - EastM(from);
    const double northM = NorthM(to) - NorthM(from);
    return (eastM * (node.mNorth - NorthM(from)) - northM * (node.mEast - EastM(from))) /
           std::sqrt(eastM * eastM + northM * northM);
}

// A node in the plane of an edge's face: in plan for a Pitched edge, about the face's first node;
// along the edge from its start, and up, for a Vertical one.
inline FacePoint InFace(const Ring& outline, EdgeSpeed speed, std::size_t edge,
                        const SkeletonNode& origin, const SkeletonNode& node) {
    if (speed == EdgeSpeed::Pitched) {
        return {.mX = node.mEast - origin.mEast, .mY = node.mNorth - origin.mNorth};
    }
    const GridPoint& from = outline[edge];
    const GridPoint& to = outline[(edge + 1) % outline.size()];
    const double eastM = EastM(to) - EastM(from);
    const double northM = NorthM(to) - NorthM(from);
    return {.mX = (eastM * (node.mEast - EastM(from)) + northM * (node.mNorth - NorthM(from))) /
                  std::sqrt(eastM * eastM + northM * northM),
            .mY = node.mHeight};
}

// Twice the signed area of a polygon. The shoelace runs about the first point, so its products
// stay small for a building far from the Settlement's origin: there, products of whole positions
// lose about 1e-6 m² each.
inline double TwiceArea(const std::vector<FacePoint>& polygon) {
    double sum = 0.0;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const FacePoint& a = polygon[i];
        const FacePoint& b = polygon[(i + 1) % polygon.size()];
        sum += (a.mX - polygon.front().mX) * (b.mY - polygon.front().mY) -
               (a.mY - polygon.front().mY) * (b.mX - polygon.front().mX);
    }
    return sum;
}

// Twice the outline's signed area, in square metres, about its first point.
inline double TwiceOutlineArea(const Ring& outline) {
    std::vector<FacePoint> polygon;
    for (const GridPoint& point : outline) {
        polygon.push_back({.mX = GuToMetres(point.mEast - outline.front().mEast),
                           .mY = GuToMetres(point.mNorth - outline.front().mNorth)});
    }
    return TwiceArea(polygon);
}

// The distance from p to the segment from a to b.
inline double DistanceToSegment(const FacePoint& p, const FacePoint& a, const FacePoint& b) {
    const double x = b.mX - a.mX;
    const double y = b.mY - a.mY;
    const double lengthSquared = x * x + y * y;
    const double along =
        lengthSquared > 0.0
            ? std::clamp(((p.mX - a.mX) * x + (p.mY - a.mY) * y) / lengthSquared, 0.0, 1.0)
            : 0.0;
    const double offX = p.mX - (a.mX + along * x);
    const double offY = p.mY - (a.mY + along * y);
    return std::sqrt(offX * offX + offY * offY);
}

// The distance of r from the line through p and q, positive on its left.
inline double SignedDistance(const FacePoint& r, const FacePoint& p, const FacePoint& q) {
    const double x = q.mX - p.mX;
    const double y = q.mY - p.mY;
    const double length = std::sqrt(x * x + y * y);
    if (!(length > 0.0)) {
        return 0.0;
    }
    return (x * (r.mY - p.mY) - y * (r.mX - p.mX)) / length;
}

// Whether the segments a-b and c-d cross, or come within `touch` of each other. A crossing counts
// only where each segment's ends lie further than `touch` on either side of the other's line, so
// that rounding can't make one of segments along one line.
inline bool SegmentsMeet(const FacePoint& a, const FacePoint& b, const FacePoint& c,
                         const FacePoint& d, double touch) {
    const auto across = [touch](double first, double second) {
        return (first > touch && second < -touch) || (first < -touch && second > touch);
    };
    if (across(SignedDistance(c, a, b), SignedDistance(d, a, b)) &&
        across(SignedDistance(a, c, d), SignedDistance(b, c, d))) {
        return true;
    }
    return std::min({DistanceToSegment(a, c, d), DistanceToSegment(b, c, d),
                     DistanceToSegment(c, a, b), DistanceToSegment(d, a, b)}) <= touch;
}

// The face's corners in its plane, where each point within `touch` of the corner before it is
// taken as that corner, and the last as the first.
inline std::vector<FacePoint> Corners(const std::vector<FacePoint>& points, double touch) {
    std::vector<FacePoint> corners;
    const auto apart = [touch](const FacePoint& a, const FacePoint& b) {
        return std::fabs(a.mX - b.mX) > touch || std::fabs(a.mY - b.mY) > touch;
    };
    for (const FacePoint& point : points) {
        if (corners.empty() || apart(corners.back(), point)) {
            corners.push_back(point);
        }
    }
    if (corners.size() > 1 && !apart(corners.back(), corners.front())) {
        corners.pop_back();
    }
    return corners;
}

// What is wrong with a face's polygon in its plane, where its corners are `corners`: a side that
// meets another but its neighbours, or that folds back along its neighbour, or nothing.
inline std::string PolygonFault(const std::vector<FacePoint>& corners, double touch) {
    const std::size_t count = corners.size();
    if (count < 3) {
        return "has fewer than three corners";
    }
    for (std::size_t i = 0; i < count; ++i) {
        const FacePoint& a = corners[i];
        const FacePoint& b = corners[(i + 1) % count];
        const FacePoint& c = corners[(i + 2) % count];
        // Neighbouring sides meet only at their shared corner.
        if (DistanceToSegment(a, b, c) <= touch || DistanceToSegment(c, b, a) <= touch) {
            return "folds back at corner " + std::to_string((i + 1) % count);
        }
        for (std::size_t j = i + 2; j < count; ++j) {
            if (i == 0 && j + 1 == count) {
                continue;
            }
            if (SegmentsMeet(a, b, corners[j], corners[(j + 1) % count], touch)) {
                return "isn't simple: sides " + std::to_string(i) + " and " + std::to_string(j) +
                       " meet";
            }
        }
    }
    return {};
}

// What keeps the faces from closing up along the arcs, or nothing: every side of a face but its
// edge must be an arc, and every arc the side of two faces, once each way.
inline std::string ClosureFault(const StraightSkeleton& skeleton) {
    // (lower node, higher node, from the higher), sorted, so each arc's two sides are neighbours.
    std::vector<std::tuple<std::size_t, std::size_t, bool>> sides;
    for (const std::vector<std::size_t>& face : skeleton.mFaces) {
        for (std::size_t i = 1; i < face.size(); ++i) {
            const std::size_t from = face[i];
            const std::size_t to = face[(i + 1) % face.size()];
            sides.emplace_back(std::min(from, to), std::max(from, to), from > to);
        }
    }
    std::sort(sides.begin(), sides.end());
    for (const SkeletonArc& arc : skeleton.mArcs) {
        const std::size_t low = std::min(arc.mFrom, arc.mTo);
        const std::size_t high = std::max(arc.mFrom, arc.mTo);
        const auto first =
            std::lower_bound(sides.begin(), sides.end(),
                             std::tuple<std::size_t, std::size_t, bool>{low, high, false});
        const auto last =
            std::upper_bound(sides.begin(), sides.end(),
                             std::tuple<std::size_t, std::size_t, bool>{low, high, true});
        if (last - first != 2 || std::get<2>(*first) == std::get<2>(*(first + 1))) {
            return "has the arc from node " + std::to_string(arc.mFrom) + " to node " +
                   std::to_string(arc.mTo) + " on other than two faces, once each way";
        }
    }
    if (sides.size() != 2 * skeleton.mArcs.size()) {
        return "has a side of a face that isn't an arc";
    }
    return {};
}

} // namespace Internal

/// What is wrong with a skeleton of an outline at a pitch, with its edges' speeds, or nothing when
/// it is a closed roof:
/// - its first nodes are the outline's points, exactly, at height zero, and every other node is
///   above them;
/// - its arcs form a tree and never run downhill;
/// - it has one face per edge, which stands on its own edge: it starts with the edge, passes no
///   node twice, reaches no other corner of the outline and keeps every node in its plane: at the
///   pitch times its distance from the edge's line for a Pitched edge, and on that line for a
///   Vertical one;
/// - each face has a positive area and is simple in its plane: no side meets another but its
///   neighbours, at their shared corner, and none folds back along its neighbour;
/// - the faces close up: every side of a face but its edge is an arc, and every arc is the side of
///   two faces, once each way;
/// - the sloping faces' areas add up to the outline's.
/// The outline must lie near the Settlement's origin, within about a kilometre, where positions are
/// rounded to far less than the tolerances.
inline std::string FaultOf(const Ring& outline, const StraightSkeleton& skeleton, double pitch,
                           const std::vector<EdgeSpeed>& speeds) {
    const std::size_t count = outline.size();
    const double extentM = ExtentM(outline);
    const double heightTolerance = kRelativeTolerance * extentM * std::max(1.0, pitch);
    const std::vector<SkeletonNode>& nodes = skeleton.mNodes;
    if (speeds.size() != count) {
        return "hasn't one speed per edge";
    }
    if (nodes.size() < count) {
        return "has fewer nodes than the outline has points";
    }
    for (std::size_t i = 0; i < count; ++i) {
        if (nodes[i].mEast != EastM(outline[i]) || nodes[i].mNorth != NorthM(outline[i]) ||
            nodes[i].mHeight != 0.0) {
            return "node " + std::to_string(i) + " isn't the outline's point";
        }
    }
    for (std::size_t i = count; i < nodes.size(); ++i) {
        if (!(nodes[i].mHeight > 0.0)) {
            return "node " + std::to_string(i) + " isn't above the outline";
        }
    }

    // A tree: one arc fewer than nodes, and no arc closes a cycle.
    if (skeleton.mArcs.size() + 1 != nodes.size()) {
        return "hasn't one arc fewer than nodes";
    }
    std::vector<std::size_t> parent(nodes.size());
    std::iota(parent.begin(), parent.end(), std::size_t{0});
    const auto root = [&parent](std::size_t node) {
        while (parent[node] != node) {
            node = parent[node];
        }
        return node;
    };
    for (const SkeletonArc& arc : skeleton.mArcs) {
        if (arc.mFrom >= nodes.size() || arc.mTo >= nodes.size()) {
            return "has an arc to no node";
        }
        // A ridge between two nodes at one height may fall by a rounding error.
        if (nodes[arc.mFrom].mHeight > nodes[arc.mTo].mHeight + heightTolerance) {
            return "has an arc from node " + std::to_string(arc.mFrom) + " downhill";
        }
        const std::size_t from = root(arc.mFrom);
        const std::size_t to = root(arc.mTo);
        if (from == to) {
            return "has arcs that close a cycle";
        }
        parent[from] = to;
    }

    if (skeleton.mFaces.size() != count) {
        return "hasn't one face per edge";
    }
    double twiceSlopesArea = 0.0;
    for (std::size_t edge = 0; edge < count; ++edge) {
        const std::vector<std::size_t>& face = skeleton.mFaces[edge];
        const bool vertical = speeds[edge] == EdgeSpeed::Vertical;
        const std::string name =
            (vertical ? "vertical face " : "face ") + std::to_string(edge) + " ";
        if (face.size() < 3 || face[0] != edge || face[1] != (edge + 1) % count) {
            return name + "doesn't start with its edge";
        }
        std::vector<std::size_t> sorted = face;
        std::sort(sorted.begin(), sorted.end());
        if (std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end()) {
            return name + "passes a node twice";
        }
        for (std::size_t i = 2; i < face.size(); ++i) {
            if (face[i] >= nodes.size()) {
                return name + "has no node " + std::to_string(face[i]);
            }
            if (face[i] < count) {
                return name + "reaches another corner of the outline";
            }
            const SkeletonNode& node = nodes[face[i]];
            const double distanceM = Internal::DistanceFromEdge(outline, edge, node);
            const double offM = vertical ? distanceM : node.mHeight - pitch * distanceM;
            if (std::fabs(offM) > heightTolerance) {
                return name + "has node " + std::to_string(face[i]) + " off its plane";
            }
        }
        std::vector<Internal::FacePoint> points;
        for (const std::size_t node : face) {
            points.push_back(
                Internal::InFace(outline, speeds[edge], edge, nodes[face.front()], nodes[node]));
        }
        const double twiceArea = Internal::TwiceArea(points);
        if (!(twiceArea > 0.0)) {
            return name + "hasn't a positive area";
        }
        if (!vertical) {
            twiceSlopesArea += twiceArea;
        }
        const double touch = kTouchRelative * extentM * (vertical ? std::max(1.0, pitch) : 1.0);
        if (const std::string fault =
                Internal::PolygonFault(Internal::Corners(points, touch), touch);
            !fault.empty()) {
            return name + fault;
        }
    }
    if (const std::string fault = Internal::ClosureFault(skeleton); !fault.empty()) {
        return fault;
    }
    const double twiceOutlineArea = Internal::TwiceOutlineArea(outline);
    if (std::fabs(twiceSlopesArea - twiceOutlineArea) > twiceOutlineArea * kRelativeTolerance) {
        return "has sloping faces whose areas don't add up to the outline's";
    }
    return {};
}

/// What is wrong with a hip roof, every edge Pitched, or nothing.
inline std::string FaultOf(const Ring& outline, const StraightSkeleton& skeleton, double pitch) {
    return FaultOf(outline, skeleton, pitch,
                   std::vector<EdgeSpeed>(outline.size(), EdgeSpeed::Pitched));
}

/// Two nodes nearer than `apart` times the outline's extent, in plan and height, or nothing:
/// events at one time and place share one node, so nodes that near are one event's nodes, split
/// by rounding, where no events nearly coincide.
inline std::string CloseNodes(const Ring& outline, const StraightSkeleton& skeleton, double apart) {
    const double distance = apart * ExtentM(outline);
    const std::vector<SkeletonNode>& nodes = skeleton.mNodes;
    for (std::size_t i = outline.size(); i < nodes.size(); ++i) {
        for (std::size_t j = i + 1; j < nodes.size(); ++j) {
            if (std::fabs(nodes[i].mEast - nodes[j].mEast) <= distance &&
                std::fabs(nodes[i].mNorth - nodes[j].mNorth) <= distance &&
                std::fabs(nodes[i].mHeight - nodes[j].mHeight) <= distance) {
                return "nodes " + std::to_string(i) + " and " + std::to_string(j) +
                       " are nearly at one place";
            }
        }
    }
    return {};
}

} // namespace SkeletonChecks
