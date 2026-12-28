#pragma once

#include "Buildings/BuildingMesh.hpp"

#include <array>
#include <cstdint>
#include <vector>

// The mesh of something that isn't a building: a flat area, such as a street or a Block, or a piece
// of a tree.

namespace CityGrammar::Detail {

/// Points with their normals and the triangles between them, in one colour. Positions are metres
/// from a zero point: x to the east, y up, z to the south.
struct GroundMesh {
    std::vector<MeshPoint> mPoints;
    /// Indices into mPoints, counter-clockwise as seen from the side the normals point to.
    std::vector<std::array<std::uint32_t, 3>> mTriangles;
};

} // namespace CityGrammar::Detail
