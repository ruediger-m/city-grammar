#pragma once

#include "Geometry/Grid.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

// The one place that calls Clipper2, on its integer paths only. Clipper2's headers stay in
// Clipper.cpp, so a file that includes this one never sees them, nor the exceptions they may throw.
//
// Every function here returns its rings in canonical form (MakeCanonical in Geometry/Rings.hpp),
// outer rings counter-clockwise and holes clockwise, as Clipper2 winds them. Two kinds of ring
// that rounding can leave are left out: a ring without an area, and a clockwise sliver with no
// land around it. Each lets std::bad_alloc through, thrown when there isn't enough memory, and
// catches whatever else Clipper2 throws. On the grid such a throw is our bug: in Debug it fails
// CITY_GRAMMAR_ASSERT; in Release the function returns std::nullopt, which its caller logs as an
// error and treats like geometry too degenerate to use. A caller that is noexcept ends the program
// when memory runs out there, as it does anywhere else in it.

namespace CityGrammar::Detail {

/// A Boolean operation on two regions.
enum class BooleanOperation : std::uint8_t {
    Intersection,
    Union,
    Difference,
    Xor,
};

/// How far a mitre of an offset reaches at most, as a multiple of the offset, before it is squared
/// off: Clipper2's default.
inline constexpr double kMitreLimit = 2.0;

/// How an offset turns a corner. There is no round join: Clipper2's calls `acos`, `sin` and
/// `cos`, whose results differ between systems (ADR 0001).
enum class OffsetJoin : std::uint8_t {
    /// A sharp corner, squared off where it would reach beyond kMitreLimit times the offset.
    Mitre,
    /// A corner squared off at the offset distance.
    Square,
    /// A corner cut straight across between the two offset edges.
    Bevel,
};

/// How widening an open path ends it.
enum class PathCap : std::uint8_t {
    /// Flat, at the path's end.
    Butt,
    /// Flat, half the width beyond the path's end.
    Square,
};

/// The rings of `subjects` combined with those of `clips` by `operation`. Both are read with
/// the non-zero fill rule, so canonical rings and either orientation of a simple ring work.
/// Precondition: every point lies within the grid limit.
[[nodiscard]] std::optional<Rings>
Boolean(BooleanOperation operation, std::span<const Ring> subjects, std::span<const Ring> clips);

/// The same as Boolean, its result split into pieces: each piece an outer ring, counter-clockwise,
/// then its holes, clockwise, each part in canonical form by itself, so the outer ring comes first.
/// An island inside a hole is a piece of its own. The pieces are sorted by their outer rings: by
/// their first points, then their following points.
[[nodiscard]] std::optional<std::vector<Rings>> BooleanAreas(BooleanOperation operation,
                                                             std::span<const Ring> subjects,
                                                             std::span<const Ring> clips);

/// The region of `rings` grown by `deltaGu`, or shrunk by a negative one. Outer rings must run
/// counter-clockwise and holes clockwise, as canonical rings do. Precondition: every point lies
/// within the grid limit, before the offset and after it.
[[nodiscard]] std::optional<Rings> OffsetRings(std::span<const Ring> rings, std::int64_t deltaGu,
                                               OffsetJoin join);

/// The region within `halfWidthGu` of open paths, such as a street's area around its centre line.
/// Preconditions: every point lies within the grid limit, before the widening and after it, and
/// `halfWidthGu` > 0.
[[nodiscard]] std::optional<Rings> WidenPaths(std::span<const Path> paths, std::int64_t halfWidthGu,
                                              OffsetJoin join, PathCap cap);

/// Runs `call`, which reaches Clipper2 and returns no value when Clipper2 reports an error,
/// catching whatever it throws but std::bad_alloc: the guard every function above runs its Clipper2
/// work through, and the test seam for a throw. Returns what `call` returns. Throws std::bad_alloc
/// when `call` does, so that the caller can report that there isn't enough memory. When it throws
/// anything else or returns no value, fails CITY_GRAMMAR_ASSERT in Debug and returns std::nullopt
/// in Release.
[[nodiscard]] std::optional<Rings> CallClipper(const std::function<std::optional<Rings>()>& call);

} // namespace CityGrammar::Detail
