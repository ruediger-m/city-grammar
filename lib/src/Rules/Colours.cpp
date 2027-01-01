#include "Rules/Colours.hpp"

#include "Basics/Assert.hpp"

#include <CityGrammar/Colour.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace CityGrammar::Detail {

namespace {

constexpr NamedColour Colour(std::string_view name, std::uint8_t red, std::uint8_t green,
                             std::uint8_t blue, ColourUse use) {
    return {.mName = name, .mRgb = Rgb8{.mRed = red, .mGreen = green, .mBlue = blue}, .mUse = use};
}

// New colours go at the end, so that the index of each stays the same.
constexpr std::array kColours = {
    Colour("cream", 0xf0, 0xe2, 0xc0, ColourUse::Walls),
    Colour("white", 0xf4, 0xf0, 0xe6, ColourUse::Walls),
    Colour("ochre", 0xe0, 0xb5, 0x66, ColourUse::Walls),
    Colour("sand", 0xdb, 0xc8, 0xa0, ColourUse::Walls),
    Colour("rose", 0xdd, 0xa4, 0x8c, ColourUse::Walls),
    Colour("grey", 0xc6, 0xc6, 0xbe, ColourUse::Walls),
    Colour("green", 0xb5, 0xc4, 0xa0, ColourUse::Walls),
    Colour("blue", 0xaa, 0xc3, 0xcf, ColourUse::Walls),
    Colour("brick", 0xab, 0x5c, 0x45, ColourUse::Walls),
    Colour("stone", 0xb8, 0xb0, 0xa0, ColourUse::Walls),
    Colour("light_stone", 0xd0, 0xc3, 0xa4, ColourUse::Walls),
    Colour("grey_wood", 0x9c, 0x8f, 0x7d, ColourUse::Walls),
    Colour("brown_wood", 0x85, 0x65, 0x4a, ColourUse::Walls),
    Colour("red", 0xbf, 0x5f, 0x40, ColourUse::Roofs),
    Colour("red_brown", 0xa2, 0x52, 0x3c, ColourUse::Roofs),
    Colour("brown", 0x88, 0x59, 0x4a, ColourUse::Roofs),
    Colour("slate", 0x6a, 0x75, 0x80, ColourUse::Roofs),
    Colour("tin", 0x98, 0xa1, 0xa6, ColourUse::Roofs),
    Colour("tar", 0x91, 0x8d, 0x87, ColourUse::Roofs),
    Colour("planted", 0x93, 0xad, 0x68, ColourUse::Roofs),
    Colour("gravel", 0xc4, 0xbf, 0xb3, ColourUse::Roofs),
    Colour("anthracite", 0x55, 0x5b, 0x62, ColourUse::Roofs),
    Colour("copper", 0x76, 0xae, 0x9b, ColourUse::Roofs),
    Colour("fire_wall", 0xc2, 0xa9, 0x94, ColourUse::PartsOfBuildings),
    Colour("plinth", 0xa1, 0x9a, 0x8d, ColourUse::PartsOfBuildings),
    Colour("concrete", 0xd3, 0xd0, 0xc8, ColourUse::PartsOfBuildings),
    Colour("timber", 0x5f, 0x44, 0x33, ColourUse::PartsOfBuildings),
    Colour("light_trim", 0xf6, 0xf0, 0xe2, ColourUse::PartsOfBuildings),
    Colour("white_frame", 0xf8, 0xf6, 0xf0, ColourUse::PartsOfBuildings),
    Colour("dark_frame", 0x43, 0x4a, 0x4f, ColourUse::PartsOfBuildings),
    Colour("glass", 0x4f, 0x60, 0x6b, ColourUse::PartsOfBuildings),
    Colour("door", 0x66, 0x48, 0x2f, ColourUse::PartsOfBuildings),
    Colour("shutter", 0x5e, 0x80, 0x60, ColourUse::PartsOfBuildings),
    Colour("railing", 0xb4, 0xba, 0xbb, ColourUse::PartsOfBuildings),
    Colour("solar", 0x22, 0x34, 0x4b, ColourUse::PartsOfBuildings),
    Colour("gold", 0xd0, 0xa5, 0x40, ColourUse::PartsOfBuildings),
    Colour("chimney", 0x9c, 0x5b, 0x48, ColourUse::PartsOfBuildings),
    Colour("roof_edge", 0x7c, 0x68, 0x58, ColourUse::PartsOfBuildings),
    Colour("street", 0xbd, 0xba, 0xb3, ColourUse::Ground),
    Colour("land", 0xb7, 0xc5, 0x92, ColourUse::Ground),
    Colour("garden", 0xa3, 0xbd, 0x7c, ColourUse::Ground),
    Colour("park", 0x8f, 0xb5, 0x6a, ColourUse::Ground),
    Colour("courtyard", 0xcf, 0xc6, 0xb4, ColourUse::Ground),
    Colour("square", 0xd8, 0xcd, 0xb5, ColourUse::Ground),
    Colour("water", 0x6f, 0xa8, 0xbd, ColourUse::Ground),
    Colour("path", 0xdd, 0xd2, 0xba, ColourUse::Ground),
    Colour("field", 0xc2, 0xcb, 0x9d, ColourUse::Ground),
    Colour("light_leaves", 0x86, 0xa8, 0x4d, ColourUse::Trees),
    Colour("dark_leaves", 0x6b, 0x96, 0x47, ColourUse::Trees),
    Colour("trunk", 0x6b, 0x54, 0x43, ColourUse::Trees),
    Colour("surroundings_1", 0xc2, 0xbc, 0xb0, ColourUse::Surroundings),
    Colour("surroundings_2", 0xcc, 0xc7, 0xbc, ColourUse::Surroundings),
    Colour("surroundings_3", 0xd5, 0xd2, 0xc8, ColourUse::Surroundings),
    Colour("surroundings_4", 0xdf, 0xdd, 0xd4, ColourUse::Surroundings),
};

} // namespace

std::span<const NamedColour> Colours() noexcept {
    return kColours;
}

std::optional<std::size_t> FindColour(std::string_view name) noexcept {
    for (std::size_t i = 0; i < kColours.size(); ++i) {
        if (kColours[i].mName == name) {
            return i;
        }
    }
    return std::nullopt;
}

std::size_t ColourIndex(std::string_view name) noexcept {
    const std::optional<std::size_t> index = FindColour(name);
    CITY_GRAMMAR_ASSERT(index.has_value(), "the colour exists");
    return index.value_or(0);
}

std::vector<std::string_view> ColourNames(ColourUse use) noexcept {
    std::vector<std::string_view> names;
    for (const NamedColour& colour : kColours) {
        if (colour.mUse == use) {
            names.push_back(colour.mName);
        }
    }
    return names;
}

} // namespace CityGrammar::Detail
