#pragma once

#include "Blocks/Blocks.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/Rounding.hpp"
#include "Layout/StreetLand.hpp"
#include "Plan/DrawLayout.hpp"
#include "unit/Blocks/BentNet.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// What the tests of the Lots step share: a bent net to cut, the edges of a Lot at a street, whether
// a Block's Lots and open land tile it, whether CheckLayout accepts a Layout, and a Plan written to
// the tests' output folder.
namespace LotChecks {

using CityGrammar::Detail::AddBlocks;
using CityGrammar::Detail::Boolean;
using CityGrammar::Detail::BooleanAreas;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::kRoundingGu;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::MiddleOnLand;
using CityGrammar::Detail::OpenLand;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;

// The bent net of BentNet for `net`, its Blocks found, as a District of `kind` of `era`.
inline Layout BentDistrict(std::string_view era, std::string_view kind, std::uint64_t net) {
    Layout layout = BentNet::Make(net);
    layout.mPhases[0].mEra = std::string(era);
    layout.mDistricts[0].mEra = std::string(era);
    layout.mDistricts[0].mDistrictKind = std::string(kind);
    AddBlocks(layout, 0);
    layout.mCentre = {.mEast = MetresToGu(180.0), .mNorth = MetresToGu(180.0)};
    return layout;
}

// Fails the test for each mistake that CheckLayout finds in `layout`.
inline void ExpectNoMistake(const Layout& layout) {
    for (const auto& mistake : CheckLayout(layout)) {
        ADD_FAILURE() << Describe(mistake);
    }
}

// The edges of `ring` whose middle lies on `reach`, each as its two ends.
inline std::vector<std::pair<GridPoint, GridPoint>> EdgesAtStreet(const Ring& ring,
                                                                  const Rings& reach) {
    std::vector<std::pair<GridPoint, GridPoint>> edges;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const GridPoint& from = ring[i];
        const GridPoint& to = ring[(i + 1) % ring.size()];
        if (MiddleOnLand(reach, from, to)) {
            edges.emplace_back(from, to);
        }
    }
    return edges;
}

inline double LengthM(const GridPoint& from, const GridPoint& to) {
    return std::hypot(GuToMetres(to.mEast - from.mEast), GuToMetres(to.mNorth - from.mNorth));
}

// Whether nothing of any piece of `area`, the result of a Boolean operation, is left once it is
// shrunk by kRoundingGu, as CheckLayout tells rounding.
inline bool IsOnlyRounding(const Rings& area) {
    const std::optional<std::vector<Rings>> pieces =
        BooleanAreas(BooleanOperation::Union, area, Rings{});
    EXPECT_TRUE(pieces.has_value());
    return pieces.has_value() && std::ranges::all_of(*pieces, [](const Rings& piece) {
               return CityGrammar::Detail::IsRounding(piece);
           });
}

inline double AreaSquareM(const Rings& area) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(std::span<const Ring>(area)));
}

inline double PerimeterM(const Rings& area) {
    double perimeter = 0.0;
    for (const Ring& ring : area) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            perimeter += LengthM(ring[i], ring[(i + 1) % ring.size()]);
        }
    }
    return perimeter;
}

// The rings of the Lots and of the open land of Block `block`.
inline Rings LandOfBlock(const Layout& layout, std::uint32_t block) {
    Rings land;
    for (const Lot& lot : layout.mLots) {
        if (lot.mBlock == block) {
            land.insert(land.end(), lot.mArea.begin(), lot.mArea.end());
        }
    }
    for (const OpenLand& open : layout.mOpenLand) {
        if (open.mBlock == block) {
            land.insert(land.end(), open.mArea.begin(), open.mArea.end());
        }
    }
    return land;
}

// Checks that no two pieces of land of a Block of `layout`, its Lots and open land, overlap by more
// than rounding, and that together they cover the Block. Returns how many Blocks it checked.
inline std::size_t LotsTileTheirBlocks(const Layout& layout) {
    std::vector<std::vector<const Rings*>> landOf(layout.mBlocks.size());
    for (const Lot& lot : layout.mLots) {
        landOf[lot.mBlock].push_back(&lot.mArea);
    }
    for (const OpenLand& open : layout.mOpenLand) {
        landOf[open.mBlock].push_back(&open.mArea);
    }
    std::size_t blocks = 0;
    for (std::uint32_t block = 0; block < layout.mBlocks.size(); ++block) {
        const std::vector<const Rings*>& land = landOf[block];
        double landSquareM = 0.0;
        double edgesM = 0.0;
        for (std::size_t a = 0; a < land.size(); ++a) {
            landSquareM += AreaSquareM(*land[a]);
            edgesM += PerimeterM(*land[a]);
            for (std::size_t b = a + 1; b < land.size(); ++b) {
                const std::optional<Rings> both =
                    Boolean(BooleanOperation::Intersection, *land[a], *land[b]);
                EXPECT_TRUE(both.has_value());
                EXPECT_TRUE(!both.has_value() || IsOnlyRounding(*both)) << "Block " << block;
            }
        }
        // Together they lie on the Block, and leave no more of it than a band of kRoundingGu
        // along their edges, where rounding parts them.
        const std::optional<Rings> beyond = Boolean(
            BooleanOperation::Difference, LandOfBlock(layout, block), layout.mBlocks[block].mArea);
        EXPECT_TRUE(beyond.has_value());
        EXPECT_TRUE(!beyond.has_value() || IsOnlyRounding(*beyond)) << "Block " << block;
        const double blockSquareM = AreaSquareM(layout.mBlocks[block].mArea);
        EXPECT_LE(landSquareM, blockSquareM + (GuToMetres(kRoundingGu) * edgesM))
            << "Block " << block;
        EXPECT_GE(landSquareM, blockSquareM - (GuToMetres(kRoundingGu) * edgesM))
            << "Block " << block;
        ++blocks;
    }
    return blocks;
}

// Writes `layout` as a Plan to `name` in the tests' output folder.
inline void WritePlan(const Layout& layout, const std::string& name) {
    const CityGrammar::PlanImage image =
        CityGrammar::RasterisePlan(CityGrammar::Detail::DrawLayout(layout), 1600);
    const CityGrammar::Result<std::vector<std::uint8_t>> png = CityGrammar::EncodePng(image);
    ASSERT_TRUE(png.has_value());
    std::ofstream out(std::string(CITY_GRAMMAR_TEST_OUTPUT "/") + name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(png->data()),
              static_cast<std::streamsize>(png->size()));
    EXPECT_TRUE(out.good());
}

} // namespace LotChecks
