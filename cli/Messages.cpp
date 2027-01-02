#include "Messages.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>

#include <cstdio>
#include <cstdlib>
#include <format>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

namespace CityGrammar::Cli {

Unexpected SettingsMistake(std::string message) {
    return Unexpected(Error{.mCode = ErrorCode::OutOfRange, .mMessage = std::move(message)});
}

std::string KeyPathOf(const Error& error) {
    return error.mKeyPath.empty() ? std::string() : error.mKeyPath + ": ";
}

std::string PlaceInFile(std::string_view path, const Error& error) {
    return std::format("{}:{}:{}: {}", path, error.mLine, error.mColumn, KeyPathOf(error));
}

int PrintError(const Error& error, std::string_view where) {
    const std::string prefix = where.empty() ? KeyPathOf(error) : std::string(where);
    std::cerr << kProgramName << ": " << prefix << error.mMessage << '\n';
    return EXIT_FAILURE;
}

void PrintWarning(std::string_view message) {
    std::cerr << kProgramName << ": " << ToString(LogLevel::Warning) << ": " << message << '\n';
}

LogLevel StderrLogSink::HighestLevel() const noexcept {
    return LogLevel::Warning;
}

void StderrLogSink::Write(const LogRecord& record) noexcept {
    const std::string_view level = ToString(record.mLevel);
    std::fprintf(stderr, "%s: %.*s: %.*s\n", kProgramName, static_cast<int>(level.size()),
                 level.data(), static_cast<int>(record.mMessage.size()), record.mMessage.data());
}

} // namespace CityGrammar::Cli
