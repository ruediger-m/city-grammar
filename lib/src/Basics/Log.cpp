#include <CityGrammar/Log.hpp>

#include <chrono>
#include <string_view>

namespace CityGrammar {

std::string_view ToString(LogLevel level) noexcept {
    // No default: the compiler flags a level without a case.
    switch (level) {
    case LogLevel::Error:
        return "error";
    case LogLevel::Warning:
        return "warning";
    case LogLevel::Info:
        return "info";
    case LogLevel::Debug:
        return "debug";
    }
    return "unknown";
}

std::string_view ToString(LogSource source) noexcept {
    // No default: the compiler flags a source without a case.
    switch (source) {
    case LogSource::Host:
        return "host";
    case LogSource::Settlement:
        return "settlement";
    case LogSource::Plan:
        return "plan";
    }
    return "unknown";
}

void Log(LogSink* sink, LogLevel level, LogSource source, std::string_view message) noexcept {
    if (sink == nullptr || level > sink->HighestLevel()) {
        return;
    }
    sink->Write(LogRecord{.mLevel = level,
                          .mSource = source,
                          .mMessage = message,
                          .mTime = std::chrono::system_clock::now()});
}

} // namespace CityGrammar
