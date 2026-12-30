#pragma once

#include "Layout/Layout.hpp"
#include "Rules/Facts.hpp"

#include <string_view>

// How the roof and the part of a Footprint translate to the words of a Rule File, both ways, so
// that Placement, which writes them into the Layout, and the steps after it, which read them back,
// always agree.

namespace CityGrammar::Detail {

/// The RoofType that the Layout keeps for the roof `roof` of a Rule File.
[[nodiscard]] RoofType RoofTypeOf(RoofKind roof) noexcept;

/// The roof of a Rule File that the Layout's `roof` is: the reverse of RoofTypeOf.
[[nodiscard]] RoofKind RoofKindOf(RoofType roof) noexcept;

/// The word of the fact `building.part` for `part`, such as "side_wing".
[[nodiscard]] std::string_view PartWord(BuildingPart part) noexcept;

} // namespace CityGrammar::Detail
