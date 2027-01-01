#pragma once

// Fake executors for the tests: fakes at the executor seam, as docs/coding-conventions.md asks.
// Each one keeps the Executor contract (every task exactly once, then return), but bends the
// freedoms it gives, so a result that depends on the order or the threads shows up as a
// difference.

#include <CityGrammar/Executor.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <numeric>
#include <optional>
#include <random>
#include <vector>

namespace CityGrammar::Testing {

/// Runs each batch on the calling thread, from the last task to the first.
class ReverseExecutor final : public Executor {
public:
    void Run(std::size_t taskCount, TaskRef task) noexcept override {
        for (std::size_t index = taskCount; index > 0; --index) {
            task(index - 1);
        }
    }
};

/// Runs each batch on the calling thread in a shuffled order, a different one for every batch.
/// The orders come from a fixed seed, so a failing test fails the same way again.
class ShuffledExecutor final : public Executor {
public:
    /// Shuffles with orders that follow from `seed`.
    explicit ShuffledExecutor(std::uint64_t seed = 1) noexcept : mSeed(seed) {}

    void Run(std::size_t taskCount, TaskRef task) noexcept override {
        std::vector<std::size_t> order(taskCount);
        std::iota(order.begin(), order.end(), std::size_t{0});
        // The order may come from <random>, because no result may depend on it.
        std::mt19937_64 engine(mSeed + mBatches.fetch_add(1, std::memory_order_relaxed));
        std::ranges::shuffle(order, engine);
        for (const std::size_t index : order) {
            task(index);
        }
    }

private:
    std::uint64_t mSeed;
    std::atomic<std::uint64_t> mBatches = 0;
};

/// Passes each batch on to another executor and records what the library asked of it: each
/// batch's task count, whether every task ran exactly once, and whether the batch was asked for
/// from inside a task, which the library must never do.
class RecordingExecutor final : public Executor {
public:
    /// What the library asked for in one batch.
    struct Batch {
        /// The number of tasks in the batch.
        std::size_t mTaskCount = 0;
        /// Whether every task ran exactly once.
        bool mEveryTaskRanOnce = false;
        /// Whether the batch was asked for from inside one of this executor's tasks.
        bool mFromInsideATask = false;
    };

    /// Records the batches and has `executor` run them.
    explicit RecordingExecutor(Executor& executor) noexcept : mExecutor(executor) {}

    void Run(std::size_t taskCount, TaskRef task) noexcept override {
        const bool fromInsideATask = sInsideTask;
        std::vector<std::atomic<int>> runs(taskCount);
        mExecutor.Run(taskCount, [&runs, task](std::size_t index) {
            const bool wasInsideTask = sInsideTask;
            sInsideTask = true;
            runs[index].fetch_add(1, std::memory_order_relaxed);
            task(index);
            sInsideTask = wasInsideTask;
        });
        const bool everyTaskRanOnce = std::ranges::all_of(
            runs, [](const std::atomic<int>& count) { return count.load() == 1; });

        const std::lock_guard lock(mMutex);
        mBatches.push_back(Batch{.mTaskCount = taskCount,
                                 .mEveryTaskRanOnce = everyTaskRanOnce,
                                 .mFromInsideATask = fromInsideATask});
    }

    /// The batches so far, in the order they were asked for.
    [[nodiscard]] std::vector<Batch> Batches() const {
        const std::lock_guard lock(mMutex);
        return mBatches;
    }

private:
    // Whether the current thread is running a task of a RecordingExecutor.
    static inline thread_local bool sInsideTask = false;

    Executor& mExecutor;
    mutable std::mutex mMutex;
    std::vector<Batch> mBatches;
};

/// Sets the host's stop flag when the task that is number `stopAt` of the whole run to start does
/// so, counting the tasks of every batch together. It runs each batch on the calling thread, in
/// order, or has another executor run it, and then the other threads may be in the middle of their
/// tasks when the flag is set. It keeps when it set the flag, so a test can tell how soon the
/// library came back.
class StoppingExecutor final : public Executor {
public:
    /// Sets `stop` when task `stopAt` starts; `stopAt` past the last task only counts the tasks.
    /// `executor` runs the batches, or the calling thread when there is none.
    StoppingExecutor(std::atomic<bool>& stop, std::size_t stopAt,
                     Executor* executor = nullptr) noexcept
        : mStop(stop), mStopAt(stopAt), mExecutor(executor) {}

    void Run(std::size_t taskCount, TaskRef task) noexcept override {
        const auto countAndRun = [this, task](std::size_t index) {
            // Only one task gets the number mStopAt, so only one thread writes mStoppedAt.
            if (mTasks.fetch_add(1) == mStopAt) {
                mStoppedAt = std::chrono::steady_clock::now();
                mStop.store(true);
            }
            task(index);
        };
        if (mExecutor != nullptr) {
            mExecutor->Run(taskCount, countAndRun);
            return;
        }
        for (std::size_t index = 0; index < taskCount; ++index) {
            countAndRun(index);
        }
    }

    /// How many tasks it has started.
    [[nodiscard]] std::size_t Tasks() const noexcept { return mTasks.load(); }

    /// When it set the flag, if it did. Call it only between batches: with another executor, a
    /// task on another thread may set it during one.
    [[nodiscard]] std::optional<std::chrono::steady_clock::time_point> StoppedAt() const noexcept {
        return mStoppedAt;
    }

private:
    std::atomic<bool>& mStop;
    std::size_t mStopAt;
    Executor* mExecutor;
    std::atomic<std::size_t> mTasks = 0;
    std::optional<std::chrono::steady_clock::time_point> mStoppedAt;
};

} // namespace CityGrammar::Testing
