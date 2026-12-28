#pragma once

#include "Buildings/BuildingMesh.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// Carries out the rules of `buildings` on one wall of a building, and makes a mesh of what stands
// on it: windows, doors, shop windows, balconies, timber framing, cornices and bands. The wall
// itself is MakeBuildingMesh's. Nothing calls this yet: the 3D buildings will, for each wall.

namespace CityGrammar::Detail {

/// How deep the rules of `buildings` may call each other on one wall. A Rule File that goes deeper
/// has a mistake.
inline constexpr std::size_t kMostFacadeRuleLevels = 64;

/// How many parts the cuts may make on one wall. A Rule File that makes more has a mistake.
inline constexpr std::size_t kMostPartsOnWall = 10'000;

/// How much a cut on a wall may be too long and still fit, in grid units: the ends of a wall are
/// rounded to the grid, as the corners of a Lot are for Placement.
inline constexpr std::int64_t kFacadeRoundingGu = 2;

/// How much a wall shows of what stands on it.
enum class LevelOfDetail : std::uint8_t {
    /// Every frame, pane, shutter, slab and railing.
    Full,
    /// Fewer pieces, for a wall seen from further away: a window at the street is one frame and
    /// one pane, elsewhere only the pane.
    Simpler,
    /// Nothing: only the walls and roofs that MakeBuildingMesh makes.
    WallsAndRoofs,
};

/// One wall of a building, below its eaves.
struct FacadeWall {
    /// Its start, a grid point of the building's outline. Seen from outside, it is on the left.
    GridPoint mStart;
    /// Its end, the next grid point of the outline, counter-clockwise, not at mStart.
    GridPoint mEnd;
    /// The grid point the mesh's positions are measured from, as Building::mZero.
    GridPoint mZero;
    /// The height of its eaves above the ground, in metres, above 0. The wall reaches from the
    /// ground to there.
    double mEavesM = 0.0;
    /// What it stands at.
    EdgeSide mSide = EdgeSide::Street;
};

/// The triangles of a FacadeMesh in one colour.
struct FacadePart {
    /// The colour, an index in Colours().
    std::size_t mColour = 0;
    /// Its points are mPoints[mFirstPoint] onwards.
    std::size_t mFirstPoint = 0;
    std::size_t mPointCount = 0;
    /// Its triangles are mTriangles[mFirstTriangle] onwards.
    std::size_t mFirstTriangle = 0;
    std::size_t mTriangleCount = 0;
};

/// What stands on a wall, as a mesh. Positions are metres from the wall's zero point: x to the
/// east, y up, z to the south.
struct FacadeMesh {
    /// Every flat face has points of its own, all with the face's normal.
    std::vector<MeshPoint> mPoints;
    /// Indices into mPoints, counter-clockwise as seen from outside.
    std::vector<std::array<std::uint32_t, 3>> mTriangles;
    /// One part for each colour that the mesh has, in the order of Colours(), which share no
    /// points.
    std::vector<FacadePart> mParts;
};

/// The mesh of what stands on `wall`, in front of it, by the rules of `buildings` of `kind`.
///
/// A wall at the street starts with the rule `StreetWall`, any other free wall with
/// `CourtyardWall`, and stays plain when `kind` has no such rule. A shared wall, and the level
/// LevelOfDetail::WallsAndRoofs, give nothing.
///
/// `up` cuts from the ground up, `across` from left to right as seen from outside, and `from right`
/// turns `across` round. The sizes of a cut are those of CutSizesOf, with a tolerance of
/// kFacadeRoundingGu, and what it leaves at its end stays plain. `a x b` puts b across the cut:
/// the height from the bottom of the piece for `across`, the width from the left for `up`, and
/// leaves the rest plain. A cut that doesn't fit, whose sizes give no value, or that is `back`,
/// `around` or `from paired_side`, doesn't apply, and the next case is tried. A piece where no case
/// applies stays plain. The keys of the pieces come from KeyOfPart and KeyOfRepeatedPart, starting
/// from `place.mPiece` for the whole wall, while Place::mBuilding stays that of `place`.
///
/// For each piece it sets the facts `wall.faces`, `street` at the street and else `courtyard`,
/// `storey.number` and `storey.top`; `facts` hold all the others of Buildings for the whole
/// building. A piece has the number of the storey that its middle lies in: 1, the ground floor,
/// reaches from the ground to `building.base_height` + `building.ground_floor_height`, every storey
/// above is `building.storey_height` high, and what lies above the top storey,
/// `building.storeys`, has its number. The floor of a piece, which windows, shops and balconies
/// stand on, is that of its storey, `building.base_height` for the ground floor, or the bottom of
/// the piece if that is higher.
///
/// The Shapes are those of AddShape in Facades/FacadeShapes.hpp, with the sizes of `look`, at
/// kTimberOutM, kFrameOutM and kPaneOutM in front of the wall. Each stays inside its piece as seen
/// from the front, but the slab of a balcony, which reaches 0.2 m below it. `Bay`, `Dormer`,
/// `Chimney`, `SolarPanels` and `Plain` give nothing, nor does a Shape that is too small for its
/// piece.
///
/// Returns ErrorCode::RuleFileInvalid, with the position and key path of a rule's case, when rules
/// call each other more than kMostFacadeRuleLevels deep or make more than kMostPartsOnWall parts.
/// Preconditions: `evaluator` is one for `kind`, and `facts` hold every fact of Buildings but the
/// three above, with numbers at least 0.
[[nodiscard]] Result<FacadeMesh> MakeFacade(const FacadeWall& wall, Evaluator& evaluator,
                                            const DistrictKind& kind, const FactValues& facts,
                                            const BuildingLook& look, const Place& place,
                                            LevelOfDetail detail) noexcept;

} // namespace CityGrammar::Detail
