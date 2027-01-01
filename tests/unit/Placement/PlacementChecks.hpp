#pragma once

#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Placement/Placement.hpp"
#include "Plan/DrawLayout.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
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

/// Expects `one` and `other` to place each Lot of each of `layouts`, with each of `settings`, the
/// same: the same Footprints, Open land and walls. Gives the number of Footprints it compared.
inline std::size_t
ExpectSamePlacement(const CityGrammar::Detail::RuleFile& one,
                    const CityGrammar::Detail::RuleFile& other,
                    const std::vector<CityGrammar::Detail::Layout>& layouts,
                    const std::vector<CityGrammar::Detail::PlacementSettings>& settings) {
    std::size_t footprints = 0;
    for (std::size_t index = 0; index < layouts.size(); ++index) {
        const CityGrammar::Detail::Layout& layout = layouts[index];
        for (const CityGrammar::Detail::PlacementSettings& each : settings) {
            for (std::uint32_t lot = 0; lot < layout.mLots.size(); ++lot) {
                SCOPED_TRACE(std::format("Layout {}, {}, seed {}, Lot {}", index,
                                         each.mPhaseFacts.mRank, each.mSeed, lot));
                const CityGrammar::Detail::LotPlacement first = Place(layout, lot, one, each);
                const CityGrammar::Detail::LotPlacement second = Place(layout, lot, other, each);
                EXPECT_EQ(first.mFootprints, second.mFootprints);
                EXPECT_EQ(first.mOpenLand, second.mOpenLand);
                EXPECT_EQ(first.mWalls, second.mWalls);
                footprints += first.mFootprints.size();
            }
        }
    }
    return footprints;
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

/// The lengths of the sides of a Footprint of four corners, the shorter first, in metres; zeros for
/// any other.
inline std::array<double, 2> SidesM(const CityGrammar::Detail::Footprint& footprint) {
    const CityGrammar::Detail::Ring& outline = footprint.mOutline;
    if (outline.size() != 4) {
        return {0.0, 0.0};
    }
    const double a = CityGrammar::Detail::DistanceM(outline[0], outline[1]);
    const double b = CityGrammar::Detail::DistanceM(outline[1], outline[2]);
    return {std::min(a, b), std::max(a, b)};
}

/// Expects `footprint`, on the Lot of a kindergarten, to be its building: a Main Building 30 m wide
/// and 13 to 18 m deep.
inline void ExpectKindergarten(const CityGrammar::Detail::Footprint& footprint) {
    EXPECT_EQ(footprint.mPart, CityGrammar::Detail::BuildingPart::MainBuilding);
    const std::array<double, 2> sidesM = SidesM(footprint);
    EXPECT_NEAR(sidesM[1], 30.0, 0.01);
    EXPECT_GE(sidesM[0], 13.0 - 0.01);
    EXPECT_LE(sidesM[0], 18.0 + 0.01);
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
