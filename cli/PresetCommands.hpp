#pragma once

#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <string_view>

// The command `presets`, and the Preset of `generate --preset`.

namespace CityGrammar::Cli {

/// Prints the Presets that ship, in their order, one on each line: the title and the number of
/// Main Buildings that its Phases ask for together. Returns the exit code 0, or prints the error of
/// Presets() and returns 1.
[[nodiscard]] int PrintPresets();

/// The settings of the Preset whose title is `title`, in capital or small letters. Returns
/// ErrorCode::OutOfRange with a message that lists the titles there are, for one that isn't there,
/// and the error of Presets() when the Presets can't be read.
[[nodiscard]] Result<SettlementSettings> SettingsOfPreset(std::string_view title);

} // namespace CityGrammar::Cli
