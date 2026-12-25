#pragma once

// The library writes its log through a sink the host passes in, the way work that needs many cores
// goes through an Executor (ADR 0002). There is no global logger.

#include <CityGrammar/Result.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string_view>

namespace CityGrammar {

/// How much a log record matters, from the most important level to the most detailed. A sink that
/// wants one level also wants every level before it, so levels compare with `<` and `<=`.
enum class LogLevel : std::int32_t {
    /// Something failed. The library returns its own failures as Results and never logs them, so
    /// this level is for hosts that write their own records through the same sink.
    Error = 0,
    /// Something a person should look at, though the call succeeded.
    Warning = 1,
    /// One line per call or step worth knowing about, such as a Settlement generated.
    Info = 2,
    /// Details for finding a problem, such as each generation step with its time.
    Debug = 3,
};

/// The level's name as the log spells it: "error", "warning", "info" or "debug". A value that is
/// not one of the levels gives "unknown".
[[nodiscard]] std::string_view ToString(LogLevel level) noexcept;

/// Which part of the library, or the host, wrote a log record. Sources keep their values: a new one
/// goes at the end.
enum class LogSource : std::int32_t {
    /// A host's own records, such as the command-line tool's. The library never writes this source.
    Host = 0,
    /// Generating a Settlement.
    Settlement = 1,
    /// Drawing a Plan.
    Plan = 2,
};

/// The source's short name as the log spells it: "host", "settlement" or "plan". A value that is
/// not one of the sources gives "unknown".
[[nodiscard]] std::string_view ToString(LogSource source) noexcept;

/// One log record. It refers to its message rather than owning it, so a sink that keeps a record
/// past Write must copy the message.
struct LogRecord {
    /// How much the record matters.
    LogLevel mLevel = LogLevel::Info;
    /// Which part of the library, or the host, wrote it.
    LogSource mSource = LogSource::Host;
    /// One or more sentences for people, in English, without a final newline. It stays valid only
    /// until the Write it was passed to returns.
    std::string_view mMessage = {};
    /// The wall-clock time the record was written at.
    std::chrono::system_clock::time_point mTime = {};
};

/// Where the library writes its log. A host passes one in with a request, and what that request
/// does is logged there. An app passes the records on to its engine's log, and a tool writes them
/// to a file with FileLogSink.
///
/// The library asks HighestLevel before it formats a record, so a record nobody wants costs one
/// comparison. It calls Write on the thread that called into it, never from inside an executor
/// task, so one call's records arrive in order. Several host threads may make requests with
/// one sink, so both functions must be safe to call from several threads at once; no order is
/// promised across threads. The library never reads anything back from a sink, so a Settlement is
/// the same bit for bit with any sink or none.
class LogSink {
public:
    virtual ~LogSink() = default;

    /// The most detailed level the sink wants: the library writes only records at this level or
    /// a more important one. It may change while the sink is in use, such as when a person turns on
    /// verbose logging.
    [[nodiscard]] virtual LogLevel HighestLevel() const noexcept = 0;

    /// Writes one record. It must not throw, because the library lets no exception out and the
    /// Godot app builds with exceptions off (ADR 0002).
    virtual void Write(const LogRecord& record) noexcept = 0;

protected:
    LogSink() = default;
    LogSink(const LogSink&) = default;
    LogSink(LogSink&&) = default;
    LogSink& operator=(const LogSink&) = default;
    LogSink& operator=(LogSink&&) = default;
};

/// Writes a record of the message to the sink, stamped with the current wall-clock time, if the
/// sink isn't null and wants the level. For hosts that write their own records through the sink
/// they gave the library.
void Log(LogSink* sink, LogLevel level, LogSource source, std::string_view message) noexcept;

/// A ready-made LogSink that writes a plain-text log file, for tools such as the command-line
/// tool. Each record becomes one line: the time in ISO 8601 local time with milliseconds and its
/// UTC offset, the level, the source and the message, separated by spaces, such as
/// `2026-11-20T14:03:12.345+01:00 info settlement Generated ...`. A line break inside a message
/// is written as `\n` or `\r`, so a record never spans two lines. Each line is flushed as it is
/// written, so the log survives a crash.
///
/// It rotates once per run: Open renames a log that already exists after its last-write time in
/// local time, so `town.log` becomes `town_2026-11-20T14.03.12.log` (dots, because Windows forbids
/// colons), with `_1`, `_2` and so on added when that name is taken. Then it deletes the oldest
/// rotated logs beyond the kKeptLogs newest. It deletes only files next to the log whose names
/// match that pattern exactly.
///
/// Write is safe to call from several threads at once; each record is one whole line.
class FileLogSink final : public LogSink {
    struct Token {
        explicit Token() = default;
    };

public:
    /// The number of rotated logs Open keeps next to the log, besides the log itself.
    static constexpr std::size_t kKeptLogs = 10;

    /// Rotates the log at `path` if it exists, then creates it anew, empty, for records up to
    /// `highestLevel`. Returns `ErrorCode::FileWriteFailed` if `path` is a folder, if the old log
    /// can't be renamed, or if the new one can't be created, such as when its folder doesn't
    /// exist. It returns the same, and leaves an old log as it is, if `path` can't be written as
    /// UTF-8, such as a Windows name with half a surrogate pair. Failing to delete an old rotated
    /// log is no error: it stays.
    [[nodiscard]] static Result<std::shared_ptr<FileLogSink>>
    Open(const std::filesystem::path& path, LogLevel highestLevel = LogLevel::Info) noexcept;

    /// For Open only: the Token type is private.
    FileLogSink(Token token, LogLevel highestLevel) noexcept;
    /// Closes the log file.
    ~FileLogSink() override;

    FileLogSink(const FileLogSink&) = delete;
    FileLogSink(FileLogSink&&) = delete;
    FileLogSink& operator=(const FileLogSink&) = delete;
    FileLogSink& operator=(FileLogSink&&) = delete;

    /// The level the sink was opened with.
    [[nodiscard]] LogLevel HighestLevel() const noexcept override;

    /// Appends the record as one line and flushes it, or drops it if its level is more detailed
    /// than HighestLevel. A failure to write, such as a full disk, is ignored.
    void Write(const LogRecord& record) noexcept override;

private:
    class File;

    LogLevel mHighestLevel;
    std::unique_ptr<File> mFile;
};

} // namespace CityGrammar
