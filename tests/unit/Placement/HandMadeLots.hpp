#pragma once

#include "Geometry/Grid.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/Layout.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>

// A Layout made by hand for the tests of Placement, in whole metres: one street along the east
// axis, a District around it, one Block north of the street, and a row of rectangular Lots in it,
// their fronts on the street. Lot i reaches from east i * width to (i + 1) * width, and from north
// 0, the edge of the street's land, to north depth. With partners, Lots 0 and 1 are a Pair, 2 and 3
// and so on, and a last Lot left over is a Pair by itself.
namespace HandMadeLots {

using CityGrammar::Detail::Block;
using CityGrammar::Detail::District;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Street;

/// How the Lots are made.
struct LotsSpec {
    /// The District Kind of the District, as the Rule File spells it.
    std::string mDistrictKind = "tenements";
    /// How many Lots there are, in a row from west to east.
    std::int64_t mCount = 2;
    /// The width of each Lot along the street, in whole metres.
    std::int64_t mWidthM = 18;
    /// The depth of each Lot from the street, in whole metres.
    std::int64_t mDepthM = 40;
    /// Whether neighbouring Lots are Pairs.
    bool mPartners = true;
    /// The width of the street with its pavements, in whole metres, an even number.
    std::int64_t mStreetWidthM = 16;
    /// Whether the street is a Main Street.
    bool mMainStreet = false;
};

/// A grid point given in metres.
inline GridPoint AtM(double eastM, double northM) {
    return {.mEast = CityGrammar::Detail::MetresToGu(eastM),
            .mNorth = CityGrammar::Detail::MetresToGu(northM)};
}

/// A rectangle from its south-west to its north-east corner, in metres, as a canonical ring.
inline Ring RectangleM(double westM, double southM, double eastM, double northM) {
    return {AtM(westM, southM), AtM(eastM, southM), AtM(eastM, northM), AtM(westM, northM)};
}

/// The Layout that `spec` describes.
inline Layout MakeLots(const LotsSpec& spec) {
    const std::int64_t lengthM = spec.mCount * spec.mWidthM;
    const std::int64_t halfStreetM = spec.mStreetWidthM / 2;
    // The street runs past the Block on both sides, and its land ends at north 0.
    constexpr std::int64_t kBeyondM = 20;
    Layout layout;
    layout.mPhases.push_back(CityGrammar::Detail::Phase{.mEra = "Test"});
    layout.mStreets.push_back(Street{
        .mCentreLine = {AtM(static_cast<double>(-kBeyondM), static_cast<double>(-halfStreetM)),
                        AtM(static_cast<double>(lengthM + kBeyondM),
                            static_cast<double>(-halfStreetM))},
        .mHalfWidthGu = CityGrammar::Detail::MetresToGu(static_cast<double>(halfStreetM)),
        .mIsMainStreet = spec.mMainStreet});
    layout.mDistricts.push_back(District{
        .mOutline = {RectangleM(static_cast<double>(-kBeyondM), static_cast<double>(-halfStreetM),
                                static_cast<double>(lengthM + kBeyondM),
                                static_cast<double>(spec.mDepthM + kBeyondM))},
        .mEra = "Test",
        .mDistrictKind = spec.mDistrictKind});
    layout.mBlocks.push_back(Block{.mDistrict = 0,
                                   .mArea = {RectangleM(0.0, 0.0, static_cast<double>(lengthM),
                                                        static_cast<double>(spec.mDepthM))}});
    for (std::int64_t i = 0; i < spec.mCount; ++i) {
        std::optional<std::uint32_t> partner;
        if (spec.mPartners) {
            const std::int64_t other = i % 2 == 0 ? i + 1 : i - 1;
            if (other < spec.mCount) {
                partner = static_cast<std::uint32_t>(other);
            }
        }
        layout.mLots.push_back(Lot{.mBlock = 0,
                                   .mArea = {RectangleM(static_cast<double>(i * spec.mWidthM), 0.0,
                                                        static_cast<double>((i + 1) * spec.mWidthM),
                                                        static_cast<double>(spec.mDepthM))},
                                   .mPartner = partner});
    }
    return layout;
}

/// `layout` turned around the origin so that east points along (`east`, `north`), its points
/// rounded to the grid, so that its rectangles are only rectangles up to rounding, as those of a
/// generated Layout are. `east`, `north` and `length` are a Pythagorean triple.
inline Layout Turned(Layout layout, double east, double north, double length) {
    const auto turn = [&](GridPoint& point) {
        const double eastM = CityGrammar::Detail::GuToMetres(point.mEast);
        const double northM = CityGrammar::Detail::GuToMetres(point.mNorth);
        point = AtM(((eastM * east) - (northM * north)) / length,
                    ((eastM * north) + (northM * east)) / length);
    };
    const auto turnArea = [&](CityGrammar::Detail::Rings& area) {
        for (Ring& ring : area) {
            std::ranges::for_each(ring, turn);
        }
        CityGrammar::Detail::MakeCanonicalArea(area);
    };
    for (Street& street : layout.mStreets) {
        std::ranges::for_each(street.mCentreLine, turn);
    }
    for (District& district : layout.mDistricts) {
        turnArea(district.mOutline);
    }
    for (Block& block : layout.mBlocks) {
        turnArea(block.mArea);
    }
    for (Lot& lot : layout.mLots) {
        turnArea(lot.mArea);
    }
    return layout;
}

} // namespace HandMadeLots
