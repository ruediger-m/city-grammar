#pragma once

#include <CityGrammar/Result.hpp>

#include <filesystem>
#include <string>
#include <string_view>

// The files the tool reads and writes. Paths and texts are UTF-8 on every system.

namespace CityGrammar::Cli {

/// The path of a file the arguments name. CLI11 has made the arguments UTF-8 (ensure_utf8), and
/// on Windows a path made from a plain string would read them in the system's code page.
[[nodiscard]] std::filesystem::path PathOf(std::string_view utf8);

/// The whole text of the file at `path`, byte for byte. Returns ErrorCode::OutOfRange with a
/// message that names `option`, such as "--rules", and the path when the file can't be read.
[[nodiscard]] Result<std::string> ReadFile(const std::string& path, std::string_view option);

/// Writes `bytes` into the file at `path`, replacing what was there. It writes a file beside it
/// first and then renames that, so that a failure leaves no half-written file, and an existing
/// one stays as it was. Returns ErrorCode::FileWriteFailed with a message that names `option`,
/// such as "--plan", and the path when the file can't be written.
[[nodiscard]] Result<void> WriteFile(const std::string& path, std::string_view option,
                                     std::string_view bytes);

/// Writes `bytes` to stdout as they are: on Windows too, no line end becomes another.
void WriteToStdout(std::string_view bytes);

} // namespace CityGrammar::Cli
