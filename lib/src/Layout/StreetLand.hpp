#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"

#include <optional>
#include <span>

namespace CityGrammar::Detail {

/// The land that `streets` cover, as canonical rings: outer rings counter-clockwise and holes
/// clockwise, sorted by their first points, with no point where a ring runs straight on, so the
/// order of the streets doesn't show.
///
/// Each street covers its half width on both sides of its centre line, with flat ends. Where
/// streets share a point, the corner between them is filled: for every two segments of different
/// streets that meet there, the path made of both is widened by the smaller of their half widths,
/// with mitred joins and flat ends. Flat ends alone would leave a notch at a corner, and longer
/// ends would make a wide street stick out behind a narrow one.
///
/// Returns std::nullopt when Clipper2 fails, which on the grid is our bug (Geometry/Clipper.hpp).
/// Preconditions: every centre line has at least two points, no two of them the same in a row,
/// every half width is above 0, and every point lies within the grid limit with the widening.
[[nodiscard]] std::optional<Rings> StreetLand(std::span<const Street> streets) noexcept;

} // namespace CityGrammar::Detail
