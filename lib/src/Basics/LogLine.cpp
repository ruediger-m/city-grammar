#include "Basics/LogLine.hpp"

#include <CityGrammar/Log.hpp>

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <format>
#include <string>

namespace CityGrammar::Detail {

namespace {

// The broken-down local time of a time_t, from the C runtime's thread-safe function.
bool LocalTm(std::time_t time, std::tm& out) noexcept {
#if defined(_WIN32)
    return localtime_s(&out, &time) == 0;
#else
    return localtime_r(&time, &out) != nullptr;
#endif
}

} // namespace

LocalTime ToLocalTime(std::chrono::system_clock::time_point time) noexcept {
    using namespace std::chrono;
    const auto wholeMs = floor<milliseconds>(time);
    const auto wholeSeconds = floor<seconds>(wholeMs);
    const auto millisecond = static_cast<std::int32_t>((wholeMs - wholeSeconds).count());

    std::tm local{};
    if (!LocalTm(system_clock::to_time_t(wholeSeconds), local)) {
        const auto midnight = floor<days>(wholeSeconds);
        const year_month_day date{midnight};
        const hh_mm_ss clock{wholeSeconds - midnight};
        return LocalTime{
            .mYear = static_cast<std::int32_t>(date.year()),
            .mMonth = static_cast<std::int32_t>(static_cast<unsigned>(date.month())),
            .mDay = static_cast<std::int32_t>(static_cast<unsigned>(date.day())),
            .mHour = static_cast<std::int32_t>(clock.hours().count()),
            .mMinute = static_cast<std::int32_t>(clock.minutes().count()),
            .mSecond = static_cast<std::int32_t>(clock.seconds().count()),
            .mMillisecond = millisecond,
            .mUtcOffsetMinutes = 0,
        };
    }

    // The offset is the local clock read as if it were UTC, minus the time itself. Unlike
    // tm_gmtoff, this works with every C runtime, and it follows daylight saving time.
    const sys_seconds localAsUtc =
        sys_days{year{local.tm_year + 1900} / month{static_cast<unsigned>(local.tm_mon + 1)} /
                 day{static_cast<unsigned>(local.tm_mday)}} +
        hours{local.tm_hour} + minutes{local.tm_min} + seconds{local.tm_sec};
    return LocalTime{
        .mYear = local.tm_year + 1900,
        .mMonth = local.tm_mon + 1,
        .mDay = local.tm_mday,
        .mHour = local.tm_hour,
        .mMinute = local.tm_min,
        .mSecond = local.tm_sec,
        .mMillisecond = millisecond,
        .mUtcOffsetMinutes =
            static_cast<std::int32_t>(duration_cast<minutes>(localAsUtc - wholeSeconds).count()),
    };
}

std::string FormatLogLine(const LogRecord& record) {
    const LocalTime time = ToLocalTime(record.mTime);
    const char offsetSign = time.mUtcOffsetMinutes < 0 ? '-' : '+';
    const std::int32_t offset = std::abs(time.mUtcOffsetMinutes);
    std::string line = std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}.{:03}{}{:02}:{:02} {} {} ",
                                   time.mYear, time.mMonth, time.mDay, time.mHour, time.mMinute,
                                   time.mSecond, time.mMillisecond, offsetSign, offset / 60,
                                   offset % 60, ToString(record.mLevel), ToString(record.mSource));
    line.reserve(line.size() + record.mMessage.size() + 1);
    // One line per record, so a line break inside the message is written out.
    for (const char character : record.mMessage) {
        if (character == '\n') {
            line += "\\n";
        } else if (character == '\r') {
            line += "\\r";
        } else {
            line += character;
        }
    }
    line += '\n';
    return line;
}

std::string FormatRotationTime(const LocalTime& time) {
    return std::format("{:04}-{:02}-{:02}T{:02}.{:02}.{:02}", time.mYear, time.mMonth, time.mDay,
                       time.mHour, time.mMinute, time.mSecond);
}

} // namespace CityGrammar::Detail
