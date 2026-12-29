#include "Plan/OriginValues.hpp"

#include "Rules/Utf8.hpp"

#include <CityGrammar/Plan.hpp>

#include <algorithm>
#include <cstddef>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace CityGrammar::Detail {

namespace {

// Why a name can't be a keyword of PNG, as the end of a sentence, or std::nullopt when it can.
std::optional<std::string> NameProblem(std::string_view name) {
    // Printable ASCII first, so that the bytes counted below are characters.
    if (!std::ranges::all_of(name,
                             [](char character) { return character >= ' ' && character <= '~'; })) {
        return std::string("holds a character that isn't printable ASCII");
    }
    if (name.empty() || name.size() > kMaxOriginNameLength) {
        return std::format("has {} characters, but may have 1 to {}", name.size(),
                           kMaxOriginNameLength);
    }
    if (name.front() == ' ' || name.back() == ' ') {
        return std::string("has a space at its start or end");
    }
    if (name.find("  ") != std::string_view::npos) {
        return std::string("has two spaces in a row");
    }
    return std::nullopt;
}

} // namespace

std::optional<std::string> OriginValuesProblem(std::span<const OriginValue> values) {
    for (std::size_t i = 0; i < values.size(); ++i) {
        const OriginValue& value = values[i];
        if (std::optional<std::string> problem = NameProblem(value.mName)) {
            return std::format("The name of origin value {} {}", i + 1, *problem);
        }
        if (!DecodeUtf8(value.mValue).mValid) {
            return std::format("The value of origin value {}, {}, isn't valid UTF-8", i + 1,
                               value.mName);
        }
    }
    return std::nullopt;
}

} // namespace CityGrammar::Detail
