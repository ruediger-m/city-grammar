#include "Growth/SeparateAreas.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/LayoutCheck.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <vector>

using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::kRoundingGu;
using CityGrammar::Detail::MakeCanonicalArea;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::SeparateAreas;

namespace {

// `rings` with their points in whole metres on the grid, in canonical form.
Rings AreaM(Rings rings) {
    for (Ring& ring : rings) {
        for (GridPoint& point : ring) {
            point = {MetresToGu(static_cast<double>(point.mEast)),
                     MetresToGu(static_cast<double>(point.mNorth))};
        }
    }
    MakeCanonicalArea(rings);
    return rings;
}

// A square of 100 m with a spike 30 m long and `widthGu` wide at its north-east corner.
Rings SquareWithSpike(std::int64_t widthGu) {
    const std::int64_t sideGu = MetresToGu(100.0);
    return {{GridPoint{0, 0}, GridPoint{sideGu, 0}, GridPoint{sideGu, sideGu - widthGu},
             GridPoint{MetresToGu(130.0), sideGu}, GridPoint{sideGu, sideGu},
             GridPoint{0, sideGu}}};
}

} // namespace

TEST(SeparateAreas, CutsOffAHairThatRoundingLeft) {
    // The land of a piece that runs out to a point and back left such a hair on a District (#306).
    const std::vector<Rings> areas = SeparateAreas(SquareWithSpike(kRoundingGu));
    ASSERT_EQ(areas.size(), 1U);
    ASSERT_EQ(areas.front().size(), 1U);
    EXPECT_TRUE(std::ranges::all_of(areas.front().front(), [](const GridPoint& point) {
        return point.mEast <= MetresToGu(100.0);
    }));
    // A grid unit wider, it is more than rounding and stays.
    const std::vector<Rings> wider = SeparateAreas(SquareWithSpike(kRoundingGu + 1));
    ASSERT_EQ(wider.size(), 1U);
    EXPECT_TRUE(std::ranges::any_of(wider.front().front(), [](const GridPoint& point) {
        return point.mEast == MetresToGu(130.0);
    }));
}

TEST(SeparateAreas, TakesTwoPartsThatTouchAtAPointApart) {
    const std::vector<Rings> areas = SeparateAreas({AreaM(
        {{{0, 0}, {50, 0}, {50, 50}, {100, 50}, {100, 100}, {50, 100}, {50, 50}, {0, 50}}})});
    ASSERT_EQ(areas.size(), 2U);
    EXPECT_TRUE(std::ranges::find(areas, AreaM({{{0, 0}, {50, 0}, {50, 50}, {0, 50}}})) !=
                areas.end());
    EXPECT_TRUE(std::ranges::find(areas, AreaM({{{50, 50}, {100, 50}, {100, 100}, {50, 100}}})) !=
                areas.end());
}

TEST(SeparateAreas, KeepsAHoleWithACornerThatRoundingLeftJustOutsideItsOuterRing) {
    // Two squares, the second with a hole that touches its western edge. Rounding left the corner
    // there, the first of the hole, a grid unit outside. The hole went missing before (#306).
    const Rings squares =
        AreaM({{{0, 0}, {40, 0}, {40, 100}, {0, 100}}, {{50, 0}, {150, 0}, {150, 100}, {50, 100}}});
    const Ring hole = {GridPoint{MetresToGu(50.0) - 1, MetresToGu(50.0)},
                       GridPoint{MetresToGu(80.0), MetresToGu(60.0)},
                       GridPoint{MetresToGu(80.0), MetresToGu(40.0)}};
    const std::vector<Rings> areas = SeparateAreas({squares[0], squares[1], hole});
    ASSERT_EQ(areas.size(), 2U);
    for (const Rings& area : areas) {
        const bool isSecond = area.front() == squares[1];
        ASSERT_EQ(area.size(), isSecond ? 2U : 1U);
        if (isSecond) {
            EXPECT_TRUE(std::ranges::is_permutation(area.back(), hole));
        }
    }
}

TEST(SeparateAreas, KeepsAHoleWhoseCornersAllTouchItsOuterRing) {
    // A square of tenements round a triangle of rows whose three corners lie on the square's edges,
    // so that no corner of the hole lies inside the square. The hole went missing before, and the
    // District of tenements covered the District of rows (#365, LaterPhaseSeeds, a grown town,
    // seed 7, a Borough, 500).
    const Rings square = AreaM({{{0, 0}, {100, 0}, {100, 100}, {0, 100}}});
    const Rings triangle = AreaM({{{50, 0}, {100, 50}, {0, 50}}});
    Ring hole = triangle.front();
    std::ranges::reverse(hole);
    const std::vector<Rings> areas = SeparateAreas({square.front(), hole});
    ASSERT_EQ(areas.size(), 1U);
    ASSERT_EQ(areas.front().size(), 2U);
    EXPECT_EQ(areas.front().front(), square.front());
    EXPECT_TRUE(std::ranges::is_permutation(areas.front().back(), hole));
}
