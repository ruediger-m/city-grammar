#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Placement/Placement.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <utility>

// What the tests of Placement share: placing a Lot and checking the Layout it makes, and measuring
// a ring.
namespace PlacementChecks {

/// Places Lot `lot` and checks that the result passes CheckLayout once added to the Layout. Fails
/// the test, and gives an empty LotPlacement, when PlaceLot fails.
inline CityGrammar::Detail::LotPlacement
Place(const CityGrammar::Detail::Layout& layout, std::uint32_t lot,
      const CityGrammar::Detail::RuleFile& file,
      const CityGrammar::Detail::PlacementSettings& settings) {
    CityGrammar::Result<CityGrammar::Detail::LotPlacement> placed =
        CityGrammar::Detail::PlaceLot(layout, lot, file, settings);
    if (!placed.has_value()) {
        ADD_FAILURE() << placed.error().mMessage;
        return {};
    }
    CityGrammar::Detail::Layout added = layout;
    CityGrammar::Detail::AddLotPlacement(added, placed.value());
    for (const CityGrammar::Detail::LayoutMistake& mistake :
         CityGrammar::Detail::CheckLayout(added)) {
        ADD_FAILURE() << CityGrammar::Detail::Describe(mistake);
    }
    return std::move(placed).value();
}

/// The extent of a ring along east, in metres.
inline double WidthM(const CityGrammar::Detail::Ring& ring) {
    const auto [lowest, highest] =
        std::ranges::minmax(ring, {}, &CityGrammar::Detail::GridPoint::mEast);
    return CityGrammar::Detail::GuToMetres(highest.mEast - lowest.mEast);
}

/// The extent of a ring along north, in metres.
inline double DepthM(const CityGrammar::Detail::Ring& ring) {
    const auto [lowest, highest] =
        std::ranges::minmax(ring, {}, &CityGrammar::Detail::GridPoint::mNorth);
    return CityGrammar::Detail::GuToMetres(highest.mNorth - lowest.mNorth);
}

} // namespace PlacementChecks
