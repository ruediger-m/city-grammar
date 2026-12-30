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

std::string PlaceInFile(std::string_view path, const Error& error) {
    std::string where = std::format("{}:{}:{}: ", path, error.mLine, error.mColumn);
    if (!error.mKeyPath.empty()) {
        where += error.mKeyPath + ": ";
    }
    return where;
}

int PrintError(const Error& error, std::string_view where) {
    std::string prefix(where);
    if (prefix.empty() && !error.mKeyPath.empty()) {
        prefix = error.mKeyPath + ": ";
    }
    std::cerr << kProgramName << ": " << prefix << error.mMessage << '\n';
    return EXIT_FAILURE;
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
