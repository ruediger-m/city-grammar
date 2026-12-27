#pragma once

#include "Geometry/Grid.hpp"
#include "Ground/GroundMesh.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>

// One flat area as a mesh, such as a street, a Block, a square, a park or water: its rings in,
// triangles at one height out.

namespace CityGrammar::Detail {

/// How far every point of a flat area may lie from the mesh's zero point, east and north: 2^24 grid
/// units, 16,384 m. Within it every point is exact as a `float` in metres.
inline constexpr std::int64_t kFlatAreaReachGu = std::int64_t{1} << 24;

/// The mesh of one flat area at a height: triangles that cover the area exactly once, all facing
/// straight up and counter-clockwise as seen from above, with no underside and no edge.
///
/// `area` is one area as the Layout keeps it: its outer ring counter-clockwise first, then its
/// holes, clockwise. Rings may touch themselves or each other at single points. `heightM` is
/// metres above the ground, and may be below zero. Positions are metres from `zero`: x to the east,
/// y up, z to the south. A point in the middle of a straight side may be left out.
///
/// earcut cuts the area. It doesn't promise a right result, so TrianglesCoverArea checks each one
/// exactly. Where that fails, the rings mostly cross by less than a grid unit, because Clipper2
/// rounded their points to the grid, and a Layout can hold such an area. Then the crossings are
/// resolved, which can split the area and moves its edge by about a grid unit, 1 mm, and each part
/// is cut and checked exactly too. When a part still fails, or no land is left, the function
/// returns nothing: whoever calls it logs that the area was left out. The triangles are the same on
/// every system. Precondition: every point lies within kFlatAreaReachGu of `zero`, east and north,
/// and the area isn't empty.
[[nodiscard]] std::optional<GroundMesh> MakeFlatAreaMesh(std::span<const Ring> area, double heightM,
                                                         const GridPoint& zero);

/// What is wrong with triangles that should cover an area.
enum class CoverFault : std::uint8_t {
    /// A triangle has a corner that isn't a point of the area.
    IndexOutside,
    /// A triangle's area is zero or below: it isn't counter-clockwise.
    NoArea,
    /// Together the triangles don't have the area of the rings.
    WrongArea,
};

/// The first fault of triangles that should cover an area, or nothing. Each corner is an index into
/// the points of the area's rings, one after another in their order. Every triangle must have an
/// area above zero, and together they must have the area of the rings, outer rings counted positive
/// and holes negative. Exact on the whole grid: each triangle's area is TwiceSignedArea of
/// Geometry/Predicates.hpp, and their sum is taken in Int128.
[[nodiscard]] std::optional<CoverFault>
TrianglesCoverArea(std::span<const Ring> area,
                   std::span<const std::array<std::uint32_t, 3>> triangles);

} // namespace CityGrammar::Detail
