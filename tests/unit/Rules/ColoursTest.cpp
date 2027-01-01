#include "Rules/Colours.hpp"

#include <CityGrammar/Colour.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string_view>
#include <vector>

using CityGrammar::Rgb8;
using CityGrammar::Detail::ColourIndex;
using CityGrammar::Detail::ColourNames;
using CityGrammar::Detail::Colours;
using CityGrammar::Detail::ColourUse;
using CityGrammar::Detail::FindColour;
using CityGrammar::Detail::NamedColour;

namespace {

struct Expected {
    std::string_view mName;
    std::uint32_t mRgb;
    ColourUse mUse;
};

// The colour as 0xRRGGBB.
std::uint32_t Packed(const Rgb8& rgb) {
    return (static_cast<std::uint32_t>(rgb.mRed) << 16U) |
           (static_cast<std::uint32_t>(rgb.mGreen) << 8U) | rgb.mBlue;
}

} // namespace

TEST(Colours, HoldEveryColourOfTheProgramWithItsValueInAFixedOrder) {
    // The table of the spec for the 3D buildings, in its order.
    const std::vector<Expected> expected = {
        {"cream", 0xf0e2c0, ColourUse::Walls},
        {"white", 0xf4f0e6, ColourUse::Walls},
        {"ochre", 0xe0b566, ColourUse::Walls},
        {"sand", 0xdbc8a0, ColourUse::Walls},
        {"rose", 0xdda48c, ColourUse::Walls},
        {"grey", 0xc6c6be, ColourUse::Walls},
        {"green", 0xb5c4a0, ColourUse::Walls},
        {"blue", 0xaac3cf, ColourUse::Walls},
        {"brick", 0xab5c45, ColourUse::Walls},
        {"stone", 0xb8b0a0, ColourUse::Walls},
        {"light_stone", 0xd0c3a4, ColourUse::Walls},
        {"grey_wood", 0x9c8f7d, ColourUse::Walls},
        {"brown_wood", 0x85654a, ColourUse::Walls},
        {"red", 0xbf5f40, ColourUse::Roofs},
        {"red_brown", 0xa2523c, ColourUse::Roofs},
        {"brown", 0x88594a, ColourUse::Roofs},
        {"slate", 0x6a7580, ColourUse::Roofs},
        {"tin", 0x98a1a6, ColourUse::Roofs},
        {"tar", 0x918d87, ColourUse::Roofs},
        {"planted", 0x93ad68, ColourUse::Roofs},
        {"gravel", 0xc4bfb3, ColourUse::Roofs},
        {"anthracite", 0x555b62, ColourUse::Roofs},
        {"copper", 0x76ae9b, ColourUse::Roofs},
        {"fire_wall", 0xc2a994, ColourUse::PartsOfBuildings},
        {"plinth", 0xa19a8d, ColourUse::PartsOfBuildings},
        {"concrete", 0xd3d0c8, ColourUse::PartsOfBuildings},
        {"timber", 0x5f4433, ColourUse::PartsOfBuildings},
        {"light_trim", 0xf6f0e2, ColourUse::PartsOfBuildings},
        {"white_frame", 0xf8f6f0, ColourUse::PartsOfBuildings},
        {"dark_frame", 0x434a4f, ColourUse::PartsOfBuildings},
        {"glass", 0x4f606b, ColourUse::PartsOfBuildings},
        {"door", 0x66482f, ColourUse::PartsOfBuildings},
        {"shutter", 0x5e8060, ColourUse::PartsOfBuildings},
        {"railing", 0xb4babb, ColourUse::PartsOfBuildings},
        {"solar", 0x22344b, ColourUse::PartsOfBuildings},
        {"gold", 0xd0a540, ColourUse::PartsOfBuildings},
        {"chimney", 0x9c5b48, ColourUse::PartsOfBuildings},
        {"roof_edge", 0x7c6858, ColourUse::PartsOfBuildings},
        {"street", 0xbdbab3, ColourUse::Ground},
        {"land", 0xb7c592, ColourUse::Ground},
        {"garden", 0xa3bd7c, ColourUse::Ground},
        {"park", 0x8fb56a, ColourUse::Ground},
        {"courtyard", 0xcfc6b4, ColourUse::Ground},
        {"square", 0xd8cdb5, ColourUse::Ground},
        {"water", 0x6fa8bd, ColourUse::Ground},
        {"path", 0xddd2ba, ColourUse::Ground},
        {"field", 0xc2cb9d, ColourUse::Ground},
        {"light_leaves", 0x86a84d, ColourUse::Trees},
        {"dark_leaves", 0x6b9647, ColourUse::Trees},
        {"trunk", 0x6b5443, ColourUse::Trees},
        {"surroundings_1", 0xc2bcb0, ColourUse::Surroundings},
        {"surroundings_2", 0xccc7bc, ColourUse::Surroundings},
        {"surroundings_3", 0xd5d2c8, ColourUse::Surroundings},
        {"surroundings_4", 0xdfddd4, ColourUse::Surroundings},
    };
    ASSERT_EQ(Colours().size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const NamedColour& colour = Colours()[i];
        EXPECT_EQ(colour.mName, expected[i].mName) << i;
        EXPECT_EQ(Packed(colour.mRgb), expected[i].mRgb) << colour.mName;
        EXPECT_EQ(colour.mUse, expected[i].mUse) << colour.mName;
    }
}

TEST(Colours, Have54DifferentNames13ForWallsAnd10ForRoofs) {
    EXPECT_EQ(Colours().size(), 54U);
    std::set<std::string_view> names;
    for (const NamedColour& colour : Colours()) {
        EXPECT_TRUE(names.insert(colour.mName).second) << colour.mName;
    }
    EXPECT_EQ(ColourNames(ColourUse::Walls).size(), 13U);
    EXPECT_EQ(ColourNames(ColourUse::Roofs).size(), 10U);
    EXPECT_EQ(ColourNames(ColourUse::PartsOfBuildings).size(), 15U);
    EXPECT_EQ(ColourNames(ColourUse::Ground).size(), 9U);
    EXPECT_EQ(ColourNames(ColourUse::Trees).size(), 3U);
    EXPECT_EQ(ColourNames(ColourUse::Surroundings).size(), 4U);
    EXPECT_EQ(ColourNames(ColourUse::Walls).front(), "cream");
    EXPECT_EQ(ColourNames(ColourUse::Roofs).back(), "copper");
}

TEST(Colours, FindsAColourByItsName) {
    const std::optional<std::size_t> slate = FindColour("slate");
    ASSERT_TRUE(slate.has_value());
    EXPECT_EQ(Colours()[*slate].mName, "slate");
    EXPECT_EQ(Colours()[*slate].mUse, ColourUse::Roofs);
    EXPECT_EQ(FindColour("cream"), std::optional<std::size_t>(0));
    EXPECT_EQ(FindColour("Cream"), std::nullopt);
    EXPECT_EQ(FindColour("purple"), std::nullopt);
}

TEST(Colours, GivesTheIndexOfEachColourByItsName) {
    for (std::size_t i = 0; i < Colours().size(); ++i) {
        EXPECT_EQ(ColourIndex(Colours()[i].mName), i) << Colours()[i].mName;
    }
}
