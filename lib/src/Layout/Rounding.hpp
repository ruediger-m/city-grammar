#pragma once

#include "Geometry/Grid.hpp"

#include <vector>

// What rounding to the grid leaves where rings should meet exactly, as CheckLayout tells it, and
// how to cut it off a ring.

namespace CityGrammar::Detail {

/// Whether `a` and `b` lie no more than kRoundingGu apart on each axis, as two points that rounding
/// to the grid left where one was meant. Exact. Precondition: both lie within the grid limit.
[[nodiscard]] bool WithinRounding(const GridPoint& a, const GridPoint& b) noexcept;

/// Whether `area` is no more than rounding to the grid explains, such as where a building overlaps
/// another or reaches outside its Lot, as CheckLayout tells: nothing of it is left once it is
/// shrunk by kRoundingGu. Outer rings run counter-clockwise and holes clockwise. False when
/// Clipper2 fails, which on the grid is our bug.
[[nodiscard]] bool IsRounding(const Rings& area) noexcept;

/// Cuts off the loops of `ring`, counter-clockwise, that rounding explains, where it meets itself:
/// Clipper2 can leave such a loop, a grid unit or two across, where the land of a ring piece
/// touches itself after rounding.
/// - Where the ring passes the same point twice, the loop with the larger area stays, and the other
///   is cut off when it has fewer than 3 points or is rounding.
/// - Where two of its edges still cross or touch, a union takes the ring apart, and the largest
///   part stays when each other one is rounding. The point where they meet is rounded to the grid.
///   Where the ring still meets itself then, because a corner only touches an edge or the rounded
///   point crosses one again, corners there are dropped, as long as each spans a triangle with its
///   neighbours that is rounding.
/// A loop is rounding when nothing of it is left once it is shrunk by kRoundingGu, as CheckLayout
/// tells it. At a loop that is more, or when Clipper2 fails, which on the grid is our bug, the ring
/// stays as it is then, not simple. Precondition: every point lies within the grid limit.
void CutRoundingLoops(Ring& ring);

/// The parts into which land falls apart where its outline `ring`, counter-clockwise, meets itself,
/// such as a tongue that hangs on it by a single point, which a union takes for one area: each a
/// simple ring, counter-clockwise, in no order to rely on. A point where two edges cross is rounded
/// to the grid. Loops with fewer than 3 points, or that run clockwise because rounding twists them,
/// are left out. A simple ring is its only part. Where taking it apart never ends, which rounding
/// could only bring about on a ring of loops a few grid units across, the ring that is left stays
/// as it is, not simple. Precondition: every point lies within the grid limit.
[[nodiscard]] std::vector<Ring> PartsWhereItMeetsItself(const Ring& ring);

} // namespace CityGrammar::Detail
