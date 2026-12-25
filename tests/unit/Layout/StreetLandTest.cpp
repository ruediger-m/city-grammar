#include "Layout/StreetLand.hpp"

#include "ExampleLayout.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Int128;
using CityGrammar::Detail::kGridUnitsPerMetre;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::StreetLand;
using CityGrammar::Detail::TwiceSignedArea;
using ExampleLayout::AtM;

namespace {

// A straight or bent street through points in whole metres, `widthM` wide.
Street StreetM(std::vector<GridPoint> centreLine, double widthM) {
    return {.mCentreLine = std::move(centreLine), .mHalfWidthGu = MetresToGu(widthM / 2.0)};
}

// Twice an area of whole square metres in square grid units, as TwiceSignedArea gives it.
Int128 TwiceSquareMetres(std::int64_t squareMetres) {
    return Int128(2 * squareMetres * kGridUnitsPerMetre * kGridUnitsPerMetre);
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
// north-east side, and the old centre's block as the hole it leaves.
TEST(StreetLand, OfTheExampleIsTheSameToTheLastPointOnEverySystem) {
    const Rings expected{
        {AtM(-6, -80), AtM(6, -80), AtM(6, -6), AtM(180, -6), AtM(180, 6), AtM(104, 6),
         AtM(104, 104), AtM(6, 104), AtM(6, 180), AtM(-6, 180), AtM(-6, 6), AtM(-80, 6),
         AtM(-80, -6), AtM(-6, -6)},
        {AtM(6, 6), AtM(6, 96), AtM(96, 96), AtM(96, 6)},
    };
    EXPECT_EQ(StreetLand(ExampleLayout::Example().mStreets), expected);
}
