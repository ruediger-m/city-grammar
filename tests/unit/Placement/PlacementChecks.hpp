#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Placement/Placement.hpp"
#include "Plan/DrawLayout.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <ios>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

// What the tests of Placement share: placing a Lot and checking the Layout it makes, picking its
// Footprints, measuring a ring, and drawing a Layout as a Plan.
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

/// The Footprints of `placement` that are `part`.
inline std::vector<CityGrammar::Detail::Footprint>
OfPart(const CityGrammar::Detail::LotPlacement& placement, CityGrammar::Detail::BuildingPart part) {
    std::vector<CityGrammar::Detail::Footprint> found;
    std::ranges::copy_if(placement.mFootprints, std::back_inserter(found),
                         [part](const CityGrammar::Detail::Footprint& footprint) {
                             return footprint.mPart == part;
                         });
    return found;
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

/// Draws `layout` as a Plan 1600 pixels wide and writes it as a PNG to `path`. Fails the test
/// when it can't.
inline void WritePlan(const CityGrammar::Detail::Layout& layout, const std::string& path) {
    const CityGrammar::PlanImage image =
        CityGrammar::RasterisePlan(CityGrammar::Detail::DrawLayout(layout), 1600);
    const CityGrammar::Result<std::vector<std::uint8_t>> png = CityGrammar::EncodePng(image);
    ASSERT_TRUE(png.has_value());
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(png->data()),
              static_cast<std::streamsize>(png->size()));
    EXPECT_TRUE(out.good()) << path;
}

} // namespace PlacementChecks
