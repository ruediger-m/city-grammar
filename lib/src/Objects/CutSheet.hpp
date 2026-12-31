#pragma once

#include "Geometry/Grid.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// A sheet of triangles that share their points, such as the slopes of an embankment, and cutting
// it along rings seen from above, so that parts of it can be left out. Neighbours stay neighbours:
// a side that is cut gets one new point, which the triangles on both sides of it share, so walls
// can close the parts without a gap.

namespace CityGrammar::Detail {

/// How far a point of a sheet may lie beside a line that cuts it, in metres, and still count as
/// on it: 3 mm. Edges that should be the same lie up to a few grid units apart, since each was
/// rounded to the grid by itself, and cutting along both would leave needles between them.
inline constexpr double kOnCutM = 0.003;

/// A point of a sheet, in metres from the zero point.
struct SheetPoint {
    double mEast = 0.0;
    double mNorth = 0.0;
    double mUp = 0.0;
};

/// A triangle of a sheet: its corners, as indices into Sheet::mPoints, counter-clockwise as
/// seen from above, and its colour, as an index in Colours().
struct SheetTriangle {
    std::array<std::uint32_t, 3> mCorners = {};
    std::size_t mColour = 0;
};

/// A sheet over the ground.
struct Sheet {
    std::vector<SheetPoint> mPoints = {};
    std::vector<SheetTriangle> mTriangles = {};
};

/// Cuts the triangles of `sheet` along the edges of `rings`, whose points are measured from
/// `zero`, so that afterwards each triangle lies on one side of every edge, to within kOnCutM. The
/// sheet keeps its shape, and triangles that met along whole sides still do. A new point gets its
/// height from the side it lies on.
void CutAlong(Sheet& sheet, std::span<const Ring> rings, const GridPoint& zero);

/// Whether the middle of `triangle` lies in the area of `rings`, outer rings and holes, whose
/// points are measured from `zero`. After CutAlong with the same rings the whole triangle does.
[[nodiscard]] bool LiesIn(const Sheet& sheet, const SheetTriangle& triangle,
                          std::span<const Ring> rings, const GridPoint& zero) noexcept;

/// A side of a part of a sheet, where the part ends: the way round that its triangle has it, so
/// the part lies on its left as seen from above.
struct SheetSide {
    /// Its points, as indices into Sheet::mPoints.
    std::uint32_t mFrom = 0;
    std::uint32_t mTo = 0;
    /// The triangle on its other side, which isn't in the part, or nothing where the sheet ends.
    std::optional<std::size_t> mBeyond = std::nullopt;
};

/// The sides at which the part of `sheet` ends whose triangles are true in `part`, which has one
/// entry for each triangle: each side of such a triangle that has no neighbour, or one that isn't
/// in the part, in the order of the triangles and of their sides.
[[nodiscard]] std::vector<SheetSide> SidesOf(const Sheet& sheet, const std::vector<bool>& part);

} // namespace CityGrammar::Detail
