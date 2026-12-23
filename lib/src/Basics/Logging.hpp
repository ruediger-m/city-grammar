#pragma once

// How the library's own code writes to the host's log sink.

#include "Basics/Assert.hpp"
#include "Basics/RunTasks.hpp"

#include <CityGrammar/Log.hpp>

#include <chrono>
#include <format>
#include <string>
#include <utility>

namespace CityGrammar::Detail {

/// Whether the sink wants records of this level: false for a null sink, so a request without
/// one pays one null check.
[[nodiscard]] inline bool Wants(const LogSink* sink, LogLevel level) noexcept {
    return sink != nullptr && level <= sink->HighestLevel();
}

/// Formats a record and writes it to the sink, only if the sink wants the level: a record nobody
/// wants is never formatted. The library logs per call or per step, never per building, and never
/// from inside an executor task, so one call's records arrive in order on its own thread.
/// Arguments that cost something to work out belong behind a Wants check.
template <class... Args>
void Log(LogSink* sink, LogLevel level, LogSource source, std::format_string<Args...> format,
         Args&&... args) noexcept {
    CITY_GRAMMAR_ASSERT(!InsideTask(), "the library must not log from inside an executor task");
    if (!Wants(sink, level)) {
        return;
    }
    const std::string message = std::format(format, std::forward<Args>(args)...);
    sink->Write(LogRecord{.mLevel = level,
                          .mSource = source,
                          .mMessage = message,
                          .mTime = std::chrono::system_clock::now()});
}

/// Measures how long a call takes, for the times its records report. It reads the clock only when
/// it is started, so a call that logs nothing never reads it.
class Stopwatch final {
public:
    /// Starts measuring now if `start` is true; otherwise ElapsedMs gives 0.
    explicit Stopwatch(bool start) noexcept
        : mStart(start ? std::chrono::steady_clock::now()
                       : std::chrono::steady_clock::time_point{}),
          mStarted(start) {}

    /// The milliseconds since the stopwatch started, or 0 if it never did.
    [[nodiscard]] double ElapsedMs() const noexcept {
        if (!mStarted) {
            return 0.0;
        }
        const std::chrono::duration<double, std::milli> elapsed =
            std::chrono::steady_clock::now() - mStart;
        return elapsed.count();
    }

private:
    std::chrono::steady_clock::time_point mStart;
    bool mStarted;
};

} // namespace CityGrammar::Detail
