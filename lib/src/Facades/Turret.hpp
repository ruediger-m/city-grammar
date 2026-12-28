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
/// middle of the longest ridge at the roof's highest height, or over its highest point where it has
/// no ridge there. Of ridges as long, to 1 cm, the first in the order of the mesh counts, and
/// heights count as the same to 1 cm. Its walls run in `white` from 1.0 m below that height, or
/// from 0.1 m below the lowest point of the roof under it where that is lower, so that no gap shows
/// on a steep roof, to 2.6 m above it, under a pyramid of slope 2.2 in `slate`. It looks the same
/// in every LevelOfDetail, so it takes none, nor the colours of the building. It is closed but at
/// its bottom. A flat roof, mesh.mRoof, gets none: the mesh is empty. Preconditions: the Building's
/// comments hold, and `mesh` is MakeBuildingMesh's of it.
[[nodiscard]] FacadeMesh MakeTownHallTurret(const Building& building, const BuildingMesh& mesh);

} // namespace CityGrammar::Detail
