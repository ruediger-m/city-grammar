#pragma once

#include "Facades/Facade.hpp"
#include "Objects/PartsOfBuildings.hpp"

#include <CityGrammar/Mesh.hpp>

#include <cstdint>
#include <vector>

// The ground, the walls on open land, the river and the railway cut into meshes of at most 2 MB,
// the Parts of the ground that the app hands to Godot a few at a time. It is a piece of section 2
// of the spec for live editing and speed (#97). MakeGround of the public header Ground.hpp hands
// them to a host.

namespace CityGrammar::Detail {

/// The least `mostBytes` that CutIntoParts takes: one triangle with three points of its own.
inline constexpr std::uint64_t kLeastPartBytes =
    (3 * sizeof(MeshPoint)) + (3 * sizeof(std::uint32_t));

/// `mesh` cut between triangles into meshes of at most `mostBytes` each, counted as PartBytesOf
/// counts them: its points, sizeof(MeshPoint) each, and its triangles, 12 bytes each.
///
/// - A mesh that fits and whose triangles use every point is the one part, as it is, moved and
///   not copied. One without triangles gives no part.
/// - Else its triangles fill the parts in their order, each part up to `mostBytes`; a triangle
///   that doesn't fit begins the next part. A part holds only the points that its triangles use,
///   in the order in which they are first used, and one run for each colour, as mesh.mParts has
///   them, in the same order; a colour without a triangle in the part has no run.
///
/// So the parts together have the triangles of `mesh`, each once and at the same places, and the
/// same mesh always gives the same parts. Throws std::bad_alloc when there isn't enough memory.
/// Preconditions: `mostBytes` is at least kLeastPartBytes, the runs of mesh.mParts cover its
/// triangles in their order, and each triangle uses only points of its own run.
[[nodiscard]] std::vector<FacadeMesh> CutIntoParts(FacadeMesh&& mesh,
                                                   std::uint64_t mostBytes = kMostPartBytes);

} // namespace CityGrammar::Detail
