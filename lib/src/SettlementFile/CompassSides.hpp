#pragma once

#include <CityGrammar/SettlementSettings.hpp>

#include <array>
#include <cstddef>
#include <string_view>

// The words of the sides of the Centre, as a Settlement File and the values of every export spell
// them.

namespace CityGrammar::Detail {

/// The words of the sides of the Centre, in the order of CompassSide.
inline constexpr std::array<std::string_view, 4> kCompassSideWords = {"north", "east", "south",
                                                                      "west"};

/// The word of `side`, such as "west". Precondition: `side` is one of CompassSide's values.
[[nodiscard]] constexpr std::string_view CompassSideWord(CompassSide side) noexcept {
    return kCompassSideWords[static_cast<std::size_t>(side)];
}

} // namespace CityGrammar::Detail
