#pragma once

// The flag through which a host stops the work of a request, and the error a stopped step returns.

#include <CityGrammar/Result.hpp>

#include <atomic>

namespace CityGrammar::Detail {

/// Whether the host has set the flag `stop` that stops the work; false when there is none. Any
/// thread may read it, executor tasks too, so steps check it inside their long loops.
[[nodiscard]] inline bool IsStopped(const std::atomic<bool>* stop) noexcept {
    return stop != nullptr && stop->load(std::memory_order_relaxed);
}

/// The error that a step returns when the host has stopped it: ErrorCode::Stopped.
[[nodiscard]] inline Error StoppedError() {
    return Error{.mCode = ErrorCode::Stopped, .mMessage = "The work was stopped"};
}

} // namespace CityGrammar::Detail
