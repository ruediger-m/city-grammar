#include "Basics/NotEnoughMemory.hpp"
#include "Basics/Stop.hpp"
#include "Plan/OriginValues.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <lodepng.h>

namespace CityGrammar {

namespace {

using Detail::IsStopped;
using Detail::StoppedError;

static_assert(sizeof(Rgba8) == 4, "the pixels are packed RGBA bytes");

// The rows that EncodePng turns into RGB between two looks at the flag `stop`: a few
// milliseconds even in the widest picture.
constexpr std::size_t kRowsBetweenStops = 64;

// Gives back a block that lodepng took with malloc.
struct FreeBlock {
    void operator()(unsigned char* block) const noexcept { std::free(block); }
};

Unexpected Malformed(std::string message) {
    return Unexpected(Error{.mCode = ErrorCode::FileWriteFailed, .mMessage = std::move(message)});
}

// The picture's pixels as RGB bytes, row after row, as the PNG holds them before they are
// filtered; std::nullopt when the host has stopped the work. It is what lodepng would make of
// them, but row by row, so that it can stop.
std::optional<std::unique_ptr<unsigned char[]>> RgbRows(const PlanImage& image,
                                                        const std::atomic<bool>* stop) {
    const auto width = static_cast<std::size_t>(image.mWidth);
    const auto height = static_cast<std::size_t>(image.mHeight);
    // Every byte is written below, so they needn't be set to 0 first, which takes long in a big
    // picture.
    auto rgb = std::make_unique_for_overwrite<unsigned char[]>(width * height * 3);
    for (std::size_t row = 0; row < height; ++row) {
        if (row % kRowsBetweenStops == 0 && IsStopped(stop)) {
            return std::nullopt;
        }
        const Rgba8* pixel = image.mPixels.data() + (row * width);
        unsigned char* out = rgb.get() + (row * width * 3);
        for (std::size_t column = 0; column < width; ++column) {
            out[column * 3] = pixel[column].mRed;
            out[(column * 3) + 1] = pixel[column].mGreen;
            out[(column * 3) + 2] = pixel[column].mBlue;
        }
    }
    return rgb;
}

// lodepng's own zlib, after a look at the flag `stop` that the settings carry as their context:
// it is the only point between filtering the rows and packing them where lodepng lets us in.
// Returns lodepng's error, or 1 when the host has stopped the work.
unsigned ZlibUnlessStopped(unsigned char** out, std::size_t* outSize, const unsigned char* in,
                           std::size_t inSize, const LodePNGCompressSettings* settings) {
    if (IsStopped(static_cast<const std::atomic<bool>*>(settings->custom_context))) {
        return 1;
    }
    LodePNGCompressSettings own = *settings;
    own.custom_zlib = nullptr;
    return lodepng_zlib_compress(out, outSize, in, inSize, &own);
}

Result<std::vector<std::uint8_t>> Encode(const PlanImage& image,
                                         std::span<const OriginValue> originValues,
                                         const std::atomic<bool>* stop) {
    std::optional<std::unique_ptr<unsigned char[]>> rgb = RgbRows(image, stop);
    if (!rgb.has_value()) {
        return Unexpected(StoppedError());
    }
    // An RGB PNG, 8 bits per channel, from RGB rows, so lodepng converts nothing. It writes no
    // pHYs chunk, so the PNG has no physical size, nor a tIME chunk or its own name.
    lodepng::State state;
    state.info_raw.colortype = LCT_RGB;
    state.info_raw.bitdepth = 8;
    state.info_png.color.colortype = LCT_RGB;
    state.info_png.color.bitdepth = 8;
    state.encoder.auto_convert = 0;
    state.encoder.add_id = 0;
    state.encoder.zlibsettings.custom_zlib = &ZlibUnlessStopped;
    state.encoder.zlibsettings.custom_context = stop;
    // Each origin value an iTXt chunk that isn't compressed, so its text stands in the file as it
    // is. lodepng takes texts that end in a zero byte, so a zero byte inside one is left out.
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
    // lodepng filters the rows, then packs them, and looks at the flag only in between, through
    // ZlibUnlessStopped: in the largest picture, each of the two takes a second or more.
    //
    // This is lodepng's C function, because its C++ one, lodepng::encode, loses the block with the
    // PNG when there is no memory to copy it into a vector. The block may be there after an error
    // too, so it gets its owner before anything else happens.
    unsigned char* block = nullptr;
    std::size_t blockSize = 0;
    const unsigned encodeError =
        lodepng_encode(&block, &blockSize, rgb->get(), static_cast<unsigned>(image.mWidth),
                       static_cast<unsigned>(image.mHeight), &state);
    const std::unique_ptr<unsigned char[], FreeBlock> png(block);
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    if (encodeError != 0) {
        return Malformed(
            std::format("lodepng could not encode the PNG: {}", lodepng_error_text(encodeError)));
    }
    return std::vector<std::uint8_t>(png.get(), png.get() + blockSize);
}

} // namespace

Result<std::vector<std::uint8_t>> EncodePng(const PlanImage& image,
                                            std::span<const OriginValue> originValues,
                                            ProgressRef progress,
                                            const std::atomic<bool>* stop) noexcept {
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    // The checks take memory too, for their sentences and for the UTF-8 of the origin values.
    try {
        if (image.mWidth < 1 || image.mHeight < 1) {
            return Malformed(std::format(
                "The Plan's picture is {} by {} pixels, but a PNG needs at least 1 by 1",
                image.mWidth, image.mHeight));
        }
        const std::size_t pixelCount =
            static_cast<std::size_t>(image.mWidth) * static_cast<std::size_t>(image.mHeight);
        if (image.mPixels.size() != pixelCount) {
            return Malformed(std::format("The Plan's picture is {} by {} pixels, but holds {}",
                                         image.mWidth, image.mHeight, image.mPixels.size()));
        }

        if (std::optional<std::string> problem = Detail::OriginValuesProblem(originValues)) {
            return Unexpected(
                Error{.mCode = ErrorCode::OutOfRange, .mMessage = std::move(*problem)});
        }

        progress({.mStep = Step::Encoding, .mShare = 0.0});
        Result<std::vector<std::uint8_t>> png = Encode(image, originValues, stop);
        if (!png.has_value()) {
            return png;
        }
        progress({.mStep = Step::Encoding, .mShare = 1.0});
        // The host may stop the work while it hears that the step has ended.
        if (IsStopped(stop)) {
            return Unexpected(StoppedError());
        }
        return png;
    } catch (...) {
        return Unexpected(Detail::NotEnoughMemory("encode the PNG"));
    }
}

} // namespace CityGrammar
