#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// The version of City Grammar, as a Settlement File keeps it in `made_with`, such as "1.2.0".

namespace CityGrammar::Detail {

/// A version of City Grammar: three whole numbers. Versions compare by their first number, then
/// the second, then the third.
struct Version {
    /// The first number. Every version with the same one makes the same Layout from a Settlement
    /// File (ADR 0008).
    std::uint32_t mMajor = 0;
    /// The second number.
    std::uint32_t mMinor = 0;
    /// The third number.
    std::uint32_t mPatch = 0;

    /// Compares by mMajor, then mMinor, then mPatch.
    friend auto operator<=>(const Version&, const Version&) = default;
};

/// The version that `text` writes as three whole numbers with dots, such as "1.2.0", each of the
/// digits 0 to 9 only and at most 4,294,967,295. std::nullopt for any other text.
[[nodiscard]] std::optional<Version> ParseVersion(std::string_view text) noexcept;

/// This version of City Grammar, from project() in the top CMakeLists.txt.
[[nodiscard]] Version ThisVersion() noexcept;

/// The version as text, such as "1.2.0".
[[nodiscard]] std::string VersionText(Version version);

} // namespace CityGrammar::Detail
