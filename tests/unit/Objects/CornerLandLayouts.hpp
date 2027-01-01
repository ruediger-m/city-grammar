#pragma once

#include "Blocks/BlockCorners.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Layout/Layout.hpp"
#include "unit/Objects/LinesLayouts.hpp"

#include <cstddef>
#include <cstdint>

// A Layout made by hand whose one Block has Corner land, a small square and cut-off corners, as
// CutBlockCorners gives them, for the tests of its ground in 3D (#327). Nothing here needs gtest.

namespace CornerLandLayouts {

using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;

/// The half width of the streets along the Block's edges, in metres.
inline constexpr double kHalfWidthM = 6.0;

/// The seed of CutBlockCorners.
inline constexpr std::uint64_t kSeed = 7;

/// How wide the water of PointedBesideRiver's river is, and how far its land reaches north of the
/// Block's southern side, into its Corner land, in metres.
inline constexpr double kRiverWideM = 20.0;
inline constexpr double kRiverIntoBlockM = 1.0;

/// A Layout of one Phase of the Gründerzeit and one District of `tenements`, whose one Block is a
/// triangle with a corner of 30° at the Centre and two of 75°, 200 m long on its southern side,
/// with a street along each side, after CutBlockCorners: the corner of 30° is a small square, and
/// four corners of the Block that is left, its two of 75° and the two where the small square was
/// cut, are cut off.
inline Layout Pointed() {
    using LinesLayouts::At;
    // cos 30° and sin 30°, 200 m from the Centre.
    Ring ring = {At(0.0, 0.0), At(200.0, 0.0), At(200.0 * 0.8660254037844386, 200.0 * 0.5)};
    Rings area{ring};
    CityGrammar::Detail::MakeCanonicalArea(area);
    Layout layout;
    layout.mPhases.push_back({.mEra = "Gründerzeit", .mRank = "big_city"});
    layout.mDistricts.push_back(
        {.mOutline = area, .mEra = "Gründerzeit", .mDistrictKind = "tenements", .mPhase = 0});
    layout.mBlocks.push_back({.mDistrict = 0, .mArea = area});
    for (std::size_t edge = 0; edge < ring.size(); ++edge) {
        layout.mStreets.push_back({.mCentreLine = {ring[edge], ring[(edge + 1) % ring.size()]},
                                   .mHalfWidthGu = CityGrammar::Detail::MetresToGu(kHalfWidthM)});
    }
    layout.mCentre = ring.front();
    CityGrammar::Detail::CutBlockCorners(layout, 0, kSeed);
    return layout;
}

/// Pointed, with a river along the Block's southern side whose Bank reaches across the street
/// there and kRiverIntoBlockM into the Block, over the small square and the corners cut off along
/// that side.
inline Layout PointedBesideRiver() {
    Layout layout = Pointed();
    const double halfLandM = CityGrammar::Detail::RiverValues(false, kRiverWideM).mHalfLandM;
    const double northM = kRiverIntoBlockM - halfLandM;
    LinesLayouts::AddRiver(
        layout, {LinesLayouts::At(-400.0, northM), LinesLayouts::At(600.0, northM)}, kRiverWideM);
    return layout;
}

} // namespace CornerLandLayouts
