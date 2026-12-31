#pragma once

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"

#include <optional>
#include <span>
#include <vector>

// Land cut into the pieces that become flat areas in 3D, without the slivers that cutting leaves.

namespace CityGrammar::Detail {

/// How wide a piece of land is on average, in metres, below which it is left out in 3D: 1 cm. Two
/// lines that should be the same, such as the edge of a street and the edge of what was cut off
/// along it, lie up to a few grid units apart once their points are rounded to the grid, which
/// leaves slivers many metres long and a fraction of a millimetre wide between them. Nobody sees
/// one, and most can't be cut into triangles.
inline constexpr double kLeastPieceWidthM = 0.01;

/// The pieces of `subjects` combined with `clips` by `operation`, as BooleanAreas gives them,
/// without each whose average width, twice its area divided by the length of its edge, is below
/// kLeastPieceWidthM. Returns std::nullopt when Clipper2 fails, which on the grid is our bug.
/// Precondition: every point lies within the grid limit.
[[nodiscard]] std::optional<std::vector<Rings>> PiecesOf(BooleanOperation operation,
                                                         std::span<const Ring> subjects,
                                                         std::span<const Ring> clips) noexcept;

/// The rings of `pieces`, one piece after another.
[[nodiscard]] Rings Flattened(std::span<const Rings> pieces);

} // namespace CityGrammar::Detail
