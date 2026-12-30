// The public FindWhatIsHere and DescribeBuilding give what the private ones of
// Layout/WhatIsHere.hpp give, at random points of a village of 150 and a grown old town centre of
// 130.

#include "Basics/Hash.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/WhatIsHere.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "unit/Settlement/HostSettlements.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/WhatIsHere.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <tuple>
#include <vector>

using CityGrammar::Point;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::Detail::Bounds;
using CityGrammar::Detail::BoundsOf;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutOf;
using CityGrammar::Detail::Locate;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RingSide;

namespace {

// The rectangle round every District of `layout`.
Bounds DistrictBounds(const Layout& layout) {
    std::vector<GridPoint> corners;
    for (const auto& district : layout.mDistricts) {
        for (const Ring& ring : district.mOutline) {
            corners.insert(corners.end(), ring.begin(), ring.end());
        }
    }
    return BoundsOf(corners);
}

} // namespace

TEST(WhatIsHereAgrees, FindsAtAThousandRandomPointsWhatThePrivateFunctionFinds) {
    for (const auto& [seed, settlement] : {std::tuple(1U, HostSettlements::Village()),
                                           std::tuple(2U, HostSettlements::GrownTown())}) {
        SCOPED_TRACE(seed);
        ASSERT_TRUE(settlement);
        const Layout& layout = LayoutOf(*settlement);
        const Bounds bounds = DistrictBounds(layout);
        // 20 m beyond the Districts on every side, so that some points find nothing.
        const double westM = GuToMetres(bounds.mWest) - 20.0;
        const double southM = GuToMetres(bounds.mSouth) - 20.0;
        const double widthM = GuToMetres(bounds.mEast - bounds.mWest) + 40.0;
        const double heightM = GuToMetres(bounds.mNorth - bounds.mSouth) + 40.0;
        std::size_t buildings = 0;
        std::size_t nothing = 0;
        for (std::uint64_t i = 0; i < 1'000; ++i) {
            const auto draw = [&](std::uint64_t axis) {
                return CityGrammar::Detail::ToUnitDouble(CityGrammar::Detail::Hash(
                    seed, CityGrammar::Detail::StreamId::Choice, i, axis));
            };
            const Point point{.mEast = westM + (widthM * draw(0)),
                              .mNorth = southM + (heightM * draw(1))};
            const GridPoint onGrid{.mEast = MetresToGu(point.mEast),
                                   .mNorth = MetresToGu(point.mNorth)};
            const CityGrammar::WhatIsHere found = CityGrammar::FindWhatIsHere(*settlement, point);
            const CityGrammar::Detail::WhatIsHere expected =
                CityGrammar::Detail::FindWhatIsHere(layout, onGrid);
            EXPECT_EQ(found.mBuilding, expected.mBuilding) << "point " << i;
            EXPECT_EQ(found.mMainBuilding, expected.mMainBuilding) << "point " << i;
            EXPECT_EQ(found.mLot, expected.mLot) << "point " << i;
            EXPECT_EQ(found.mBlock, expected.mBlock) << "point " << i;
            EXPECT_EQ(found.mDistrict, expected.mDistrict) << "point " << i;
            EXPECT_EQ(found.mOpenLand, expected.mOpenLand) << "point " << i;
            EXPECT_EQ(found.mStreet, expected.mStreet) << "point " << i;
            if (found.mBuilding) {
                const Result<CityGrammar::AboutBuilding> about = CityGrammar::DescribeBuilding(
                    *settlement, *found.mBuilding, HostSettlements::ShippedTexts());
                ASSERT_TRUE(about.has_value());
                // The outline in metres comes back to the grid exactly, and holds the point.
                Ring outline;
                for (const Point& corner : about->mOutline) {
                    outline.push_back(
                        {.mEast = MetresToGu(corner.mEast), .mNorth = MetresToGu(corner.mNorth)});
                }
                EXPECT_EQ(outline, layout.mFootprints[*found.mBuilding].mOutline);
                EXPECT_NE(Locate(outline, onGrid), RingSide::Outside) << "point " << i;
                ++buildings;
            }
            nothing += found == CityGrammar::WhatIsHere{} ? 1U : 0U;
        }
        EXPECT_GT(buildings, 30U);
        EXPECT_GT(nothing, 10U);
    }
}
