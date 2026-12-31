#pragma once

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Layout/Layout.hpp"

#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Layouts made by hand with a river, a railway and streets across them, for the tests of both in
// 3D. Nothing here needs gtest.

namespace LinesLayouts {

using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;

/// The Ranks whose looks differ: a green Bank and a railway on the ground, or a quay and an
/// embankment.
inline constexpr std::string_view kVillage = "village";
inline constexpr std::string_view kBigCity = "big_city";

/// A point `east` and `north` metres from the origin, which is the Centre of these Layouts.
inline GridPoint At(double east, double north) {
    return {.mEast = CityGrammar::Detail::MetresToGu(east),
            .mNorth = CityGrammar::Detail::MetresToGu(north)};
}

/// A rectangle, counter-clockwise, in metres.
inline Ring Rectangle(double west, double south, double east, double north) {
    return {At(west, south), At(east, south), At(east, north), At(west, north)};
}

/// The land within `halfM` of `line`, with mitred corners and flat ends.
inline Rings Band(const Path& line, double halfM) {
    return CityGrammar::Detail::WidenPaths(
               std::span(&line, 1), CityGrammar::Detail::MetresToGu(halfM),
               CityGrammar::Detail::OffsetJoin::Mitre, CityGrammar::Detail::PathCap::Butt)
        .value_or(Rings{});
}

/// A Layout of `rank` whose Districts are the rectangles `districts`, without anything else.
inline Layout Empty(std::string_view rank, const std::vector<Ring>& districts) {
    Layout layout;
    layout.mPhases.push_back({.mRank = std::string(rank)});
    for (const Ring& district : districts) {
        layout.mDistricts.push_back({.mOutline = {district}});
    }
    return layout;
}

/// Adds a street `wideM` wide along `line`.
inline void AddStreet(Layout& layout, Path line, double wideM) {
    layout.mStreets.push_back({.mCentreLine = std::move(line),
                               .mHalfWidthGu = CityGrammar::Detail::MetresToGu(wideM / 2.0)});
}

/// Gives `layout` a river along `line` whose water is `wideM` wide, with the Bank that a river of
/// that width has outside a Borough.
inline void AddRiver(Layout& layout, Path line, double wideM) {
    const double halfLandM = CityGrammar::Detail::RiverValues(false, wideM).mHalfLandM;
    Rings water = Band(line, wideM / 2.0);
    Rings land = Band(line, halfLandM);
    layout.mRiver = {.mCentreLine = std::move(line),
                     .mWaterWidthGu = CityGrammar::Detail::MetresToGu(wideM),
                     .mWater = std::move(water),
                     .mLand = std::move(land)};
}

/// Gives `layout` a railway along `line`, with the land that one has outside a Borough.
inline void AddRailway(Layout& layout, Path line) {
    Rings land = Band(line, CityGrammar::Detail::RailwayValues(false).mHalfLandM);
    layout.mRailway = {.mCentreLine = std::move(line), .mLand = std::move(land)};
}

/// Where RailwayOverRiver's river runs from the south to the north, and its railway from the west
/// to the east, in metres east and north of the Centre.
inline constexpr double kCrossedEastM = 160.0;
inline constexpr double kCrossingNorthM = 200.0;

/// A District with one short street, a river `wideM` wide in the east and a railway that crosses
/// the river in the north, far enough from the District that both Banks are green there in every
/// look.
inline Layout RailwayOverRiver(std::string_view rank, double wideM) {
    constexpr double kFarM = 4600.0;
    Layout layout = Empty(rank, {Rectangle(-100.0, -100.0, 100.0, 100.0)});
    AddStreet(layout, {At(-60.0, 0.0), At(60.0, 0.0)}, 8.0);
    AddRiver(layout, {At(kCrossedEastM, -kFarM), At(kCrossedEastM, kFarM)}, wideM);
    AddRailway(layout, {At(-kFarM, kCrossingNorthM), At(kFarM, kCrossingNorthM)});
    return layout;
}

} // namespace LinesLayouts
