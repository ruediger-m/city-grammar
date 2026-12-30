#pragma once

#include "Basics/Hash.hpp"
#include "Blocks/Blocks.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// A bent street net in one square District, made from a seed, for the tests of the Blocks step and
// its picture. Streets run along the whole outline and across it in both directions, through a
// grid of 7 × 7 crossings, 60 m apart, that the seed moves by up to 10 m: those on the outline
// only along it, so the outline keeps running along the streets' centre lines. Each street inside
// the District bends once between two crossings, by up to 5 m, and every street is 8 m to 14 m
// wide. That leaves 36 Blocks, none too thin. A street's segments stay within 37° of its
// direction, so two streets meet only at a crossing, which both centre lines hold.
namespace BentNet {

using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Street;

/// Cells along each side of the District.
inline constexpr std::int64_t kCells = 6;
/// The distance between crossings before the seed moves them, in metres.
inline constexpr double kCellM = 60.0;

namespace Inner {

// What a random value is for.
enum class Purpose : std::uint8_t { CrossingEast, CrossingNorth, Bend, Width };

constexpr auto kStream = static_cast<CityGrammar::Detail::StreamId>(1);

// A random value from -1 to 1.
inline double Random(std::uint64_t seed, Purpose purpose, std::int64_t a, std::int64_t b) {
    const std::uint64_t hash =
        CityGrammar::Detail::Hash(seed, kStream, static_cast<std::uint8_t>(purpose), a, b);
    return (2.0 * CityGrammar::Detail::ToUnitDouble(hash)) - 1.0;
}

inline std::int64_t Gu(double metres) {
    return CityGrammar::Detail::MetresToGu(metres);
}

// Crossing (column, row), moved by the seed.
inline GridPoint Crossing(std::uint64_t seed, std::int64_t column, std::int64_t row) {
    constexpr double kMoveM = 10.0;
    double east = kCellM * static_cast<double>(column);
    double north = kCellM * static_cast<double>(row);
    const bool onWestOrEast = column == 0 || column == kCells;
    const bool onSouthOrNorth = row == 0 || row == kCells;
    if (!onWestOrEast) {
        east += kMoveM * Random(seed, Purpose::CrossingEast, column, row);
    }
    if (!onSouthOrNorth) {
        north += kMoveM * Random(seed, Purpose::CrossingNorth, column, row);
    }
    return {.mEast = Gu(east), .mNorth = Gu(north)};
}

// A street through `crossings`, bent between each two of them unless it runs along the outline.
// `alongEast` says whether it runs east, so it bends north, or runs north, so it bends east.
inline Street StreetThrough(std::uint64_t seed, std::int64_t street,
                            const std::vector<GridPoint>& crossings, bool alongEast,
                            bool onOutline) {
    constexpr double kBendM = 5.0;
    Street result;
    for (std::size_t i = 0; i < crossings.size(); ++i) {
        result.mCentreLine.push_back(crossings[i]);
        if (onOutline || i + 1 == crossings.size()) {
            continue;
        }
        const std::int64_t bendGu =
            Gu(kBendM * Random(seed, Purpose::Bend, street, static_cast<std::int64_t>(i)));
        GridPoint middle{.mEast = (crossings[i].mEast + crossings[i + 1].mEast) / 2,
                         .mNorth = (crossings[i].mNorth + crossings[i + 1].mNorth) / 2};
        (alongEast ? middle.mNorth : middle.mEast) += bendGu;
        result.mCentreLine.push_back(middle);
    }
    // From 8 m to 14 m wide.
    result.mHalfWidthGu = Gu(5.5 + (1.5 * Random(seed, Purpose::Width, street, 0)));
    return result;
}

} // namespace Inner

/// The net for `seed`: District 0, and its streets, first those running east from south to north,
/// then those running north from west to east. It has no Blocks yet.
inline Layout Make(std::uint64_t seed) {
    const double sideM = kCellM * static_cast<double>(kCells);
    Layout layout;
    layout.mPhases.push_back(CityGrammar::Detail::Phase{.mEra = "Gründerzeit"});
    layout.mDistricts.push_back(
        {.mOutline = {{GridPoint{.mEast = 0, .mNorth = 0},
                       GridPoint{.mEast = Inner::Gu(sideM), .mNorth = 0},
                       GridPoint{.mEast = Inner::Gu(sideM), .mNorth = Inner::Gu(sideM)},
                       GridPoint{.mEast = 0, .mNorth = Inner::Gu(sideM)}}},
         .mEra = "Gründerzeit",
         .mDistrictKind = "Tenements"});
    for (const bool alongEast : std::array{true, false}) {
        for (std::int64_t line = 0; line <= kCells; ++line) {
            std::vector<GridPoint> crossings;
            for (std::int64_t step = 0; step <= kCells; ++step) {
                crossings.push_back(alongEast ? Inner::Crossing(seed, step, line)
                                              : Inner::Crossing(seed, line, step));
            }
            const std::int64_t street = alongEast ? line : kCells + 1 + line;
            const bool onOutline = line == 0 || line == kCells;
            layout.mStreets.push_back(
                Inner::StreetThrough(seed, street, crossings, alongEast, onOutline));
        }
    }
    return layout;
}

/// The net for `seed` as a District of `kind` of `era`, its Blocks found, with the Centre in the
/// middle of the District, at 180 m east and north.
inline Layout District(std::string_view era, std::string_view kind, std::uint64_t seed) {
    Layout layout = Make(seed);
    layout.mPhases[0].mEra = std::string(era);
    layout.mDistricts[0].mEra = std::string(era);
    layout.mDistricts[0].mDistrictKind = std::string(kind);
    const double middleM = kCellM * static_cast<double>(kCells) / 2.0;
    layout.mCentre = {.mEast = Inner::Gu(middleM), .mNorth = Inner::Gu(middleM)};
    CityGrammar::Detail::AddBlocks(layout, 0);
    return layout;
}

} // namespace BentNet
