#include "Basics/RunTasks.hpp"
#include "fakes/FakeExecutors.hpp"

#include <CityGrammar/Executor.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <new>
#include <numeric>
#include <set>
#include <thread>
#include <vector>

using CityGrammar::Executor;
using CityGrammar::TaskRef;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::TryTasks;
using CityGrammar::Testing::RecordingExecutor;
using CityGrammar::Testing::ReverseExecutor;
using CityGrammar::Testing::ShuffledExecutor;

namespace {

// Runs a batch and returns how often each task ran.
std::vector<int> RunCounts(Executor& executor, std::size_t taskCount) {
    std::vector<std::atomic<int>> runs(taskCount);
    executor.Run(taskCount, [&runs](std::size_t index) {
        runs[index].fetch_add(1, std::memory_order_relaxed);
    });
    std::vector<int> counts;
    counts.reserve(taskCount);
    for (const std::atomic<int>& count : runs) {
        counts.push_back(count.load());
    }
    return counts;
}

// Runs a batch on an executor that runs it on the calling thread, and returns the order the
// tasks ran in.
std::vector<std::size_t> RunOrder(Executor& executor, std::size_t taskCount) {
    std::vector<std::size_t> order;
    executor.Run(taskCount, [&order](std::size_t index) { order.push_back(index); });
    return order;
}

std::vector<std::size_t> Indices(std::size_t count) {
    std::vector<std::size_t> indices(count);
    std::iota(indices.begin(), indices.end(), std::size_t{0});
    return indices;
}

} // namespace

TEST(TaskRef, CallsTheFunctionWithEachIndex) {
    std::vector<std::size_t> seen;
    const auto record = [&seen](std::size_t index) {
        seen.push_back(index);
    };
    const TaskRef task = record;

    task(3);
    task(0);
    EXPECT_EQ(seen, (std::vector<std::size_t>{3, 0}));
}

TEST(TaskRef, CopiesReferToTheSameFunction) {
    std::size_t sum = 0;
    const auto add = [&sum](std::size_t index) {
        sum += index;
    };
    const TaskRef task = add;
    const TaskRef copy = task;

    task(2);
    copy(5);
    EXPECT_EQ(sum, std::size_t{7});
}

TEST(ThreadPool, RunsEveryTaskExactlyOnce) {
    for (const std::size_t threadCount : std::vector<std::size_t>{1, 2, 3, 8}) {
        ThreadPool pool(threadCount);
        for (const std::size_t taskCount : std::vector<std::size_t>{0, 1, 2, 7, 64, 1000}) {
            EXPECT_EQ(RunCounts(pool, taskCount), std::vector<int>(taskCount, 1))
                << threadCount << " threads, " << taskCount << " tasks";
        }
    }
}

TEST(ThreadPool, CountsTheCallingThreadAmongItsThreads) {
    EXPECT_EQ(ThreadPool(1).ThreadCount(), std::size_t{1});
    EXPECT_EQ(ThreadPool(2).ThreadCount(), std::size_t{2});
    EXPECT_EQ(ThreadPool(9).ThreadCount(), std::size_t{9});
}

TEST(ThreadPool, DefaultHasOneThreadPerHardwareThread) {
    const std::size_t hardware = std::thread::hardware_concurrency();
    EXPECT_EQ(ThreadPool::HardwareThreadCount(), hardware == 0 ? std::size_t{1} : hardware);
    EXPECT_EQ(ThreadPool().ThreadCount(), ThreadPool::HardwareThreadCount());
}

TEST(ThreadPool, WithOneThreadRunsEveryTaskOnTheCallingThreadInOrder) {
    ThreadPool pool(1);
    std::vector<std::size_t> order;
    std::vector<std::thread::id> threads;
    pool.Run(6, [&order, &threads](std::size_t index) {
        order.push_back(index);
        threads.push_back(std::this_thread::get_id());
    });

    EXPECT_EQ(order, Indices(6));
    EXPECT_EQ(threads, std::vector<std::thread::id>(6, std::this_thread::get_id()));
}

TEST(ThreadPool, RunsTasksOnAllItsThreadsAtOnce) {
    // Each task waits until every one of them has started, which only happens when each one runs
    // on a thread of its own. The timeout keeps a broken pool from hanging the test.
    static constexpr std::size_t kThreads = 4;
    ThreadPool pool(kThreads);
    std::mutex mutex;
    std::condition_variable started;
    std::size_t startedCount = 0;
    std::set<std::thread::id> threads;
    bool allMet = true;
    pool.Run(kThreads, [&](std::size_t /*index*/) {
        std::unique_lock lock(mutex);
        ++startedCount;
        threads.insert(std::this_thread::get_id());
        started.notify_all();
        if (!started.wait_for(lock, std::chrono::seconds(10),
                              [&startedCount] { return startedCount == kThreads; })) {
            allMet = false;
        }
    });

    EXPECT_TRUE(allMet);
    EXPECT_EQ(threads.size(), kThreads);
    // The thread that called Run took a task too.
    EXPECT_EQ(threads.count(std::this_thread::get_id()), std::size_t{1});
}

TEST(ThreadPool, RunReturnsOnlyOnceEveryTaskIsDone) {
    // Plain writes, which the tasks finish at different times: Run must wait for all of them and
    // make them visible to the caller.
    ThreadPool pool(8);
    std::vector<std::size_t> squares(200, 0);
    pool.Run(squares.size(), [&squares](std::size_t index) {
        std::this_thread::sleep_for(std::chrono::microseconds(
            static_cast<std::chrono::microseconds::rep>(index % 7) * 100));
        squares[index] = index * index;
    });

    for (std::size_t index = 0; index < squares.size(); ++index) {
        ASSERT_EQ(squares[index], index * index) << "task " << index;
    }
}

TEST(ThreadPool, RunsManyBatchesInARow) {
    ThreadPool pool(4);
    for (std::size_t batch = 0; batch < 1000; ++batch) {
        const std::size_t taskCount = batch % 13;
        std::vector<std::size_t> values(taskCount, 0);
        pool.Run(taskCount, [&values, batch](std::size_t index) { values[index] = batch + index; });
        for (std::size_t index = 0; index < taskCount; ++index) {
            ASSERT_EQ(values[index], batch + index) << "batch " << batch << ", task " << index;
        }
    }
}

TEST(ThreadPool, BatchesFromSeveralThreadsAtOnceAllRunFully) {
    static constexpr std::size_t kCallers = 4;
    static constexpr std::size_t kBatches = 100;
    static constexpr std::size_t kTasks = 16;
    ThreadPool pool(4);
    // Checked here, on the test's own thread, once the callers are done.
    std::vector<std::size_t> wrongBatches(kCallers, 0);
    std::vector<std::thread> callers;
    for (std::size_t caller = 0; caller < kCallers; ++caller) {
        callers.emplace_back([&pool, &wrongBatches, caller] {
            for (std::size_t batch = 0; batch < kBatches; ++batch) {
                if (RunCounts(pool, kTasks) != std::vector<int>(kTasks, 1)) {
                    ++wrongBatches[caller];
                }
            }
        });
    }
    for (std::thread& caller : callers) {
        caller.join();
    }

    EXPECT_EQ(wrongBatches, std::vector<std::size_t>(kCallers, 0));
}

TEST(ThreadPool, TaskCanRunABatchOnItsOwnPool) {
    // The library never does this, but a host might. The inner batch runs on the task's own
    // thread instead of waiting for threads that are busy with the outer one.
    static constexpr std::size_t kOuter = 4;
    static constexpr std::size_t kInner = 5;
    ThreadPool pool(4);
    std::vector<std::atomic<int>> runs(kOuter * kInner);
    std::atomic<int> otherThreads = 0;
    pool.Run(kOuter, [&](std::size_t outer) {
        const std::thread::id thread = std::this_thread::get_id();
        pool.Run(kInner, [&, outer, thread](std::size_t inner) {
            runs[outer * kInner + inner].fetch_add(1);
            if (std::this_thread::get_id() != thread) {
                otherThreads.fetch_add(1);
            }
        });
    });

    for (std::size_t index = 0; index < runs.size(); ++index) {
        EXPECT_EQ(runs[index].load(), 1) << "inner task " << index;
    }
    EXPECT_EQ(otherThreads.load(), 0);
}

TEST(ThreadPool, StartsAndStopsCleanly) {
    // Pools destroyed straight away, and after a batch, whether their threads have started waiting
    // yet or not.
    for (std::size_t round = 0; round < 50; ++round) {
        ThreadPool pool(4);
        if (round % 2 == 1) {
            EXPECT_EQ(RunCounts(pool, 3), std::vector<int>(3, 1));
        }
    }
}

TEST(TryTasks, RunsEveryTaskAndSaysSo) {
    ThreadPool pool(4);
    for (Executor* const executor :
         {static_cast<Executor*>(nullptr), static_cast<Executor*>(&pool)}) {
        std::vector<std::atomic<int>> runs(50);
        EXPECT_TRUE(
            TryTasks(executor, runs.size(), [&](std::size_t index) { runs[index].fetch_add(1); }));
        EXPECT_TRUE(std::ranges::all_of(
            runs, [](const std::atomic<int>& count) { return count.load() == 1; }));
    }
}

TEST(TryTasks, SkipsTheRestAndSaysSoWhenATaskThrows) {
    std::vector<std::size_t> began;
    EXPECT_FALSE(TryTasks(nullptr, 10, [&](std::size_t index) {
        began.push_back(index);
        if (index == 3) {
            throw std::bad_alloc();
        }
    }));
    EXPECT_EQ(began, (std::vector<std::size_t>{0, 1, 2, 3}));
    // On several threads too, where others may have begun.
    ThreadPool pool(4);
    EXPECT_FALSE(TryTasks(&pool, 100, [](std::size_t index) {
        if (index % 2 == 0) {
            throw std::bad_alloc();
        }
    }));
}

TEST(ReverseExecutor, RunsTasksFromLastToFirst) {
    ReverseExecutor executor;
    EXPECT_EQ(RunOrder(executor, 4), (std::vector<std::size_t>{3, 2, 1, 0}));
    EXPECT_TRUE(RunOrder(executor, 0).empty());
}

TEST(ShuffledExecutor, RunsEveryTaskOnceInAShuffledOrder) {
    ShuffledExecutor executor;
    const std::vector<std::size_t> first = RunOrder(executor, 50);
    const std::vector<std::size_t> second = RunOrder(executor, 50);

    EXPECT_TRUE(std::is_permutation(first.begin(), first.end(), Indices(50).begin()));
    EXPECT_NE(first, Indices(50));
    // Each batch gets an order of its own.
    EXPECT_NE(first, second);
}

TEST(RecordingExecutor, RecordsEachBatchAndBatchesFromInsideATask) {
    ThreadPool pool(3);
    RecordingExecutor recording(pool);
    EXPECT_EQ(RunCounts(recording, 5), std::vector<int>(5, 1));
    recording.Run(
        2, [&recording](std::size_t /*index*/) { recording.Run(1, [](std::size_t /*index*/) {}); });

    const std::vector<RecordingExecutor::Batch> batches = recording.Batches();
    ASSERT_EQ(batches.size(), std::size_t{4});
    EXPECT_EQ(batches[0].mTaskCount, std::size_t{5});
    EXPECT_TRUE(batches[0].mEveryTaskRanOnce);
    EXPECT_FALSE(batches[0].mFromInsideATask);
    // The two inner batches finish before the outer one, so they come first.
    EXPECT_TRUE(batches[1].mFromInsideATask);
    EXPECT_TRUE(batches[2].mFromInsideATask);
    EXPECT_EQ(batches[3].mTaskCount, std::size_t{2});
    EXPECT_FALSE(batches[3].mFromInsideATask);
}
