#pragma once

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <span>

// One building made whole, in its colours: its walls and roof, what stands on its walls, gables and
// roof, its eaves and plinth, and the turret of an old town hall. Nothing calls this yet: the 3D
// buildings will, for each building of a Layout.

namespace CityGrammar::Detail {

/// The walls and the roof of `mesh`, MakeBuildingMesh's of `building`, in the colours of `look`, as
/// a FacadeMesh in the building's frame:
///
/// - A wall that isn't shared is `look.mGroundFloorColour` from its bottom up to `groundFloorTopM`
///   above the ground, and `look.mWallColour` above that. Its gable, the parapet and an upright
///   part of the roof are `look.mWallColour`, all of them.
/// - A shared wall is `fire_wall`, all of it, below and above the eaves.
/// - PieceKind::FirstSlope and PieceKind::FlatRoof are `look.mRoofColour`, but the FirstSlope of a
///   roof that is steep to the street above an edge that isn't at the street, which is
///   `look.mUpperRoofColour` as PieceKind::SecondSlope is.
///
/// An edge is shared, or at the street, when SidesAlongLines says so. The walls below the eaves are
/// cut at `groundFloorTopM` all round the building, shared walls too, so that the mesh stays closed
/// but at the bottom of its walls, as `mesh` is. Each triangle that the cut crosses becomes a
/// triangle and a four-cornered face, which is cut into two triangles. Nothing is cut when the two
/// colours are the same, when that height, as a `float`, isn't above the bottom of the walls, or
/// when the ground floor reaches the eaves. It does so up to kFacadeRoundingGu below them too, and
/// then the walls below the eaves are ground floor all the way up. Every flat piece keeps its
/// normal. Precondition: `mesh` is MakeBuildingMesh's of `building`.
[[nodiscard]] FacadeMesh ColourWallsAndRoof(const Building& building, const BuildingMesh& mesh,
                                            const BuildingLook& look, double groundFloorTopM);

/// `meshes` as one mesh: one part for each colour, in the order of Colours(), that share no points,
/// and within a colour the triangles of each mesh in the order of `meshes`, and in their own order.
[[nodiscard]] FacadeMesh JoinMeshes(std::span<const FacadeMesh> meshes);

/// What MakeWholeBuilding needs to know of one building beside its rules.
struct WholeBuildingInput {
    /// Its outline, heights and roof.
    Building mBuilding;
    /// The facts of Buildings for the whole building, all but `wall.faces`, `storey.number` and
    /// `storey.top`, with numbers at least 0.
    FactValues mFacts;
    /// Its Place, whose Place::mPiece is the building's key.
    Place mPlace;
    /// Whether it has the turret of an old town hall.
    bool mTownHallTurret = false;
    /// How much it shows.
    LevelOfDetail mDetail = LevelOfDetail::Full;
};

/// A building made whole.
struct WholeBuilding {
    /// Everything in it, measured from the building's zero point: one part for each colour, in the
    /// order of Colours(), that share no points.
    FacadeMesh mMesh;
    /// The roof that was made, and whether it is a simpler one, as BuildingMesh says, so that the
    /// caller can log it.
    RoofKind mRoof = RoofKind::Flat;
    bool mIsSimplerRoof = false;
};

/// The building of `input` made whole by the rules of `kind`, with `evaluator`.
///
/// The steps are WorkOutBuildingLook at `input.mPlace`, MakeBuildingMesh, MakeFacade for each edge,
/// whose wall has the key KeyOfPart(place.mPiece, edge), MakeGablesAndRoof at `input.mPlace`,
/// MakeBuildingAdditions, and MakeTownHallTurret when `input.mTownHallTurret` asks for it. The
/// walls and the roof come from ColourWallsAndRoof, cut at the top of the ground floor,
/// `building.base_height` + `building.ground_floor_height`. Within a colour, the walls and the roof
/// come first, then what stands on the walls in the order of the edges, on the gables and roof, the
/// additions and the turret.
///
/// A building whose `building.part` is `shed` or `garage` is plain: neither MakeFacade nor
/// MakeGablesAndRoof is carried out for it. It has one door, the Shape `Door` for a shed and
/// `Gateway` for a garage, made by AddShape with the whole wall below the eaves as its piece, on
/// its longest wall at the street, or on its longest free wall when none is at the street. Of
/// walls as long to 1 cm, the first counts. If the door doesn't fit, or in
/// LevelOfDetail::WallsAndRoofs, there is none.
///
/// It logs nothing, because it may run inside a task of an executor. Returns the mistake of
/// MakeFacade or MakeGablesAndRoof as it is. Preconditions: as for those steps, and `evaluator` is
/// one for `kind`.
[[nodiscard]] Result<WholeBuilding> MakeWholeBuilding(const WholeBuildingInput& input,
                                                      Evaluator& evaluator,
                                                      const DistrictKind& kind) noexcept;

} // namespace CityGrammar::Detail
