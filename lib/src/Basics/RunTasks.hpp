#pragma once

#include <CityGrammar/Executor.hpp>

#include <atomic>
#include <cstddef>

namespace CityGrammar::Detail {

/// Runs tasks 0 to `taskCount` − 1 on the executor, or on the calling thread in order when there
/// is none. The library runs every batch through here, never through Executor::Run
/// directly, so it keeps its side of the executor's contract: the caller picks `taskCount` from
/// the work, never from a thread count, and combines the results in task order. It must not be
/// called from inside a task, which is asserted.
void RunTasks(Executor* executor, std::size_t taskCount, TaskRef task) noexcept;

/// Runs tasks as RunTasks does, for a step that reports it when there isn't enough memory: a task
/// of RunTasks must not throw, so there the program would end. `task` is callable with a task's
/// index, and may throw, as the standard library does when memory runs out. The tasks that haven't
/// begun then skip their work. Returns whether every task ran to its end.
template <class Task>
[[nodiscard]] bool TryTasks(Executor* executor, std::size_t taskCount, const Task& task) noexcept {
    std::atomic<bool> failed = false;
    RunTasks(executor, taskCount, [&](std::size_t index) {
        if (failed.load(std::memory_order_relaxed)) {
            return;
        }
        try {
            task(index);
        } catch (...) {
            failed.store(true, std::memory_order_relaxed);
        }
    });
    return !failed.load(std::memory_order_relaxed);
}

/// Whether the calling thread is running one of the library's tasks right now. The library logs
/// only outside them.
[[nodiscard]] bool InsideTask() noexcept;

} // namespace CityGrammar::Detail
