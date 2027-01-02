#include "Export/Glb.hpp"
#include "Geometry/Clipper.hpp"
#include "Objects/GroundObjects.hpp"
#include "Objects/SurroundingsObjects.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/FailingHeap.hpp"
#include "unit/Growth/LinesVillages.hpp"
#include "unit/Objects/GroundChecks.hpp"
#include "unit/Settlement/HostSettlements.hpp"
#include "unit/Surroundings/SurroundingsLayouts.hpp"

#include <CityGrammar/Buildings.hpp>
#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Export.hpp>
#include <CityGrammar/Ground.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>
#include <CityGrammar/Surroundings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// What a host gets when memory runs out while the 3D buildings or the ground are made, or a file is
// encoded, or the Surroundings are kept: the error ErrorCode::NotEnoughMemory, and never the end of
// its program, nor a ground with land left out (#325, #358, #362, #377, #400).

using CityGrammar::BuildingsOfSettlement;
using CityGrammar::BuildingTriangles;
using CityGrammar::DistrictBuildings;
using CityGrammar::ErrorCode;
using CityGrammar::Executor;
using CityGrammar::GlbDetail;
using CityGrammar::GroundOfSettlement;
using CityGrammar::MakeBuildings;
using CityGrammar::MakeGround;
using CityGrammar::OriginValue;
using CityGrammar::PartOfBuildings;
using CityGrammar::PlanImage;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::TaskRef;
using CityGrammar::ThreadPool;
using CityGrammar::TrianglesOfBuilding;
using CityGrammar::Testing::FailAllocation;
using CityGrammar::Testing::StopFailing;

namespace {

// More blocks than are ever asked for, so that none fails.
constexpr std::size_t kNone = std::numeric_limits<std::size_t>::max();

// Passes its batches on to another executor, or runs them on the calling thread, and has block
// `failing` fail, counted from the start of the first batch.
class FailingExecutor final : public Executor {
public:
    explicit FailingExecutor(std::size_t failing, Executor* executor = nullptr) noexcept
        : mFailing(failing), mExecutor(executor) {}

    void Run(std::size_t taskCount, TaskRef task) noexcept override {
        if (!mStarted) {
            mStarted = true;
            FailAllocation(mFailing);
        }
        if (mExecutor != nullptr) {
            mExecutor->Run(taskCount, task);
            return;
        }
        for (std::size_t index = 0; index < taskCount; ++index) {
            task(index);
        }
    }

private:
    std::size_t mFailing;
    Executor* mExecutor;
    bool mStarted = false;
};

// A small village, and one whose church has a tower and side wings.
std::vector<std::shared_ptr<const Settlement>> SmallSettlements() {
    return {HostSettlements::Make(30, "village"), HostSettlements::Make(80, "grown_town")};
}

// The numbers of the blocks that a test has fail, out of `count`: about `spread` all over them,
// and each of the last `last`, when the parts are joined, moved and compared.
std::vector<std::size_t> Failing(std::size_t count, std::size_t spread, std::size_t last) {
    std::vector<std::size_t> failing;
    const std::size_t step = std::max<std::size_t>(count / spread, 1);
    for (std::size_t number = 0; number < count; number += step) {
        failing.push_back(number);
    }
    for (std::size_t number = count - std::min(count, last); number < count; ++number) {
        failing.push_back(number);
    }
    return failing;
}

TEST(NotEnoughMemory, MakeBuildingsReturnsAnErrorWhereverMemoryRunsOut) {
    for (const std::shared_ptr<const Settlement>& settlement : SmallSettlements()) {
        ASSERT_NE(settlement, nullptr);
        // A last result in another level of detail, after which every building is made, and one
        // in the same, after which every District is taken over (#385).
        for (const GlbDetail lastDetail : {GlbDetail::Simpler, GlbDetail::Full}) {
            SCOPED_TRACE(static_cast<int>(lastDetail));
            const Result<BuildingsOfSettlement> last =
                MakeBuildings(*settlement, lastDetail, nullptr, nullptr);
            ASSERT_TRUE(last.has_value());
            FailingExecutor counting(kNone);
            const Result<BuildingsOfSettlement> first =
                MakeBuildings(*settlement, GlbDetail::Full, &counting, nullptr, &last.value());
            const std::size_t count = StopFailing();
            ASSERT_TRUE(first.has_value());
            ASSERT_GT(count, lastDetail == GlbDetail::Full ? 100U : 1000U);

            for (const std::size_t number : Failing(count, 20, 30)) {
                SCOPED_TRACE(number);
                FailingExecutor failing(number);
                const Result<BuildingsOfSettlement> made =
                    MakeBuildings(*settlement, GlbDetail::Full, &failing, nullptr, &last.value());
                // Nothing else takes memory meanwhile, so the block was asked for.
                ASSERT_GT(StopFailing(), number);
                ASSERT_FALSE(made.has_value());
                EXPECT_EQ(made.error().mCode, ErrorCode::NotEnoughMemory);
                EXPECT_TRUE(made.error().mMessage.starts_with("There was not enough memory"));
            }

            // With enough memory again, it makes them as before.
            const Result<BuildingsOfSettlement> again =
                MakeBuildings(*settlement, GlbDetail::Full, nullptr, nullptr, &first.value());
            ASSERT_TRUE(again.has_value());
            EXPECT_TRUE(std::ranges::none_of(again->mDistricts, &DistrictBuildings::mChanged));
        }
    }
}

TEST(NotEnoughMemory, MakeBuildingsReturnsAnErrorWhenItRunsOutAtOnce) {
    const std::shared_ptr<const Settlement> settlement = HostSettlements::Make(30, "village");
    ASSERT_NE(settlement, nullptr);
    FailAllocation(0);
    const Result<BuildingsOfSettlement> made =
        MakeBuildings(*settlement, GlbDetail::Simpler, nullptr, nullptr);
    EXPECT_GT(StopFailing(), 0U);
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error().mCode, ErrorCode::NotEnoughMemory);
}

TEST(NotEnoughMemory, MakeBuildingsReturnsAnErrorOnSeveralThreads) {
    const std::shared_ptr<const Settlement> settlement = HostSettlements::Make(30, "village");
    ASSERT_NE(settlement, nullptr);
    ThreadPool pool(4);
    for (const std::size_t number : {std::size_t{0}, std::size_t{100}, std::size_t{1000}}) {
        SCOPED_TRACE(number);
        FailingExecutor failing(number, &pool);
        const Result<BuildingsOfSettlement> made =
            MakeBuildings(*settlement, GlbDetail::Full, &failing, nullptr);
        EXPECT_GT(StopFailing(), number);
        ASSERT_FALSE(made.has_value());
        EXPECT_EQ(made.error().mCode, ErrorCode::NotEnoughMemory);
    }
}

TEST(NotEnoughMemory, TrianglesOfBuildingReturnsAnErrorWhenItHasNoMemoryForTheList) {
    PartOfBuildings part;
    part.mBuildings = {{.mBuilding = 4, .mFirstTriangle = 0, .mTriangleCount = 2},
                       {.mBuilding = 9, .mFirstTriangle = 2, .mTriangleCount = 1}};
    FailAllocation(0);
    const Result<std::vector<BuildingTriangles>> runs = TrianglesOfBuilding(part, 9);
    EXPECT_GT(StopFailing(), 0U);
    ASSERT_FALSE(runs.has_value());
    EXPECT_EQ(runs.error().mCode, ErrorCode::NotEnoughMemory);
    EXPECT_TRUE(runs.error().mMessage.starts_with("There was not enough memory"));

    // With enough memory again, it finds them.
    const Result<std::vector<BuildingTriangles>> again = TrianglesOfBuilding(part, 9);
    ASSERT_TRUE(again.has_value());
    EXPECT_EQ(*again, std::vector<BuildingTriangles>{part.mBuildings[1]});
}

TEST(NotEnoughMemory, MakeGlbReturnsAnErrorWhileItMakesTheBuildings) {
    const std::shared_ptr<const Settlement> settlement = HostSettlements::Make(30, "village");
    ASSERT_NE(settlement, nullptr);
    for (const std::size_t number : {std::size_t{0}, std::size_t{100}, std::size_t{1000}}) {
        SCOPED_TRACE(number);
        FailingExecutor failing(number);
        const Result<std::vector<std::uint8_t>> made =
            CityGrammar::MakeGlb(*settlement, {.mDetail = GlbDetail::Full}, &failing, nullptr);
        EXPECT_GT(StopFailing(), number);
        ASSERT_FALSE(made.has_value());
        EXPECT_EQ(made.error().mCode, ErrorCode::NotEnoughMemory);
    }
}

// The groups of `made` that MakeGround found changed since the `last` it was given, by name: empty
// when every group and the trees are as they were, hash for hash.
std::string ChangedGroups(const GroundOfSettlement& made) {
    std::string changed;
    for (const auto& [name, group] :
         std::initializer_list<std::pair<const char*, bool>>{{"ground ", made.mGround.mChanged},
                                                             {"walls ", made.mWalls.mChanged},
                                                             {"river ", made.mRiver.mChanged},
                                                             {"railway ", made.mRailway.mChanged},
                                                             {"trees ", made.mTrees.mChanged}}) {
        if (group) {
            changed += name;
        }
    }
    return changed;
}

// The numbers of the blocks that a test of the ground has fail, out of `count`, of which the first
// `beforeTasks` are asked for before the first batch of tasks: about `spread` all over them, as
// Failing gives them, and as many again among those before the batch, when Clipper2 works out the
// land of the streets, the footpaths, the river and the railway.
std::vector<std::size_t> FailingInGround(std::size_t count, std::size_t beforeTasks,
                                         std::size_t spread) {
    std::vector<std::size_t> failing = Failing(count, spread, 10);
    for (const std::size_t number : Failing(beforeTasks, spread, 0)) {
        failing.push_back(number);
    }
    std::ranges::sort(failing);
    const auto [first, last] = std::ranges::unique(failing);
    failing.erase(first, last);
    return failing;
}

// Runs its batches on the calling thread, and counts the blocks until its first batch begins.
class CountingExecutor final : public Executor {
public:
    void Run(std::size_t taskCount, TaskRef task) noexcept override {
        if (!mBeforeTasks.has_value()) {
            // Counting goes on, from 0 again.
            mBeforeTasks = StopFailing();
            FailAllocation(kNone);
        }
        for (std::size_t index = 0; index < taskCount; ++index) {
            task(index);
        }
    }

    // How many blocks were asked for before the first batch, or nothing when there was none.
    [[nodiscard]] std::optional<std::size_t> BeforeTasks() const noexcept { return mBeforeTasks; }

private:
    std::optional<std::size_t> mBeforeTasks;
};

// The village of 150 with a river and a railway that the tests of the lines draw, as a Settlement
// with the Rule Files of a village. Its last Phase is of a big city, so the river has a quay and
// the railway an embankment. A Settlement with a railway can't be made through MakeSettlement yet.
std::shared_ptr<const Settlement> VillageWithLines() {
    std::optional<CityGrammar::Detail::Layout> layout = LinesVillages::VillageWithLines("big_city");
    const std::shared_ptr<const Settlement> village = HostSettlements::Make(30, "village");
    if (!layout.has_value() || village == nullptr || !layout->mRiver.has_value() ||
        !layout->mRailway.has_value()) {
        return nullptr;
    }
    return std::make_shared<const Settlement>(CityGrammar::Detail::SettlementAccess::Make(
        std::move(*layout), CityGrammar::Detail::SettlementAccess::OriginOf(*village)));
}

TEST(NotEnoughMemory, MakeGroundReturnsAnErrorWhereverMemoryRunsOut) {
    const std::shared_ptr<const Settlement> settlement = VillageWithLines();
    ASSERT_NE(settlement, nullptr);
    const Result<GroundOfSettlement> last = MakeGround(*settlement, nullptr, nullptr);
    ASSERT_TRUE(last.has_value());
    ASSERT_FALSE(last->mRiver.mParts.empty());
    ASSERT_FALSE(last->mRailway.mParts.empty());

    // On the calling thread the order of the blocks is always the same.
    CountingExecutor counting;
    FailAllocation(kNone);
    {
        const Result<GroundOfSettlement> counted =
            MakeGround(*settlement, &counting, nullptr, &last.value());
        ASSERT_TRUE(counted.has_value());
    }
    const std::size_t afterTasks = StopFailing();
    ASSERT_TRUE(counting.BeforeTasks().has_value());
    const std::size_t beforeTasks = *counting.BeforeTasks();
    const std::size_t count = beforeTasks + afterTasks;
    ASSERT_GT(beforeTasks, 1000U);
    ASSERT_GT(afterTasks, 1000U);

    std::size_t checked = 0;
    for (const std::size_t number : FailingInGround(count, beforeTasks, 40)) {
        SCOPED_TRACE(number);
        FailAllocation(number);
        const Result<GroundOfSettlement> made =
            MakeGround(*settlement, nullptr, nullptr, &last.value());
        // Nothing else takes memory meanwhile, so the block was asked for.
        ASSERT_GT(StopFailing(), number);
        ASSERT_FALSE(made.has_value());
        EXPECT_EQ(made.error().mCode, ErrorCode::NotEnoughMemory);
        EXPECT_TRUE(made.error().mMessage.starts_with("There was not enough memory"));
        ++checked;
    }
    EXPECT_GE(checked, 60U);

    // With enough memory again, it makes them as before.
    const Result<GroundOfSettlement> again =
        MakeGround(*settlement, nullptr, nullptr, &last.value());
    ASSERT_TRUE(again.has_value());
    EXPECT_EQ(ChangedGroups(*again), "");
}

TEST(NotEnoughMemory, MakeGroundReturnsAnErrorOnSeveralThreads) {
    const std::shared_ptr<const Settlement> settlement = VillageWithLines();
    ASSERT_NE(settlement, nullptr);
    const Result<GroundOfSettlement> last = MakeGround(*settlement, nullptr, nullptr);
    ASSERT_TRUE(last.has_value());
    CountingExecutor counting;
    FailAllocation(kNone);
    {
        const Result<GroundOfSettlement> counted =
            MakeGround(*settlement, &counting, nullptr, &last.value());
        ASSERT_TRUE(counted.has_value());
    }
    const std::size_t afterTasks = StopFailing();
    ASSERT_TRUE(counting.BeforeTasks().has_value());
    const std::size_t beforeTasks = *counting.BeforeTasks();
    ASSERT_GT(beforeTasks, 1000U);
    ASSERT_GT(afterTasks, 1000U);

    ThreadPool pool(4);
    for (const std::size_t number : FailingInGround(beforeTasks + afterTasks, beforeTasks, 40)) {
        SCOPED_TRACE(number);
        if (number < beforeTasks) {
            // Before the first batch, while Clipper2 works out the land.
            FailAllocation(number);
            const Result<GroundOfSettlement> made = MakeGround(*settlement, &pool, nullptr);
            EXPECT_GT(StopFailing(), number);
            ASSERT_FALSE(made.has_value());
            EXPECT_EQ(made.error().mCode, ErrorCode::NotEnoughMemory);
            continue;
        }
        // From the first batch on, in the tasks of the river, the railway and the ground, where
        // the blocks come in another order.
        FailingExecutor failing(number - beforeTasks, &pool);
        const Result<GroundOfSettlement> made = MakeGround(*settlement, &failing, nullptr);
        EXPECT_GT(StopFailing(), number - beforeTasks);
        ASSERT_FALSE(made.has_value());
        EXPECT_EQ(made.error().mCode, ErrorCode::NotEnoughMemory);
    }
    const Result<GroundOfSettlement> again = MakeGround(*settlement, &pool, nullptr, &last.value());
    ASSERT_TRUE(again.has_value());
    EXPECT_EQ(ChangedGroups(*again), "");
}

// Has blocks fail from the start of the step Step::Ground, which MakeGlb tells it of, and counts
// them until the step Step::Encoding begins.
class GroundStep {
public:
    explicit GroundStep(std::size_t failing) noexcept : mFailing(failing) {}

    void operator()(const CityGrammar::Progress& progress) const noexcept {
        if (progress.mShare != 0.0) {
            return;
        }
        if (progress.mStep == CityGrammar::Step::Ground) {
            FailAllocation(mFailing);
        } else if (progress.mStep == CityGrammar::Step::Encoding) {
            *mCount = StopFailing();
        }
    }

    // How many blocks the step asked for, or nothing when it didn't end.
    [[nodiscard]] std::optional<std::size_t> Count() const noexcept { return *mCount; }

private:
    std::size_t mFailing;
    // The progress is const.
    std::shared_ptr<std::optional<std::size_t>> mCount =
        std::make_shared<std::optional<std::size_t>>();
};

TEST(NotEnoughMemory, MakeGlbReturnsAnErrorWhereverMemoryRunsOutWhileItMakesTheGround) {
    const std::shared_ptr<const Settlement> settlement = VillageWithLines();
    ASSERT_NE(settlement, nullptr);
    const CityGrammar::GlbOptions options{.mDetail = GlbDetail::Simpler};
    const GroundStep counting(kNone);
    const Result<std::vector<std::uint8_t>> whole =
        CityGrammar::MakeGlb(*settlement, options, nullptr, nullptr, counting);
    ASSERT_TRUE(whole.has_value());
    ASSERT_TRUE(counting.Count().has_value());
    const std::size_t count = *counting.Count();
    ASSERT_GT(count, 2000U);

    ThreadPool pool(4);
    for (const std::size_t number : Failing(count, 30, 5)) {
        SCOPED_TRACE(number);
        // On several threads too, where the blocks come in another order.
        for (Executor* executor :
             {static_cast<Executor*>(nullptr), static_cast<Executor*>(&pool)}) {
            const GroundStep failing(number);
            const Result<std::vector<std::uint8_t>> made =
                CityGrammar::MakeGlb(*settlement, options, executor, nullptr, failing);
            // A failure ends the step, so Step::Encoding never begins.
            EXPECT_GT(StopFailing(), number);
            ASSERT_FALSE(made.has_value());
            EXPECT_EQ(made.error().mCode, ErrorCode::NotEnoughMemory);
        }
    }

    // With enough memory again, it gives the same bytes.
    const Result<std::vector<std::uint8_t>> again =
        CityGrammar::MakeGlb(*settlement, options, &pool, nullptr);
    ASSERT_TRUE(again.has_value());
    EXPECT_TRUE(*again == *whole);
}

TEST(NotEnoughMemory, MakeSurroundingsObjectsReturnsAnErrorWhereverMemoryRunsOut) {
    using CityGrammar::Detail::MakeSurroundingsObjects;
    using CityGrammar::Detail::SurroundingsObjects;
    const CityGrammar::Detail::Layout borough = SurroundingsLayouts::Borough();
    const CityGrammar::Detail::Surroundings surroundings = SurroundingsLayouts::AroundBorough();
    // The land of the Districts, which the Surroundings leave out.
    std::vector<CityGrammar::Detail::Ring> without;
    for (const CityGrammar::Detail::District& district : borough.mDistricts) {
        without.insert(without.end(), district.mOutline.begin(), district.mOutline.end());
    }

    FailAllocation(kNone);
    const Result<SurroundingsObjects> whole =
        MakeSurroundingsObjects(borough, surroundings, without, borough.mCentre, nullptr);
    const std::size_t count = StopFailing();
    ASSERT_TRUE(whole.has_value());
    ASSERT_FALSE(whole->mStreetsFailed);
    ASSERT_GT(whole->mMesh.mTriangles.size(), 1000U);
    ASSERT_GT(count, 1000U);

    ThreadPool pool(4);
    for (const std::size_t number : Failing(count, 40, 10)) {
        SCOPED_TRACE(number);
        FailAllocation(number);
        const Result<SurroundingsObjects> made =
            MakeSurroundingsObjects(borough, surroundings, without, borough.mCentre, nullptr);
        ASSERT_GT(StopFailing(), number);
        ASSERT_FALSE(made.has_value());
        EXPECT_EQ(made.error().mCode, ErrorCode::NotEnoughMemory);
        EXPECT_EQ(made.error().mMessage, "There was not enough memory to make the Surroundings");

        // On several threads too.
        FailAllocation(number);
        const Result<SurroundingsObjects> onPool =
            MakeSurroundingsObjects(borough, surroundings, without, borough.mCentre, &pool);
        EXPECT_GT(StopFailing(), number);
        ASSERT_FALSE(onPool.has_value());
        EXPECT_EQ(onPool.error().mCode, ErrorCode::NotEnoughMemory);
    }

    // With enough memory again, it makes the same mesh, on any number of threads.
    for (Executor* executor : {static_cast<Executor*>(nullptr), static_cast<Executor*>(&pool)}) {
        const Result<SurroundingsObjects> again =
            MakeSurroundingsObjects(borough, surroundings, without, borough.mCentre, executor);
        ASSERT_TRUE(again.has_value());
        EXPECT_EQ(again->mLeftOut, whole->mLeftOut);
        EXPECT_TRUE(GroundChecks::SameMesh(again->mMesh, whole->mMesh));
    }
}

// The ground with the Surroundings of a Borough made by hand, as MakeGroundObjects makes it for
// MakeGlb: the river, the railway and the Surroundings together.
TEST(NotEnoughMemory, MakeGroundObjectsWithSurroundingsReturnsAnErrorWhereverMemoryRunsOut) {
    using CityGrammar::Detail::GroundObjects;
    using CityGrammar::Detail::MakeGroundObjects;
    const CityGrammar::Detail::Layout borough = SurroundingsLayouts::Borough();
    const CityGrammar::Detail::Surroundings surroundings = SurroundingsLayouts::AroundBorough();
    FailAllocation(kNone);
    const Result<GroundObjects> whole =
        MakeGroundObjects(borough, nullptr, nullptr, nullptr, &surroundings);
    const std::size_t count = StopFailing();
    ASSERT_TRUE(whole.has_value());
    ASSERT_TRUE(whole->mSurroundings.has_value());
    ASSERT_FALSE(whole->mRiver.mTriangles.empty());
    ASSERT_FALSE(whole->mRailway.mTriangles.empty());
    ASSERT_GT(count, 1000U);

    ThreadPool pool(4);
    for (const std::size_t number : Failing(count, 40, 10)) {
        SCOPED_TRACE(number);
        FailAllocation(number);
        const Result<GroundObjects> made =
            MakeGroundObjects(borough, nullptr, nullptr, nullptr, &surroundings);
        ASSERT_GT(StopFailing(), number);
        ASSERT_FALSE(made.has_value());
        EXPECT_EQ(made.error().mCode, ErrorCode::NotEnoughMemory);

        // On several threads too.
        FailAllocation(number);
        const Result<GroundObjects> onPool =
            MakeGroundObjects(borough, &pool, nullptr, nullptr, &surroundings);
        EXPECT_GT(StopFailing(), number);
        ASSERT_FALSE(onPool.has_value());
        EXPECT_EQ(onPool.error().mCode, ErrorCode::NotEnoughMemory);
    }

    // With enough memory again, it makes the same meshes, on any number of threads.
    for (Executor* executor : {static_cast<Executor*>(nullptr), static_cast<Executor*>(&pool)}) {
        const Result<GroundObjects> again =
            MakeGroundObjects(borough, executor, nullptr, nullptr, &surroundings);
        ASSERT_TRUE(again.has_value());
        EXPECT_TRUE(GroundChecks::SameMesh(again->mGround, whole->mGround));
        EXPECT_TRUE(GroundChecks::SameMesh(again->mRiver, whole->mRiver));
        EXPECT_TRUE(GroundChecks::SameMesh(again->mRailway, whole->mRailway));
        ASSERT_TRUE(again->mSurroundings.has_value());
        EXPECT_TRUE(GroundChecks::SameMesh(*again->mSurroundings, *whole->mSurroundings));
    }
}

// Clipper2 itself takes memory: what runs out there reaches the caller as std::bad_alloc, and
// isn't taken for a bug of ours, which would fail the assertion of CallClipper.
TEST(NotEnoughMemory, ClipperLetsStdBadAllocThrough) {
    using CityGrammar::Detail::BooleanOperation;
    using CityGrammar::Detail::GridPoint;
    using CityGrammar::Detail::Ring;
    using CityGrammar::Detail::Rings;
    const std::vector<Ring> subjects{
        {GridPoint{.mEast = 0, .mNorth = 0}, GridPoint{.mEast = 100, .mNorth = 0},
         GridPoint{.mEast = 100, .mNorth = 100}, GridPoint{.mEast = 0, .mNorth = 100}}};
    const std::vector<Ring> clips{
        {GridPoint{.mEast = 50, .mNorth = 50}, GridPoint{.mEast = 150, .mNorth = 50},
         GridPoint{.mEast = 150, .mNorth = 150}, GridPoint{.mEast = 50, .mNorth = 150}}};
    FailAllocation(kNone);
    const std::optional<Rings> whole =
        CityGrammar::Detail::Boolean(BooleanOperation::Union, subjects, clips);
    const std::size_t count = StopFailing();
    ASSERT_TRUE(whole.has_value());
    ASSERT_GT(count, 10U);

    for (std::size_t number = 0; number < count; ++number) {
        SCOPED_TRACE(number);
        FailAllocation(number);
        EXPECT_THROW(static_cast<void>(
                         CityGrammar::Detail::Boolean(BooleanOperation::Union, subjects, clips)),
                     std::bad_alloc);
        EXPECT_GT(StopFailing(), number);
    }

    // With enough memory again, it gives the same rings.
    EXPECT_EQ(CityGrammar::Detail::Boolean(BooleanOperation::Union, subjects, clips), whole);
}

TEST(NotEnoughMemory, EncodePngReturnsAnErrorWhereverMemoryRunsOut) {
    const PlanImage image{.mWidth = 3, .mHeight = 2, .mPixels = std::vector<CityGrammar::Rgba8>(6)};
    // A value long enough that checking it as UTF-8 takes memory, before the PNG is made.
    const std::vector<OriginValue> originValues{
        {.mName = "Rule Files", .mValue = std::string(100, 'x')}};
    FailAllocation(kNone);
    const Result<std::vector<std::uint8_t>> whole = CityGrammar::EncodePng(image, originValues);
    const std::size_t count = StopFailing();
    ASSERT_TRUE(whole.has_value());
    ASSERT_GT(count, 0U);

    for (std::size_t number = 0; number < count; ++number) {
        SCOPED_TRACE(number);
        FailAllocation(number);
        const Result<std::vector<std::uint8_t>> png = CityGrammar::EncodePng(image, originValues);
        ASSERT_GT(StopFailing(), number);
        ASSERT_FALSE(png.has_value());
        EXPECT_EQ(png.error().mCode, ErrorCode::NotEnoughMemory);
        EXPECT_EQ(png.error().mMessage, "There was not enough memory to encode the PNG");
    }

    // With enough memory again, it gives the same bytes.
    const Result<std::vector<std::uint8_t>> again = CityGrammar::EncodePng(image, originValues);
    ASSERT_TRUE(again.has_value());
    EXPECT_EQ(*again, *whole);
}

TEST(NotEnoughMemory, EncodeGlbReturnsAnErrorWhereverMemoryRunsOut) {
    CityGrammar::Detail::GlbScene scene;
    scene.mObjects = {{.mName = "street"}};
    FailAllocation(kNone);
    const Result<std::vector<std::uint8_t>> whole = CityGrammar::Detail::EncodeGlb(scene);
    const std::size_t count = StopFailing();
    ASSERT_TRUE(whole.has_value());
    ASSERT_GT(count, 0U);

    for (std::size_t number = 0; number < count; ++number) {
        SCOPED_TRACE(number);
        FailAllocation(number);
        const Result<std::vector<std::uint8_t>> glb = CityGrammar::Detail::EncodeGlb(scene);
        ASSERT_GT(StopFailing(), number);
        ASSERT_FALSE(glb.has_value());
        EXPECT_EQ(glb.error().mCode, ErrorCode::NotEnoughMemory);
        EXPECT_EQ(glb.error().mMessage, "There was not enough memory to write the GLB file");
    }

    // With enough memory again, it gives the same bytes.
    const Result<std::vector<std::uint8_t>> again = CityGrammar::Detail::EncodeGlb(scene);
    ASSERT_TRUE(again.has_value());
    EXPECT_EQ(*again, *whole);
}

// Running out of memory while they grow ends the program, as it does in MakeSettlement, so only
// the last block, which keeps them for the host, may fail.
TEST(NotEnoughMemory, MakeSurroundingsReturnsAnErrorWhenItHasNoMemoryToKeepThem) {
    ThreadPool pool(4);
    const CityGrammar::SettlementSettings settings{
        .mSeed = 1, .mBorough = true, .mPhases = {{.mEra = "Gründerzeit", .mMainBuildings = 700}}};
    const Result<Settlement> borough =
        CityGrammar::MakeSettlement(settings, HostSettlements::ShippedTexts(), &pool, nullptr);
    ASSERT_TRUE(borough.has_value()) << borough.error().mMessage;

    FailAllocation(kNone);
    const Result<CityGrammar::Surroundings> whole =
        CityGrammar::MakeSurroundings(*borough, nullptr, nullptr);
    const std::size_t count = StopFailing();
    ASSERT_TRUE(whole.has_value());
    ASSERT_TRUE(whole->Any());
    ASSERT_GT(count, 0U);

    FailAllocation(count - 1);
    const Result<CityGrammar::Surroundings> made =
        CityGrammar::MakeSurroundings(*borough, nullptr, nullptr);
    EXPECT_GE(StopFailing(), count);
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error().mCode, ErrorCode::NotEnoughMemory);
    EXPECT_EQ(made.error().mMessage, "There was not enough memory to make the Surroundings");
}

} // namespace
