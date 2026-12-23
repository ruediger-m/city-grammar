#pragma once

#include <CityGrammar/Log.hpp>

#include <chrono>
#include <cstdint>
#include <string>

namespace CityGrammar::Detail {

/// A wall-clock time broken down in the system's local time zone, with that zone's offset from UTC
/// at the time.
struct LocalTime {
    /// The year, such as 2026.
    std::int32_t mYear = 1970;
    /// The month, from 1 to 12.
    std::int32_t mMonth = 1;
    /// The day of the month, from 1 to 31.
    std::int32_t mDay = 1;
    /// The hour, from 0 to 23.
    std::int32_t mHour = 0;
    /// The minute, from 0 to 59.
    std::int32_t mMinute = 0;
    /// The second, from 0 to 59.
    std::int32_t mSecond = 0;
    /// The millisecond, from 0 to 999.
    std::int32_t mMillisecond = 0;
    /// How far local time is ahead of UTC, in minutes: 60 for UTC+01:00, −300 for UTC−05:00.
    std::int32_t mUtcOffsetMinutes = 0;
};

/// The time in the system's local time zone, rounded down to the millisecond. Where the C runtime
/// can't convert it, such as before 1970 on Windows, it gives the time in UTC with an offset of 0.
[[nodiscard]] LocalTime ToLocalTime(std::chrono::system_clock::time_point time) noexcept;

/// The line FileLogSink writes for a record, ending in a newline: ISO 8601 local time
/// with milliseconds and the UTC offset, then the level, the source and the message. Line breaks
/// in the message are written as `\n` and `\r`.
[[nodiscard]] std::string FormatLogLine(const LogRecord& record);

/// The time as a rotated log's name holds it: ISO 8601 local time to the second, with dots instead
/// of colons, such as "2026-11-20T14.03.12".
[[nodiscard]] std::string FormatRotationTime(const LocalTime& time);

} // namespace CityGrammar::Detail
