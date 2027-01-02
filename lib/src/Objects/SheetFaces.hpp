#pragma once

#include "Facades/FaceMesh.hpp"
#include "Geometry/Grid.hpp"
#include "Objects/CutSheet.hpp"
#include "Objects/LineBeside.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

// Sheets made of strips between lines beside the same line, and the faces that close them, for the
// slopes, the embankment and the rails of the river and the railway and for the platforms of a
// station. Positions are metres from a zero point: east, up and, as in a mesh, north turned into
// -z.

namespace CityGrammar::Detail {

/// `point` at the height `upM`.
[[nodiscard]] SheetPoint AtHeight(SheetPoint point, double upM) noexcept;

/// Adds the triangle `a`, `b`, `c` in `colour` to `faces`, counter-clockwise as seen from outside,
/// with its normal. One without an area adds nothing.
void AddSheetTriangle(std::vector<MeshFace>& faces, std::size_t colour, const SheetPoint& a,
                      const SheetPoint& b, const SheetPoint& c);

/// Adds an upright wall in `colour` to `faces` that hangs from `from` and `to` down to `bottomM`,
/// or rises from them up to it, and looks to the right of the way from `from` to `to`, as seen from
/// above.
void AddSheetWall(std::vector<MeshFace>& faces, std::size_t colour, const SheetPoint& from,
                  const SheetPoint& to, double bottomM);

/// Adds the triangles of `sheet` for which `kept` is true, each in its colour (AddSheetTriangle).
/// `kept` has one value for each triangle of `sheet`.
void AddSheetTriangles(std::vector<MeshFace>& faces, const Sheet& sheet,
                       const std::vector<bool>& kept);

/// Adds an upright wall in `colour` down to `bottomM`, or up to it, along each side where the part
/// of `sheet` that `kept` marks ends (SidesOf and AddSheetWall), so that it looks out of the part.
/// `kept` has one value for each triangle of `sheet`.
void AddSheetWalls(std::vector<MeshFace>& faces, const Sheet& sheet, const std::vector<bool>& kept,
                   std::size_t colour, double bottomM);

/// A line on the way of a strip: its points and its height.
struct StripLine {
    Path mPoints;
    double mUpM = 0.0;
};

/// Builds a sheet of strips, in metres from a zero point. Points at the same place and height are
/// one point, so strips that have a line in common meet along whole sides.
class StripBuilder {
public:
    /// A builder of an empty sheet whose positions are metres from `zero`.
    explicit StripBuilder(const GridPoint& zero) : mZero(zero) {}

    /// Adds the strip from `left` to `right`, two lines beside the same one, with one point for
    /// each of its points, `right` to the right of `left`, in `colour`. Each quadrilateral between
    /// them is two triangles, cut along the diagonal that leaves the larger of the two smaller
    /// triangles, and a triangle without an area is left out.
    void Add(const StripLine& left, const StripLine& right, LineEnds ends, std::size_t colour);

    /// The sheet built so far, which the builder no longer has.
    [[nodiscard]] Sheet Take();

private:
    /// The index in the sheet of the point at `point` and the height `upM`, added if it has none.
    std::uint32_t IndexOf(const GridPoint& point, double upM);
    /// Adds the triangle of `corners` in `colour` if `twiceArea`, twice its area on the grid, is
    /// more than 0: if it is counter-clockwise, as seen from above, and has an area.
    void AddTriangle(std::int64_t twiceArea, const std::array<std::uint32_t, 3>& corners,
                     std::size_t colour);

    GridPoint mZero;
    Sheet mSheet;
    std::map<std::pair<GridPoint, double>, std::uint32_t> mPlaces;
};

} // namespace CityGrammar::Detail
