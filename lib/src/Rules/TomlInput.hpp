#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// What the readers of TOML files share, the Rule File and the Settlement File: positions in the
// file, and the guard against what toml++ must not read: keys with so many parts that it would
// overflow the stack, and characters on which it reaches undefined behaviour. Only
// .cpp files include toml++, with the settings that lib/CMakeLists.txt gives all of them.

namespace CityGrammar::Detail {

/// Where something stands in a file.
struct FilePosition {
    /// The line, counted from 1.
    std::int32_t mLine = 0;
    /// The column, counted from 1 in characters.
    std::int32_t mColumn = 0;
};

/// The position of toml++'s line and column, each at most the largest std::int32_t.
[[nodiscard]] FilePosition ToFilePosition(std::uint64_t line, std::uint64_t column) noexcept;

/// Whether `first` stands before `second`, by line and then column.
[[nodiscard]] bool Before(FilePosition first, FilePosition second) noexcept;

/// The most parts a key may have, such as the 2 of `town.choices`. toml++ makes a table inside a
/// table for each part, without a limit, and walks and destroys them by recursion, so a long key
/// would overflow the stack. No key that a Rule File or a Settlement File knows needs more than 4.
/// Together with TOML_MAX_NESTED_VALUES in lib/CMakeLists.txt this bounds how deep the tables nest.
inline constexpr std::size_t kMostKeyParts = 16;

/// A mistake in the TOML of a file.
struct TomlMistake {
    /// Where it is, at line 1 and column 1 or later.
    FilePosition mPosition = {};
    /// A sentence for people.
    std::string mMessage = {};
};

/// What toml++ may read of a text.
struct TomlInput {
    /// The text, or the part of it before the first mistake that toml++ must not see.
    std::string_view mText = {};
    /// That mistake, if the text has one.
    std::optional<TomlMistake> mStop = std::nullopt;
};

/// What toml++ may read of `text`. It sees nothing of a key with more than kMostKeyParts parts
/// behind the ones it may have, nor anything from the first character beyond ASCII that stands
/// outside a text in quotes and a comment, where TOML allows none and toml++ 3.4.0 reaches
/// undefined behaviour. Up to the first mistake of TOML it sees the strings and comments as toml++
/// does, and toml++ reads nothing behind that mistake.
[[nodiscard]] TomlInput GuardToml(std::string_view text);

/// The mistake that a file of `input` has as TOML: toml++'s `parseMistake` on input.mText,
/// input.mStop, or none. A mistake of toml++ before input.mStop comes first. One behind its start
/// only says that the text ends there. `parseMistake` is moved to line 1 and column 1
/// at least.
[[nodiscard]] std::optional<TomlMistake> FirstTomlMistake(const TomlInput& input,
                                                          std::optional<TomlMistake> parseMistake);

} // namespace CityGrammar::Detail
