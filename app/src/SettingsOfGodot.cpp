#include "SettingsOfGodot.hpp"

#include "GodotText.hpp"

#include <CityGrammar/SettlementSettings.hpp>

#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/variant.hpp>

#include <cstdint>
#include <optional>
#include <utility>

namespace CityGrammar::App {

namespace {

// Adds the value of an enum under `name`, unless it is open.
template <class Enum>
void SetEnum(godot::Dictionary& into, const char* name, const std::optional<Enum>& value) {
    if (value.has_value()) {
        into[name] = static_cast<std::int64_t>(*value);
    }
}

void SetNumber(godot::Dictionary& into, const char* name, const std::optional<double>& value) {
    if (value.has_value()) {
        into[name] = *value;
    }
}

template <class Enum>
std::optional<Enum> EnumOf(const godot::Dictionary& from, const char* name) {
    if (!from.has(name)) {
        return std::nullopt;
    }
    return static_cast<Enum>(static_cast<std::int64_t>(from[name]));
}

std::optional<double> NumberOf(const godot::Dictionary& from, const char* name) {
    if (!from.has(name)) {
        return std::nullopt;
    }
    return static_cast<double>(from[name]);
}

} // namespace

// Names every field of the settings, so that this doesn't compile when one of them gets a new
// field. That one then needs its place in FromGodot too.
godot::Dictionary ToGodot(const SettlementSettings& settings) noexcept {
    const auto& [seed, borough, region, river, railway, phases] = settings;
    godot::Dictionary into;
    into["seed"] = static_cast<std::int64_t>(seed);
    into["borough"] = borough;
    into["region"] = static_cast<std::int64_t>(region);
    if (river.has_value()) {
        const auto& [side, distanceM, widthM] = *river;
        godot::Dictionary entry;
        SetEnum(entry, "side", side);
        SetNumber(entry, "distance", distanceM);
        SetNumber(entry, "width", widthM);
        into["river"] = entry;
    }
    if (railway.has_value()) {
        const auto& [side, distanceM] = *railway;
        godot::Dictionary entry;
        SetEnum(entry, "side", side);
        SetNumber(entry, "distance", distanceM);
        into["railway"] = entry;
    }
    godot::Array phaseEntries;
    for (const auto& [era, mainBuildings, districtKind, rank] : phases) {
        godot::Dictionary entry;
        entry["era"] = ToGodot(era);
        entry["main_buildings"] = mainBuildings;
        if (districtKind.has_value()) {
            entry["district_kind"] = ToGodot(*districtKind);
        }
        SetEnum(entry, "rank", rank);
        phaseEntries.append(entry);
    }
    into["phases"] = phaseEntries;
    return into;
}

SettlementSettings FromGodot(const godot::Dictionary& settings) noexcept {
    SettlementSettings into;
    into.mSeed = static_cast<std::uint64_t>(static_cast<std::int64_t>(settings["seed"]));
    into.mBorough = static_cast<bool>(settings["borough"]);
    into.mRegion = static_cast<Region>(static_cast<std::int64_t>(settings["region"]));
    if (settings.has("river")) {
        const godot::Dictionary river = settings["river"];
        into.mRiver = RiverSettings{.mSide = EnumOf<CompassSide>(river, "side"),
                                    .mDistanceM = NumberOf(river, "distance"),
                                    .mWidthM = NumberOf(river, "width")};
    }
    if (settings.has("railway")) {
        const godot::Dictionary railway = settings["railway"];
        into.mRailway = RailwaySettings{.mSide = EnumOf<CompassSide>(railway, "side"),
                                        .mDistanceM = NumberOf(railway, "distance")};
    }
    const godot::Array phases = settings["phases"];
    for (std::int64_t i = 0; i < phases.size(); ++i) {
        const godot::Dictionary entry = phases[i];
        PhaseSettings phase{.mEra = FromGodot(static_cast<godot::String>(entry["era"])),
                            .mMainBuildings = static_cast<std::int64_t>(entry["main_buildings"]),
                            .mRank = EnumOf<Rank>(entry, "rank")};
        if (entry.has("district_kind")) {
            phase.mDistrictKind = FromGodot(static_cast<godot::String>(entry["district_kind"]));
        }
        into.mPhases.push_back(std::move(phase));
    }
    return into;
}

} // namespace CityGrammar::App
