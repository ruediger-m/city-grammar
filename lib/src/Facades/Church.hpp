#pragma once

#include "Facades/Facade.hpp"
#include "Facades/Solids.hpp"
#include "Geometry/Grid.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/RuleFile.hpp"

#include <cstdint>
#include <vector>

// A whole church as a mesh: its nave, choir and arms, its tower with one of four tops, and what
// stands on their walls. Nothing calls this yet: the 3D buildings will, for each church.

namespace CityGrammar::Detail {

/// A church's tower from this height on, in metres, belongs to the church of an old town, which
/// differs from a village church.
inline constexpr double kTownChurchM = 20.0;
/// A church's tower from this height on, in metres, belongs to a church of the Gründerzeit.
inline constexpr double kGruenderzeitChurchM = 35.0;

/// What a church is made from: the outlines of its parts as Placement makes them, its tower's
/// height and top, its colours and the zero point.
struct Church {
    /// The tower: 4 grid points, counter-clockwise, a rectangle. Its shorter side is the side of
    /// the square tower that is made, in its middle.
    Ring mTower;
    /// The nave with its choir: grid points, counter-clockwise, 8 corners where two point inwards,
    /// and the line between those two divides the nave on the tower's side from the choir; or a
    /// convex outline without a choir. Its edges along the line between the inward corners lie on
    /// that line.
    Ring mNaveAndChoir;
    /// None, or the two arms, each a rectangle of 4 grid points, counter-clockwise, that face each
    /// other across the nave.
    std::vector<Ring> mArms;
    /// The height of the tower's walls, in metres, from the ground, as are all walls of a church.
    double mTowerHeightM = 0.0;
    /// The top of the tower.
    TowerTop mTop = TowerTop::SaddleRoof;
    /// The colours of its walls, its roof, and with mUpperRoofColour the top of its tower.
    BuildingLook mLook;
    /// The grid point the mesh's positions are measured from. Every point of the outlines lies
    /// within kBuildingReachGu of it, east and north.
    GridPoint mZero;
};

/// What a body of a church is.
enum class ChurchPart : std::uint8_t {
    /// The nave, with a gabled roof along the church.
    Nave,
    /// The choir, with a roof that falls on every side but the one at the nave.
    Choir,
    /// Both arms as one building through the nave, with a gabled roof across the church.
    Arms,
    /// The tower's walls and the roof on them: a gabled roof, a pyramid, or a hipped roof under an
    /// onion or a spire. Under a spire between four gables, a flat roof.
    Tower,
    /// The round form with 8 sides of an onion, or the spire.
    TowerTop,
    /// The four gables around a spire, with their roof.
    Gables,
    /// A small tower on a corner of the tower.
    CornerTower,
    /// The pane of an arched window.
    Window,
    /// The border around a window.
    WindowBorder,
    /// The door of the tower.
    Door,
    /// The border around the door.
    DoorBorder,
    /// A band round the tower.
    Band,
    /// A buttress on the side of the nave.
    Buttress,
    /// The cross on top of the tower.
    Cross,
};

/// One body of a church: a closed one or a flat face in front of a wall.
struct ChurchBody {
    /// What it is.
    ChurchPart mPart = ChurchPart::Nave;
    /// The body whose wall it stands on, for a window, a door, a buttress and their borders, and
    /// otherwise mPart.
    ChurchPart mOn = ChurchPart::Nave;
    /// Whether it is closed but at its bottom: every side of a triangle is the side of another one,
    /// the other way round, but the sides along its level bottom. Windows, doors and their borders
    /// are flat and not closed.
    bool mClosed = true;
    /// Its faces, with positions in metres from the church's zero point.
    std::vector<SolidFace> mFaces = {};
};

/// The bodies of `church` in `detail`, in the order of ChurchPart: what the church's parts and
/// sizes are and what stands on its walls, as the table of each says, by the height of its tower:
///
/// - Below kTownChurchM a village church, from there on that of an old town, and from
///   kGruenderzeitChurchM on one of the Gründerzeit. The nave's walls go up to 6, 11.5 and 14 m
///   for a tower of 14.5, 30 and 37 m, and to two fifths of the tower's height otherwise. Every
///   wall begins at the ground.
/// - The nave has a gabled roof along the church, of slope 1.15 in a village and 1.3 otherwise;
///   the choir walls four fifths as high and a roof of the same slope that falls on every side but
///   the one at the nave; the arms walls as high as the nave's and a gabled roof across the church,
///   1.15 times as steep. These three come from MakeBuildingMesh.
/// - "Along the church" is the direction from the tower to the nave, along a side of the tower.
///   With a, half the side of the tower, its top is a gabled roof along the church of slope 1.6 in
///   the roof's colour; a pyramid of 3.0 a in a village and 3.4 a otherwise; a hipped roof of slope
///   0.5 under an onion of 4.3 a; or a hipped roof of slope 0.9 under a spire of 4.4 a, and from
///   kGruenderzeitChurchM on of 5.2 a between four gables, without the hipped roof. The tops but
///   the gabled roof are in mUpperRoofColour, and so is the gables' roof.
/// - LevelOfDetail::Full has arched windows with borders, the door with its border, bands,
///   buttresses, corner towers and a cross; LevelOfDetail::Simpler only the panes and the door;
///   LevelOfDetail::WallsAndRoofs none of these. A window that comes nearer than 0.2 m to the
///   corner of its wall, one in the nave that an arm covers, or one too low for its arch to begin
///   above its bottom, is left out. A wall is cut into as many pieces as fit, up to
///   kFacadeRoundingGu too long.
///
/// Every closed body is closed but at its bottom, as ChurchBody says. Preconditions: the Church's
/// comments hold.
[[nodiscard]] std::vector<ChurchBody> MakeChurchBodies(const Church& church, LevelOfDetail detail);

/// The church's bodies, MakeChurchBodies, as one mesh, as MeshOfFaces makes it. The bodies may
/// reach into each other.
[[nodiscard]] FacadeMesh MakeChurch(const Church& church, LevelOfDetail detail);

/// The height of a nave's walls for a tower of `towerHeightM`, in metres: 6, 11.5 and 14 m for
/// towers of exactly 14.5, 30 and 37 m, and two fifths of the tower's height otherwise.
[[nodiscard]] double NaveWallsM(double towerHeightM) noexcept;

} // namespace CityGrammar::Detail
