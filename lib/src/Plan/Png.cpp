#include "Plan/OriginValues.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <lodepng.h>

namespace CityGrammar {

namespace {

static_assert(sizeof(Rgba8) == 4, "lodepng reads the pixels as packed RGBA bytes");

Unexpected Malformed(std::string message) {
    return Unexpected(Error{.mCode = ErrorCode::FileWriteFailed, .mMessage = std::move(message)});
}

} // namespace

Result<std::vector<std::uint8_t>> EncodePng(const PlanImage& image,
                                            std::span<const OriginValue> originValues) noexcept {
    if (image.mWidth < 1 || image.mHeight < 1) {
        return Malformed(
            std::format("The Plan's picture is {} by {} pixels, but a PNG needs at least 1 by 1",
                        image.mWidth, image.mHeight));
    }
    const std::size_t pixelCount =
        static_cast<std::size_t>(image.mWidth) * static_cast<std::size_t>(image.mHeight);
    if (image.mPixels.size() != pixelCount) {
        return Malformed(std::format("The Plan's picture is {} by {} pixels, but holds {}",
                                     image.mWidth, image.mHeight, image.mPixels.size()));
    }

    if (std::optional<std::string> problem = Detail::OriginValuesProblem(originValues)) {
        return Unexpected(Error{.mCode = ErrorCode::OutOfRange, .mMessage = std::move(*problem)});
    }

    // An RGB PNG, 8 bits per channel. lodepng drops the alpha channel as it converts the pixels,
    // and writes no pHYs chunk, so the PNG has no physical size, nor a tIME chunk or its own name.
    try {
        lodepng::State state;
        state.info_raw.colortype = LCT_RGBA;
        state.info_raw.bitdepth = 8;
        state.info_png.color.colortype = LCT_RGB;
        state.info_png.color.bitdepth = 8;
        state.encoder.auto_convert = 0;
        state.encoder.add_id = 0;
        // Each origin value an iTXt chunk that isn't compressed, so its text stands in the file as
        // it is. lodepng takes texts that end in a zero byte, so a zero byte inside one is left
        // out.
        state.encoder.text_compression = 0;
        for (const OriginValue& value : originValues) {
            std::string text = value.mValue;
            std::erase(text, '\0');
            const unsigned textError =
                lodepng_add_itext(&state.info_png, value.mName.c_str(), "", "", text.c_str());
            if (textError != 0) {
                return Malformed(std::format("lodepng could not add the origin value {}: {}",
                                             value.mName, lodepng_error_text(textError)));
            }
        }
        std::vector<unsigned char> png;
        const unsigned encodeError = lodepng::encode(
            png, reinterpret_cast<const unsigned char*>(image.mPixels.data()),
            static_cast<unsigned>(image.mWidth), static_cast<unsigned>(image.mHeight), state);
        if (encodeError != 0) {
            return Malformed(std::format("lodepng could not encode the PNG: {}",
                                         lodepng_error_text(encodeError)));
        }
        return png;
    } catch (...) {
        return Malformed("There was not enough memory to encode the PNG");
    }
}

} // namespace CityGrammar
