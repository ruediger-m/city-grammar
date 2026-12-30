#pragma once

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"
#include "Rules/BuildingLook.hpp"

// What a building has beside its walls, its roof and what stands on them: eaves that stick out,
// with the thickness of the roof, a plinth along the foot of its walls, and on a flat roof an extra
// floor that is set back. Nothing calls this yet: the 3D buildings will, for each building.

namespace CityGrammar::Detail {

/// How far the roof sticks out over a gable at most, in metres.
inline constexpr double kMostGableOverhangM = 0.22;
/// How far from its corner the outer end of a strip of eaves or of the plinth may lie where it
/// meets the next strip at their mitre, as a multiple of the wider of the two strips. Two almost
/// parallel edges with strips of different widths would meet far away, so beyond this both end on
/// the line halfway between the two edges' directions, each as wide as it is, and their outer lines
/// needn't meet. Where that line too would take a strip more than this many times its width from
/// the corner, as where the outline almost turns back on itself, or where the other edge has no
/// strip, the strip ends straight out of its own edge.
inline constexpr double kMostMitreReach = 4.0;
/// How thick the roof is in LevelOfDetail::Full, measured straight down, in metres.
inline constexpr double kRoofThicknessM = 0.14;
/// How far the plinth stands in front of the wall, in metres. Timber framing, frames and doors lie
/// further out, so they cover it.
inline constexpr double kPlinthOutM = 0.02;
/// The height of the walls of the floor that is set back, in metres.
inline constexpr double kSetBackWallsM = 3.0;
/// The thickness of the slab on top of the floor that is set back, and how far it sticks out over
/// a wall at most, in metres.
inline constexpr double kSetBackSlabM = 0.3;
inline constexpr double kMostSlabOverhangM = 0.5;
/// The least area of the floor that is set back, in square metres. A smaller one is left out.
inline constexpr double kLeastSetBackFloorSquareM = 50.0;
/// The piece of a wall of the floor that is set back that holds one window, at least, and the
/// window's width, its bottom and its top above the eaves, all in metres.
inline constexpr double kSetBackWindowPieceM = 2.6;
inline constexpr double kSetBackWindowWidthM = 1.9;
inline constexpr double kSetBackWindowBottomM = 0.15;
inline constexpr double kSetBackWindowTopM = 2.5;
/// How far from the line of an edge, seen from above, a corner of a slope may lie and still count
/// as on it, in metres, so that the slope goes on over that edge as a gable. The corners are
/// `float`s, rounded from points on that line, so they lie far closer, and no slope that ends
/// elsewhere comes so near.
inline constexpr double kOnWallM = 0.001;
/// How far apart, in metres, two sides of the roof may be at a corner of their eaves and still
/// count as meeting there. Meshes only have to match to about a millimetre (ADR 0001), and planes
/// from the `float` points of a mesh are a little off.
inline constexpr double kEavesMeetM = 0.001;

/// What `building`, whose mesh is `mesh`, has beside its walls and roof, with the look `look`, as a
/// mesh whose positions are metres from the building's zero point, as in FacadeMesh. Every flat
/// face has points of its own with one normal, and its triangles run counter-clockwise as seen from
/// outside. Only what is added is in it: the walls and the roof above the outline stay those of
/// `mesh`.
///
/// What was made decides, not what was asked for: the pieces of `mesh` and its roof. An edge is a
/// shared wall when SidesAlongLines says so, and a shared wall never gets eaves or a plinth.
///
/// - **Eaves**, with `look.mEavesOverhangM` above 0 and a roof that isn't flat. Above an edge with
///   a piece of PieceKind::FirstSlope, that slope goes on outwards in its own plane until it is the
///   overhang in front of the wall, seen from above. Above any other edge that isn't shared, a
///   gable, the slopes that end at it go on outwards by the overhang, but by kMostGableOverhangM at
///   most. At a corner the two strips are cut where their outer lines meet, unless their planes
///   are more than kEavesMeetM apart there: then the lower of the two planes goes on beyond, at a
///   corner that turns outwards, and the higher one at a corner that turns inwards. Beside a
///   shared wall they end on its line. Where that point lies more than kMostMitreReach times the
///   wider strip from the corner, as where two almost parallel edges have strips of different
///   widths, each strip ends on the line halfway between the two edges' directions, or straight
///   out of its own edge beside a shared wall or where the outline almost turns back on itself.
///   Where the ends of a strip cross, so that it vanishes, the strips before and after it meet
///   each other as at a corner without it, where their outer lines meet, unless that point lies
///   more than kMostMitreReach times the wider of them from an end of the edges between; a face
///   from those edges to that point, which goes on from the slope of the strip before, closes the
///   gap. Beside a vanished strip next to a shared wall, a strip ends where it met the vanished
///   one. A join never takes away the strip of an edge that had one, unless the strips beside it
///   then meet across it: where they can't, that join is left out, and the strips beside the
///   vanished one end where they did without it. The top is in `look.mRoofColour`, or
///   `look.mUpperRoofColour` where it goes on from a PieceKind::SecondSlope or from a side of
///   SteepToStreet that isn't at the street.
///   LevelOfDetail::Full has a roof kRoofThicknessM thick: a top, an underside and the rim along
///   the outer edges, the last two in `roof_edge`. LevelOfDetail::Simpler has the top and an
///   underside in its plane, and LevelOfDetail::WallsAndRoofs no eaves.
/// - **A plinth**, in `plinth`, in LevelOfDetail::Full and LevelOfDetail::Simpler: kPlinthOutM in
///   front of every wall that isn't shared, from the bottom of the walls up to
///   `look.mPlinthHeightM` above the ground, or to the eaves if they are lower, with a face on top.
///   The strips meet at corners as those of the eaves do, and end on the line of a shared wall.
///   None when that top isn't above the bottom of the walls.
/// - **A floor that is set back**, with `look.mSetBackFloorM` above 0 and a flat roof, in every
///   level. Its outline is the building's, with every edge but shared walls moved inwards by it.
///   It is left out where the outline has a corner that turns inwards, as GoesOnAlongLine tells
///   corners, or where it has less than kLeastSetBackFloorSquareM. Its walls reach from the eaves
///   kSetBackWallsM up, `white`, or `grey` when `look.mWallColour` is `white`. On them lies a slab
///   kSetBackSlabM thick, which sticks out over every wall that isn't shared by
///   kMostSlabOverhangM, or by `look.mSetBackFloorM` if that is less: its top is `gravel`, its
///   sides and underside `dark_frame`. Every wall that isn't shared has as many windows as whole
///   pieces kSetBackWindowPieceM long fit along it, one in the middle of each equal piece,
///   kSetBackWindowWidthM wide, from kSetBackWindowBottomM to kSetBackWindowTopM above the eaves,
///   as AddWindowAt makes them, at the street when the edge below is. LevelOfDetail::WallsAndRoofs
///   has no windows.
///
/// Precondition: `mesh` is MakeBuildingMesh's of `building`, and the sizes of `look` are at least
/// 0.
[[nodiscard]] FacadeMesh MakeBuildingAdditions(const Building& building, const BuildingMesh& mesh,
                                               const BuildingLook& look, LevelOfDetail detail);

} // namespace CityGrammar::Detail
