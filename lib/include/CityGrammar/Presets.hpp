#pragma once

#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <cstddef>
#include <span>
#include <string>

// The Presets: ready-made Settlements to start from, built into the library from the files in
// presets/. A Preset holds no rules, so the Rule Files in use apply to it too.

namespace CityGrammar {

/// The most characters that the title of a Preset may have.
inline constexpr std::size_t kMostPresetTitleCharacters = 60;

/// A ready-made Settlement to start from.
struct Preset {
    /// The title it is listed by, such as "Small town", in UTF-8: not empty, and at most
    /// kMostPresetTitleCharacters characters long.
    std::string mTitle = {};
    /// The settings of its Settlement.
    SettlementSettings mSettings = {};
};

/// The Presets that ship, in the order of their file names in presets/. They are read once, the
/// first time this is called, and stay valid as long as the program runs.
///
/// Returns ErrorCode::SettlementFileInvalid for the first Preset that can't be read, with its place
/// in the list, counted from 1, in the message, and the line, column and key path in its file. That
/// is a bug of our own, which a test rules out.
[[nodiscard]] Result<std::span<const Preset>> Presets() noexcept;

} // namespace CityGrammar
