#include "Layout/StreetLand.hpp"

#include "ExampleLayout.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

using CityGrammar::Detail::CornerLandKind;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::HasStreetLand;
using CityGrammar::Detail::Int128;
using CityGrammar::Detail::kStreetReachGu;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::MiddleInsideLand;
using CityGrammar::Detail::MiddleOnLand;
using CityGrammar::Detail::NearestStreet;
using CityGrammar::Detail::ReachesStreet;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::StreetFrontM;
using CityGrammar::Detail::StreetLand;
using CityGrammar::Detail::StreetReach;
using CityGrammar::Detail::StreetsCoverABuilding;
using CityGrammar::Detail::TwiceSignedArea;
using CityGrammar::Detail::TwiceSquareGuOnLand;
using ExampleLayout::AtM;
using ExampleLayout::RectangleHoleM;
using ExampleLayout::RectangleM;

namespace {

// A straight or bent street through points in whole metres, `widthM` wide.
Street StreetM(std::vector<GridPoint> centreLine, double widthM) {
    return {.mCentreLine = std::move(centreLine), .mHalfWidthGu = MetresToGu(widthM / 2.0)};
}

// Twice an area of whole square metres in square grid units, as TwiceSignedArea gives it.
Int128 TwiceSquareMetres(std::int64_t squareMetres) {
    const std::int64_t metreGu = MetresToGu(1.0);
    return Int128(2 * squareMetres * metreGu * metreGu);
}

// Whether every corner of every ring is a right angle.
bool AllCornersAreRight(const Rings& rings) {
    return std::ranges::all_of(rings, [](const Ring& ring) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const GridPoint& a = ring[i];
            const GridPoint& b = ring[(i + 1) % ring.size()];
            const GridPoint& c = ring[(i + 2) % ring.size()];
            const std::int64_t dot = ((b.mEast - a.mEast) * (c.mEast - b.mEast)) +
                                     ((b.mNorth - a.mNorth) * (c.mNorth - b.mNorth));
            if (dot != 0) {
                return false;
            }
        }
        return true;
    });
}

struct LandCase {
    const char* mName;
    std::vector<Street> mStreets;
    std::int64_t mSquareMetres;
};

std::vector<LandCase> LandCases() {
    return {
        {.mName = "a corner",
         .mStreets = {StreetM({AtM(0, 0), AtM(50, 0)}, 8.0), StreetM({AtM(0, 0), AtM(0, 40)}, 8.0)},
         .mSquareMetres = 720},
        {.mName = "a wide street ending at a narrow one",
         .mStreets = {StreetM({AtM(0, 0), AtM(0, 40)}, 16.0),
                      StreetM({AtM(-50, 0), AtM(0, 0), AtM(50, 0)}, 4.0)},
         .mSquareMetres = 1008},
        {.mName = "a crossing",
         .mStreets = {StreetM({AtM(-50, 0), AtM(0, 0), AtM(50, 0)}, 8.0),
                      StreetM({AtM(0, -40), AtM(0, 0), AtM(0, 40)}, 8.0)},
         .mSquareMetres = 1376},
        {.mName = "one street carrying on another",
         .mStreets = {StreetM({AtM(0, 0), AtM(50, 0)}, 8.0),
                      StreetM({AtM(50, 0), AtM(100, 0)}, 8.0)},
         .mSquareMetres = 800},
    };
}

} // namespace

TEST(StreetLand, CoversExactlyTheAreaOfEachMeetingWithRightAngledCorners) {
    for (const LandCase& landCase : LandCases()) {
        SCOPED_TRACE(landCase.mName);
        const std::optional<Rings> land = StreetLand(landCase.mStreets);
        ASSERT_TRUE(land.has_value());
        EXPECT_EQ(TwiceSignedArea(*land), TwiceSquareMetres(landCase.mSquareMetres));
        EXPECT_TRUE(AllCornersAreRight(*land));
    }
}

TEST(StreetLand, DoesNotDependOnTheOrderOfTheStreets) {
    std::vector<Street> streets = ExampleLayout::Example().mStreets;
    const std::optional<Rings> land = StreetLand(streets);
    ASSERT_TRUE(land.has_value());
    std::ranges::reverse(streets);
    EXPECT_EQ(StreetLand(streets), land);
    std::ranges::rotate(streets, streets.begin() + 1);
    EXPECT_EQ(StreetLand(streets), land);
    for (const LandCase& landCase : LandCases()) {
        SCOPED_TRACE(landCase.mName);
        std::vector<Street> reversed = landCase.mStreets;
        std::ranges::reverse(reversed);
        EXPECT_EQ(StreetLand(reversed), StreetLand(landCase.mStreets));
    }
}

TEST(StreetLand, OfNoStreetsIsEmpty) {
    EXPECT_EQ(StreetLand({}), Rings{});
}

// The same points on every system (ADR 0001): the Main Streets' cross, with the bent street on its
// north-east side, and the older District's Block as the hole it leaves.
TEST(StreetLand, OfTheExampleIsTheSameToTheLastPointOnEverySystem) {
    const Rings expected{
        {AtM(-6, -80), AtM(6, -80), AtM(6, -6), AtM(180, -6), AtM(180, 6), AtM(104, 6),
         AtM(104, 104), AtM(6, 104), AtM(6, 180), AtM(-6, 180), AtM(-6, 6), AtM(-80, 6),
         AtM(-80, -6), AtM(-6, -6)},
        {AtM(6, 6), AtM(6, 96), AtM(96, 96), AtM(96, 6)},
    };
    EXPECT_EQ(StreetLand(ExampleLayout::Example().mStreets), expected);
}

TEST(StreetLand, StreetReachIsTheLandOfTheStreetsGrownByTheReach) {
    Layout layout;
    EXPECT_EQ(StreetReach(layout), Rings{});
    layout.mStreets.push_back(StreetM({AtM(0, 0), AtM(10, 0)}, 4.0));
    const std::optional<Rings> reach = StreetReach(layout);
    ASSERT_TRUE(reach.has_value());
    const std::int64_t lengthGu = MetresToGu(10.0);
    const std::int64_t halfGu = MetresToGu(2.0) + kStreetReachGu;
    EXPECT_EQ(*reach, (Rings{{GridPoint{-kStreetReachGu, -halfGu},
                              GridPoint{lengthGu + kStreetReachGu, -halfGu},
                              GridPoint{lengthGu + kStreetReachGu, halfGu},
                              GridPoint{-kStreetReachGu, halfGu}}}));
}

TEST(StreetLand, TellsAMiddleOnLandWithItsEdgesFromOneInsideIt) {
    // A square of 10 m with a hole of 4 m, the hole clockwise, and an island of 2 m in the hole.
    const Rings land = {RectangleM(0, 0, 10, 10), RectangleHoleM(3, 3, 7, 7),
                        RectangleM(4, 4, 6, 6)};
    const GridPoint inHoleFrom{.mEast = MetresToGu(3.5), .mNorth = MetresToGu(4.0)};
    const GridPoint inHoleTo{.mEast = MetresToGu(3.5), .mNorth = MetresToGu(5.0)};
    // Inside the land, on its outer edge, on the hole's edge, in the hole, on the island and on its
    // edge, and outside.
    const std::vector<std::pair<Ring, std::pair<bool, bool>>> cases = {
        {{AtM(1, 1), AtM(2, 1)}, {true, true}},     {{AtM(1, 0), AtM(2, 0)}, {true, false}},
        {{AtM(3, 4), AtM(3, 5)}, {true, false}},    {{inHoleFrom, inHoleTo}, {false, false}},
        {{AtM(5, 5), AtM(5, 5)}, {true, true}},     {{AtM(4, 5), AtM(4, 5)}, {true, false}},
        {{AtM(11, 1), AtM(12, 1)}, {false, false}},
    };
    for (std::size_t i = 0; i < cases.size(); ++i) {
        const auto& [edge, expected] = cases[i];
        EXPECT_EQ(MiddleOnLand(land, edge[0], edge[1]), expected.first) << "case " << i;
        EXPECT_EQ(MiddleInsideLand(land, edge[0], edge[1]), expected.second) << "case " << i;
    }
}

TEST(StreetLand, AddsUpTheEdgesOfAnAreaWhoseMiddlesLieOnTheReach) {
    // A street of 10 m along the south of a Lot of 6 by 8 m, which reaches 2 m past its east end.
    Layout layout;
    layout.mStreets.push_back(StreetM({AtM(0, 0), AtM(10, 0)}, 4.0));
    const std::optional<Rings> reach = StreetReach(layout);
    ASSERT_TRUE(reach.has_value());
    // Only the south edge of 6 m: the middles of the sides lie 4 m north of the street's middle.
    EXPECT_DOUBLE_EQ(StreetFrontM(Rings{RectangleM(6, 2, 12, 10)}, *reach), 6.0);
    // A Lot away from the street has no front.
    EXPECT_DOUBLE_EQ(StreetFrontM(Rings{RectangleM(0, 20, 6, 28)}, *reach), 0.0);
    // Nor has anything when there is no street.
    EXPECT_DOUBLE_EQ(StreetFrontM(Rings{RectangleM(6, 2, 12, 10)}, Rings{}), 0.0);
}

TEST(StreetLand, AnAreaReachesAStreetWithAFrontOfAMetre) {
    // A street of 10 m, whose land ends 2 m north of its middle, and Lots beside it that reach past
    // its east end, all but the first stretch of their south edge. The part of a Lot on the reach
    // is kStreetReachGu wide and runs that much past the end, so the limit lies 8 grid units under
    // kMinStreetFrontM.
    Layout layout;
    layout.mStreets.push_back(StreetM({AtM(0, 0), AtM(10, 0)}, 4.0));
    const std::optional<Rings> reach = StreetReach(layout);
    ASSERT_TRUE(reach.has_value());
    const std::int64_t metreGu = AtM(1, 0).mEast;
    const auto lotWithFront = [&](std::int64_t frontGu) {
        Ring ring = RectangleM(9, 2, 16, 10);
        for (GridPoint& point : ring) {
            point.mEast += metreGu - frontGu;
        }
        return Rings{ring};
    };
    EXPECT_EQ(ReachesStreet(lotWithFront(metreGu), *reach), true);
    EXPECT_EQ(ReachesStreet(lotWithFront(metreGu - 8), *reach), true);
    EXPECT_EQ(ReachesStreet(lotWithFront(metreGu - 9), *reach), false);
    EXPECT_EQ(ReachesStreet(Rings{RectangleM(0, 20, 6, 28)}, *reach), false);
    EXPECT_EQ(ReachesStreet(lotWithFront(metreGu), Rings{}), false);
    // Asked for two metres, a front of two reaches it and one of a metre does not.
    EXPECT_EQ(ReachesStreet(lotWithFront(2 * metreGu), *reach, 2.0), true);
    EXPECT_EQ(ReachesStreet(lotWithFront(metreGu), *reach, 2.0), false);
}

TEST(StreetLand, FindsTheStreetWhoseCentreLineLiesNearest) {
    const std::vector<Street> streets = {StreetM({AtM(0, 0), AtM(100, 0)}, 8.0),
                                         StreetM({AtM(0, 20), AtM(50, 20), AtM(50, 100)}, 6.0)};
    EXPECT_EQ(NearestStreet(streets, AtM(30, 9)), 0U);
    EXPECT_EQ(NearestStreet(streets, AtM(30, 11)), 1U);
    // Measured to every segment of a bent centre line.
    EXPECT_EQ(NearestStreet(streets, AtM(70, 30)), 1U);
    // As near to both: the first.
    EXPECT_EQ(NearestStreet(streets, AtM(30, 10)), 0U);
    EXPECT_EQ(NearestStreet(std::vector<Street>{}, AtM(0, 0)), std::nullopt);
}

TEST(StreetLand, ALayoutHasLandOfTheStreetsWithAStreetOrCornerLand) {
    Layout layout;
    EXPECT_FALSE(HasStreetLand(layout));
    layout.mCornerLand.push_back(
        {.mKind = CornerLandKind::CutOff, .mArea = {{AtM(0, 0), AtM(3, 0), AtM(0, 3)}}});
    EXPECT_TRUE(HasStreetLand(layout));
    layout.mCornerLand.clear();
    layout.mStreets.push_back(
        Street{.mCentreLine = {AtM(0, 0), AtM(20, 0)}, .mHalfWidthGu = MetresToGu(6.0)});
    EXPECT_TRUE(HasStreetLand(layout));
}

TEST(StreetLand, MeasuresHowMuchOfARingLiesOnTheLand) {
    const std::vector<Street> streets = {StreetM({AtM(0, 0), AtM(100, 0)}, 8.0)};
    const std::optional<Rings> land = StreetLand(streets);
    ASSERT_TRUE(land.has_value());
    EXPECT_EQ(TwiceSquareGuOnLand(RectangleM(50, 3, 52, 10), *land), TwiceSquareMetres(2));
    EXPECT_EQ(TwiceSquareGuOnLand(RectangleM(50, 4, 52, 10), *land), TwiceSquareMetres(0));
}

// A Footprint counts as on the land of the streets as CheckLayout counts it: from more than
// kMaxBuildingOnLandSquareM on, one square metre.
TEST(StreetLand, TellsWhetherStreetsCoverMoreThanTheLimitOfABuilding) {
    const std::vector<Street> streets = {StreetM({AtM(0, 0), AtM(100, 0)}, 8.0)};
    const auto covers = [&](const Ring& outline) {
        return StreetsCoverABuilding(streets, std::vector<Footprint>{{.mOutline = outline}});
    };
    EXPECT_EQ(covers(RectangleM(50, 3, 52, 10)), true);
    EXPECT_EQ(covers(RectangleM(50, 3, 51, 10)), false);
    EXPECT_EQ(covers(RectangleM(50, 20, 60, 30)), false);
    EXPECT_EQ(
        StreetsCoverABuilding(std::vector<Street>{},
                              std::vector<Footprint>{{.mOutline = RectangleM(50, 3, 52, 10)}}),
        false);
}

// The land of several streets is several outer rings; a building beside any of them counts, not
// only one beside the first (#365).
TEST(StreetLand, FindsABuildingOnTheLandOfAnyOfTheStreets) {
    const std::vector<Street> streets = {StreetM({AtM(0, 0), AtM(100, 0)}, 8.0),
                                         StreetM({AtM(0, 40), AtM(100, 40)}, 8.0)};
    const std::optional<Rings> land = StreetLand(streets);
    ASSERT_TRUE(land.has_value());
    ASSERT_EQ(land->size(), 2U);
    EXPECT_EQ(StreetsCoverABuilding(
                  streets, std::vector<Footprint>{{.mOutline = RectangleM(50, 42, 60, 50)}}),
              true);
    EXPECT_EQ(StreetsCoverABuilding(
                  streets, std::vector<Footprint>{{.mOutline = RectangleM(50, -10, 60, -2)}}),
              true);
    EXPECT_EQ(StreetsCoverABuilding(
                  streets, std::vector<Footprint>{{.mOutline = RectangleM(50, 10, 60, 30)}}),
              false);
}
