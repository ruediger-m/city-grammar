#pragma once

#include "Facades/Facade.hpp"

#include <array>
#include <cstddef>
#include <vector>

// Flat faces joined into one mesh, for the gables and roofs of a building.

namespace CityGrammar::Detail {

/// Twice the area of the smallest triangle that MeshOf keeps, in square metres. Smaller ones, which
/// cutting the timber framing off along a gable can leave, can't be seen, and `float` would turn
/// them the wrong way.
inline constexpr double kLeastTwiceAreaSquareM = 1e-6;

/// A flat, convex face of a mesh.
struct MeshFace {
    /// Its place in Colours().
    std::size_t mColour = 0;
    /// Its corners, in metres, counter-clockwise as seen from the way it looks.
    std::vector<std::array<float, 3>> mPositions;
    /// The way it looks, of unit length.
    std::array<float, 3> mNormal{};
};

/// The mesh of `faces`, joined by colour in the order of Colours(), and in their own order within a
/// colour. Each is cut into a fan of triangles from its first corner, without those whose twice
/// area is below kLeastTwiceAreaSquareM. A face with no triangle left, such as one of fewer than
/// three corners, adds nothing.
[[nodiscard]] FacadeMesh MeshOf(std::vector<MeshFace> faces);

} // namespace CityGrammar::Detail
