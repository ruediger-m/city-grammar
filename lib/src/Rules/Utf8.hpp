#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace CityGrammar::Detail {

/// A text split into Unicode code points, as far as it is valid UTF-8.
struct CodePoints {
    /// The code points, from the start of the text up to its end or its first invalid byte.
    std::vector<char32_t> mCodePoints = {};
    /// Where each code point starts in the text, in bytes, and one more entry for where the last
    /// one ends.
    std::vector<std::size_t> mByteOffsets = {0};
    /// Whether the whole text is valid UTF-8. When it isn't, the bytes from
    /// mByteOffsets.back() on are not a valid code point.
    bool mValid = true;
};

/// Splits `text` into code points. Overlong forms, surrogates and values above U+10FFFF are not
/// valid, and decoding stops at the first byte that doesn't start a valid code point.
[[nodiscard]] CodePoints DecodeUtf8(std::string_view text) noexcept;

} // namespace CityGrammar::Detail
