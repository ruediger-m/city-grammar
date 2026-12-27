#pragma once

#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

// One building as a closed mesh of walls and a roof: outline, heights and roof type in, triangles
// out. No windows, facades or colours yet. Later code fills a Building from a Footprint, and picks
// colours and cuts facades by the kind of each piece.

namespace CityGrammar::Detail {

/// How far every point of a Building's mOutline may lie from its zero point, east and north: 2^21
/// grid units, 2048 m. Within it every point of the outline is exact as a `float`, and the roof's
/// nodes are within a quarter of a millimetre.
inline constexpr std::int64_t kBuildingReachGu = std::int64_t{1} << 21;

/// The roofs a building can have.
enum class RoofKind : std::uint8_t {
    /// Level at the eaves, with a parapet.
    Flat,
    /// Sloping faces between gables, along the ridge.
    Gabled,
    /// Every edge slopes, except shared walls.
    Hipped,
    /// MansardProfiles: steep, then nearly flat.
    Mansard,
    /// SteepToStreetProfiles: steep at the street and nearly flat behind.
    SteepToStreet,
};

/// What a mesh is made from: one building's outline, where each edge stands, its heights and its
/// roof.
struct Building {
    /// The outline: 3 to 12 grid points, counter-clockwise, without holes, as MakeStraightSkeleton
    /// takes it, spanning at most kBuildingSpanGu and each point within kBuildingReachGu of mZero,
    /// east and north. Edge i runs from point i to point i + 1.
    Ring mOutline;
    /// Where each edge stands, one per edge.
    std::vector<EdgeSide> mSides;
    /// Metres above the ground where the walls begin, below mEavesM. It may be below zero.
    double mWallBottomM = 0.0;
    /// Metres above the ground of the eaves, where the roof begins.
    double mEavesM = 3.0;
    /// The roof asked for.
    RoofKind mRoof = RoofKind::Flat;
    /// The slope of a gabled or hipped roof, a rise over a run, finite and above zero. Always
    /// given, because a roof that can't be made gives way to a simpler one, which may need it.
    double mSlope = 1.0;
    /// Metres of parapet above a flat roof, zero or more. Zero gives none.
    double mParapetM = 0.0;
    /// The grid point the mesh's positions are measured from, near the building.
    GridPoint mZero;
};

/// What a piece of a building's mesh is.
enum class PieceKind : std::uint8_t {
    /// A wall from the bottom to the eaves.
    WallBelowEaves,
    /// A wall above the eaves: a gable, or a shared wall that goes all the way up.
    WallAboveEaves,
    /// The upright part of a roof face, above the eaves and below its slope.
    Upright,
    /// The slope of a roof face above its upright part.
    FirstSlope,
    /// A roof face's second slope, from the height where its slope changes.
    SecondSlope,
    /// A flat roof, inside the parapet. It stands on no edge.
    FlatRoof,
    /// The parapet of a flat roof: its outer side, top or inner side.
    Parapet,
};

/// A point of a mesh, with its normal. Positions are metres from the building's zero point: x to
/// the east, y up, z to the south.
struct MeshPoint {
    std::array<float, 3> mPosition{};
    /// Of unit length, pointing out of the side that is seen: out of a building or a tree, or up
    /// from a flat area.
    std::array<float, 3> mNormal{};
};

/// One flat piece of a mesh: its own points, all with one normal, and its triangles.
struct MeshPiece {
    PieceKind mKind = PieceKind::WallBelowEaves;
    /// The outline edge it stands on, or nothing for a flat roof.
    std::optional<std::size_t> mEdge;
    /// Its points are mPoints[mFirstPoint] onwards.
    std::size_t mFirstPoint = 0;
    std::size_t mPointCount = 0;
    /// Its triangles are mTriangles[mFirstTriangle] onwards.
    std::size_t mFirstTriangle = 0;
    std::size_t mTriangleCount = 0;
};

/// A building as a mesh, closed except at the bottom of its walls: every side of a triangle is the
/// side of exactly one other triangle, the other way round, but those along the bottom of the
/// walls. There is no floor.
struct BuildingMesh {
    std::vector<MeshPoint> mPoints;
    /// Indices into mPoints, counter-clockwise as seen from outside.
    std::vector<std::array<std::uint32_t, 3>> mTriangles;
    /// The pieces, which share no points: walls below the eaves first, one per edge in its order,
    /// then the roof's.
    std::vector<MeshPiece> mPieces;
    /// The roof that was made: the one asked for, or a simpler one.
    RoofKind mRoof = RoofKind::Flat;
    /// Whether mRoof is a simpler roof, because the one asked for couldn't be made. The hipped roof
    /// that a building with three corners always gets isn't one.
    bool mIsSimplerRoof = false;
};

/// The roof's name, for the log: "flat", "gabled", "hipped", "mansard" or "steep to the street".
[[nodiscard]] const char* NameOf(RoofKind roof) noexcept;

/// The mesh of a building: a wall from the bottom to the eaves on every edge, and the roof above.
///
/// - A gabled roof slopes between gables along the ridge, as GabledSpeeds in Buildings/Gables.hpp
///   says.
/// - A hipped roof slopes on every edge but shared walls. On a building more than 17 m deep, as
///   RidgeOf measures it, its slope becomes 0.05 from 5.3 m above the eaves on.
/// - A mansard and a roof steep to the street follow MansardProfiles and SteepToStreetProfiles.
/// - A flat roof lies at the eaves inside a parapet 0.3 m thick, which follows the outline, on
///   shared walls too. It has none where its height is zero, or where the outline is too narrow,
///   so that the parapet's inner line would lose a corner or fall apart.
///
/// Shared walls go all the way up under every roof, and edges along one line count as one side
/// (SidesAlongLines). A building with three corners (CornersOf) always gets a hipped roof with a
/// slope of 0.65, unless a flat one is asked for. If the roof asked for can't be made, the building
/// gets the gabled one, then the hipped one, then the flat one, each unless it was the one asked
/// for, and mIsSimplerRoof says so. The flat roof can always be made.
///
/// Every flat piece has its own points and one normal, from the plane of the whole piece. Corners
/// that `float` can't tell apart become one point, and triangles left without an area go away.
/// It may run inside an executor task, so it logs nothing: whoever makes the meshes of many
/// buildings logs how many got a simpler roof. Precondition: the Building's comments hold.
[[nodiscard]] BuildingMesh MakeBuildingMesh(const Building& building);

} // namespace CityGrammar::Detail
