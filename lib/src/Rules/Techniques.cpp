#include "Rules/Techniques.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <string_view>

namespace CityGrammar::Detail {

namespace {

constexpr bool kNeeded = true;
constexpr bool kOptional = false;

// A length or a width in metres, above 0.
constexpr TechniqueKey Length(std::string_view key, bool needed) {
    return {.mKey = key,
            .mKind = TechniqueValueKind::Number,
            .mNeeded = needed,
            .mLowest = 0.0,
            .mAboveLowest = true};
}

// A number of at least `lowest`.
constexpr TechniqueKey AtLeast(std::string_view key, bool needed, double lowest) {
    return {.mKey = key,
            .mKind = TechniqueValueKind::Number,
            .mNeeded = needed,
            .mLowest = lowest,
            .mAboveLowest = false};
}

// A whole number of at least `lowest`.
constexpr TechniqueKey Count(std::string_view key, bool needed, double lowest) {
    TechniqueKey value = AtLeast(key, needed, lowest);
    value.mWhole = true;
    return value;
}

constexpr TechniqueKey Percentage(std::string_view key, bool needed) {
    return {.mKey = key,
            .mKind = TechniqueValueKind::Percentage,
            .mNeeded = needed,
            .mLowest = 0.0,
            .mAboveLowest = false};
}

constexpr TechniqueKey OneOf(std::string_view key, bool needed,
                             std::span<const std::string_view> words) {
    return {.mKey = key, .mKind = TechniqueValueKind::Word, .mNeeded = needed, .mWords = words};
}

// `value`, which needs `with` beside it.
constexpr TechniqueKey With(TechniqueKey value, std::string_view with) {
    value.mWith = with;
    return value;
}

// `value`, which can't stand beside `notWith`.
constexpr TechniqueKey NotWith(TechniqueKey value, std::string_view notWith) {
    value.mNotWith = notWith;
    return value;
}

// The forms of the Centre that Growth builds (FindCentreForm).
constexpr std::array<std::string_view, 4> kCentreForms = {"green", "road", "crossing", "market"};
// What happens to land that no Lot takes (ADR 0004).
constexpr std::array<std::string_view, 3> kLeftovers = {"green", "join", "cut"};

// `leftover`, one plain word, as Lots/Lots.cpp reads it.
constexpr TechniqueKey Leftover() {
    TechniqueKey value = OneOf("leftover", kNeeded, kLeftovers);
    value.mPlainWord = true;
    return value;
}

// Growth/Growth.cpp: `centre` and `main_street` always; `lane` and `junctions` for every Phase
// with lanes, and `follow_centre` and `dead_ends` there, in percent, 0 when they are missing.
constexpr std::array<TechniqueKey, 6> kGrownLanes = {{
    OneOf("centre", kNeeded, kCentreForms),
    Length("main_street", kNeeded),
    Length("lane", kNeeded),
    Length("junctions", kNeeded),
    Percentage("follow_centre", kOptional),
    Percentage("dead_ends", kOptional),
}};

// Growth/Growth.cpp, ReadParallelValues: no `centre`, and `rows` from 2.
constexpr std::array<TechniqueKey, 5> kParallelStreets = {{
    Count("rows", kNeeded, 2.0),
    Length("row_distance", kNeeded),
    Length("cross_streets", kNeeded),
    Length("main_street", kNeeded),
    Length("lane", kNeeded),
}};

// Not built yet: the values that the shipped Rule Files give it.
constexpr std::array<TechniqueKey, 5> kGridsBetweenMainStreets = {{
    Length("main_street", kNeeded),
    Length("block_length", kNeeded),
    Length("block_depth", kNeeded),
    Length("side_street", kNeeded),
    Length("wide_street", kNeeded),
}};

// Not built yet: the values that the shipped Rule Files give it. `green_axis` may be 0, for no
// green axis, and `first_rounds` counts rounds of cutting.
constexpr std::array<TechniqueKey, 8> kCutInTwo = {{
    Length("street", kNeeded),
    Length("main_street", kNeeded),
    Length("first_streets", kNeeded),
    Count("first_rounds", kNeeded, 1.0),
    AtLeast("green_axis", kNeeded, 0.0),
    Percentage("axis_lean", kNeeded),
    Length("block_length", kNeeded),
    Length("block_depth", kNeeded),
}};

// Not built yet: the values that the shipped Rule Files give it.
constexpr std::array<TechniqueKey, 3> kPlainRows = {{
    Length("street", kNeeded),
    Length("main_street", kNeeded),
    Length("block_length", kNeeded),
}};

// Lots/Lots.cpp, ReadLotsValues.
constexpr std::array<TechniqueKey, 5> kNearestFront = {{
    Length("width", kNeeded),
    Length("depth", kNeeded),
    Percentage("vary", kOptional),
    Length("corner_width", kOptional),
    Leftover(),
}};

// Lots/Lots.cpp, ReadLotsValues, with `run` from 1. A `short_side_depth` of 0 means that short
// sides get no Lots. With `semi_detached`, a side is cut by draws, for the village edge: that needs
// the share of the pairs too, has no runs and no corner Lots, and only it has small apartment
// buildings.
constexpr std::array<TechniqueKey, 10> kStrips = {{
    Length("width", kNeeded),
    Length("depth", kNeeded),
    NotWith(Length("corner_width", kOptional), "semi_detached"),
    Percentage("vary", kOptional),
    NotWith(Count("run", kOptional, 1.0), "semi_detached"),
    AtLeast("short_side_depth", kOptional, 0.0),
    With(Length("semi_detached", kOptional), "semi_detached_share"),
    With(Percentage("semi_detached_share", kOptional), "semi_detached"),
    With(Length("small_apartment_building", kOptional), "semi_detached"),
    Leftover(),
}};

constexpr std::array<TechniqueDefinition, 8> kTechniques = {{
    {.mName = "grown_lanes",
     .mSection = TechniqueSection::Streets,
     .mKeys = kGrownLanes,
     .mNeedsPer100M = true},
    {.mName = "parallel_streets",
     .mSection = TechniqueSection::Streets,
     .mKeys = kParallelStreets,
     .mNeedsPer100M = true},
    {.mName = "grids_between_main_streets",
     .mSection = TechniqueSection::Streets,
     .mKeys = kGridsBetweenMainStreets,
     .mNeedsPer100M = false},
    {.mName = "cut_in_two",
     .mSection = TechniqueSection::Streets,
     .mKeys = kCutInTwo,
     .mNeedsPer100M = false},
    {.mName = "plain_rows",
     .mSection = TechniqueSection::Streets,
     .mKeys = kPlainRows,
     .mNeedsPer100M = false},
    {.mName = "nearest_front",
     .mSection = TechniqueSection::Lots,
     .mKeys = kNearestFront,
     .mNeedsPer100M = false},
    {.mName = "strips",
     .mSection = TechniqueSection::Lots,
     .mKeys = kStrips,
     .mNeedsPer100M = false},
    {.mName = "whole_block",
     .mSection = TechniqueSection::Lots,
     .mKeys = {},
     .mNeedsPer100M = false},
}};

} // namespace

std::span<const TechniqueDefinition> Techniques() noexcept {
    return kTechniques;
}

const TechniqueDefinition* FindTechnique(std::string_view name) noexcept {
    const auto found = std::ranges::find(kTechniques, name, &TechniqueDefinition::mName);
    return found == kTechniques.end() ? nullptr : &*found;
}

const TechniqueKey* FindTechniqueKey(const TechniqueDefinition& technique,
                                     std::string_view key) noexcept {
    const auto found = std::ranges::find(technique.mKeys, key, &TechniqueKey::mKey);
    return found == technique.mKeys.end() ? nullptr : &*found;
}

std::string_view SectionName(TechniqueSection section) noexcept {
    return section == TechniqueSection::Streets ? "streets" : "lots";
}

std::string_view SectionPurpose(TechniqueSection section) noexcept {
    return section == TechniqueSection::Streets ? "how its streets are laid out"
                                                : "how its Blocks are cut into Lots";
}

} // namespace CityGrammar::Detail
