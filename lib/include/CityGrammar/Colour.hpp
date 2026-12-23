#pragma once

#include <cstdint>

namespace CityGrammar {

/// One colour: 8-bit sRGB red, green and blue, plus 8-bit alpha, where 255 is opaque. It is four
/// bytes in that order, so a host copies pixels into an RGBA8 texture as they are.
struct Rgba8 {
    /// Red, from 0 to 255.
    std::uint8_t mRed = 0;
    /// Green, from 0 to 255.
    std::uint8_t mGreen = 0;
    /// Blue, from 0 to 255.
    std::uint8_t mBlue = 0;
    /// Alpha, from 0 (transparent) to 255 (opaque).
    std::uint8_t mAlpha = 255;

    /// Whether all four channels match.
    [[nodiscard]] friend bool operator==(const Rgba8&, const Rgba8&) = default;
};

/// One opaque colour: 8-bit sRGB red, green and blue.
struct Rgb8 {
    /// Red, from 0 to 255.
    std::uint8_t mRed = 0;
    /// Green, from 0 to 255.
    std::uint8_t mGreen = 0;
    /// Blue, from 0 to 255.
    std::uint8_t mBlue = 0;

    /// Whether all three channels match.
    [[nodiscard]] friend bool operator==(const Rgb8&, const Rgb8&) = default;
};

} // namespace CityGrammar
