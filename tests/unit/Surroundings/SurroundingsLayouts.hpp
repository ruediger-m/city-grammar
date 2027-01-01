#pragma once

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Surroundings.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

// A Borough made by hand, with two Districts, a river and a railway, and its Surroundings made by
// hand, for the tests of drawing them. Nothing here needs gtest.

namespace SurroundingsLayouts {

using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::Surroundings;

/// A point `east` and `north` metres from the origin, which is the Centre of the Borough.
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

/// The Districts of the Borough: west and east of the Centre, each 200 m × 240 m.
inline constexpr double kDistrictsEastM = 200.0;
inline constexpr double kDistrictsNorthM = 120.0;

/// Where the river runs from the south to the north, the width of its water, and where the railway
/// runs from the west to the east, in metres from the Centre.
inline constexpr double kRiverEastM = 330.0;
inline constexpr double kRiverWaterM = 30.0;
inline constexpr double kRailwayNorthM = 250.0;

/// How far the river and the railway reach from the Centre, far beyond the Surroundings.
inline constexpr double kFarM = 4600.0;

/// The Borough: two Districts of the Gründerzeit with a main street through both and a cross
/// street between them, a Block with a Lot and a Main Building in each quarter, and a river in the
/// east and a railway in the north, beyond the Districts.
inline Layout Borough() {
    using namespace CityGrammar::Detail;
    Layout layout;
    layout.mPhases.push_back({.mEra = "Gründerzeit", .mRank = "big_city"});
    layout.mLinesInBorough = true;
    layout.mDistricts.push_back(
        {.mOutline = {Rectangle(-kDistrictsEastM, -kDistrictsNorthM, 0.0, kDistrictsNorthM)},
         .mEra = "Gründerzeit",
         .mDistrictKind = "tenements"});
    layout.mDistricts.push_back(
        {.mOutline = {Rectangle(0.0, -kDistrictsNorthM, kDistrictsEastM, kDistrictsNorthM)},
         .mEra = "Gründerzeit",
         .mDistrictKind = "tenements"});
    layout.mStreets.push_back({.mCentreLine = {At(-kDistrictsEastM, 0.0), At(kDistrictsEastM, 0.0)},
                               .mHalfWidthGu = MetresToGu(8.0),
                               .mIsMainStreet = true});
    layout.mStreets.push_back(
        {.mCentreLine = {At(0.0, -kDistrictsNorthM), At(0.0, kDistrictsNorthM)},
         .mHalfWidthGu = MetresToGu(6.0)});
    for (const double west : {-kDistrictsEastM, 0.0}) {
        for (const double south : {-kDistrictsNorthM, 0.0}) {
            const auto block = static_cast<std::uint32_t>(layout.mBlocks.size());
            const Ring area = Rectangle(west + 10.0, south + 10.0, west + 190.0, south + 110.0);
            layout.mBlocks.push_back({.mDistrict = west < 0.0 ? 0U : 1U, .mArea = {area}});
            const auto lot = static_cast<std::uint32_t>(layout.mLots.size());
            layout.mLots.push_back({.mBlock = block, .mArea = {area}});
            const Ring outline = Rectangle(west + 20.0, south + 20.0, west + 50.0, south + 35.0);
            layout.mFootprints.push_back({.mLot = lot,
                                          .mOutline = outline,
                                          .mSharedWalls = std::vector<bool>(4, false),
                                          .mStoreys = 4});
        }
    }
    const Path river{At(kRiverEastM, -kFarM), At(kRiverEastM, kFarM)};
    layout.mRiver = {.mCentreLine = river,
                     .mWaterWidthGu = MetresToGu(kRiverWaterM),
                     .mWater = Band(river, kRiverWaterM / 2.0),
                     .mLand = Band(river, RiverValues(true, kRiverWaterM).mHalfLandM)};
    const Path railway{At(-kFarM, kRailwayNorthM), At(kFarM, kRailwayNorthM)};
    layout.mRailway = {.mCentreLine = railway,
                       .mLand = Band(railway, RailwayValues(true).mHalfLandM)};
    return layout;
}

/// The grid of the Surroundings: Blocks kBlockM square, kStreetM apart, from kGridWestM and
/// kGridSouthM on, kColumns of them east and kRows north.
inline constexpr double kBlockM = 60.0;
inline constexpr double kStreetM = 10.0;
inline constexpr double kGridWestM = -485.0;
inline constexpr double kGridSouthM = -415.0;
inline constexpr int kColumns = 14;
inline constexpr int kRows = 12;

/// A Block of the Surroundings far outside, where its strength is 0.
inline constexpr double kFarBlockEastM = 700.0;

/// Whether the rectangle from `west` and `south` to `east` and `north` comes within `byM` of the
/// rectangle from `otherWest` to `otherEast` and from `otherSouth` to `otherNorth`.
inline bool Near(double west, double south, double east, double north, double otherWest,
                 double otherSouth, double otherEast, double otherNorth, double byM) {
    return west < otherEast + byM && otherWest - byM < east && south < otherNorth + byM &&
           otherSouth - byM < north;
}

/// The Surroundings of Borough(): their land, a grid of streets, one of which runs on from the
/// Borough's main street, a Block between each two streets that keeps clear of the Districts, the
/// river's land and the railway's land, every fifth of them open land, three buildings along the
/// south of each other Block, and one Block far outside.
inline Surroundings AroundBorough() {
    using namespace CityGrammar::Detail;
    Surroundings surroundings;
    const double gridEastM = kGridWestM + (kColumns * (kBlockM + kStreetM)) - kStreetM;
    const double gridNorthM = kGridSouthM + (kRows * (kBlockM + kStreetM)) - kStreetM;
    surroundings.mLand = {
        Rectangle(kGridWestM, kGridSouthM, gridEastM, gridNorthM),
        {At(-kDistrictsEastM, -kDistrictsNorthM), At(-kDistrictsEastM, kDistrictsNorthM),
         At(kDistrictsEastM, kDistrictsNorthM), At(kDistrictsEastM, -kDistrictsNorthM)}};
    for (int column = 1; column < kColumns; ++column) {
        const double east = kGridWestM + (column * (kBlockM + kStreetM)) - (kStreetM / 2.0);
        surroundings.mStreets.push_back(
            {.mCentreLine = {At(east, kGridSouthM), At(east, gridNorthM)},
             .mHalfWidthGu = MetresToGu(kStreetM / 2.0)});
    }
    for (int row = 1; row < kRows; ++row) {
        const double north = kGridSouthM + (row * (kBlockM + kStreetM)) - (kStreetM / 2.0);
        // The street along the main street of the Borough runs on from it, as wide as it is.
        const bool runsOn = north == 0.0;
        surroundings.mStreets.push_back(
            {.mCentreLine = {At(kGridWestM, north), At(gridEastM, north)},
             .mHalfWidthGu = MetresToGu(runsOn ? 8.0 : kStreetM / 2.0)});
    }
    const double riverHalfLandM = RiverValues(true, kRiverWaterM).mHalfLandM;
    const double railwayHalfLandM = RailwayValues(true).mHalfLandM;
    int blockCount = 0;
    for (int column = 0; column < kColumns; ++column) {
        for (int row = 0; row < kRows; ++row) {
            const double west = kGridWestM + (column * (kBlockM + kStreetM));
            const double south = kGridSouthM + (row * (kBlockM + kStreetM));
            const double east = west + kBlockM;
            const double north = south + kBlockM;
            if (Near(west, south, east, north, -kDistrictsEastM, -kDistrictsNorthM, kDistrictsEastM,
                     kDistrictsNorthM, 10.0) ||
                Near(west, south, east, north, kRiverEastM - riverHalfLandM, -kFarM,
                     kRiverEastM + riverHalfLandM, kFarM, 0.0) ||
                Near(west, south, east, north, -kFarM, kRailwayNorthM - railwayHalfLandM, kFarM,
                     kRailwayNorthM + railwayHalfLandM, 0.0)) {
                continue;
            }
            const bool open = blockCount % 5 == 4;
            ++blockCount;
            surroundings.mBlocks.push_back(
                {.mArea = {Rectangle(west, south, east, north)}, .mOpenLand = open});
            if (open) {
                continue;
            }
            for (int house = 0; house < 3; ++house) {
                const double houseWest = west + 4.0 + (house * 19.0);
                surroundings.mBuildings.push_back(
                    {.mOutline = Rectangle(houseWest, south + 4.0, houseWest + 14.0, south + 14.0),
                     .mStoreys = 2 + ((blockCount + house) % 4)});
            }
        }
    }
    surroundings.mBlocks.push_back(
        {.mArea = {Rectangle(kFarBlockEastM, -30.0, kFarBlockEastM + 60.0, 30.0)}});
    return surroundings;
}

} // namespace SurroundingsLayouts
