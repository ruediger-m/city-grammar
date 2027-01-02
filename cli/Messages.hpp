#pragma once

#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>

#include <string>
#include <string_view>

// What the tool says on stderr.

namespace CityGrammar::Cli {

/// The name the tool signs its output with: the program's own, from cli/CMakeLists.txt.
inline constexpr const char* kProgramName = CITY_GRAMMAR_PROGRAM_NAME;

/// A mistake in the settings, which the tool prints and ends with 1.
[[nodiscard]] Unexpected SettingsMistake(std::string message);

/// The key path of the mistake `error` and ": ", such as "village.lots.width: ", or empty when it
/// has none.
[[nodiscard]] std::string KeyPathOf(const Error& error);

/// Where the mistake `error` stands in the file at `path`: "path:line:column: ", then the key path
/// and ": " when it has one.
[[nodiscard]] std::string PlaceInFile(std::string_view path, const Error& error);

/// Prints the message of `error` on stderr, after `where`, or after its key path when `where` is
/// empty, and returns the exit code 1.
[[nodiscard]] int PrintError(const Error& error, std::string_view where = {});

/// Prints the warning `message` on stderr, signed with the tool's name, as the library's warnings
/// are.
void PrintWarning(std::string_view message);

/// Writes the library's warnings, and errors, to stderr, signed with the tool's name.
class StderrLogSink final : public LogSink {
public:
    [[nodiscard]] LogLevel HighestLevel() const noexcept override;
    void Write(const LogRecord& record) noexcept override;
};

} // namespace CityGrammar::Cli
