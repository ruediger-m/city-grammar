#pragma once

#include <CityGrammar/Executor.hpp>

#include <cstddef>

namespace CityGrammar::Detail {

/// Runs tasks 0 to `taskCount` − 1 on the executor, or on the calling thread in order when there
/// is none. The library runs every batch through here, never through Executor::Run
/// directly, so it keeps its side of the executor's contract: the caller picks `taskCount` from
/// the work, never from a thread count, and combines the results in task order. It must not be
/// called from inside a task, which is asserted.
void RunTasks(Executor* executor, std::size_t taskCount, TaskRef task) noexcept;

/// Whether the calling thread is running one of the library's tasks right now. The library logs
/// only outside them.
[[nodiscard]] bool InsideTask() noexcept;

} // namespace CityGrammar::Detail
