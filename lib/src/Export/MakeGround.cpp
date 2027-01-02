#include "Basics/Logging.hpp"
#include "Basics/NotEnoughMemory.hpp"
#include "Basics/RunTasks.hpp"
#include "Basics/Stop.hpp"
#include "Basics/WordHash.hpp"
#include "Export/HostMeshes.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Ground/Trees.hpp"
#include "Layout/Layout.hpp"
#include "Objects/GroundObjects.hpp"
#include "Objects/PartsOfGround.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "Settlement/SurroundingsAccess.hpp"

#include <CityGrammar/Buildings.hpp>
#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Ground.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/Surroundings.hpp>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace CityGrammar {

namespace {

using Detail::IsStopped;
using Detail::StoppedError;
using Detail::WordHash;

// The hash of every byte of `part` that GroupOfGround::mChanged compares.
std::uint64_t HashOfPart(const PartOfGround& part) noexcept {
    WordHash hash;
    hash.Add(part.mZero.mEast);
    hash.Add(part.mZero.mNorth);
    Detail::AddMesh(hash, part.mPoints, part.mTriangles, part.mColours);
    return hash.Value();
}

// The hash of every byte of `trees` that TreesOfSettlement::mChanged compares.
std::uint64_t HashOfTrees(const TreesOfSettlement& trees) noexcept {
    WordHash hash;
    hash.Add(trees.mZero.mEast);
    hash.Add(trees.mZero.mNorth);
    for (const TreeModelMesh& model : trees.mModels) {
        Detail::AddMesh(hash, model.mPoints, model.mTriangles, model.mColours);
    }
    hash.Add(static_cast<std::uint64_t>(trees.mTrees.size()));
    for (const TreeOfSettlement& tree : trees.mTrees) {
        hash.Add(tree.mPositionM[0]);
        hash.Add(tree.mPositionM[1]);
        hash.Add(tree.mPositionM[2]);
        hash.Add(tree.mCrownRadiusM);
        hash.Add(static_cast<std::uint64_t>(tree.mModel));
    }
    return hash.Value();
}

// The number of groups of the ground.
constexpr std::size_t kGroups = 5;

// The groups of `ground`: the ground, the walls on open land, the river, the railway and the
// Surroundings.
std::array<GroupOfGround*, kGroups> GroupsOf(GroundOfSettlement& ground) noexcept {
    return {&ground.mGround, &ground.mWalls, &ground.mRiver, &ground.mRailway,
            &ground.mSurroundings};
}

// The groups of `ground`, as GroupsOf above, to read.
std::array<const GroupOfGround*, kGroups> GroupsOf(const GroundOfSettlement& ground) noexcept {
    return {&ground.mGround, &ground.mWalls, &ground.mRiver, &ground.mRailway,
            &ground.mSurroundings};
}

// `mesh` for the host, measured from `zero`, its points and triangles moved over, not copied.
PartOfGround PublicPart(Detail::FacadeMesh&& mesh, const Point& zero) {
    PartOfGround part;
    part.mZero = zero;
    part.mColours = Detail::ColourRunsOf(mesh.mParts);
    part.mPoints = std::move(mesh.mPoints);
    part.mTriangles = std::move(mesh.mTriangles);
    return part;
}

// The tree model `mesh` for the host, moved over.
TreeModelMesh PublicModel(Detail::FacadeMesh&& mesh) {
    TreeModelMesh model;
    model.mColours = Detail::ColourRunsOf(mesh.mParts);
    model.mPoints = std::move(mesh.mPoints);
    model.mTriangles = std::move(mesh.mTriangles);
    return model;
}

// Makes everything of a Settlement in 3D that isn't a building, one sub-step after the other.
class GroundMaker {
public:
    GroundMaker(Executor* executor, LogSink* logSink, ProgressRef progress,
                const std::atomic<bool>* stop) noexcept
        : mExecutor(executor), mLogSink(logSink), mProgress(progress), mStop(stop) {}

    Result<GroundOfSettlement> Make(const Settlement& settlement, const GroundOfSettlement* last,
                                    const Detail::Surroundings* surroundings) {
        if (IsStopped(mStop)) {
            return Unexpected(StoppedError());
        }
        mProgress({.mStep = Step::Ground, .mShare = 0.0});
        if (IsStopped(mStop)) {
            return Unexpected(StoppedError());
        }
        const bool timed = Detail::Wants(mLogSink, LogLevel::Debug);
        const Detail::Stopwatch whole(timed || Detail::Wants(mLogSink, LogLevel::Info));
        const Detail::Layout& layout = Detail::SettlementAccess::LayoutOf(settlement);

        Detail::Stopwatch stopwatch(timed);
        Result<Detail::GroundObjects> madeObjects =
            Detail::MakeGroundObjects(layout, mExecutor, mLogSink, mStop, surroundings);
        // The host may have stopped the work after the meshes were made.
        if (IsStopped(mStop)) {
            return Unexpected(StoppedError());
        }
        if (!madeObjects.has_value()) {
            return Unexpected(std::move(madeObjects).error());
        }
        Detail::GroundObjects objects = std::move(madeObjects).value();
        const double madeMs = stopwatch.ElapsedMs();

        stopwatch = Detail::Stopwatch(timed);
        const Point zero{.mEast = Detail::GuToMetres(objects.mZero.mEast),
                         .mNorth = Detail::GuToMetres(objects.mZero.mNorth)};
        GroundOfSettlement made{.mGround = {},
                                .mWalls = {},
                                .mRiver = {},
                                .mRailway = {},
                                .mSurroundings = {},
                                .mTrees = {},
                                .mColours = Detail::MeshColours()};
        // Without Surroundings, their group is empty, as the river's is without a river.
        Detail::FacadeMesh noSurroundings;
        const std::array<GroupOfGround*, kGroups> groups = GroupsOf(made);
        const std::array<Detail::FacadeMesh*, kGroups> meshes = {
            &objects.mGround, &objects.mWalls, &objects.mRiver, &objects.mRailway,
            objects.mSurroundings.has_value() ? &*objects.mSurroundings : &noSurroundings};
        for (std::size_t g = 0; g < groups.size(); ++g) {
            for (Detail::FacadeMesh& part : Detail::CutIntoParts(std::move(*meshes.at(g)))) {
                groups.at(g)->mParts.push_back(PublicPart(std::move(part), zero));
            }
            // Cutting a large group takes a while.
            if (IsStopped(mStop)) {
                return Unexpected(StoppedError());
            }
        }
        made.mTrees.mZero = zero;
        for (std::size_t m = 0; m < objects.mTreeModels.size(); ++m) {
            made.mTrees.mModels.at(m) = PublicModel(std::move(objects.mTreeModels.at(m)));
        }
        made.mTrees.mTrees.reserve(objects.mTrees.size());
        for (const Detail::PlacedTree& tree : objects.mTrees) {
            made.mTrees.mTrees.push_back({.mPositionM = tree.mPositionM,
                                          .mCrownRadiusM = tree.mSize,
                                          .mModel = static_cast<std::uint32_t>(tree.mModel)});
        }
        objects = {};
        const double cutMs = stopwatch.ElapsedMs();

        stopwatch = Detail::Stopwatch(timed);
        Compare(made, last);
        if (IsStopped(mStop)) {
            return Unexpected(StoppedError());
        }
        const double comparedMs = stopwatch.ElapsedMs();

        std::size_t parts = 0;
        std::size_t changed = made.mTrees.mChanged ? 1U : 0U;
        for (const GroupOfGround* group : groups) {
            parts += group->mParts.size();
            changed += group->mChanged ? 1U : 0U;
        }
        Detail::Log(mLogSink, LogLevel::Debug, LogSource::Settlement,
                    "Making the ground took {:.1f} ms, cutting it into parts {:.1f} ms and "
                    "comparing them {:.1f} ms.",
                    madeMs, cutMs, comparedMs);
        mProgress({.mStep = Step::Ground, .mShare = 1.0});
        // The host may stop the work while it hears that the step has ended.
        if (IsStopped(mStop)) {
            return Unexpected(StoppedError());
        }
        Detail::Log(mLogSink, LogLevel::Info, LogSource::Settlement,
                    "Made the ground in {} parts and {} trees, {} of {} groups changed, in {:.0f} "
                    "ms.",
                    parts, made.mTrees.mTrees.size(), changed, kGroups + 1, whole.ElapsedMs());
        return made;
    }

private:
    // Sets the hash of each group of `made` and of its trees, one task for each part and one for
    // the trees, and whether each changed since `last`. Leaves the rest when the host stops the
    // work.
    void Compare(GroundOfSettlement& made, const GroundOfSettlement* last) {
        const std::array<GroupOfGround*, kGroups> groups = GroupsOf(made);
        std::vector<const PartOfGround*> parts;
        for (const GroupOfGround* group : groups) {
            for (const PartOfGround& part : group->mParts) {
                parts.push_back(&part);
            }
        }
        // The hashes of the parts, then that of the trees.
        std::vector<std::uint64_t> hashes(parts.size() + 1, 0);
        Detail::RunTasks(mExecutor, hashes.size(), [&](std::size_t i) {
            if (IsStopped(mStop)) {
                return;
            }
            hashes[i] = i < parts.size() ? HashOfPart(*parts[i]) : HashOfTrees(made.mTrees);
        });
        if (IsStopped(mStop)) {
            return;
        }
        const std::array<const GroupOfGround*, kGroups> before =
            last == nullptr ? std::array<const GroupOfGround*, kGroups>{} : GroupsOf(*last);
        std::size_t next = 0;
        for (std::size_t g = 0; g < groups.size(); ++g) {
            GroupOfGround& group = *groups.at(g);
            WordHash hash;
            hash.Add(static_cast<std::uint64_t>(group.mParts.size()));
            for (std::size_t p = 0; p < group.mParts.size(); ++p) {
                hash.Add(hashes[next + p]);
            }
            next += group.mParts.size();
            group.mHash = hash.Value();
            group.mChanged = before.at(g) == nullptr || before.at(g)->mHash != group.mHash;
        }
        made.mTrees.mHash = hashes.back();
        made.mTrees.mChanged = last == nullptr || last->mTrees.mHash != made.mTrees.mHash;
    }

    Executor* mExecutor;
    LogSink* mLogSink;
    ProgressRef mProgress;
    const std::atomic<bool>* mStop;
};

} // namespace

Result<GroundOfSettlement> MakeGround(const Settlement& settlement, Executor* executor,
                                      LogSink* logSink, const GroundOfSettlement* last,
                                      ProgressRef progress, const std::atomic<bool>* stop,
                                      const Surroundings* surroundings) noexcept {
    try {
        return GroundMaker(executor, logSink, progress, stop)
            .Make(settlement, last, Detail::SurroundingsAccess::Of(surroundings, settlement));
    } catch (...) {
        return Unexpected(Detail::NotEnoughMemory("make the ground"));
    }
}

} // namespace CityGrammar
