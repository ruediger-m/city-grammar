#pragma once

#include "Geometry/Grid.hpp"
#include "Geometry/Rings.hpp"
#include "HandMadeLots.hpp"
#include "Layout/Layout.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// A Layout made by hand for the tests of placing whole Districts, in metres: one District for each
// District Kind, side by side from west to east along a street that runs east at north 0. A street
// runs north to south at the west edge of each District and crosses it. North of the long street,
// each District has a Block with a row of Lots, the first a corner Lot at the crossing and the last
// a wedge whose east side leans inwards. South of it, each has a Block that stays whole as one Lot,
// a corner Lot too.
namespace HandMadeDistricts {

using CityGrammar::Detail::Block;
using CityGrammar::Detail::District;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::Street;
using HandMadeLots::AtM;
using HandMadeLots::RectangleM;

/// The Lots of one District.
struct KindSpec {
    /// The District Kind, as the Rule File spells it.
    std::string mDistrictKind;
    /// The width and depth of each Lot of the row, in metres.
    double mWidthM = 18.0;
    double mDepthM = 40.0;
    /// The number of Lots in the row, at least 2.
    std::int64_t mCount = 4;
    /// The width and depth of the Block that stays whole, in metres.
    double mWholeWidthM = 60.0;
    double mWholeDepthM = 50.0;
};

/// Half the width of the long street, and of the streets that cross it, in metres.
inline constexpr double kHalfLongStreetM = 8.0;
inline constexpr double kHalfCrossStreetM = 6.0;
/// How far the land of a District goes on beyond its Blocks, in metres.
inline constexpr double kBeyondM = 10.0;

/// How far the east side of the wedge leans inwards over its depth, in metres.
inline double LeanM(const KindSpec& spec) {
    return spec.mWidthM / 4.0;
}

/// The Layout of one Era: one District of the Era `era` for each of `kinds`, in their order.
inline Layout MakeDistricts(const std::string& era, std::span<const KindSpec> kinds) {
    Layout layout;
    // One Phase made every District.
    layout.mPhases.push_back(CityGrammar::Detail::Phase{.mEra = era});
    Ring longStreet = {AtM(-2.0 * kBeyondM, 0.0)};
    double westM = 0.0;
    for (const KindSpec& spec : kinds) {
        const auto district = static_cast<std::uint32_t>(layout.mDistricts.size());
        const double rowWestM = westM + kHalfCrossStreetM;
        const double rowEastM = rowWestM + (spec.mWidthM * static_cast<double>(spec.mCount));
        const double rowSouthM = kHalfLongStreetM;
        const double rowNorthM = rowSouthM + spec.mDepthM;
        const double wholeSouthM = -kHalfLongStreetM - spec.mWholeDepthM;
        const double eastM =
            std::max(rowEastM, rowWestM + spec.mWholeWidthM) + kBeyondM + kHalfCrossStreetM;
        layout.mStreets.push_back(
            Street{.mCentreLine = {AtM(westM, wholeSouthM - kBeyondM), AtM(westM, 0.0),
                                   AtM(westM, rowNorthM + kBeyondM)},
                   .mHalfWidthGu = CityGrammar::Detail::MetresToGu(kHalfCrossStreetM),
                   .mIsMainStreet = false});
        longStreet.push_back(AtM(westM, 0.0));
        layout.mDistricts.push_back(District{
            .mOutline = {RectangleM(westM, wholeSouthM - kBeyondM, eastM, rowNorthM + kBeyondM)},
            .mEra = era,
            .mDistrictKind = spec.mDistrictKind});

        // The row, its last Lot a wedge.
        const auto rowBlock = static_cast<std::uint32_t>(layout.mBlocks.size());
        layout.mBlocks.push_back(
            Block{.mDistrict = district,
                  .mArea = {{AtM(rowWestM, rowSouthM), AtM(rowEastM, rowSouthM),
                             AtM(rowEastM - LeanM(spec), rowNorthM), AtM(rowWestM, rowNorthM)}}});
        const auto firstLot = static_cast<std::uint32_t>(layout.mLots.size());
        for (std::int64_t i = 0; i < spec.mCount; ++i) {
            const double lotWestM = rowWestM + (spec.mWidthM * static_cast<double>(i));
            const double lotEastM = lotWestM + spec.mWidthM;
            Ring area =
                i + 1 < spec.mCount
                    ? RectangleM(lotWestM, rowSouthM, lotEastM, rowNorthM)
                    : Ring{AtM(lotWestM, rowSouthM), AtM(lotEastM, rowSouthM),
                           AtM(lotEastM - LeanM(spec), rowNorthM), AtM(lotWestM, rowNorthM)};
            std::optional<std::uint32_t> partner;
            const std::int64_t other = i % 2 == 0 ? i + 1 : i - 1;
            if (other < spec.mCount) {
                partner = firstLot + static_cast<std::uint32_t>(other);
            }
            layout.mLots.push_back(
                Lot{.mBlock = rowBlock, .mArea = {std::move(area)}, .mPartner = partner});
        }

        // The whole Block.
        const auto wholeBlock = static_cast<std::uint32_t>(layout.mBlocks.size());
        const Rings whole = {
            RectangleM(rowWestM, wholeSouthM, rowWestM + spec.mWholeWidthM, -kHalfLongStreetM)};
        layout.mBlocks.push_back(Block{.mDistrict = district, .mArea = whole});
        layout.mLots.push_back(Lot{.mBlock = wholeBlock, .mArea = whole});
        westM = eastM;
    }
    longStreet.push_back(AtM(westM + (2.0 * kBeyondM), 0.0));
    layout.mStreets.push_back(
        Street{.mCentreLine = std::move(longStreet),
               .mHalfWidthGu = CityGrammar::Detail::MetresToGu(kHalfLongStreetM),
               .mIsMainStreet = true});
    return layout;
}

} // namespace HandMadeDistricts
