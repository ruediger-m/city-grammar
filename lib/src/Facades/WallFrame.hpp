#pragma once

#include "Facades/FacadeShapes.hpp"
#include "Facades/FaceMesh.hpp"
#include "Geometry/Grid.hpp"

#include <array>
#include <vector>

// The frame of one edge of a building's outline: along it, up, and out of the building. What
// stands on a wall, a gable or a side of the roof above it is made in it, and turned into the
// positions of a mesh here.

namespace CityGrammar::Detail {

/// Turns points of a wall's frame into positions of a mesh, and directions into normals.
class WallFrame {
public:
    /// The frame of the edge from `start` to `end`, grid points of an outline counter-clockwise,
    /// not one point, with positions measured from `zero`.
    WallFrame(const GridPoint& start, const GridPoint& end, const GridPoint& zero) noexcept;

    /// The length of the edge, in metres.
    [[nodiscard]] double LengthM() const noexcept { return mLengthM; }

    /// The position of `point`, in metres from the zero point: x east, y up, z south. The outline
    /// runs counter-clockwise, so out is to the right of the way along.
    [[nodiscard]] std::array<float, 3> PositionOf(const WallPoint& point) const noexcept;

    /// The normal of a face that looks so.
    [[nodiscard]] std::array<float, 3> NormalOf(FaceSide side) const noexcept;

    /// The direction `vector`, along, up and out in the frame, as x east, y up and z south.
    [[nodiscard]] std::array<double, 3> DirectionOf(const WallPoint& vector) const noexcept;

    /// A point of a mesh, in metres from the zero point, as a point of the frame.
    [[nodiscard]] WallPoint PointOf(const std::array<float, 3>& position) const noexcept;

private:
    double mStartEastM = 0.0;
    double mStartNorthM = 0.0;
    double mLengthM = 0.0;
    double mAlongEast = 1.0;
    double mAlongNorth = 0.0;
};

/// `face`, made in `frame`, as a face of a mesh: its corners as positions, and its normal.
[[nodiscard]] MeshFace MeshFaceOf(const ShapeFace& face, const WallFrame& frame);

/// `faces`, made in `frame`, as one mesh: one part for each colour, in the order of Colours(), and
/// within a colour the faces in their own order.
[[nodiscard]] FacadeMesh MeshOf(const std::vector<ShapeFace>& faces, const WallFrame& frame);

} // namespace CityGrammar::Detail
