#include "Basics/RunTasks.hpp"

#include "Basics/Assert.hpp"

#include <CityGrammar/Executor.hpp>

#include <cstddef>

namespace CityGrammar::Detail {

namespace {

// Whether the current thread is running one of the library's tasks. A host's executor may run
// tasks on any thread, so this is per thread.
thread_local bool sInsideTask = false;

} // namespace

void RunTasks(Executor* executor, std::size_t taskCount, TaskRef task) noexcept {
    // Never a batch from inside a task, so an executor needs no nested batches.
    CITY_GRAMMAR_ASSERT(!sInsideTask,
                        "the library must not run a batch of tasks from inside a task");
    if (taskCount == 0) {
        return;
    }

    const auto runTask = [task](std::size_t index) noexcept {
        const bool wasInsideTask = sInsideTask;
        sInsideTask = true;
        task(index);
        sInsideTask = wasInsideTask;
    };
    if (executor == nullptr) {
        for (std::size_t index = 0; index < taskCount; ++index) {
            runTask(index);
        }
        return;
    }
    executor->Run(taskCount, runTask);
}

bool InsideTask() noexcept {
    return sInsideTask;
}

} // namespace CityGrammar::Detail
