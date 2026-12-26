#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

// A small Layout made by hand, for the tests of every step that reads one. Coordinates are in
// metres. Two Main Streets, 12 m wide, cross at the origin. A bent street, 8 m wide, leaves the
// east-west one at (100, 0), turns at (100, 100) and ends at the north-south one at (0, 100). The
// square these three streets enclose is the older District, and a newer one lies around it.
namespace ExampleLayout {

using CityGrammar::Detail::Block;
using CityGrammar::Detail::District;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RoofType;
using CityGrammar::Detail::Street;

/// A grid point given in whole metres.
inline GridPoint AtM(std::int64_t eastM, std::int64_t northM) {
    return {.mEast = CityGrammar::Detail::MetresToGu(static_cast<double>(eastM)),
            .mNorth = CityGrammar::Detail::MetresToGu(static_cast<double>(northM))};
}

/// A rectangle from its south-west to its north-east corner, in whole metres, as a canonical ring:
/// counter-clockwise from the south-west corner, so its edges run south, east, north and west.
inline Ring RectangleM(std::int64_t westM, std::int64_t southM, std::int64_t eastM,
                       std::int64_t northM) {
    return {AtM(westM, southM), AtM(eastM, southM), AtM(eastM, northM), AtM(westM, northM)};
}

/// The same rectangle as a canonical hole: clockwise from the south-west corner.
inline Ring RectangleHoleM(std::int64_t westM, std::int64_t southM, std::int64_t eastM,
                           std::int64_t northM) {
    return {AtM(westM, southM), AtM(westM, northM), AtM(eastM, northM), AtM(eastM, southM)};
}

/// A Footprint on Lot `lot`, with no shared walls and 3 m of eaves height for each storey.
inline Footprint FootprintOn(std::uint32_t lot, Ring outline, std::int32_t storeys, RoofType roof,
                             bool isMainBuilding) {
    const std::vector<bool> sharedWalls(outline.size(), false);
    return {.mLot = lot,
            .mOutline = std::move(outline),
            .mSharedWalls = sharedWalls,
            .mStoreys = storeys,
            .mEavesHeightGu = CityGrammar::Detail::MetresToGu(3.0 * storeys),
            .mRoofType = roof,
            .mIsMainBuilding = isMainBuilding};
}

// The indices of its rectangles' edges.
inline constexpr std::size_t kEastEdge = 1;
inline constexpr std::size_t kWestEdge = 3;

/// The example Layout.
inline Layout Example() {
    Layout layout;
    // District 0, the older one, runs along the centre lines of the three streets around it.
    layout.mDistricts.push_back({.mOutline = {RectangleM(0, 0, 100, 100)},
                                 .mEra = "Pre-industrial",
                                 .mDistrictKind = "Town houses"});
    // District 1 lies around it, with the older District as its hole.
    layout.mDistricts.push_back(
        {.mOutline = {RectangleM(-80, -80, 180, 180), RectangleHoleM(0, 0, 100, 100)},
         .mEra = "Gründerzeit",
         .mDistrictKind = "Villas"});

    // Street 0 runs west to east and holds the points where the others meet it.
    layout.mStreets.push_back({.mCentreLine = {AtM(-80, 0), AtM(0, 0), AtM(100, 0), AtM(180, 0)},
                               .mHalfWidthGu = CityGrammar::Detail::MetresToGu(6.0),
                               .mIsMainStreet = true});
    // Street 1 runs south to north and crosses street 0 at the origin.
    layout.mStreets.push_back({.mCentreLine = {AtM(0, -80), AtM(0, 0), AtM(0, 100), AtM(0, 180)},
                               .mHalfWidthGu = CityGrammar::Detail::MetresToGu(6.0),
                               .mIsMainStreet = true});
    // Street 2 is bent, and ends at the side of each Main Street.
    layout.mStreets.push_back({.mCentreLine = {AtM(100, 0), AtM(100, 100), AtM(0, 100)},
                               .mHalfWidthGu = CityGrammar::Detail::MetresToGu(4.0),
                               .mIsMainStreet = false});

    // Block 0 fills the older District between its streets.
    layout.mBlocks.push_back({.mDistrict = 0, .mArea = {RectangleM(6, 6, 96, 96)}});
    // Blocks 1 to 3 lie in the newer District.
    layout.mBlocks.push_back({.mDistrict = 1, .mArea = {RectangleM(6, -60, 80, -6)}});
    layout.mBlocks.push_back({.mDistrict = 1, .mArea = {RectangleM(104, 6, 170, 96)}});
    layout.mBlocks.push_back({.mDistrict = 1, .mArea = {RectangleM(-70, 6, -6, 70)}});

    // Lots 0 to 2 face street 0, and lot 3 takes the rest of block 0.
    layout.mLots.push_back({.mBlock = 0, .mArea = {RectangleM(6, 6, 36, 40)}});
    layout.mLots.push_back({.mBlock = 0, .mArea = {RectangleM(36, 6, 66, 40)}});
    layout.mLots.push_back({.mBlock = 0, .mArea = {RectangleM(66, 6, 96, 40)}});
    layout.mLots.push_back({.mBlock = 0, .mArea = {RectangleM(6, 40, 96, 96)}});
    // Block 1 stays whole, as lot 4.
    layout.mLots.push_back({.mBlock = 1, .mArea = {RectangleM(6, -60, 80, -6)}});
    layout.mLots.push_back({.mBlock = 2, .mArea = {RectangleM(104, 6, 170, 50)}});
    layout.mLots.push_back({.mBlock = 2, .mArea = {RectangleM(104, 50, 170, 96)}});
    layout.mLots.push_back({.mBlock = 3, .mArea = {RectangleM(-70, 6, -6, 70)}});

    // Footprints 0 and 1 are neighbours on lots 0 and 1 that share the wall between them.
    Footprint west = FootprintOn(0, RectangleM(6, 6, 36, 18), 3, RoofType::Gabled, true);
    west.mSharedWalls[kEastEdge] = true;
    layout.mFootprints.push_back(west);
    Footprint east = FootprintOn(1, RectangleM(36, 6, 66, 18), 3, RoofType::Gabled, true);
    east.mSharedWalls[kWestEdge] = true;
    layout.mFootprints.push_back(east);
    // Footprint 2 is a rear building behind footprint 1, not a Main Building.
    layout.mFootprints.push_back(
        FootprintOn(1, RectangleM(42, 28, 60, 36), 1, RoofType::Flat, false));
    layout.mFootprints.push_back(
        FootprintOn(2, RectangleM(70, 10, 92, 22), 2, RoofType::Hipped, true));
    layout.mFootprints.push_back(
        FootprintOn(3, RectangleM(10, 50, 22, 90), 2, RoofType::Gabled, true));
    layout.mFootprints.push_back(
        FootprintOn(4, RectangleM(20, -40, 40, -20), 2, RoofType::Hipped, true));
    layout.mFootprints.push_back(
        FootprintOn(5, RectangleM(110, 10, 130, 30), 4, RoofType::Flat, true));
    layout.mFootprints.push_back(
        FootprintOn(6, RectangleM(110, 60, 130, 80), 2, RoofType::Gabled, true));
    layout.mFootprints.push_back(
        FootprintOn(7, RectangleM(-40, 20, -20, 40), 2, RoofType::Hipped, true));
    return layout;
}

} // namespace ExampleLayout
