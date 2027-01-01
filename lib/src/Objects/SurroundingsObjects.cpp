#include "Objects/SurroundingsObjects.hpp"

#include "Basics/Assert.hpp"
#include "Basics/NotEnoughMemory.hpp"
#include "Basics/RunTasks.hpp"
#include "Basics/Stop.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Predicates.hpp"
#include "Ground/FlatArea.hpp"
#include "Ground/GroundMesh.hpp"
#include "Layout/Surroundings.hpp"
#include "Objects/AreaPieces.hpp"
#include "Objects/GroundObjects.hpp"
#include "Objects/MeshParts.hpp"
#include "Rules/Colours.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// What MakeSurroundingsObjects does, for the error when memory runs out.
constexpr std::string_view kMakeSurroundings = "make the Surroundings";

// The strengths above which a place takes the first, second and third grey; up to the last of
// them it takes the fourth, from the spec.
constexpr std::array<double, kSurroundingsGreys - 1> kGreyAbove = {0.75, 0.5, 0.25};

// The greys, from the nearest to the palest, as indices in Colours().
std::array<std::size_t, kSurroundingsGreys> Greys() noexcept {
    return {ColourIndex("surroundings_1"), ColourIndex("surroundings_2"),
            ColourIndex("surroundings_3"), ColourIndex("surroundings_4")};
}

// What one task makes: a flat area, or a box.
struct SurroundingsTask {
    // The land of a flat area, or the outline of a box.
    std::span<const Ring> mArea;
    // The height of a flat area, or how high a box is.
    double mUpM = 0.0;
    std::size_t mColour = 0;
    bool mBox = false;
};

// What one task has made, and how many of its pieces it left out.
struct TaskMeshes {
    std::vector<GroundMesh> mPieces;
    std::size_t mLeftOut = 0;
};

// A point of the ground in metres from `zero`, at `upM`: x to the east, y up and z to the south.
// Within kFlatAreaReachGu each value is exact as a `float`, as MakeFlatAreaMesh's are, so a wall
// and the top share their corners exactly.
std::array<float, 3> PositionOf(const GridPoint& point, const GridPoint& zero, float upM) noexcept {
    return {static_cast<float>(GuToMetres(point.mEast - zero.mEast)), upM,
            static_cast<float>(GuToMetres(zero.mNorth - point.mNorth))};
}

// `outline` without points that repeat the one before or lie on the line between their neighbours,
// decided exactly.
Ring Simplified(const Ring& outline) {
    Ring points;
    for (const GridPoint& point : outline) {
        if (points.empty() || points.back() != point) {
            points.push_back(point);
        }
    }
    while (points.size() > 1 && points.front() == points.back()) {
        points.pop_back();
    }
    bool changed = true;
    while (changed && points.size() >= 3) {
        changed = false;
        for (std::size_t i = 0; i < points.size(); ++i) {
            const GridPoint& before = points[(i + points.size() - 1) % points.size()];
            const GridPoint& after = points[(i + 1) % points.size()];
            if (Orientation(before, points[i], after) == 0) {
                points.erase(points.begin() + static_cast<std::ptrdiff_t>(i));
                changed = true;
                break;
            }
        }
    }
    return points;
}

// The meshes of one task, with `without` the land that its flat areas leave out and its boxes
// keep clear of.
TaskMeshes MeshesOf(const SurroundingsTask& task, const BoundedRings& without,
                    const GridPoint& zero) {
    TaskMeshes meshes;
    std::vector<GridPoint> points;
    for (const Ring& ring : task.mArea) {
        points.insert(points.end(), ring.begin(), ring.end());
    }
    const Rings near = without.Near(BoundsOf(points));
    if (task.mBox) {
        if (!near.empty()) {
            const std::optional<Rings> overlap =
                Boolean(BooleanOperation::Intersection, task.mArea, near);
            if (!overlap.has_value() || !overlap->empty()) {
                return meshes;
            }
        }
        if (std::optional<GroundMesh> box = MakeBoxMesh(task.mArea.front(), task.mUpM, zero)) {
            meshes.mPieces.push_back(std::move(*box));
        } else {
            ++meshes.mLeftOut;
        }
        return meshes;
    }
    const auto add = [&](std::span<const Ring> piece) {
        if (std::optional<GroundMesh> mesh = MakeFlatAreaMesh(piece, task.mUpM, zero)) {
            meshes.mPieces.push_back(std::move(*mesh));
        } else {
            ++meshes.mLeftOut;
        }
    };
    if (near.empty()) {
        add(task.mArea);
        return meshes;
    }
    const std::optional<std::vector<Rings>> pieces =
        PiecesOf(BooleanOperation::Difference, task.mArea, near);
    if (!pieces.has_value()) {
        ++meshes.mLeftOut;
        return meshes;
    }
    for (const Rings& piece : *pieces) {
        add(piece);
    }
    return meshes;
}

} // namespace

double BoxHighM(std::int32_t storeys) noexcept {
    return (kSurroundingsStoreyM * static_cast<double>(storeys)) + kSurroundingsRoofM;
}

std::size_t GreyOf(double strength) noexcept {
    const std::array<std::size_t, kSurroundingsGreys> greys = Greys();
    for (std::size_t i = 0; i < kGreyAbove.size(); ++i) {
        if (strength > kGreyAbove.at(i)) {
            return greys.at(i);
        }
    }
    return greys.back();
}

std::size_t PalerGrey(std::size_t grey) noexcept {
    const std::array<std::size_t, kSurroundingsGreys> greys = Greys();
    CITY_GRAMMAR_ASSERT(std::ranges::find(greys, grey) != greys.end(),
                        "the colour is a grey of the Surroundings");
    for (std::size_t i = 0; i + 1 < greys.size(); ++i) {
        if (greys.at(i) == grey) {
            return greys.at(i + 1);
        }
    }
    return greys.back();
}

std::optional<GroundMesh> MakeBoxMesh(const Ring& outline, double highM, const GridPoint& zero) {
    const Ring points = Simplified(outline);
    if (points.size() < 3) {
        return std::nullopt;
    }
    std::optional<GroundMesh> mesh = MakeFlatAreaMesh(std::span(&points, 1), highM, zero);
    if (!mesh.has_value()) {
        return std::nullopt;
    }
    const auto high = static_cast<float>(highM);
    for (std::size_t i = 0; i < points.size(); ++i) {
        const GridPoint& from = points[i];
        const GridPoint& to = points[(i + 1) % points.size()];
        const double east = GuToMetres(to.mEast - from.mEast);
        const double north = GuToMetres(to.mNorth - from.mNorth);
        const double lengthM = std::sqrt((east * east) + (north * north));
        // Out of a counter-clockwise outline is to the right of each side: east and north turned
        // clockwise, and north is minus z.
        const std::array<float, 3> normal{static_cast<float>(north / lengthM), 0.0F,
                                          static_cast<float>(east / lengthM)};
        const auto first = static_cast<std::uint32_t>(mesh->mPoints.size());
        for (const std::array<float, 3>& position :
             {PositionOf(from, zero, 0.0F), PositionOf(to, zero, 0.0F), PositionOf(to, zero, high),
              PositionOf(from, zero, high)}) {
            mesh->mPoints.push_back({.mPosition = position, .mNormal = normal});
        }
        mesh->mTriangles.push_back({first, first + 1, first + 2});
        mesh->mTriangles.push_back({first, first + 2, first + 3});
    }
    return mesh;
}

namespace {

// Makes the Surroundings in 3D as MakeSurroundingsObjects says, but throws when there isn't enough
// memory outside its tasks.
Result<SurroundingsObjects> MakeObjects(const Layout& layout, const Surroundings& surroundings,
                                        std::span<const Ring> without, const GridPoint& zero,
                                        Executor* executor, const std::atomic<bool>* stop) {
    SurroundingsObjects objects;
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    const SurroundingsStrengths strengths = StrengthsOf(layout, surroundings);
    const std::vector<double>& blockStrengths = strengths.mStrengthOfEachBlock;
    const std::vector<double>& buildingStrengths = strengths.mStrengthOfEachBuilding;

    // The land of the streets, cut where the grey changes, up to where the strength is 0.
    std::vector<double> cutsM;
    for (const double above : kGreyAbove) {
        cutsM.push_back(DistanceOfStrengthM(above));
    }
    cutsM.push_back(DistanceOfStrengthM(0.0));
    std::vector<DistancePiece> streetPieces;
    if (std::optional<Rings> streetLand = SurroundingsStreetLand(layout, surroundings)) {
        if (std::optional<std::vector<DistancePiece>> pieces =
                CutByDistance(layout, *streetLand, cutsM, stop)) {
            streetPieces = std::move(*pieces);
        } else {
            objects.mStreetsFailed = true;
        }
    } else {
        objects.mStreetsFailed = true;
    }
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }

    std::vector<SurroundingsTask> tasks;
    for (std::size_t i = 0; i < surroundings.mBlocks.size(); ++i) {
        if (blockStrengths[i] > 0.0 && !surroundings.mBlocks[i].mArea.empty()) {
            tasks.push_back({.mArea = surroundings.mBlocks[i].mArea,
                             .mUpM = kBlocksUpM,
                             .mColour = GreyOf(blockStrengths[i])});
        }
    }
    for (const DistancePiece& piece : streetPieces) {
        // Each piece lies between two cuts where the grey changes, so its middle has its grey.
        const std::size_t grey = GreyOf(StrengthInMiddleOf(piece));
        tasks.push_back({.mArea = piece.mLand, .mUpM = kStreetsUpM, .mColour = PalerGrey(grey)});
    }
    for (std::size_t i = 0; i < surroundings.mBuildings.size(); ++i) {
        if (buildingStrengths[i] > 0.0) {
            const SurroundingsBuilding& building = surroundings.mBuildings[i];
            tasks.push_back({.mArea = std::span(&building.mOutline, 1),
                             .mUpM = BoxHighM(building.mStoreys),
                             .mColour = GreyOf(buildingStrengths[i]),
                             .mBox = true});
        }
    }

    const BoundedRings withoutRings(Rings(without.begin(), without.end()));
    std::vector<TaskMeshes> meshes(tasks.size());
    const bool enoughMemory = TryTasks(executor, tasks.size(), [&](std::size_t task) {
        if (IsStopped(stop)) {
            return;
        }
        meshes[task] = MeshesOf(tasks[task], withoutRings, zero);
    });
    // Tasks that saw the flag made nothing.
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    if (!enoughMemory) {
        return Unexpected(NotEnoughMemory(kMakeSurroundings));
    }

    // One part for each grey, in the order of Colours(), and within it the order of the tasks.
    std::vector<std::size_t> order(tasks.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_sort(order, {}, [&](std::size_t i) { return tasks[i].mColour; });
    for (const std::size_t i : order) {
        for (const GroundMesh& mesh : meshes[i].mPieces) {
            AddTo(objects.mMesh, mesh, tasks[i].mColour);
        }
        objects.mLeftOut += meshes[i].mLeftOut;
    }
    return objects;
}

} // namespace

Result<SurroundingsObjects> MakeSurroundingsObjects(const Layout& layout,
                                                    const Surroundings& surroundings,
                                                    std::span<const Ring> without,
                                                    const GridPoint& zero, Executor* executor,
                                                    const std::atomic<bool>* stop) noexcept {
    try {
        return MakeObjects(layout, surroundings, without, zero, executor, stop);
    } catch (...) {
        return Unexpected(NotEnoughMemory(kMakeSurroundings));
    }
}

} // namespace CityGrammar::Detail
