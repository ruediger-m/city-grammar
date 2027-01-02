#pragma once

#include <CityGrammar/SettlementSettings.hpp>

#include <godot_cpp/variant/dictionary.hpp>

namespace CityGrammar::App {

/// The settings of a Settlement as the app's scripts keep them: a Dictionary with the names that
/// the library's messages give them in a key path.
///
/// - "seed", "borough" and "region", a value of Region
/// - "river", with its "side", a value of CompassSide, its "distance" and its "width" in metres,
///   and "railway", with a "side" and a "distance"; neither of them without that Line
/// - "phases", oldest first, each with its "era", its "main_buildings", its "district_kind" and its
///   "rank", a value of Rank
///
/// What is left to the library has no entry.
[[nodiscard]] godot::Dictionary ToGodot(const SettlementSettings& settings) noexcept;

/// The settings in such a Dictionary. They aren't checked: that is for MakeSettlement, whose
/// message goes to the person.
[[nodiscard]] SettlementSettings FromGodot(const godot::Dictionary& settings) noexcept;

} // namespace CityGrammar::App
