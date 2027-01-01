#pragma once

#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Mesh.hpp>
#include <CityGrammar/Result.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// The 3D buildings joined into larger meshes for the app, which hands them to Godot a few at a
// time: the buildings of one District that stand in one square of the ground share a part, and
// each part knows which of its triangles belong to which building, so that a click finds it. It is
// a piece of section 2 of the spec for live editing and speed (#97). MakeBuildings of the public
// header Buildings.hpp hands the parts to a host.

namespace CityGrammar::Detail {

/// The side of the squares that the ground is cut into for the parts, in metres.
inline constexpr double kPartSquareM = 90.0;
/// The most bytes a part has, counted as its points (sizeof(MeshPoint) each) and its triangles
/// (three indices of 4 bytes each), unless it holds a single building.
inline constexpr std::uint64_t kMostPartBytes = 2'000'000;
/// The bytes of one point of a part, as kMostPartBytes counts them.
inline constexpr std::uint64_t kPointBytes = sizeof(MeshPoint);
/// The bytes of one triangle of a part, as kMostPartBytes counts them: three indices of 4 bytes.
inline constexpr std::uint64_t kTriangleBytes = 3 * sizeof(std::uint32_t);

/// The triangles of one building in one colour of a part.
struct BuildingTriangles {
    /// The building: the index in Layout::mFootprints of the first Footprint of its object, its
    /// Main Building (BuildingObject::mFootprints).
    std::uint32_t mBuilding = 0;
    /// Its triangles are mTriangles[mFirstTriangle] onwards, all of one colour.
    std::size_t mFirstTriangle = 0;
    std::size_t mTriangleCount = 0;
};

/// Buildings of one District that stand in one square, as one mesh.
struct PartOfBuildings {
    /// The index in Layout::mDistricts of the District of all its buildings.
    std::uint32_t mDistrict = 0;
    /// Its square, counted in squares of kPartSquareM east and north of the one whose south-west
    /// corner is the Centre.
    std::int64_t mSquareEast = 0;
    std::int64_t mSquareNorth = 0;
    /// Its zero point: the grid point on the ground in the middle of its square.
    GridPoint mZero = {};
    /// Its buildings, measured from mZero: x to the east, y up and z to the south. One part for
    /// each colour, in the order of Colours(); within one, the triangles of each building stand
    /// together, in the order of the objects.
    FacadeMesh mMesh = {};
    /// The triangles of each building in each colour, in the order of the triangles: they cover
    /// every triangle of mMesh exactly once, and none is empty.
    std::vector<BuildingTriangles> mRuns = {};
};

/// The size of `mesh` as kMostPartBytes counts it, in bytes: its points and triangles in parts.
[[nodiscard]] std::uint64_t PartBytesOf(const FacadeMesh& mesh) noexcept;

/// The buildings of `objects`, those of MakeBuildingObjects for `layout`, joined into parts:
///
/// - A part holds the objects of one District, that of the Lot of an object's first Footprint,
///   whose zero point lies in one square of kPartSquareM, along the axes and counted from the
///   Centre (Layout::mCentre). A zero point on the line between two squares belongs to the one
///   east or north of it.
/// - The objects of one District and square fill parts in their order, each up to kMostPartBytes;
///   an object that doesn't fit begins the next part. An object is never split, so one larger than
///   kMostPartBytes is a part by itself. An object without triangles is in no part.
/// - Each object's mesh is turned from its front (BuildingObject::mFacing) back to the east and
///   south, points and normals alike, and moved from its zero point to the part's.
/// - The parts come by District, then by square, from south to north and each row from west to
///   east, then in the order they were filled.
///
/// One task for each part, through RunTasks on `executor`, so the number of threads changes
/// nothing. When the host sets the flag `stop`, from any thread, the tasks that haven't begun skip
/// their work, and it returns ErrorCode::Stopped. Returns ErrorCode::NotEnoughMemory when there
/// isn't enough memory. Preconditions: `objects` were made from `layout`,
/// every index of the Layout names an element that exists, and it must not be called from inside a
/// task of `executor`.
[[nodiscard]] Result<std::vector<PartOfBuildings>>
MakePartsOfBuildings(const Layout& layout, std::span<const BuildingObject> objects,
                     Executor* executor, const std::atomic<bool>* stop = nullptr) noexcept;

/// The building of triangle `triangle` of `part`, as BuildingTriangles::mBuilding says. It searches
/// mRuns by halves, so it takes a time that grows only with the logarithm of their number.
/// Precondition: `triangle` indexes a triangle of part.mMesh.
[[nodiscard]] std::uint32_t BuildingOfTriangle(const PartOfBuildings& part,
                                               std::size_t triangle) noexcept;

/// The triangles of building `building` in `part`, one range for each of its colours, in the order
/// of the triangles; none when the part doesn't hold it.
[[nodiscard]] std::vector<BuildingTriangles> TrianglesOfBuilding(const PartOfBuildings& part,
                                                                 std::uint32_t building);

} // namespace CityGrammar::Detail
