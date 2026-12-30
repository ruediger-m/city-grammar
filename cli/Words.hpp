#pragma once

#include <span>
#include <string>
#include <string_view>

// Words as the tool's messages and help write them.

namespace CityGrammar::Cli {

/// `words` as a sentence lists them: "a", "a and b", "a, b and c". Empty for no words.
[[nodiscard]] std::string SentenceList(std::span<const std::string> words);

/// `text`, in UTF-8, in small letters: those of ASCII, and the capital umlauts of an Era such as
/// "GRÜNDERZEIT", whose UTF-8 differs from the small ones' by 0x20 in the second byte. Every
/// other byte stays as it is.
[[nodiscard]] std::string InSmallLetters(std::string_view text);

} // namespace CityGrammar::Cli
