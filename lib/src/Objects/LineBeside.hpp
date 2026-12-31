#pragma once

#include "Geometry/Grid.hpp"

#include <span>

// A line beside another one at a given distance, for the slopes of a river, the embankment and the
// rails of a railway. It is worked out in `double`s with only `+ - * /` and `sqrt`, and rounded to
// the grid.

namespace CityGrammar::Detail {

/// How short an edge of a line is that a line beside it leaves out, in metres: rounding and
/// Clipper2 leave edges of a few grid units, which point anywhere.
inline constexpr double kShortEdgeM = 0.05;

/// The sine of the turn between two edges of a line below which a line beside it counts them as
/// parallel: then it has no mitred corner there, but the point between the ends of the two edges.
inline constexpr double kLeastTurn = 1e-6;

/// Whether the last point of a line joins its first.
enum class LineEnds { Open, Loop };

/// The line `awayM` to the right of `line`, or to its left when that is negative, one point for
/// each point of `line`, on the grid. Its corners are mitred, but reach at most twice `awayM` from
/// the corner of `line`, and an edge of which nothing is left on the inside of a turn becomes one
/// point, so several points may be the same. Edges shorter than kShortEdgeM are left out, and so
/// are corners that turn by less than kLeastTurn. Without any edge left, it is `line` itself.
/// Precondition: `line` has at least two points, and every point beside it lies within the grid
/// limit.
[[nodiscard]] Path LineBeside(std::span<const GridPoint> line, LineEnds ends, double awayM);

} // namespace CityGrammar::Detail
