#include "Basics/LogLine.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

namespace CityGrammar {

class FileLogSink::File {
public:
    // Write holds it for a whole line, so lines from different threads never interleave.
    std::mutex mMutex;
    std::ofstream mStream;
};

namespace {

// The length of a rotated log's time, such as "2026-11-20T14.03.12".
constexpr std::size_t kRotationTimeLength = 19;
// The most `_n` suffixes Open tries for a rotated log's name before it gives up: more runs than
// that within one second are a script gone wrong.
constexpr std::uint32_t kMaxRotationSuffix = 999;

// The path as UTF-8, for messages. Throws if it has no UTF-8 form, such as a Windows path with
// half a surrogate pair in it.
std::string PathText(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return {reinterpret_cast<const char*>(text.data()), text.size()};
}

Unexpected WriteFailed(std::string message) {
    return Unexpected(Error{.mCode = ErrorCode::FileWriteFailed, .mMessage = std::move(message)});
}

// WriteFailed for a catch block, with the message formatted as std::format does. An exception from
// a catch block of Open would end the program (ADR 0002), so without the memory for a message the
// error has none.
template <class... Args>
Unexpected WriteThrew(std::format_string<Args...> format, Args&&... args) noexcept {
    try {
        return WriteFailed(std::format(format, std::forward<Args>(args)...));
    } catch (...) {
        return WriteFailed({});
    }
}

// The name a log rotates to: `<stem>_<time><extension>`, or `<stem>_<time>_<n><extension>` when
// that is taken.
std::filesystem::path RotatedPath(const std::filesystem::path& log, const std::string& time,
                                  std::uint32_t suffix) {
    std::string name = time;
    if (suffix > 0) {
        name += std::format("_{}", suffix);
    }
    std::filesystem::path file = log.stem();
    file += "_";
    file += name;
    file += log.extension();
    return log.parent_path() / file;
}

// A rotated log found next to the log, with what its name says, newest first when sorted.
struct RotatedLog {
    std::filesystem::path mPath;
    std::string mTime;
    std::uint32_t mSuffix = 0;
};

// UTF-8 text that holds only ASCII, as a std::string.
std::string AsciiText(std::u8string_view text) {
    return {reinterpret_cast<const char*>(text.data()), text.size()};
}

bool IsDigit(char8_t character) {
    return character >= u8'0' && character <= u8'9';
}

// Whether the text is a rotation time: "DDDD-DD-DDTDD.DD.DD", with digits for D.
bool IsRotationTime(std::u8string_view text) {
    constexpr std::string_view kPattern = "DDDD-DD-DDTDD.DD.DD";
    static_assert(kPattern.size() == kRotationTimeLength);
    if (text.size() != kPattern.size()) {
        return false;
    }
    for (std::size_t index = 0; index < text.size(); ++index) {
        const bool matches = kPattern[index] == 'D'
                                 ? IsDigit(text[index])
                                 : text[index] == static_cast<char8_t>(kPattern[index]);
        if (!matches) {
            return false;
        }
    }
    return true;
}

// What a file name says if it is exactly `<prefix><time><extension>` or
// `<prefix><time>_<n><extension>`, with `prefix` the log's stem and an underscore. Any other name
// gives nothing, so Open never deletes a file it didn't name.
std::optional<RotatedLog> ParseRotated(const std::filesystem::path& file, std::u8string_view prefix,
                                       std::u8string_view extension) {
    std::u8string name;
    try {
        name = file.filename().u8string();
    } catch (const std::system_error&) {
        // It has no UTF-8 form. Every name Open gives has one, because the log's own path does.
        return std::nullopt;
    }
    const std::u8string_view text = name;
    if (text.size() < prefix.size() + kRotationTimeLength + extension.size() ||
        !text.starts_with(prefix) || !text.ends_with(extension)) {
        return std::nullopt;
    }
    const std::u8string_view middle =
        text.substr(prefix.size(), text.size() - prefix.size() - extension.size());
    const std::u8string_view time = middle.substr(0, kRotationTimeLength);
    if (!IsRotationTime(time)) {
        return std::nullopt;
    }

    RotatedLog log{.mPath = file, .mTime = AsciiText(time)};
    const std::u8string_view rest = middle.substr(kRotationTimeLength);
    if (rest.empty()) {
        return log;
    }
    const std::u8string_view digits = rest.substr(1);
    if (rest.front() != u8'_' || digits.empty() || digits.size() > 9 ||
        !std::ranges::all_of(digits, IsDigit)) {
        return std::nullopt;
    }
    // At most 9 digits, so the number fits.
    const std::string number = AsciiText(digits);
    static_cast<void>(std::from_chars(number.data(), number.data() + number.size(), log.mSuffix));
    return log;
}

// Deletes the oldest rotated logs next to the log, so the kKeptLogs newest stay. Failures are no
// error: an old log that can't be deleted stays.
void PruneRotatedLogs(const std::filesystem::path& log) {
    const std::filesystem::path folder = log.parent_path().empty() ? "." : log.parent_path();
    const std::u8string prefix = log.stem().u8string() + u8"_";
    const std::u8string extension = log.extension().u8string();

    std::vector<RotatedLog> rotated;
    std::error_code error;
    for (std::filesystem::directory_iterator entry(folder, error), end; !error && entry != end;
         entry.increment(error)) {
        std::error_code typeError;
        if (!entry->is_regular_file(typeError)) {
            continue;
        }
        if (std::optional<RotatedLog> parsed = ParseRotated(entry->path(), prefix, extension)) {
            rotated.push_back(std::move(*parsed));
        }
    }
    if (rotated.size() <= FileLogSink::kKeptLogs) {
        return;
    }
    // Newest first: the time in the name sorts as text, and a later suffix was written later.
    std::ranges::sort(rotated, [](const RotatedLog& left, const RotatedLog& right) {
        return std::tie(left.mTime, left.mSuffix) > std::tie(right.mTime, right.mSuffix);
    });
    for (std::size_t index = FileLogSink::kKeptLogs; index < rotated.size(); ++index) {
        std::error_code removeError;
        std::filesystem::remove(rotated[index].mPath, removeError);
    }
}

// Renames an existing log after its last-write time, then prunes the old ones.
Result<void> RotateLog(const std::filesystem::path& log) {
    std::error_code error;
    const std::filesystem::file_time_type writeTime = std::filesystem::last_write_time(log, error);
    if (error) {
        return WriteFailed(std::format(
            "Could not rotate the log file {}: its last-write time can't be read", PathText(log)));
    }
    const std::string time = Detail::FormatRotationTime(
        Detail::ToLocalTime(std::chrono::clock_cast<std::chrono::system_clock>(writeTime)));

    std::optional<std::filesystem::path> rotated;
    for (std::uint32_t suffix = 0; suffix <= kMaxRotationSuffix && !rotated; ++suffix) {
        std::filesystem::path candidate = RotatedPath(log, time, suffix);
        std::error_code existsError;
        if (!std::filesystem::exists(candidate, existsError) && !existsError) {
            rotated = std::move(candidate);
        }
    }
    if (!rotated) {
        return WriteFailed(std::format("Could not rotate the log file {}: every name for its time "
                                       "{} is taken",
                                       PathText(log), time));
    }
    std::filesystem::rename(log, *rotated, error);
    if (error) {
        return WriteFailed(
            std::format("Could not rotate the log file {}: it can't be renamed to {}",
                        PathText(log), PathText(*rotated)));
    }
    PruneRotatedLogs(log);
    return {};
}

} // namespace

Result<std::shared_ptr<FileLogSink>> FileLogSink::Open(const std::filesystem::path& path,
                                                       LogLevel highestLevel) noexcept {
    // Converted before anything on the disk changes, and outside the try block below, so that its
    // handlers have the text and need not convert a path that can't be converted.
    std::string pathText;
    try {
        pathText = PathText(path);
    } catch (const std::system_error&) {
        return WriteThrew("Could not open the log file: its path can't be written as UTF-8");
    } catch (...) {
        // Such as want of memory, which says nothing about the path.
        return WriteThrew("Could not open the log file");
    }

    try {
        std::error_code error;
        const std::filesystem::file_status status = std::filesystem::status(path, error);
        if (std::filesystem::exists(status)) {
            if (!std::filesystem::is_regular_file(status)) {
                return WriteFailed(
                    std::format("Could not open the log file {}: it is not a file", pathText));
            }
            if (Result<void> rotated = RotateLog(path); !rotated) {
                return Unexpected(std::move(rotated).error());
            }
        }

        auto sink = std::make_shared<FileLogSink>(Token{}, highestLevel);
        sink->mFile->mStream.open(path, std::ios::out | std::ios::binary | std::ios::trunc);
        if (!sink->mFile->mStream.is_open()) {
            const std::filesystem::path folder = path.parent_path();
            std::error_code folderError;
            if (!folder.empty() && !std::filesystem::is_directory(folder, folderError)) {
                return WriteFailed(std::format(
                    "Could not open the log file {}: its folder doesn't exist", pathText));
            }
            return WriteFailed(std::format("Could not open the log file {} for writing", pathText));
        }
        return sink;
    } catch (const std::exception& exception) {
        return WriteThrew("Could not open the log file {}: {}", pathText, exception.what());
    } catch (...) {
        return WriteThrew("Could not open the log file {}", pathText);
    }
}

FileLogSink::FileLogSink(Token /*token*/, LogLevel highestLevel) noexcept
    : mHighestLevel(highestLevel), mFile(std::make_unique<File>()) {}

FileLogSink::~FileLogSink() = default;

LogLevel FileLogSink::HighestLevel() const noexcept {
    return mHighestLevel;
}

void FileLogSink::Write(const LogRecord& record) noexcept {
    if (record.mLevel > mHighestLevel) {
        return;
    }
    const std::string line = Detail::FormatLogLine(record);
    const std::lock_guard lock(mFile->mMutex);
    mFile->mStream.write(line.data(), static_cast<std::streamsize>(line.size()));
    mFile->mStream.flush();
}

} // namespace CityGrammar
