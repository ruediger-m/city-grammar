#include "Rules/Utf8.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace CityGrammar::Detail {

namespace {

constexpr char32_t kLargestCodePoint = 0x10FFFF;
constexpr char32_t kFirstSurrogate = 0xD800;
constexpr char32_t kLastSurrogate = 0xDFFF;

// How long the code point is that starts with `lead`, and the smallest value it may encode, which
// rules out overlong forms. Length 0 when no code point starts with that byte.
struct Lead {
    std::size_t mLength;
    char32_t mSmallest;
    char32_t mBits;
};

Lead ReadLead(std::uint8_t lead) {
    if (lead < 0x80) {
        return {.mLength = 1, .mSmallest = 0, .mBits = lead};
    }
    if (lead >= 0xC2 && lead <= 0xDF) {
        return {.mLength = 2, .mSmallest = 0x80, .mBits = lead & 0x1FU};
    }
    if (lead >= 0xE0 && lead <= 0xEF) {
        return {.mLength = 3, .mSmallest = 0x800, .mBits = lead & 0x0FU};
    }
    if (lead >= 0xF0 && lead <= 0xF4) {
        return {.mLength = 4, .mSmallest = 0x10000, .mBits = lead & 0x07U};
    }
    return {.mLength = 0, .mSmallest = 0, .mBits = 0};
}

} // namespace

CodePoints DecodeUtf8(std::string_view text) noexcept {
    CodePoints result;
    std::size_t at = 0;
    while (at < text.size()) {
        const Lead lead = ReadLead(static_cast<std::uint8_t>(text[at]));
        if (lead.mLength == 0 || text.size() - at < lead.mLength) {
            result.mValid = false;
            return result;
        }
        char32_t codePoint = lead.mBits;
        for (std::size_t i = 1; i < lead.mLength; ++i) {
            const auto next = static_cast<std::uint8_t>(text[at + i]);
            if ((next & 0xC0U) != 0x80U) {
                result.mValid = false;
                return result;
            }
            codePoint = (codePoint << 6U) | (next & 0x3FU);
        }
        if (codePoint < lead.mSmallest || codePoint > kLargestCodePoint ||
            (codePoint >= kFirstSurrogate && codePoint <= kLastSurrogate)) {
            result.mValid = false;
            return result;
        }
        at += lead.mLength;
        result.mCodePoints.push_back(codePoint);
        result.mByteOffsets.push_back(at);
    }
    return result;
}

} // namespace CityGrammar::Detail
