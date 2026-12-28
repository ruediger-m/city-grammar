#pragma once

#include <span>
#include <string_view>

namespace CityGrammar {

/// A Rule File that ships with the library, built into it as text, so that a host needs no folder
/// of Rule Files beside it.
struct BuiltInRuleFile {
    /// The Era it builds, as its line `era = "..."` says, such as "Pre-industrial".
    std::string_view mEra = {};
    /// Its whole text, byte for byte that of its file in rules/, in UTF-8.
    std::string_view mText = {};
};

/// The Rule Files in rules/, one for each file, in the order of their file names. The texts stay
/// valid as long as the program runs.
[[nodiscard]] std::span<const BuiltInRuleFile> BuiltInRuleFiles() noexcept;

} // namespace CityGrammar
