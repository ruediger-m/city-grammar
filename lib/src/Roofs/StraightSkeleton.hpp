#pragma once

#include "Geometry/Grid.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// The straight skeleton of a Footprint's outline, from which its roof is made. Ours, written from
// the papers: Aichholzer, Aurenhammer, Alberts and Gärtner, "A Novel Type of Skeleton for Polygons"
// (1995), Felkel and Obdržálek, "Straight Skeleton Implementation" (1998), and for the two speeds,
// the weighted skeletons of Eppstein and Erickson, "Raising Roofs, Crashing Cycles, and Playing
// Pool" (1999), and Biedl, Held, Huber, Kaaser and Palfrader, "Weighted Straight Skeletons in the
// Plane" (2015). Every edge of the outline moves inwards at one of two speeds: at the roof's pitch,
// or not at all, so that it rises as a vertical face. Where the wavefront's vertices meet, the
// skeleton has a node, and each vertex's path is an arc.
//
// The outline is exact on the grid, but the skeleton runs in `double` with only +, -, *, / and
// sqrt (ADR 0001): the same on every system, but rounded. That is enough, because CheckRoof finds a
// roof that rounding spoilt, and its caller can take a simpler one.

namespace CityGrammar::Detail {

/// A node of a straight skeleton: a corner of the outline, or a point where wavefront vertices met.
struct SkeletonNode {
    /// Metres east of the Settlement's origin.
    double mEast = 0.0;
    /// Metres north of the Settlement's origin.
    double mNorth = 0.0;
    /// Metres above the outline: how far the wavefront moved to reach the node, times the pitch.
    /// Zero at the outline's corners.
    double mHeight = 0.0;
};

/// An arc of a straight skeleton: the path of one wavefront vertex, which a hip, a valley or a
/// ridge of the roof follows.
struct SkeletonArc {
    /// The node where the vertex started.
    std::size_t mFrom = 0;
    /// The node where it stopped, never lower than mFrom.
    std::size_t mTo = 0;
};

/// How fast an outline edge moves inwards as its roof face rises.
enum class EdgeSpeed : std::uint8_t {
    /// At the roof's pitch: the edge carries a sloping roof face, such as eaves or a hip.
    Pitched,
    /// Not at all: the edge rises as a vertical face, such as a gable end or a shared wall.
    Vertical,
};

/// The straight skeleton of an outline whose edges move at two speeds, with the roof faces it
/// divides the outline into.
struct StraightSkeleton {
    /// The outline's points first, in the outline's order and at height zero, then the nodes that
    /// the events made, in the order they were made.
    std::vector<SkeletonNode> mNodes;
    /// The arcs, as indices into mNodes. With the nodes they form a tree.
    std::vector<SkeletonArc> mArcs;
    /// One roof face per outline edge, in the outline's order. Face i stands on the edge from
    /// point i to point i + 1 and lists its nodes counter-clockwise as seen from outside the roof,
    /// as indices into mNodes, starting with those two points. A Vertical edge's face is
    /// vertical, in the plane through its edge.
    std::vector<std::vector<std::size_t>> mFaces;
};

/// The straight skeleton of a Footprint's outline with an EdgeSpeed for each edge: its roof, with
/// every node's height at `pitch`, a rise over a run, so 1.0 is 45 degrees. Edge i runs from point
/// i to point i + 1. Pitched edges make hips and eaves; Vertical ones make gable ends, and shared
/// walls that the roof rises from. A sloping face that reaches the line of a wall facing the same
/// way goes on past the wall's top. Where walls close off a part of the outline that no sloping
/// face reaches, that part has no roof, and the outline no skeleton.
///
/// The outline has 3 to 12 grid points, counter-clockwise
/// and simple, without holes, and every point within the grid limit. Points along one straight
/// line are allowed where the edges on either side have the same speed, and at least one edge is
/// Pitched. An outline or speeds that break these rules, or a roof that fails CheckRoof, give no
/// skeleton, so the caller takes a simpler roof: never a crash or an endless loop. A skeleton
/// returned passes CheckRoof.
///
/// Events come from a queue in a total order, the time and then a stable id. Events at one time
/// and place share one node: a square's centre, a plus sign's, the junctions of T and H shapes,
/// reflex corners that meet head-on, the ends of a gable's ridge. Whether events coincide is
/// decided exactly from the grid, not within a tolerance, so it holds however the outline is
/// turned, and events that only nearly coincide get nodes apart, joined by a short arc. Where that
/// can't be decided exactly, as after a vertex goes straight on from some nodes, events coincide
/// where `double` puts them at one time and place. Whether an edge gets shorter is decided exactly
/// where it and its neighbours are all Pitched, and from the vertices' velocities in `double`
/// otherwise.
/// Preconditions: `pitch` is finite and greater than zero, and `speeds` has one entry per point.
[[nodiscard]] std::optional<StraightSkeleton>
MakeStraightSkeleton(const Ring& outline, double pitch, std::span<const EdgeSpeed> speeds);

/// The straight skeleton of a Footprint's outline with every edge Pitched: its hip roof. The same
/// as MakeStraightSkeleton with every speed EdgeSpeed::Pitched, bit for bit.
[[nodiscard]] std::optional<StraightSkeleton> MakeStraightSkeleton(const Ring& outline,
                                                                   double pitch);

} // namespace CityGrammar::Detail
