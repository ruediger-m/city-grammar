#pragma once

// A recording log sink for the tests: a fake at the log seam, as docs/coding-conventions.md asks.

#include <CityGrammar/Log.hpp>

#include <algorithm>
#include <chrono>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace CityGrammar::Testing {

/// Keeps a copy of every record it is given, with the thread that wrote it. It keeps records more
/// detailed than its level too, so a test can see that the library never sends one.
class RecordingLogSink final : public LogSink {
public:
    /// One record as the sink was given it.
    struct Record {
        LogLevel mLevel = LogLevel::Info;
        LogSource mSource = LogSource::Host;
        std::string mMessage;
        std::chrono::system_clock::time_point mTime;
        /// The thread that called Write.
        std::thread::id mThread;
    };

    /// A sink that asks for records up to `highestLevel`.
    explicit RecordingLogSink(LogLevel highestLevel = LogLevel::Debug) noexcept
        : mHighestLevel(highestLevel) {}

    [[nodiscard]] LogLevel HighestLevel() const noexcept override { return mHighestLevel; }

    void Write(const LogRecord& record) noexcept override {
        const std::lock_guard lock(mMutex);
        mRecords.push_back(Record{.mLevel = record.mLevel,
                                  .mSource = record.mSource,
                                  .mMessage = std::string(record.mMessage),
                                  .mTime = record.mTime,
                                  .mThread = std::this_thread::get_id()});
    }

    /// Every record so far, in the order they were written.
    [[nodiscard]] std::vector<Record> Records() const {
        const std::lock_guard lock(mMutex);
        return mRecords;
    }

    /// The records so far from one source, in the order they were written.
    [[nodiscard]] std::vector<Record> RecordsFrom(LogSource source) const {
        const std::lock_guard lock(mMutex);
        std::vector<Record> records;
        std::ranges::copy_if(mRecords, std::back_inserter(records),
                             [source](const Record& record) { return record.mSource == source; });
        return records;
    }

private:
    LogLevel mHighestLevel;
    mutable std::mutex mMutex;
    std::vector<Record> mRecords;
};

/// The records as the log hands them on, which refer to `records`, so they must not outlive it.
inline std::vector<LogRecord> AsLogRecords(const std::vector<RecordingLogSink::Record>& records) {
    std::vector<LogRecord> all;
    for (const RecordingLogSink::Record& record : records) {
        all.push_back({.mLevel = record.mLevel,
                       .mSource = record.mSource,
                       .mMessage = record.mMessage,
                       .mTime = record.mTime});
    }
    return all;
}

} // namespace CityGrammar::Testing
