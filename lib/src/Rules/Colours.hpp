#pragma once

#include <CityGrammar/Colour.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

// The colours of the program, each with a name. A Rule File may name those for walls and roofs in
// the section `buildings`. The others belong to the program, and the 3D buildings use them.

namespace CityGrammar::Detail {

/// What a colour is for.
enum class ColourUse : std::uint8_t {
    /// Walls: a Rule File may give them to `wall_colour` and `ground_floor_colour`.
    Walls,
    /// Roofs: a Rule File may give them to `roof_colour` and `upper_roof_colour`.
    Roofs,
    /// The parts of buildings, such as frames, glass and doors.
    PartsOfBuildings,
    /// The ground: streets, land, gardens and water.
    Ground,
    /// Trees.
    Trees,
    /// The Surroundings of a Borough in 3D: four greys, from the nearest to the palest, and the
    /// fields around them.
    Surroundings,
};

/// A colour of the program.
struct NamedColour {
    /// Its name, such as "ochre".
    std::string_view mName;
    /// Its value.
    Rgb8 mRgb;
    /// What it is for.
    ColourUse mUse;
};

/// Every colour, each once, in a fixed order: the index of a colour in it stays the same.
[[nodiscard]] std::span<const NamedColour> Colours() noexcept;

/// The index in Colours() of the colour called `name`, or none when there is none.
[[nodiscard]] std::optional<std::size_t> FindColour(std::string_view name) noexcept;

/// The index in Colours() of the colour called `name`. Precondition: it is one of them.
[[nodiscard]] std::size_t ColourIndex(std::string_view name) noexcept;

/// The names of the colours for `use`, in the order of Colours().
[[nodiscard]] std::vector<std::string_view> ColourNames(ColourUse use) noexcept;

} // namespace CityGrammar::Detail
