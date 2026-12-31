#pragma once

#include <span>
#include <string_view>

// The texts of the Presets in presets/, built into the library by cmake/EmbedPresets.cmake.

namespace CityGrammar::Detail {

/// The text of each file in presets/, byte for byte, in the order of their file names. The texts
/// stay valid as long as the program runs.
[[nodiscard]] std::span<const std::string_view> PresetTexts() noexcept;

} // namespace CityGrammar::Detail
