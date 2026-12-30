#include "SettlementFile/Version.hpp"

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace CityGrammar::Detail {

Version ThisVersion() noexcept {
    // lib/CMakeLists.txt sets these numbers for this file only.
    return {.mMajor = CITY_GRAMMAR_VERSION_MAJOR,
            .mMinor = CITY_GRAMMAR_VERSION_MINOR,
            .mPatch = CITY_GRAMMAR_VERSION_PATCH};
}

std::optional<Version> ParseVersion(std::string_view text) noexcept {
    std::array<std::uint32_t, 3> numbers = {};
    const char* at = text.data();
    const char* const end = text.data() + text.size();
    for (std::size_t i = 0; i < numbers.size(); ++i) {
        if (i > 0) {
            if (at == end || *at != '.') {
                return std::nullopt;
            }
            ++at;
        }
        // from_chars would also take a sign, which the version has none of.
        if (at == end || *at < '0' || *at > '9') {
            return std::nullopt;
        }
        const std::from_chars_result read = std::from_chars(at, end, numbers.at(i));
        if (read.ec != std::errc{}) {
            return std::nullopt;
        }
        at = read.ptr;
    }
    if (at != end) {
        return std::nullopt;
    }
    return Version{.mMajor = numbers[0], .mMinor = numbers[1], .mPatch = numbers[2]};
}

std::string VersionText(Version version) {
    return std::format("{}.{}.{}", version.mMajor, version.mMinor, version.mPatch);
}

} // namespace CityGrammar::Detail
