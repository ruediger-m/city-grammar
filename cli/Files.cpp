#include "Files.hpp"

#include <CityGrammar/Result.hpp>

#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace CityGrammar::Cli {

std::filesystem::path PathOf(std::string_view utf8) {
    return {std::u8string(utf8.begin(), utf8.end())};
}

Result<std::string> ReadFile(const std::string& path, std::string_view option) {
    std::ifstream file(PathOf(path), std::ios::binary);
    // peek() turns an error in reading, such as of a folder, into badbit. An empty file is a file
    // with mistakes, which the library names, though `text << file.rdbuf()` fails for it.
    const bool empty = file.peek() == std::ifstream::traits_type::eof();
    std::ostringstream text;
    if (!empty) {
        text << file.rdbuf();
    }
    if (!file.is_open() || file.bad() || !text) {
        return Unexpected(
            Error{.mCode = ErrorCode::OutOfRange,
                  .mMessage = std::format("{} \"{}\": the file can't be read.", option, path)});
    }
    return std::move(text).str();
}

Result<void> WriteFile(const std::string& path, std::string_view option, std::string_view bytes) {
    const std::filesystem::path target = PathOf(path);
    std::filesystem::path beside = target;
    beside += ".part";
    std::ofstream file(beside, std::ios::binary | std::ios::trunc);
    const bool opened = file.is_open();
    file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    file.close();
    std::error_code error;
    if (file) {
        // std::filesystem::rename replaces an existing file, also on Windows.
        std::filesystem::rename(beside, target, error);
    }
    if (!file || error) {
        if (opened) {
            std::error_code ignored;
            std::filesystem::remove(beside, ignored);
        }
        return Unexpected(
            Error{.mCode = ErrorCode::FileWriteFailed,
                  .mMessage = std::format("{} \"{}\": the file can't be written.", option, path)});
    }
    return {};
}

void WriteToStdout(std::string_view bytes) {
    std::fflush(stdout);
#ifdef _WIN32
    // In text mode, Windows would write each line feed as a carriage return and a line feed.
    const int mode = _setmode(_fileno(stdout), _O_BINARY);
#endif
    std::fwrite(bytes.data(), 1, bytes.size(), stdout);
    std::fflush(stdout);
#ifdef _WIN32
    if (mode != -1) {
        _setmode(_fileno(stdout), mode);
    }
#endif
}

} // namespace CityGrammar::Cli
