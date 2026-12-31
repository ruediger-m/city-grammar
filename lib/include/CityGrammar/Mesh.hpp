#pragma once

#include <array>

// The point of a mesh in 3D, as the library makes its meshes and hands them to a host.

namespace CityGrammar {

/// A point of a mesh, with its normal, in metres from the mesh's zero point: x to the east, y up
/// and z to the south. The library's meshes have it too, so that a host takes their points over
/// without a copy.
struct MeshPoint {
    /// Its position.
    std::array<float, 3> mPosition{};
    /// Of unit length, pointing out of the side that is seen: out of a building or a tree, or up
    /// from a flat area.
    std::array<float, 3> mNormal{};
};

} // namespace CityGrammar
