#pragma once

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// Bodies made of flat faces in metres, and the mesh they become: what a church and the turret of a
// town hall are built from, since their walls and roofs have forms of their own.

namespace CityGrammar::Detail {

/// A point in metres from a zero point: east, north and up.
struct SpacePoint {
    double mEast = 0.0;
    double mNorth = 0.0;
    double mUp = 0.0;
};

/// A point or a direction on the ground, in metres east and north.
struct GroundPoint {
    double mEast = 0.0;
    double mNorth = 0.0;
};

/// The dot product of two directions on the ground, in square metres for two in metres.
[[nodiscard]] double Dot(const GroundPoint& a, const GroundPoint& b) noexcept;

/// The direction from `b` to `a`.
[[nodiscard]] GroundPoint Minus(const GroundPoint& a, const GroundPoint& b) noexcept;

/// One flat face of a body, in one colour.
struct SolidFace {
    /// Its colour, an index in Colours().
    std::size_t mColour = 0;
    /// Its corners.
    std::vector<SpacePoint> mPoints;
    /// Indices into mPoints, counter-clockwise as seen from the side the face is seen from.
    std::vector<std::array<std::uint32_t, 3>> mTriangles;
};

/// A wall of a body seen from outside, as a frame: along it from its start, which is on the left,
/// up from the ground, and out in front of it.
struct BodyWall {
    /// Its start on the ground, in metres east and north of the zero point.
    GroundPoint mStart;
    /// Its direction, of unit length.
    GroundPoint mAlong;
    /// Its length in metres.
    double mLengthM = 0.0;

    /// The point `alongM` from the start, `upM` above the ground and `outM` in front of the wall.
    [[nodiscard]] SpacePoint At(double alongM, double upM, double outM) const noexcept;
};

/// The wall from `start` to `end`, in metres east and north, seen from the right of that line.
/// Precondition: the two differ.
[[nodiscard]] BodyWall WallBetween(GroundPoint start, GroundPoint end) noexcept;

/// A face of `colour` over the convex polygon `corners`, counter-clockwise as seen from outside,
/// cut into a fan of triangles from its first corner. Precondition: it has at least three corners
/// and an area.
[[nodiscard]] SolidFace ConvexFace(std::size_t colour, std::vector<SpacePoint> corners);

/// How many times as large the smallest triangle of the fan from another corner must be as that of
/// the fan from the first corner, for FlatFace to start from that other corner. The same face,
/// turned or moved, rounds a little differently, and should keep the order of its triangles.
inline constexpr double kBetterFanStart = 2.0;

/// A face of `colour` over the convex polygon `corners`, counter-clockwise as seen from outside,
/// as ConvexFace makes it, but without the corners that lie less than kLeastFaceSideM after the
/// corner kept before them, nor a last one that lies so near the first, and cut into a fan from the
/// corner whose fan has the largest smallest triangle, the first of equal ones, where that is more
/// than kBetterFanStart times as large as that of the fan from the first corner. Rounding to
/// `float` loses the direction of so short a side, and could turn over a triangle that cuts off a
/// corner lying almost on the line of its neighbours. Nothing when fewer than three corners are
/// left. Precondition: what is left has an area.
[[nodiscard]] std::optional<SolidFace> FlatFace(std::size_t colour,
                                                std::span<const SpacePoint> corners);

/// Adds the upright walls of `colour` from `bottomM` to `topM` metres above the ground on every
/// edge of `base`, a convex ring counter-clockwise as seen from above, to `faces`.
void AddWalls(std::size_t colour, std::span<const GroundPoint> base, double bottomM, double topM,
              std::vector<SolidFace>& faces);

/// Adds a roof of `colour` from every edge of `base`, at `upM` metres, up to `tip`: one triangle on
/// each edge, to `faces`. Precondition: `base` is a convex ring, counter-clockwise as seen from
/// above, and `tip` lies above its inside.
void AddPyramid(std::size_t colour, std::span<const GroundPoint> base, double upM,
                const SpacePoint& tip, std::vector<SolidFace>& faces);

/// Adds a box of `colour` to `faces`: on `wall`, from `leftM` to `rightM` along it, `bottomM` to
/// `topM` up and `backM` to `frontM` out, with every side but, without `withBottom`, its bottom.
void AddBox(std::size_t colour, const BodyWall& wall, const std::array<double, 2>& alongM,
            const std::array<double, 2>& upM, const std::array<double, 2>& outM, bool withBottom,
            std::vector<SolidFace>& faces);

/// A ring of a turned body: its radius to a corner and its height, in metres.
struct LatheRing {
    double mRadiusM = 0.0;
    double mUpM = 0.0;
};

/// Adds a body of `colour` with 8 sides around the upright line through `middle`, whose rings
/// `rings` give from the bottom up, to `faces`: a face between each two rings on each side, and
/// triangles to the last ring if its radius is 0. Four sides are parallel to `along`, a direction
/// of unit length. Its bottom stays open. Preconditions: the rings go up, only the last may have a
/// radius of 0, and two rings in a row don't have the same radius and height.
void AddLathe(std::size_t colour, const GroundPoint& middle, const GroundPoint& along,
              std::span<const LatheRing> rings, std::vector<SolidFace>& faces);

/// The faces of a building's mesh, the walls in `wallColour` and the roof in `roofColour`, with
/// its positions as SpacePoints.
[[nodiscard]] std::vector<SolidFace> FacesOf(const BuildingMesh& mesh, std::size_t wallColour,
                                             std::size_t roofColour);

/// The faces as one mesh: one part for each colour, in the order of Colours(), with the faces in
/// their order. Every face gets points of its own, with the normal of its plane, and positions of
/// x to the east, y up and z to the south. A face whose triangles have no area as `float`s gives
/// nothing.
[[nodiscard]] FacadeMesh MeshOfFaces(std::span<const SolidFace* const> faces);

/// The faces as one mesh, as MeshOfFaces of pointers to each of them makes it.
[[nodiscard]] FacadeMesh MeshOfFaces(std::span<const SolidFace> faces);

} // namespace CityGrammar::Detail
