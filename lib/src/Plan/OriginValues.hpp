#pragma once

#include <CityGrammar/Plan.hpp>

#include <cstddef>
#include <optional>
#include <span>
#include <string>

// The check of the origin values that EncodeSvg and EncodePng write into their files.

namespace CityGrammar::Detail {

/// The most characters the name of an origin value may have, as a keyword of PNG.
inline constexpr std::size_t kMaxOriginNameLength = 79;

/// Why the origin values can't stand in a file, or std::nullopt when they can: a name that isn't
/// 1 to kMaxOriginNameLength characters of printable ASCII, has a space at either end or two
/// spaces in a row, or a value that isn't valid UTF-8. The sentence says which value, counted
/// from 1, and is the one EncodeSvg and EncodePng return.
[[nodiscard]] std::optional<std::string> OriginValuesProblem(std::span<const OriginValue> values);

} // namespace CityGrammar::Detail
