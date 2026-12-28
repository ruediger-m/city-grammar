#pragma once

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"

// The small turret on the roof of an old town hall. Nothing calls this yet: the 3D buildings will,
// for each town hall that has one.

namespace CityGrammar::Detail {

/// The side of the turret's square, in metres.
inline constexpr double kTurretSideM = 2.6;

/// The turret on the roof of `building`, whose mesh is `mesh`, as a mesh as MeshOfFaces makes it,
/// in the building's frame: a square of kTurretSideM, turned like the ridge of RidgeOf, over the
/// middle of the highest edge of the roof, or over its highest point. Its walls run in `white` from
/// 1.0 m below that height to 2.6 m above it, under a pyramid of slope 2.2 in `slate`. Its middle
/// lies halfway between the two points of the roof at that height that lie furthest apart along the
/// ridge. It looks the same in every LevelOfDetail, so it takes none, nor the colours of the
/// building. It is closed but at its bottom. A flat roof, mesh.mRoof, gets none: the mesh is empty.
/// Preconditions: the Building's comments hold, and `mesh` is MakeBuildingMesh's of it.
[[nodiscard]] FacadeMesh MakeTownHallTurret(const Building& building, const BuildingMesh& mesh);

} // namespace CityGrammar::Detail
