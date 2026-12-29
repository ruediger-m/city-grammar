#include "Rules/TomlInput.hpp"

#include "Rules/Utf8.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace CityGrammar::Detail {

namespace {

std::int32_t ToInt32(std::uint64_t value) {
    constexpr auto kLargest = static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max());
    return static_cast<std::int32_t>(std::min(value, kLargest));
}

// Where toml++ must stop reading, by bytes in the file.
struct Stop {
    // Where the mistake starts: a key with too many parts, or the character beyond ASCII.
    std::size_t mStart = 0;
    // The byte up to which toml++ may read: the dot behind the last part a key may have, or the
    // character beyond ASCII.
    std::size_t mCut = 0;
    // Whether it is a key with too many parts rather than a character beyond ASCII.
    bool mLongKey = false;
};

// The bytes of UTF-8's byte order mark, which toml++ skips at the start of a file.
constexpr std::string_view kByteOrderMark = "\xEF\xBB\xBF";

// The byte behind the TOML string whose opening quote stands at `start`, or behind what there is of
// it when it doesn't end.
std::size_t EndOfString(std::string_view text, std::size_t start) {
    constexpr std::size_t kTriple = 3;
    const char mark = text[start];
    const std::string triple(kTriple, mark);
    const bool isTriple = text.substr(start, kTriple) == triple;
    std::size_t i = start + (isTriple ? kTriple : 1);
    while (i < text.size()) {
        if (mark == '"' && text[i] == '\\') {
            i += 2;
        } else if (isTriple && text.substr(i, kTriple) == triple) {
            // Up to two quotes may stand right before the closing three.
            i += kTriple;
            for (int extra = 0; extra < 2 && i < text.size() && text[i] == mark; ++extra) {
                ++i;
            }
            return i;
        } else if (!isTriple && (text[i] == mark || text[i] == '\n')) {
            return text[i] == mark ? i + 1 : i;
        } else {
            ++i;
        }
    }
    return text.size();
}

// The first key with too many parts, or character beyond ASCII outside a text in quotes and a
// comment, if any. TOML allows no such character there, and toml++ 3.4.0 reaches undefined
// behaviour for many of them, where it asks whether they are a space.
std::optional<Stop> FindStop(std::string_view text) {
    Stop key{.mLongKey = true};
    std::size_t dots = 0;
    // The last character of the key so far that is no space, or a null character before the key.
    char last = '\0';
    std::size_t i = text.starts_with(kByteOrderMark) ? kByteOrderMark.size() : 0;
    while (i < text.size()) {
        const char c = text[i];
        constexpr unsigned char kBeyondAscii = 0x80;
        if (static_cast<unsigned char>(c) >= kBeyondAscii) {
            return Stop{.mStart = i, .mCut = i, .mLongKey = false};
        }
        if (c == '#') {
            i = std::min(text.find('\n', i), text.size());
            continue;
        }
        if (std::string_view("[]{}=,\n").find(c) != std::string_view::npos) {
            last = '\0';
            dots = 0;
            ++i;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r') {
            ++i;
            continue;
        }
        if (last == '\0') {
            key.mStart = i;
        }
        if (c == '.') {
            // Two dots in a row are a mistake that toml++ stops at.
            dots = last == '.' ? 0 : dots + 1;
            if (dots == kMostKeyParts) {
                key.mCut = i;
                return key;
            }
        }
        last = c;
        i = c == '"' || c == '\'' ? EndOfString(text, i) : i + 1;
    }
    return std::nullopt;
}

// The position of the character at `byte`.
FilePosition PositionAt(std::string_view text, std::size_t byte) {
    const std::string_view before = text.substr(0, byte);
    const std::size_t lineBreak = before.rfind('\n');
    const std::size_t lineStart = lineBreak == std::string_view::npos ? 0 : lineBreak + 1;
    return {.mLine = ToInt32(static_cast<std::uint64_t>(std::ranges::count(before, '\n')) + 1),
            .mColumn = ToInt32(DecodeUtf8(before.substr(lineStart)).mCodePoints.size() + 1)};
}

} // namespace

FilePosition ToFilePosition(std::uint64_t line, std::uint64_t column) noexcept {
    return {.mLine = ToInt32(line), .mColumn = ToInt32(column)};
}

bool Before(FilePosition first, FilePosition second) noexcept {
    return first.mLine < second.mLine ||
           (first.mLine == second.mLine && first.mColumn < second.mColumn);
}

TomlInput GuardToml(std::string_view text) {
    const std::optional<Stop> stop = FindStop(text);
    if (!stop.has_value()) {
        return {.mText = text, .mStop = std::nullopt};
    }
    std::string message =
        stop->mLongKey
            ? std::format("a key has at most {} parts", kMostKeyParts)
            : std::string("the file is not valid TOML: a character beyond ASCII may only stand "
                          "in a text in quotes or in a comment");
    return {.mText = text.substr(0, stop->mCut),
            .mStop = TomlMistake{.mPosition = PositionAt(text, stop->mStart),
                                 .mMessage = std::move(message)}};
}

std::optional<TomlMistake> FirstTomlMistake(const TomlInput& input,
                                            std::optional<TomlMistake> parseMistake) {
    std::optional<TomlMistake> mistake = std::move(parseMistake);
    if (mistake.has_value()) {
        mistake->mPosition.mLine = std::max(mistake->mPosition.mLine, std::int32_t{1});
        mistake->mPosition.mColumn = std::max(mistake->mPosition.mColumn, std::int32_t{1});
    }
    if (input.mStop.has_value() &&
        (!mistake.has_value() || !Before(mistake->mPosition, input.mStop->mPosition))) {
        mistake = input.mStop;
    }
    return mistake;
}

} // namespace CityGrammar::Detail
