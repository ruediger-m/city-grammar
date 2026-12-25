#include "Basics/Assert.hpp"

#include <CityGrammar/Executor.hpp>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace CityGrammar {

namespace {

// The pool whose tasks the current thread takes, if any: set for the whole life of a pool's own
// threads, and while a thread that called Run takes tasks. A task that calls Run on its own pool
// then gets its batch run right there, instead of waiting for threads that are busy with the batch
// it belongs to.
thread_local const void* sTakingTasksOf = nullptr;

// Marks the current thread as taking tasks of a pool until the end of the scope.
class TakingTasksOf {
public:
    explicit TakingTasksOf(const void* pool) noexcept : mPrevious(sTakingTasksOf) {
        sTakingTasksOf = pool;
    }
    ~TakingTasksOf() { sTakingTasksOf = mPrevious; }

    TakingTasksOf(const TakingTasksOf&) = delete;
    TakingTasksOf(TakingTasksOf&&) = delete;
    TakingTasksOf& operator=(const TakingTasksOf&) = delete;
    TakingTasksOf& operator=(TakingTasksOf&&) = delete;

private:
    const void* mPrevious;
};

} // namespace

// What the pool's threads share with the threads that call Run. One batch runs at a time. Run
// posts it, takes tasks itself, then waits until every pool thread that joined the batch has left
// it, so no thread touches the batch's TaskRef after Run returns.
class ThreadPool::Shared {
public:
    explicit Shared(std::size_t threadCount) noexcept {
        mThreads.reserve(threadCount - 1);
        for (std::size_t index = 1; index < threadCount; ++index) {
            mThreads.emplace_back([this] { Work(); });
        }
    }

    ~Shared() {
        {
            const std::lock_guard lock(mMutex);
            mStopping = true;
        }
        mBatchPosted.notify_all();
        for (std::thread& thread : mThreads) {
            thread.join();
        }
    }

    Shared(const Shared&) = delete;
    Shared(Shared&&) = delete;
    Shared& operator=(const Shared&) = delete;
    Shared& operator=(Shared&&) = delete;

    [[nodiscard]] std::size_t ThreadCount() const noexcept { return mThreads.size() + 1; }

    void Run(std::size_t taskCount, TaskRef task) noexcept {
        if (taskCount == 0) {
            return;
        }
        // A lone task, a pool without threads of its own, or a batch from inside one of this
        // pool's tasks runs on the calling thread, in order.
        if (taskCount == 1 || mThreads.empty() || sTakingTasksOf == this) {
            const TakingTasksOf taking(this);
            for (std::size_t index = 0; index < taskCount; ++index) {
                task(index);
            }
            return;
        }

        // Batches from several threads take turns.
        const std::lock_guard turn(mTurnMutex);
        {
            const std::lock_guard lock(mMutex);
            mTask = &task;
            mTaskCount = taskCount;
            mNextTask.store(0, std::memory_order_relaxed);
            ++mBatch;
        }
        mBatchPosted.notify_all();
        {
            const TakingTasksOf taking(this);
            TakeTasks(task, taskCount);
        }

        // Every task has been taken. Once no pool thread is still in the batch, every task is done,
        // and the mutex makes their effects visible here.
        std::unique_lock lock(mMutex);
        mThreadsLeft.wait(lock, [this] { return mThreadsInBatch == 0; });
        mTask = nullptr;
    }

private:
    // A pool thread: joins each batch once, until the pool stops.
    void Work() noexcept {
        const TakingTasksOf taking(this);
        std::uint64_t lastBatch = 0;
        std::unique_lock lock(mMutex);
        for (;;) {
            mBatchPosted.wait(lock, [this, lastBatch] {
                return mStopping || (mTask != nullptr && mBatch != lastBatch);
            });
            if (mStopping) {
                return;
            }
            lastBatch = mBatch;
            ++mThreadsInBatch;
            const TaskRef task = *mTask;
            const std::size_t taskCount = mTaskCount;
            lock.unlock();

            TakeTasks(task, taskCount);

            lock.lock();
            if (--mThreadsInBatch == 0) {
                mThreadsLeft.notify_all();
            }
        }
    }

    // Takes the batch's next task and runs it, until none is left.
    void TakeTasks(TaskRef task, std::size_t taskCount) noexcept {
        // Relaxed is enough: the index only shares out the work. The mutex orders the effects.
        for (std::size_t index = mNextTask.fetch_add(1, std::memory_order_relaxed);
             index < taskCount; index = mNextTask.fetch_add(1, std::memory_order_relaxed)) {
            task(index);
        }
    }

    // Held for the whole of a batch, so batches take turns.
    std::mutex mTurnMutex;
    // Guards everything below but mNextTask and mThreads.
    std::mutex mMutex;
    std::condition_variable mBatchPosted;
    std::condition_variable mThreadsLeft;
    // The batch being run, or null between batches.
    const TaskRef* mTask = nullptr;
    std::size_t mTaskCount = 0;
    // Counts the batches, so each pool thread joins each batch once.
    std::uint64_t mBatch = 0;
    // The pool threads taking tasks of the current batch.
    std::size_t mThreadsInBatch = 0;
    bool mStopping = false;
    // The batch's next task to take.
    std::atomic<std::size_t> mNextTask = 0;
    // Started last, once everything they use is ready.
    std::vector<std::thread> mThreads;
};

ThreadPool::ThreadPool() noexcept : ThreadPool(HardwareThreadCount()) {}

ThreadPool::ThreadPool(std::size_t threadCount) noexcept {
    CITY_GRAMMAR_ASSERT(threadCount >= 1, "a ThreadPool needs at least one thread");
    mShared = std::make_unique<Shared>(std::max<std::size_t>(threadCount, 1));
}

ThreadPool::~ThreadPool() = default;

std::size_t ThreadPool::ThreadCount() const noexcept {
    return mShared->ThreadCount();
}

void ThreadPool::Run(std::size_t taskCount, TaskRef task) noexcept {
    mShared->Run(taskCount, task);
}

std::size_t ThreadPool::HardwareThreadCount() noexcept {
    // It sizes a pool, never the number of tasks, so no Layout depends on it.
    // NOLINTNEXTLINE(bugprone-unsafe-functions)
    return std::max<std::size_t>(std::thread::hardware_concurrency(), 1);
}

} // namespace CityGrammar
