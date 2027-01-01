#include "Objects/GroundObjects.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/FailingHeap.hpp"
#include "unit/Settlement/HostSettlements.hpp"

#include <CityGrammar/Buildings.hpp>
#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Export.hpp>
#include <CityGrammar/Ground.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// What a host gets when memory runs out while the 3D buildings are made: an error, and never the
// end of its program (#325). The same for the Parts of the ground and the trees (#362).

using CityGrammar::BuildingsOfSettlement;
using CityGrammar::BuildingTriangles;
using CityGrammar::DistrictBuildings;
using CityGrammar::ErrorCode;
using CityGrammar::Executor;
using CityGrammar::GlbDetail;
using CityGrammar::GroundOfSettlement;
using CityGrammar::MakeBuildings;
using CityGrammar::MakeGround;
using CityGrammar::PartOfBuildings;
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
// `failing` fail, counted from the start of the first batch. Before that, Clipper2 works out the
// land of the streets, and where the asserts are on, they take any failure in it for our bug.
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
        FailingExecutor counting(kNone);
        const Result<BuildingsOfSettlement> last =
            MakeBuildings(*settlement, GlbDetail::Full, &counting, nullptr);
        const std::size_t count = StopFailing();
        ASSERT_TRUE(last.has_value());
        ASSERT_GT(count, 1000U);

        for (const std::size_t number : Failing(count, 20, 30)) {
            SCOPED_TRACE(number);
            FailingExecutor failing(number);
            const Result<BuildingsOfSettlement> made =
                MakeBuildings(*settlement, GlbDetail::Full, &failing, nullptr, &last.value());
            // Nothing else takes memory meanwhile, so the block was asked for.
            ASSERT_GT(StopFailing(), number);
            ASSERT_FALSE(made.has_value());
            EXPECT_EQ(made.error().mCode, ErrorCode::FileWriteFailed);
            EXPECT_TRUE(made.error().mMessage.starts_with("There was not enough memory"));
        }

        // With enough memory again, it makes them as before.
        const Result<BuildingsOfSettlement> again =
            MakeBuildings(*settlement, GlbDetail::Full, nullptr, nullptr, &last.value());
        ASSERT_TRUE(again.has_value());
        EXPECT_TRUE(std::ranges::none_of(again->mDistricts, &DistrictBuildings::mChanged));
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
    EXPECT_EQ(made.error().mCode, ErrorCode::FileWriteFailed);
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
        EXPECT_EQ(made.error().mCode, ErrorCode::FileWriteFailed);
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
    EXPECT_EQ(runs.error().mCode, ErrorCode::FileWriteFailed);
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
        EXPECT_EQ(made.error().mCode, ErrorCode::FileWriteFailed);
    }
}

// MakeGroundObjects, which makes the meshes that MakeGround cuts into parts, is noexcept: memory
// that runs out there still ends the program, and the ticket (#362) leaves it as it is. So the
// blocks that fail here are those that MakeGround asks for after it, counted on one thread, where
// the order of the blocks is always the same.
TEST(NotEnoughMemory, MakeGroundReturnsAnErrorWhereverMemoryRunsOutForThePartsAndTheTrees) {
    const std::shared_ptr<const Settlement> settlement = HostSettlements::Make(80, "grown_town");
    ASSERT_NE(settlement, nullptr);
    const Result<GroundOfSettlement> last = MakeGround(*settlement, nullptr, nullptr);
    ASSERT_TRUE(last.has_value());

    FailAllocation(kNone);
    {
        const CityGrammar::Detail::GroundObjects objects = CityGrammar::Detail::MakeGroundObjects(
            CityGrammar::Detail::SettlementAccess::LayoutOf(*settlement), nullptr, nullptr);
    }
    const std::size_t ofObjects = StopFailing();
    FailAllocation(kNone);
    {
        const Result<GroundOfSettlement> counted =
            MakeGround(*settlement, nullptr, nullptr, &last.value());
        ASSERT_TRUE(counted.has_value());
    }
    const std::size_t count = StopFailing();
    ASSERT_GT(ofObjects, 100U);
    ASSERT_GT(count, ofObjects + 20);

    std::size_t checked = 0;
    for (const std::size_t after : Failing(count - ofObjects, 20, 10)) {
        const std::size_t number = ofObjects + after;
        SCOPED_TRACE(number);
        FailAllocation(number);
        const Result<GroundOfSettlement> made =
            MakeGround(*settlement, nullptr, nullptr, &last.value());
        ASSERT_GT(StopFailing(), number);
        ASSERT_FALSE(made.has_value());
        EXPECT_EQ(made.error().mCode, ErrorCode::FileWriteFailed);
        EXPECT_TRUE(made.error().mMessage.starts_with("There was not enough memory"));
        ++checked;
    }
    EXPECT_GE(checked, 20U);

    // With enough memory again, it makes them as before.
    const Result<GroundOfSettlement> again =
        MakeGround(*settlement, nullptr, nullptr, &last.value());
    ASSERT_TRUE(again.has_value());
    EXPECT_FALSE(again->mGround.mChanged || again->mWalls.mChanged || again->mTrees.mChanged);
}

} // namespace
