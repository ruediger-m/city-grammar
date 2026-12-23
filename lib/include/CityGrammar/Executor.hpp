#pragma once

#include <concepts>
#include <cstddef>
#include <memory>
#include <type_traits>

namespace CityGrammar {

/// A reference to the work of one batch of tasks: anything callable as `void(std::size_t index)`,
/// where the index names the task. It doesn't own what it refers to and is cheap to copy, like
/// C++26's `std::function_ref`, so it must not outlive the callable it was made from.
/// Executor::Run gets one that stays valid until Run returns.
class TaskRef final {
public:
    /// Refers to `function`, which is called with each task's index, from several threads at once,
    /// so calling it must be safe from any thread. It must not throw. The conversion is implicit,
    /// so a lambda passes straight to Executor::Run.
    template <class Function>
        requires(!std::same_as<std::remove_cvref_t<Function>, TaskRef> &&
                 std::invocable<const Function&, std::size_t>)
    TaskRef(const Function& function) noexcept
        : mFunction(std::addressof(function)), mCall(&CallFunction<Function>) {}

    /// Runs the task with this index.
    void operator()(std::size_t index) const noexcept { mCall(mFunction, index); }

private:
    template <class Function>
    static void CallFunction(const void* function, std::size_t index) noexcept {
        (*static_cast<const Function*>(function))(index);
    }

    const void* mFunction;
    void (*mCall)(const void* function, std::size_t index) noexcept;
};

/// Runs batches of tasks for the library, so that work that needs many cores at once, such as
/// drawing a large Plan, can use them. The library starts no threads of its own (ADR 0002): a host
/// that has a job system wraps it in an Executor, and one that hasn't uses ThreadPool. Without an
/// executor, the library runs every task on the calling thread.
///
/// The library keeps its side of the contract, so results are bit-identical whichever executor
/// runs the tasks, and on however many threads (ADR 0001):
/// - it picks the number of tasks from the work, never from the number of threads;
/// - it combines the tasks' results in task order, never in the order they finish;
/// - it never calls Run from inside a task, so an executor needs no support for nested batches.
class Executor {
public:
    virtual ~Executor() = default;

    /// Runs tasks 0 to `taskCount` − 1, each exactly once, in any order and on any threads, and
    /// returns when every one of them is done. The tasks' effects are then visible to the calling
    /// thread. A `taskCount` of 0 runs nothing. The library may call Run from several threads at
    /// once, when a host makes several requests at once with the same executor, so an
    /// implementation must allow that. Tasks don't throw.
    virtual void Run(std::size_t taskCount, TaskRef task) noexcept = 0;

protected:
    Executor() = default;
    Executor(const Executor&) = default;
    Executor(Executor&&) = default;
    Executor& operator=(const Executor&) = default;
    Executor& operator=(Executor&&) = default;
};

/// A ready-made Executor on `std::thread`, for the command-line tool, the tests and hosts without a
/// job system of their own. Only a host makes one, never the library itself (ADR 0002). Its threads
/// start when it is made, wait for work between batches and stop when it is destroyed. The thread
/// that calls Run takes tasks too, so a pool of n threads starts n − 1 of its own.
///
/// Run is safe to call from several threads at once: their batches take turns. A task may call Run
/// on the pool that runs it, though the library never does: that batch then runs on the task's own
/// thread. A pool must not be destroyed while a Run is in progress.
class ThreadPool final : public Executor {
public:
    /// A pool with one thread per hardware thread: HardwareThreadCount() of them.
    ThreadPool() noexcept;
    /// A pool that runs tasks on `threadCount` threads, the one that calls Run included.
    /// `threadCount` must be at least 1; with 1, every task runs on the calling thread, in order.
    /// If the system can't start the threads, the program terminates, as it does when memory runs
    /// out.
    explicit ThreadPool(std::size_t threadCount) noexcept;
    /// Stops the pool's threads and waits for them to finish.
    ~ThreadPool() override;

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool(ThreadPool&&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;
    ThreadPool& operator=(ThreadPool&&) = delete;

    /// The number of threads the pool runs tasks on, the one that calls Run included.
    [[nodiscard]] std::size_t ThreadCount() const noexcept;

    /// Runs tasks 0 to `taskCount` − 1 on the pool's threads and the calling thread, as
    /// Executor::Run says, and returns when every one of them is done.
    void Run(std::size_t taskCount, TaskRef task) noexcept override;

    /// The number of hardware threads the system reports, or 1 if it reports none.
    [[nodiscard]] static std::size_t HardwareThreadCount() noexcept;

private:
    class Shared;
    std::unique_ptr<Shared> mShared;
};

} // namespace CityGrammar
