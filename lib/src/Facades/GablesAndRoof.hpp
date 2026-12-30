#pragma once

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <cstddef>
#include <cstdint>

// Carries out the rules of `buildings` on the gables and the roof of one building, and makes a mesh
// of what stands there: windows and timber framing in the gables, dormers, chimneys and solar
// panels on the roof. The gables and the roof themselves are MakeBuildingMesh's. Nothing calls this
// yet: the 3D buildings will, for each building.

namespace CityGrammar::Detail {

/// How much room a Shape in a gable keeps from the gable's edges, in metres.
inline constexpr double kGableMarginM = 0.1;

/// The key of the gable above edge `edge` of the building keyed `building`: its walls, gables and
/// sides of the roof are three repeated parts of the building, each with one copy per edge, and
/// the gables are the second.
[[nodiscard]] constexpr std::uint64_t KeyOfGable(std::uint64_t building,
                                                 std::size_t edge) noexcept {
    return KeyOfRepeatedPart(building, 1, edge);
}

/// The key of the side of the roof above edge `edge` of the building keyed `building`, the third
/// of the parts that KeyOfGable names.
[[nodiscard]] constexpr std::uint64_t KeyOfRoofSide(std::uint64_t building,
                                                    std::size_t edge) noexcept {
    return KeyOfRepeatedPart(building, 2, edge);
}

/// The mesh of what stands on the gables and the roof of `building`, whose mesh is `mesh`, by the
/// rules of `buildings` of `kind`. Positions are metres from the building's zero point, as in
/// FacadeMesh. The gables and the roof aren't in it.
///
/// What was made decides, not what was asked for: the pieces of `mesh` and its roof. A flat roof,
/// and the level LevelOfDetail::WallsAndRoofs, give nothing. Edges whose side is a shared wall, as
/// SidesAlongLines says, give nothing either.
///
/// - The rule `Gable` applies to the wall above the eaves over every other edge, a piece of
///   PieceKind::WallAboveEaves. It starts as a rectangle as wide as the edge, from the eaves to the
///   gable's highest point. `up` cuts from the eaves up, `across` from left to right as seen from
///   outside. The Shapes are those of MakeFacade, with the floor of a piece at its bottom, but
///   `Bay`, `FlatBay` and the Shapes of a roof give nothing. A Shape stays plain unless it lies
///   inside the gable with kGableMarginM to spare, but for the timber framing of `TimberWall` and
///   `TimberWindow`, which is cut off along the gable's edges.
/// - `StreetRoof` applies to the side of the roof above an edge at the street, and `CourtyardRoof`
///   to the side above every other edge: its pieces of PieceKind::FirstSlope and
///   PieceKind::SecondSlope. Seen from above, it starts as a rectangle as wide as the edge, from
///   the wall inwards to the point of the side furthest from it. `across` runs along the eaves,
///   from left to right as seen from outside, and `up` from the wall inwards. Only `Dormer`,
///   `Chimney` and `SolarPanels` make something, as GablesAndRoof.cpp says with its sizes. Each
///   stays plain unless, seen from above, it lies inside its piece and on this side of the roof.
///   Solar panels only lie on the side that faces furthest south, of those with the edge first
///   that face the same way. Where it has two slopes, they lie on the lower one, or on the upper
///   one when their piece lies on it alone.
///
/// Whether a Shape fits is the same in LevelOfDetail::Full and LevelOfDetail::Simpler: its faces in
/// the full level decide.
///
/// A rule that `kind` doesn't have leaves its pieces plain. Cases, cuts, sizes and keys work as in
/// MakeFacade, each gable from KeyOfGable and each side from KeyOfRoofSide of `place.mPiece`, the
/// building's key, while Place::mBuilding stays that of `place`. The facts are `facts` with
/// `wall.faces`, `street` above an edge at the street and else `courtyard`, `storey.number`, the
/// number of the top storey, and `storey.top`, yes.
///
/// Returns ErrorCode::RuleFileInvalid, with the position and key path of a rule's case, when rules
/// call each other more than kMostFacadeRuleLevels deep or make more than kMostPartsOnWall parts on
/// one gable or one side of the roof. Preconditions: `mesh` is MakeBuildingMesh's of `building`,
/// `evaluator` is one for `kind`, and `facts` hold every fact of Buildings but the three above,
/// with numbers at least 0.
[[nodiscard]] Result<FacadeMesh>
MakeGablesAndRoof(const Building& building, const BuildingMesh& mesh, Evaluator& evaluator,
                  const DistrictKind& kind, const FactValues& facts, const BuildingLook& look,
                  const Place& place, LevelOfDetail detail) noexcept;

} // namespace CityGrammar::Detail
