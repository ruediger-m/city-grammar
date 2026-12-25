#include "Basics/LogLine.hpp"
#include "TempFolder.hpp"
#include "fakes/RecordingLogSink.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <regex>
#include <set>
#include <string>
#include <thread>
#include <vector>

using CityGrammar::ErrorCode;
using CityGrammar::FileLogSink;
using CityGrammar::LogLevel;
using CityGrammar::LogRecord;
using CityGrammar::LogSource;
using CityGrammar::Testing::RecordingLogSink;
using CityGrammar::Testing::TempFolder;

namespace {

// A line of the log: the time with its UTC offset, the level, the source and the message.
const std::regex kLinePattern(
    R"(^(\d{4})-(\d{2})-(\d{2})T(\d{2}):(\d{2}):(\d{2})\.(\d{3})([+-])(\d{2}):(\d{2}) ([a-z]+) ([a-z]+) (.*)$)");

// A rotated log's name: the stem, the time with dots, an optional suffix and the extension.
const std::regex kRotatedPattern(R"(^run_(\d{4}-\d{2}-\d{2}T\d{2}\.\d{2}\.\d{2})(_\d+)?\.log$)");

std::vector<std::string> ReadLines(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<std::string> lines;
    for (std::string line; std::getline(file, line);) {
        lines.push_back(line);
    }
    return lines;
}

void WriteText(const std::filesystem::path& path, const std::string& text) {
    std::ofstream file(path, std::ios::binary);
    file << text;
}

// The file names in the folder, sorted.
std::vector<std::string> FileNames(const std::filesystem::path& folder) {
    std::vector<std::string> names;
    for (const std::filesystem::directory_entry& entry :
         std::filesystem::directory_iterator(folder)) {
        names.push_back(entry.path().filename().string());
    }
    std::ranges::sort(names);
    return names;
}

// The names of the files in the folder that are rotated logs of run.log, sorted.
std::vector<std::string> RotatedNames(const std::filesystem::path& folder) {
    std::vector<std::string> names;
    for (const std::filesystem::directory_entry& entry :
         std::filesystem::directory_iterator(folder)) {
        const std::string name = entry.path().filename().string();
        if (entry.is_regular_file() && std::regex_match(name, kRotatedPattern)) {
            names.push_back(name);
        }
    }
    std::ranges::sort(names);
    return names;
}

// Writes one record and returns the line FileLogSink wrote for it.
std::string LineFor(const TempFolder& folder, const LogRecord& record) {
    const std::filesystem::path path = folder.Path() / "line.log";
    {
        auto sink = FileLogSink::Open(path, LogLevel::Debug);
        EXPECT_TRUE(sink.has_value());
        (*sink)->Write(record);
    }
    const std::vector<std::string> lines = ReadLines(path);
    EXPECT_EQ(lines.size(), 1U);
    std::filesystem::remove(path);
    return lines.empty() ? std::string{} : lines.front();
}

// The instant a line's time stands for: its local time minus its UTC offset.
std::chrono::sys_time<std::chrono::milliseconds> InstantOf(const std::smatch& match) {
    const auto number = [&match](std::size_t group) {
        return std::stoi(match[group].str());
    };
    const std::chrono::sys_days date{std::chrono::year{number(1)} /
                                     std::chrono::month{static_cast<unsigned>(number(2))} /
                                     std::chrono::day{static_cast<unsigned>(number(3))}};
    const auto local = date + std::chrono::hours{number(4)} + std::chrono::minutes{number(5)} +
                       std::chrono::seconds{number(6)} + std::chrono::milliseconds{number(7)};
    const std::chrono::minutes offset{(match[8].str() == "-" ? -1 : 1) *
                                      (number(9) * 60 + number(10))};
    return local - offset;
}

// The name a log last written at `time` rotates to, from the local time the line format uses.
std::string RotatedNameAt(std::chrono::system_clock::time_point time) {
    return std::format("run_{}.log", CityGrammar::Detail::FormatRotationTime(
                                         CityGrammar::Detail::ToLocalTime(time)));
}

void SetLastWriteTime(const std::filesystem::path& path,
                      std::chrono::system_clock::time_point time) {
    std::filesystem::last_write_time(path, std::chrono::clock_cast<std::chrono::file_clock>(time));
}

// A log's name that is no valid Unicode, though the file system takes it. On Windows it holds half
// a surrogate pair, which has no UTF-8 form. On Linux names are bytes, which nothing converts, so
// the name only holds a byte that UTF-8 never uses.
std::filesystem::path NameThatIsNotUnicode() {
#if defined(_WIN32)
    return L"run\xD800.log";
#else
    return "run\xFF.log";
#endif
}

constexpr auto kSomeTime = std::chrono::sys_days{std::chrono::year{2026} / 11 / 20} +
                           std::chrono::hours{13} + std::chrono::minutes{3} +
                           std::chrono::seconds{12};

} // namespace

TEST(Log, LevelsAndSourcesHaveTheirLogNames) {
    EXPECT_EQ(CityGrammar::ToString(LogLevel::Error), "error");
    EXPECT_EQ(CityGrammar::ToString(LogLevel::Warning), "warning");
    EXPECT_EQ(CityGrammar::ToString(LogLevel::Info), "info");
    EXPECT_EQ(CityGrammar::ToString(LogLevel::Debug), "debug");
    EXPECT_EQ(CityGrammar::ToString(static_cast<LogLevel>(99)), "unknown");

    EXPECT_EQ(CityGrammar::ToString(LogSource::Host), "host");
    EXPECT_EQ(CityGrammar::ToString(LogSource::Settlement), "settlement");
    EXPECT_EQ(CityGrammar::ToString(LogSource::Plan), "plan");
    EXPECT_EQ(CityGrammar::ToString(static_cast<LogSource>(99)), "unknown");
}

TEST(Log, LevelsGoFromMostImportantToMostDetailed) {
    EXPECT_LT(LogLevel::Error, LogLevel::Warning);
    EXPECT_LT(LogLevel::Warning, LogLevel::Info);
    EXPECT_LT(LogLevel::Info, LogLevel::Debug);
}

TEST(Log, LogWritesARecordStampedWithTheCurrentTime) {
    RecordingLogSink sink(LogLevel::Info);
    const auto before = std::chrono::system_clock::now();
    CityGrammar::Log(&sink, LogLevel::Warning, LogSource::Host, "Something to look at");
    const auto after = std::chrono::system_clock::now();

    const std::vector<RecordingLogSink::Record> records = sink.Records();
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].mLevel, LogLevel::Warning);
    EXPECT_EQ(records[0].mSource, LogSource::Host);
    EXPECT_EQ(records[0].mMessage, "Something to look at");
    EXPECT_GE(records[0].mTime, before);
    EXPECT_LE(records[0].mTime, after);
}

TEST(Log, LogSkipsANullSinkAndLevelsTheSinkDoesNotWant) {
    CityGrammar::Log(nullptr, LogLevel::Error, LogSource::Host, "Nowhere to go");

    RecordingLogSink sink(LogLevel::Info);
    CityGrammar::Log(&sink, LogLevel::Debug, LogSource::Host, "Too detailed");
    CityGrammar::Log(&sink, LogLevel::Info, LogSource::Host, "Just right");
    const std::vector<RecordingLogSink::Record> records = sink.Records();
    ASSERT_EQ(records.size(), 1U);
    EXPECT_EQ(records[0].mMessage, "Just right");
}

TEST(FileLogSink, WritesOneLinePerRecordWithTimeLevelSourceAndMessage) {
    const TempFolder folder;
    const std::filesystem::path path = folder.Path() / "run.log";
    {
        auto sink = FileLogSink::Open(path, LogLevel::Debug);
        ASSERT_TRUE(sink.has_value());
        EXPECT_EQ((*sink)->HighestLevel(), LogLevel::Debug);
        (*sink)->Write(LogRecord{.mLevel = LogLevel::Info,
                                 .mSource = LogSource::Settlement,
                                 .mMessage = "Generated the Settlement",
                                 .mTime = std::chrono::system_clock::now()});
        (*sink)->Write(LogRecord{.mLevel = LogLevel::Debug,
                                 .mSource = LogSource::Host,
                                 .mMessage = "Closing",
                                 .mTime = std::chrono::system_clock::now()});
    }

    const std::vector<std::string> lines = ReadLines(path);
    ASSERT_EQ(lines.size(), 2U);
    std::smatch match;
    ASSERT_TRUE(std::regex_match(lines[0], match, kLinePattern)) << lines[0];
    EXPECT_EQ(match[11].str(), "info");
    EXPECT_EQ(match[12].str(), "settlement");
    EXPECT_EQ(match[13].str(), "Generated the Settlement");
    ASSERT_TRUE(std::regex_match(lines[1], match, kLinePattern)) << lines[1];
    EXPECT_EQ(match[11].str(), "debug");
    EXPECT_EQ(match[12].str(), "host");
    EXPECT_EQ(match[13].str(), "Closing");
}

TEST(FileLogSink, LineTimeIsTheRecordTimeInLocalTimeWithItsUtcOffset) {
    const TempFolder folder;
    // Winter and summer, so a zone with daylight saving time shows both offsets, and the last
    // millisecond of a day, which local time may carry into the next one.
    for (const std::chrono::system_clock::time_point time :
         {std::chrono::system_clock::time_point{
              std::chrono::sys_days{std::chrono::year{2026} / 1 / 15} + std::chrono::hours{12} +
              std::chrono::minutes{34} + std::chrono::seconds{56} + std::chrono::milliseconds{789}},
          std::chrono::system_clock::time_point{
              std::chrono::sys_days{std::chrono::year{2026} / 7 / 15} + std::chrono::hours{3} +
              std::chrono::minutes{4} + std::chrono::seconds{5} + std::chrono::milliseconds{6}},
          std::chrono::system_clock::time_point{
              std::chrono::sys_days{std::chrono::year{2026} / 11 / 20} + std::chrono::hours{23} +
              std::chrono::minutes{59} + std::chrono::seconds{59} +
              std::chrono::milliseconds{999}}}) {
        const std::string line = LineFor(
            folder,
            LogRecord{.mLevel = LogLevel::Info, .mSource = LogSource::Settlement, .mTime = time});
        std::smatch match;
        ASSERT_TRUE(std::regex_match(line, match, kLinePattern)) << line;
        EXPECT_EQ(InstantOf(match), std::chrono::floor<std::chrono::milliseconds>(time)) << line;
    }
}

TEST(FileLogSink, LineBreaksInAMessageStayOnOneLine) {
    const TempFolder folder;
    const std::string line = LineFor(folder, LogRecord{.mLevel = LogLevel::Warning,
                                                       .mSource = LogSource::Host,
                                                       .mMessage = "first\nsecond\r\nthird",
                                                       .mTime = std::chrono::system_clock::now()});
    std::smatch match;
    ASSERT_TRUE(std::regex_match(line, match, kLinePattern)) << line;
    EXPECT_EQ(match[13].str(), R"(first\nsecond\r\nthird)");
}

TEST(FileLogSink, DropsRecordsMoreDetailedThanItsLevel) {
    const TempFolder folder;
    const std::filesystem::path path = folder.Path() / "run.log";
    {
        auto sink = FileLogSink::Open(path);
        ASSERT_TRUE(sink.has_value());
        EXPECT_EQ((*sink)->HighestLevel(), LogLevel::Info);
        for (const LogLevel level :
             {LogLevel::Error, LogLevel::Warning, LogLevel::Info, LogLevel::Debug}) {
            (*sink)->Write(LogRecord{.mLevel = level,
                                     .mSource = LogSource::Host,
                                     .mMessage = CityGrammar::ToString(level),
                                     .mTime = std::chrono::system_clock::now()});
        }
    }
    const std::vector<std::string> lines = ReadLines(path);
    ASSERT_EQ(lines.size(), 3U);
    EXPECT_TRUE(lines[0].ends_with(" error host error"));
    EXPECT_TRUE(lines[1].ends_with(" warning host warning"));
    EXPECT_TRUE(lines[2].ends_with(" info host info"));
}

TEST(FileLogSink, LinesFromManyThreadsNeverMix) {
    constexpr int kThreads = 8;
    constexpr int kRecordsPerThread = 200;
    const TempFolder folder;
    const std::filesystem::path path = folder.Path() / "run.log";
    {
        auto opened = FileLogSink::Open(path);
        ASSERT_TRUE(opened.has_value());
        FileLogSink& sink = **opened;
        std::vector<std::thread> threads;
        for (int thread = 0; thread < kThreads; ++thread) {
            threads.emplace_back([&sink, thread] {
                for (int record = 0; record < kRecordsPerThread; ++record) {
                    const std::string message = std::format("thread {} record {}", thread, record);
                    sink.Write(LogRecord{.mLevel = LogLevel::Info,
                                         .mSource = LogSource::Host,
                                         .mMessage = message,
                                         .mTime = std::chrono::system_clock::now()});
                }
            });
        }
        for (std::thread& thread : threads) {
            thread.join();
        }
    }

    const std::vector<std::string> lines = ReadLines(path);
    ASSERT_EQ(lines.size(), static_cast<std::size_t>(kThreads * kRecordsPerThread));
    std::set<std::string> messages;
    for (const std::string& line : lines) {
        std::smatch match;
        ASSERT_TRUE(std::regex_match(line, match, kLinePattern)) << line;
        messages.insert(match[13].str());
    }
    EXPECT_EQ(messages.size(), lines.size());
}

TEST(FileLogSink, OpenFailsWhenTheFolderIsMissing) {
    const TempFolder folder;
    const std::filesystem::path path = folder.Path() / "missing" / "run.log";
    const auto sink = FileLogSink::Open(path);
    ASSERT_FALSE(sink.has_value());
    EXPECT_EQ(sink.error().mCode, ErrorCode::FileWriteFailed);
    EXPECT_NE(sink.error().mMessage.find("run.log"), std::string::npos) << sink.error().mMessage;
    EXPECT_NE(sink.error().mMessage.find("folder doesn't exist"), std::string::npos)
        << sink.error().mMessage;
    EXPECT_FALSE(std::filesystem::exists(path.parent_path()));
}

TEST(FileLogSink, OpenFailsOnAFolder) {
    const TempFolder folder;
    const std::filesystem::path path = folder.Path() / "run.log";
    std::filesystem::create_directory(path);
    const auto sink = FileLogSink::Open(path);
    ASSERT_FALSE(sink.has_value());
    EXPECT_EQ(sink.error().mCode, ErrorCode::FileWriteFailed);
    EXPECT_NE(sink.error().mMessage.find("not a file"), std::string::npos) << sink.error().mMessage;
    EXPECT_EQ(FileNames(folder.Path()), std::vector<std::string>{"run.log"});
}

TEST(FileLogSink, OpenFailsWhenTheFolderIsMissingAndTheNameIsNotUnicode) {
    const TempFolder folder;
    const auto sink = FileLogSink::Open(folder.Path() / "missing" / NameThatIsNotUnicode());
    ASSERT_FALSE(sink.has_value());
    EXPECT_EQ(sink.error().mCode, ErrorCode::FileWriteFailed);
#if defined(_WIN32)
    // The name has no UTF-8 form, so Open stops before it looks for the folder.
    EXPECT_NE(sink.error().mMessage.find("UTF-8"), std::string::npos) << sink.error().mMessage;
#else
    EXPECT_NE(sink.error().mMessage.find("its folder doesn't exist"), std::string::npos)
        << sink.error().mMessage;
#endif
}

#if defined(_WIN32)
// Only Windows has names without a UTF-8 form. Linux opens and rotates such a log like any other.
TEST(FileLogSink, OpenLeavesALogAloneWhoseNameHasNoUtf8Form) {
    const TempFolder folder;
    const std::filesystem::path path = folder.Path() / NameThatIsNotUnicode();
    WriteText(path, "the last run\n");
    const auto sink = FileLogSink::Open(path);
    ASSERT_FALSE(sink.has_value());
    EXPECT_EQ(sink.error().mCode, ErrorCode::FileWriteFailed);
    EXPECT_NE(sink.error().mMessage.find("UTF-8"), std::string::npos) << sink.error().mMessage;
    EXPECT_EQ(ReadLines(path), std::vector<std::string>{"the last run"});
}
#endif

TEST(FileLogSink, OpenCreatesANewLogWithoutRotating) {
    const TempFolder folder;
    const auto sink = FileLogSink::Open(folder.Path() / "run.log");
    ASSERT_TRUE(sink.has_value());
    EXPECT_EQ(FileNames(folder.Path()), std::vector<std::string>{"run.log"});
}

TEST(FileLogSink, OpenRenamesAnExistingLogAfterItsLastWriteTime) {
    const TempFolder folder;
    const std::filesystem::path path = folder.Path() / "run.log";
    WriteText(path, "the last run\n");
    SetLastWriteTime(path, kSomeTime);
    {
        auto sink = FileLogSink::Open(path);
        ASSERT_TRUE(sink.has_value());
        CityGrammar::Log(sink->get(), LogLevel::Info, LogSource::Host, "this run");
    }

    const std::string rotated = RotatedNameAt(kSomeTime);
    EXPECT_EQ(FileNames(folder.Path()), (std::vector<std::string>{"run.log", rotated}));
    EXPECT_EQ(ReadLines(folder.Path() / rotated), std::vector<std::string>{"the last run"});
    const std::vector<std::string> lines = ReadLines(path);
    ASSERT_EQ(lines.size(), 1U);
    EXPECT_TRUE(lines[0].ends_with(" info host this run")) << lines[0];
}

TEST(FileLogSink, RotatedNameIsTheLastWriteTimeOnTheWallClock) {
    // A log written just now rotates to a name within seconds of now: the file clock's conversion
    // to the system clock adds no leap seconds.
    const TempFolder folder;
    const std::filesystem::path path = folder.Path() / "run.log";
    const auto before = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    WriteText(path, "the last run\n");
    ASSERT_TRUE(FileLogSink::Open(path).has_value());
    const auto after = std::chrono::system_clock::now();

    const std::vector<std::string> rotated = RotatedNames(folder.Path());
    ASSERT_EQ(rotated.size(), 1U);
    std::set<std::string> expected;
    for (auto time = before - std::chrono::seconds{2}; time <= after;
         time += std::chrono::seconds{1}) {
        expected.insert(RotatedNameAt(time));
    }
    EXPECT_TRUE(expected.contains(rotated.front())) << rotated.front();
}

TEST(FileLogSink, OpenAddsASuffixWhenTheRotatedNameIsTaken) {
    const TempFolder folder;
    const std::filesystem::path path = folder.Path() / "run.log";
    const std::string first = RotatedNameAt(kSomeTime);
    const std::string stem = first.substr(0, first.size() - 4);
    for (int run = 1; run <= 3; ++run) {
        WriteText(path, std::format("run {}\n", run));
        SetLastWriteTime(path, kSomeTime);
        ASSERT_TRUE(FileLogSink::Open(path).has_value());
    }

    EXPECT_EQ(ReadLines(folder.Path() / first), std::vector<std::string>{"run 1"});
    EXPECT_EQ(ReadLines(folder.Path() / (stem + "_1.log")), std::vector<std::string>{"run 2"});
    EXPECT_EQ(ReadLines(folder.Path() / (stem + "_2.log")), std::vector<std::string>{"run 3"});
}

TEST(FileLogSink, OpenKeepsTheTenNewestRotatedLogs) {
    const TempFolder folder;
    // Twelve older logs, the last two with the same second, so their suffix orders them.
    std::vector<std::string> old;
    for (int second = 0; second < 11; ++second) {
        old.push_back(std::format("run_2020-01-01T00.00.{:02}.log", second));
    }
    old.push_back("run_2020-01-01T00.00.10_1.log");
    for (const std::string& name : old) {
        WriteText(folder.Path() / name, name);
    }
    const std::filesystem::path path = folder.Path() / "run.log";
    WriteText(path, "the last run\n");
    SetLastWriteTime(path, kSomeTime);
    ASSERT_TRUE(FileLogSink::Open(path).has_value());

    // The one just rotated is the newest, then the nine newest old ones.
    std::vector<std::string> expected(old.begin() + 3, old.end());
    expected.push_back(RotatedNameAt(kSomeTime));
    std::ranges::sort(expected);
    EXPECT_EQ(RotatedNames(folder.Path()), expected);
    EXPECT_EQ(expected.size(), FileLogSink::kKeptLogs);
    EXPECT_TRUE(std::filesystem::exists(path));
}

TEST(FileLogSink, OpenDeletesOnlyFilesWhoseNamesMatchThePattern) {
    const TempFolder folder;
    for (int second = 0; second < 12; ++second) {
        WriteText(folder.Path() / std::format("run_2020-01-01T00.00.{:02}.log", second), "old");
    }
    // Older than every rotated log, but not one: none of them may go.
    const std::vector<std::string> others = {
        "run_2019-01-01T00.00.00.txt",   "run_2019-01-01T00.00.00.log.bak",
        "run_2019-01-01T00.00.00_x.log", "run_2019-01-01T00.00.00_.log",
        "run_2019-01-01T00.00.0.log",    "run_2019-01-01 00.00.00.log",
        "walk_2019-01-01T00.00.00.log",  "run_old.log",
        "xrun_2019-01-01T00.00.00.log",  "run_2019-01-01T00.00.00_1_2.log",
    };
    for (const std::string& name : others) {
        WriteText(folder.Path() / name, "keep");
    }
    std::filesystem::create_directory(folder.Path() / "run_2019-01-01T00.00.01.log");
    const std::filesystem::path path = folder.Path() / "run.log";
    WriteText(path, "the last run\n");
    SetLastWriteTime(path, kSomeTime);
    ASSERT_TRUE(FileLogSink::Open(path).has_value());

    for (const std::string& name : others) {
        EXPECT_TRUE(std::filesystem::exists(folder.Path() / name)) << name;
    }
    EXPECT_TRUE(std::filesystem::is_directory(folder.Path() / "run_2019-01-01T00.00.01.log"));
    EXPECT_EQ(RotatedNames(folder.Path()).size(), FileLogSink::kKeptLogs);
}

TEST(FileLogSink, OpenPrunesOldLogsBesideAFileWhoseNameIsNotUnicode) {
    const TempFolder folder;
    const std::filesystem::path other = folder.Path() / NameThatIsNotUnicode();
    WriteText(other, "keep");
    // With the one Open rotates, one more than it keeps.
    for (std::size_t second = 0; second < FileLogSink::kKeptLogs; ++second) {
        WriteText(folder.Path() / std::format("run_2020-01-01T00.00.{:02}.log", second), "old");
    }
    const std::filesystem::path path = folder.Path() / "run.log";
    WriteText(path, "the last run\n");
    SetLastWriteTime(path, kSomeTime);
    const auto sink = FileLogSink::Open(path);
    ASSERT_TRUE(sink.has_value()) << sink.error().mMessage;

    EXPECT_TRUE(std::filesystem::exists(folder.Path() / RotatedNameAt(kSomeTime)));
    EXPECT_FALSE(std::filesystem::exists(folder.Path() / "run_2020-01-01T00.00.00.log"));
    EXPECT_TRUE(std::filesystem::exists(folder.Path() / "run_2020-01-01T00.00.01.log"));
    EXPECT_TRUE(std::filesystem::exists(other));
}
