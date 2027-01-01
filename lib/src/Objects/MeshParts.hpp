#pragma once

#include "Facades/Facade.hpp"
#include "Ground/GroundMesh.hpp"

#include <cstddef>

// Meshes of one colour joined into a mesh of parts, one part for each colour.

namespace CityGrammar::Detail {

/// Adds `piece` to `mesh`, in the part of `colour`: its last part when that has the colour, or else
/// a new part after it. Precondition: each part of `mesh` has its points and triangles after those
/// of the part before it, as this keeps them.
void AddTo(FacadeMesh& mesh, const GroundMesh& piece, std::size_t colour);

} // namespace CityGrammar::Detail
