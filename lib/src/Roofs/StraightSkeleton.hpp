#pragma once

#include "Geometry/Grid.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// The straight skeleton of a Footprint's outline, from which its roof is made. Ours, written from
// the papers: Aichholzer, Aurenhammer, Alberts and Gärtner, "A Novel Type of Skeleton for Polygons"
// (1995), Felkel and Obdržálek, "Straight Skeleton Implementation" (1998), and for edges that move
// at their own speeds, the weighted skeletons of Eppstein and Erickson, "Raising Roofs, Crashing
// Cycles, and Playing Pool" (1999), and Biedl, Held, Huber, Kaaser and Palfrader, "Weighted
// Straight Skeletons in the Plane" (2015). Every edge of the outline moves inwards as its roof face
// rises: at the roof's pitch, or not at all, so that it rises as a vertical face. Where the
// wavefront's vertices meet, the skeleton has a node, and each vertex's path is an arc.
//
// A profiled roof gives every edge its own profile: a wall all the way up, or a roof face of an
// upright part, a slope and, from a given height on, a second slope. Then each edge moves at its
// own speed, and the speeds change at the heights where a part ends. There the wavefront's
// vertices next to such an edge stop at a node and go on at their new speeds, and the nodes along
// the edge's piece of the wavefront are joined by a change line, where one piece of the face ends
// and the next begins.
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

/// What rises from an outline edge, from the bottom up: which part of its face a piece of a
/// profiled roof is.
enum class RoofPart : std::uint8_t {
    /// A wall all the way up, such as a gable or a shared wall.
    Wall,
    /// The upright part of a roof face, from the eaves to where its slope begins.
    Upright,
    /// The slope above the upright part.
    FirstSlope,
    /// The second slope, from the height where the slope changes.
    SecondSlope,
};

/// Where a roof face's slope changes, and to what.
struct SlopeChange {
    /// Metres above the eaves, above the upright part, from which the face has the second slope.
    double mHeightM = 0.0;
    /// The second slope, a rise over a run.
    double mSlope = 1.0;

    friend bool operator==(const SlopeChange&, const SlopeChange&) noexcept = default;
};

/// What rises from one outline edge: a wall all the way up, or a roof face of up to three parts.
struct EdgeProfile {
    /// A wall all the way up, such as a gable or a shared wall. Then the other members don't
    /// count.
    bool mWall = false;
    /// Metres of upright face above the eaves, below the slope: zero or more.
    double mUprightM = 0.0;
    /// The slope above the upright part, a rise over a run.
    double mSlope = 1.0;
    /// Where the slope changes, or nothing when it never does.
    std::optional<SlopeChange> mChange;

    friend bool operator==(const EdgeProfile&, const EdgeProfile&) noexcept = default;
};

/// Whether a profile is one MakeProfiledRoof takes, and CheckRoof accepts: a wall, or finite slopes
/// above zero, a finite upright part of zero or more, and a finite change of slope above it.
[[nodiscard]] bool IsUsableProfile(const EdgeProfile& profile) noexcept;

/// A line where one piece of an edge's face ends and the next one begins: the top of its upright
/// part, or where its slope changes. It is level, and runs the way its edge does.
struct ChangeLine {
    /// The node at its start, as an index into the roof's nodes.
    std::size_t mFrom = 0;
    /// The node at its end.
    std::size_t mTo = 0;
    /// The outline edge whose face it divides.
    std::size_t mEdge = 0;
};

/// A piece of a profiled roof: one part of one edge's face, a planar polygon.
struct RoofPiece {
    /// The outline edge whose face it is part of: edge i runs from point i to point i + 1.
    std::size_t mEdge = 0;
    /// Which part of the face it is.
    RoofPart mPart = RoofPart::Wall;
    /// Its nodes counter-clockwise as seen from outside the roof, as indices into the roof's
    /// nodes. The lowest piece of a face starts with its edge's two points; one above starts with
    /// the ends of the change line it stands on, mFrom and then mTo.
    std::vector<std::size_t> mNodes;
};

/// A roof whose edges each have an EdgeProfile: the straight skeleton of its outline, the change
/// lines across its faces, and the pieces of every face.
struct ProfiledRoof {
    /// The outline's points first, in the outline's order and at height zero, then the nodes that
    /// the events and the changes of slope made. Heights are metres above the eaves.
    std::vector<SkeletonNode> mNodes;
    /// The arcs, the paths of the wavefront's vertices, as indices into mNodes. With the nodes
    /// they form a tree: a vertex whose speed changes leaves a node on its arc.
    std::vector<SkeletonArc> mArcs;
    /// The change lines, each the side of two pieces of its edge's face: the one below and the
    /// one above.
    std::vector<ChangeLine> mChangeLines;
    /// The pieces of every face, by edge, then from the bottom up. Every edge has one lowest
    /// piece, and as many above it as the wavefront had pieces of the edge where a part began.
    std::vector<RoofPiece> mPieces;
};

/// The roof of a Footprint's outline with an EdgeProfile for each edge: edge i runs from point i to
/// point i + 1. Every face rises from its edge as its profile says: a wall, or an upright part, a
/// slope and from a height on a second slope, each part a piece of the roof. A roof may close
/// before a part begins, as narrow buildings do, and then it has no piece of that part.
///
/// The outline is one MakeStraightSkeleton takes, and edges along one straight line must have
/// equal profiles. At least one edge is not a wall, every slope is finite and greater than zero,
/// every upright part zero or more and finite, and every change of slope finite and above the
/// upright part. Anything else, or a roof that fails CheckRoof, gives no roof, so the caller takes
/// a simpler one: never a crash or an endless loop. A roof returned passes CheckRoof.
///
/// Where every edge that isn't a wall has the same profile without an upright part, as on a
/// mansard, the skeleton is MakeStraightSkeleton's with each node raised as the profile says, and
/// whether events coincide is decided exactly in the same way. Otherwise the wavefront's clock is
/// the height, every edge moves at one over its slope, and events coincide where `double` puts
/// them within a hair of each other: a far smaller distance than any building shows (ADR 0007). On
/// every profiled roof, one that closes within that hair of a change of slope has no piece above.
[[nodiscard]] std::optional<ProfiledRoof> MakeProfiledRoof(const Ring& outline,
                                                           std::span<const EdgeProfile> profiles);

} // namespace CityGrammar::Detail
