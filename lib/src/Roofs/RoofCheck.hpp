#pragma once

#include "Geometry/Grid.hpp"
#include "Roofs/StraightSkeleton.hpp"

#include <cstdint>
#include <span>

// The check that decides whether a roof from the straight skeleton can be built, or its caller must
// take a simpler one, such as a plain hip roof or a flat roof. A roof is valid when its skeleton is
// a tree, every roof face is a simple polygon standing on its own edge, and the surface is closed.
// A profiled roof's faces are made of pieces, one for each part, which meet along change lines:
// so its arcs still form a tree, but the change lines close loops with them.

namespace CityGrammar::Detail {

/// What is wrong with a roof, the first fault CheckRoof finds in this order, or nothing.
enum class RoofFault : std::uint8_t {
    /// The roof is valid.
    None,
    /// The arcs don't join the nodes into one tree: they aren't one fewer than the nodes, one
    /// reaches no node, or some close a cycle.
    NotATree,
    /// A face doesn't stand on its own edge:
    /// - the skeleton hasn't one face per edge, or speeds aren't one per edge;
    /// - the first nodes aren't the outline's points at height zero, or another node isn't above
    ///   them;
    /// - a face doesn't start with its edge, reaches another point of the outline or passes a
    ///   node twice;
    /// - a node of a Pitched edge's face isn't at the pitch times its distance from the edge's
    ///   line, or a node of a Vertical edge's face isn't on the edge's line.
    /// In a profiled roof, also:
    /// - profiles aren't one per edge, or one isn't usable;
    /// - a piece is of a part its edge's profile hasn't, or its node lies off the part's plane or
    ///   below or above the part's heights;
    /// - an edge hasn't exactly one lowest piece, starting with the edge, or a piece above it
    ///   doesn't start with a change line of its edge at the height where its part begins;
    /// - a change line has an end that is a point of the outline or no node, or both ends at one.
    FaceOffItsEdge,
    /// A face isn't a simple polygon in its own plane: it has fewer than three corners, no
    /// positive area, a side that meets another but its neighbours, or a side that folds back
    /// along its neighbour.
    FaceNotSimple,
    /// The surface isn't closed: a side of a face isn't an arc, an arc isn't the side of exactly
    /// two faces, once each way, or the sloping faces don't cover the outline exactly once. In a
    /// profiled roof, a side may also be a change line, which must be the side of exactly two
    /// pieces, once each way.
    NotClosed,
};

/// Checks a roof made from an outline, its edges' speeds and its pitch, as MakeStraightSkeleton
/// made it. Nodes are compared within tolerances far above rounding but far below anything a
/// building would show: heights and distances within 1e-10 of the outline's extent, and nodes
/// nearer than 1e-12 of it, as after events that nearly coincide, are taken as one when a face is
/// checked simple. Both grow with the outline's distance from the Settlement's origin, so a
/// building checks the same anywhere on the grid. Precondition: `pitch` is finite and greater than
/// zero.
[[nodiscard]] RoofFault CheckRoof(const Ring& outline, std::span<const EdgeSpeed> speeds,
                                  double pitch, const StraightSkeleton& skeleton);

/// Checks a profiled roof made from an outline and its edges' profiles, as MakeProfiledRoof made
/// it, within the same tolerances, where the heights' grow with the steepest slope. A face of a
/// wall or an upright part is vertical and checked in its plane as a Vertical edge's is; the
/// sloping pieces are checked in plan.
[[nodiscard]] RoofFault CheckRoof(const Ring& outline, std::span<const EdgeProfile> profiles,
                                  const ProfiledRoof& roof);

} // namespace CityGrammar::Detail
