#include "Placement/AxisTrees.hpp"

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Placement/TreePlanter.hpp"
#include "unit/Layout/ExampleLayout.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <vector>

// The trees of the green axis (#369): four rows, 7 m and 15 m to either side of its centre line,
// one tree every 10 m from 8 m along it, and none on another street or outside the District.

using CityGrammar::Detail::AxisTreePlaces;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PlantAxisTrees;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::Tree;
using ExampleLayout::AtM;
using ExampleLayout::RectangleM;

namespace {

TEST(AxisTreePlaces, AreFourRowsEveryTenMetresFromEightAlongTheLine) {
    const std::vector<GridPoint> places = AxisTreePlaces({AtM(0, 0), AtM(40, 0)});
    // At 8, 18, 28 and 38 m, each from 15 m to the right to 15 m to the left.
    std::vector<GridPoint> expected;
    for (const std::int64_t eastM : {8, 18, 28, 38}) {
        for (const std::int64_t northM : {15, 7, -7, -15}) {
            expected.push_back(AtM(eastM, -northM));
        }
    }
    EXPECT_EQ(places, expected);
}

TEST(AxisTreePlaces, CountOnRoundABendAndNoneOnALineShorterThanEightMetres) {
    // 25 m east, then 20 m north: 8 and 18 m on the first stretch, 28 - 25 = 3 m and 13 m on the
    // second, whose left is west.
    const std::vector<GridPoint> places = AxisTreePlaces({AtM(0, 0), AtM(25, 0), AtM(25, 20)});
    ASSERT_EQ(places.size(), 16U);
    EXPECT_EQ(places[8], AtM(40, 3));
    EXPECT_EQ(places[11], AtM(10, 3));
    EXPECT_EQ(places[15], AtM(10, 13));
    EXPECT_TRUE(AxisTreePlaces({AtM(0, 0), AtM(7, 0)}).empty());
}

TEST(PlantAxisTrees, PlantsNoTreeOnAnotherStreetOrOutsideTheDistrict) {
    Layout layout;
    layout.mDistricts.push_back({.mOutline = {RectangleM(0, -50, 100, 50)},
                                 .mEra = "Contemporary",
                                 .mDistrictKind = "apartments",
                                 .mPhase = 0});
    // The axis runs from west to east beyond the District, and a street 12 m wide crosses it.
    layout.mStreets.push_back({.mCentreLine = {AtM(-40, 0), AtM(140, 0)},
                               .mHalfWidthGu = MetresToGu(20.0),
                               .mIsGreenAxis = true});
    layout.mStreets.push_back(
        {.mCentreLine = {AtM(50, -60), AtM(50, 60)}, .mHalfWidthGu = MetresToGu(6.0)});
    PlantAxisTrees(layout, 0, 7, nullptr);
    const std::vector<GridPoint> places = AxisTreePlaces(layout.mStreets[0].mCentreLine);
    const std::optional<Rings> crossing =
        CityGrammar::Detail::StreetLand(std::vector<Street>{layout.mStreets[1]});
    ASSERT_TRUE(crossing.has_value());
    std::size_t expected = 0;
    for (const GridPoint& place : places) {
        const bool inDistrict =
            CityGrammar::Detail::InsideLand(layout.mDistricts[0].mOutline, place);
        const bool onStreet = CityGrammar::Detail::InsideLand(*crossing, place) ||
                              CityGrammar::Detail::NearerEdges(*crossing, place, 1);
        expected += inDistrict && !onStreet ? 1U : 0U;
    }
    ASSERT_EQ(layout.mTrees.size(), expected);
    // From 8 m to 178 m in steps of 10, 18 places of each row; inside the District from 2 to
    // 98 m east, 10 of them, less the one at 48 m on the crossing street.
    EXPECT_EQ(expected, 4U * 9U);
    for (const Tree& tree : layout.mTrees) {
        EXPECT_NE(std::ranges::find(places, tree.mPlace), places.end());
        EXPECT_GE(tree.mCrownRadiusGu, MetresToGu(CityGrammar::Detail::kMinCrownRadiusM));
        EXPECT_LE(tree.mCrownRadiusGu, MetresToGu(CityGrammar::Detail::kMaxCrownRadiusM));
    }
    // A Layout without an axis gets none.
    Layout withoutAxis = layout;
    withoutAxis.mTrees.clear();
    withoutAxis.mStreets[0].mIsGreenAxis = false;
    PlantAxisTrees(withoutAxis, 0, 7, nullptr);
    EXPECT_TRUE(withoutAxis.mTrees.empty());
}

} // namespace
