#pragma once

#include <CityGrammar/Log.hpp>

namespace CityGrammar::App {

/// Passes the library's log on to Godot, which shows it in the editor's Output panel and in the
/// terminal. A record starts with its source, such as "settlement: Generated ...". Godot's own
/// functions are safe to call from several threads, so Write is too.
class GodotLogSink final : public LogSink {
public:
    /// Always Info.
    [[nodiscard]] LogLevel HighestLevel() const noexcept override;

    /// Prints the record. An error also counts as one of Godot's own. A warning doesn't: it is
    /// about the Settlement, such as a church that found no room, and nothing is wrong with the
    /// app.
    void Write(const LogRecord& record) noexcept override;
};

} // namespace CityGrammar::App
