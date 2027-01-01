#include "Objects/PartsOfBuildings.hpp"

#include "Basics/Assert.hpp"
#include "Basics/RunTasks.hpp"
#include "Basics/Stop.hpp"
#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The bytes of one triangle: three indices of 4 bytes.
constexpr std::uint64_t kTriangleBytes = 3 * sizeof(std::uint32_t);

// `value` divided by `divisor`, rounded down, so that each square holds its west and south line.
// Precondition: `divisor` is above 0.
std::int64_t FloorDivide(std::int64_t value, std::int64_t divisor) noexcept {
    const std::int64_t quotient = value / divisor;
    return (value % divisor != 0 && value < 0) ? quotient - 1 : quotient;
}

// The parts' place in their order and the objects they hold, before their meshes are made.
struct PlannedPart {
    std::uint32_t mDistrict = 0;
    std::int64_t mSquareEast = 0;
    std::int64_t mSquareNorth = 0;
    std::vector<std::size_t> mObjects = {};
};

// An object with triangles, with what decides its part.
struct Placed {
    std::uint32_t mDistrict = 0;
    std::int64_t mSquareEast = 0;
    std::int64_t mSquareNorth = 0;
    std::size_t mObject = 0;
};

// The parts that `objects` fill, as MakePartsOfBuildings orders them.
std::vector<PlannedPart> Plan(const Layout& layout, std::span<const BuildingObject> objects,
                              std::int64_t squareGu) {
    std::vector<Placed> placed;
    for (std::size_t i = 0; i < objects.size(); ++i) {
        const BuildingObject& object = objects[i];
        if (object.mMesh.mTriangles.empty()) {
            continue;
        }
        CITY_GRAMMAR_ASSERT(!object.mFootprints.empty() &&
                                object.mFootprints.front() < layout.mFootprints.size(),
                            "an object's first Footprint exists");
        const Footprint& first = layout.mFootprints[object.mFootprints.front()];
        placed.push_back(
            {.mDistrict = layout.mBlocks[layout.mLots[first.mLot].mBlock].mDistrict,
             .mSquareEast = FloorDivide(object.mZero.mEast - layout.mCentre.mEast, squareGu),
             .mSquareNorth = FloorDivide(object.mZero.mNorth - layout.mCentre.mNorth, squareGu),
             .mObject = i});
    }
    // The object's index breaks every tie, so the order is total.
    std::ranges::sort(placed, {}, [](const Placed& one) {
        return std::tuple(one.mDistrict, one.mSquareNorth, one.mSquareEast, one.mObject);
    });
    std::vector<PlannedPart> parts;
    std::uint64_t bytes = 0;
    for (std::size_t i = 0; i < placed.size(); ++i) {
        const Placed& one = placed[i];
        const std::uint64_t objectBytes = PartBytesOf(objects[one.mObject].mMesh);
        const bool sameSquare = i > 0 && placed[i - 1].mDistrict == one.mDistrict &&
                                placed[i - 1].mSquareEast == one.mSquareEast &&
                                placed[i - 1].mSquareNorth == one.mSquareNorth;
        if (!sameSquare || bytes + objectBytes > kMostPartBytes) {
            parts.push_back({.mDistrict = one.mDistrict,
                             .mSquareEast = one.mSquareEast,
                             .mSquareNorth = one.mSquareNorth,
                             .mObjects = {}});
            bytes = 0;
        }
        parts.back().mObjects.push_back(one.mObject);
        bytes += objectBytes;
    }
    return parts;
}

// The turn that takes a vector of an object, whose front looks along +z, back to x to the east
// and z to the south: the inverse of the turn that MakeBuildingObjects gives its mesh.
struct TurnBack {
    double mCos = 1.0;
    double mSin = 0.0;
};

TurnBack TurnBackOf(const GridVector& facing) noexcept {
    const auto east = static_cast<double>(facing.mEast);
    const auto north = static_cast<double>(facing.mNorth);
    const double length = std::sqrt((east * east) + (north * north));
    if (!(length > 0.0)) {
        return {};
    }
    return {.mCos = -north / length, .mSin = east / length};
}

// `vector` turned back by `turn`, then moved by `eastM` and `southM`.
std::array<float, 3> Turned(const TurnBack& turn, const std::array<float, 3>& vector, double eastM,
                            double southM) noexcept {
    const auto x = static_cast<double>(vector[0]);
    const auto z = static_cast<double>(vector[2]);
    return {static_cast<float>(eastM + ((x * turn.mCos) + (z * turn.mSin))), vector[1],
            static_cast<float>(southM + ((z * turn.mCos) - (x * turn.mSin)))};
}

// The part of the objects `planned`.
PartOfBuildings MakePart(const PlannedPart& planned, std::span<const BuildingObject> objects,
                         const GridPoint& zero) {
    PartOfBuildings part{.mDistrict = planned.mDistrict,
                         .mSquareEast = planned.mSquareEast,
                         .mSquareNorth = planned.mSquareNorth,
                         .mZero = zero,
                         .mMesh = {},
                         .mRuns = {}};
    std::vector<std::size_t> colours;
    std::size_t points = 0;
    std::size_t triangles = 0;
    for (const std::size_t i : planned.mObjects) {
        for (const FacadePart& one : objects[i].mMesh.mParts) {
            colours.push_back(one.mColour);
            points += one.mPointCount;
            triangles += one.mTriangleCount;
        }
    }
    std::ranges::sort(colours);
    const auto [last, end] = std::ranges::unique(colours);
    colours.erase(last, end);
    part.mMesh.mPoints.reserve(points);
    part.mMesh.mTriangles.reserve(triangles);
    std::vector<TurnBack> turns;
    for (const std::size_t i : planned.mObjects) {
        turns.push_back(TurnBackOf(objects[i].mFacing));
    }
    for (const std::size_t colour : colours) {
        FacadePart joined{.mColour = colour,
                          .mFirstPoint = part.mMesh.mPoints.size(),
                          .mPointCount = 0,
                          .mFirstTriangle = part.mMesh.mTriangles.size(),
                          .mTriangleCount = 0};
        for (std::size_t n = 0; n < planned.mObjects.size(); ++n) {
            const BuildingObject& object = objects[planned.mObjects[n]];
            const auto found = std::ranges::find(object.mMesh.mParts, colour, &FacadePart::mColour);
            if (found == object.mMesh.mParts.end() || found->mTriangleCount == 0) {
                continue;
            }
            const double eastM = GuToMetres(object.mZero.mEast - zero.mEast);
            const double southM = -GuToMetres(object.mZero.mNorth - zero.mNorth);
            const auto offset = static_cast<std::uint32_t>(part.mMesh.mPoints.size());
            for (std::size_t p = found->mFirstPoint; p < found->mFirstPoint + found->mPointCount;
                 ++p) {
                const MeshPoint& point = object.mMesh.mPoints[p];
                part.mMesh.mPoints.push_back(
                    {.mPosition = Turned(turns[n], point.mPosition, eastM, southM),
                     .mNormal = Turned(turns[n], point.mNormal, 0.0, 0.0)});
            }
            const std::size_t firstTriangle = part.mMesh.mTriangles.size();
            for (std::size_t t = found->mFirstTriangle;
                 t < found->mFirstTriangle + found->mTriangleCount; ++t) {
                std::array<std::uint32_t, 3> triangle = object.mMesh.mTriangles[t];
                for (std::uint32_t& index : triangle) {
                    CITY_GRAMMAR_ASSERT(index >= found->mFirstPoint &&
                                            index < found->mFirstPoint + found->mPointCount,
                                        "a triangle uses the points of its colour");
                    index = index - static_cast<std::uint32_t>(found->mFirstPoint) + offset;
                }
                part.mMesh.mTriangles.push_back(triangle);
            }
            part.mRuns.push_back({.mBuilding = object.mFootprints.front(),
                                  .mFirstTriangle = firstTriangle,
                                  .mTriangleCount = found->mTriangleCount});
        }
        joined.mPointCount = part.mMesh.mPoints.size() - joined.mFirstPoint;
        joined.mTriangleCount = part.mMesh.mTriangles.size() - joined.mFirstTriangle;
        if (joined.mTriangleCount > 0) {
            part.mMesh.mParts.push_back(joined);
        } else {
            part.mMesh.mPoints.resize(joined.mFirstPoint);
        }
    }
    return part;
}

// The error when there isn't enough memory, as MakeBuildings has it.
Error NotEnoughMemory() {
    return Error{.mCode = ErrorCode::FileWriteFailed,
                 .mMessage = "There was not enough memory to join the buildings into parts"};
}

// Joins `objects` as MakePartsOfBuildings says, but throws when there isn't enough memory outside
// its tasks.
Result<std::vector<PartOfBuildings>> JoinObjects(const Layout& layout,
                                                 std::span<const BuildingObject> objects,
                                                 Executor* executor,
                                                 const std::atomic<bool>* stop) {
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    // 90 m are a whole and even number of grid units, so the middle of a square is on the grid.
    const std::int64_t squareGu = MetresToGu(kPartSquareM);
    const std::vector<PlannedPart> planned = Plan(layout, objects, squareGu);
    std::vector<std::optional<PartOfBuildings>> made(planned.size());
    const bool enoughMemory = TryTasks(executor, planned.size(), [&](std::size_t task) {
        if (IsStopped(stop)) {
            return;
        }
        const PlannedPart& one = planned[task];
        const GridPoint zero{
            .mEast = layout.mCentre.mEast + (one.mSquareEast * squareGu) + (squareGu / 2),
            .mNorth = layout.mCentre.mNorth + (one.mSquareNorth * squareGu) + (squareGu / 2)};
        made[task] = MakePart(one, objects, zero);
    });
    // Tasks that saw the flag made nothing.
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    if (!enoughMemory) {
        return Unexpected(NotEnoughMemory());
    }
    std::vector<PartOfBuildings> parts;
    parts.reserve(made.size());
    for (std::optional<PartOfBuildings>& one : made) {
        CITY_GRAMMAR_ASSERT(one.has_value(), "every task ran");
        parts.push_back(std::move(*one));
    }
    return parts;
}

} // namespace

std::uint64_t PartBytesOf(const FacadeMesh& mesh) noexcept {
    std::uint64_t bytes = 0;
    for (const FacadePart& part : mesh.mParts) {
        bytes += (static_cast<std::uint64_t>(part.mPointCount) * sizeof(MeshPoint)) +
                 (static_cast<std::uint64_t>(part.mTriangleCount) * kTriangleBytes);
    }
    return bytes;
}

Result<std::vector<PartOfBuildings>> MakePartsOfBuildings(const Layout& layout,
                                                          std::span<const BuildingObject> objects,
                                                          Executor* executor,
                                                          const std::atomic<bool>* stop) noexcept {
    try {
        return JoinObjects(layout, objects, executor, stop);
    } catch (...) {
        return Unexpected(NotEnoughMemory());
    }
}

std::uint32_t BuildingOfTriangle(const PartOfBuildings& part, std::size_t triangle) noexcept {
    CITY_GRAMMAR_ASSERT(triangle < part.mMesh.mTriangles.size(), "the triangle exists");
    // The last run that begins at or before the triangle holds it.
    const auto after =
        std::ranges::upper_bound(part.mRuns, triangle, {}, &BuildingTriangles::mFirstTriangle);
    CITY_GRAMMAR_ASSERT(after != part.mRuns.begin(), "the runs cover every triangle");
    return std::prev(after)->mBuilding;
}

std::vector<BuildingTriangles> TrianglesOfBuilding(const PartOfBuildings& part,
                                                   std::uint32_t building) {
    std::vector<BuildingTriangles> runs;
    for (const BuildingTriangles& run : part.mRuns) {
        if (run.mBuilding == building) {
            runs.push_back(run);
        }
    }
    return runs;
}

} // namespace CityGrammar::Detail
