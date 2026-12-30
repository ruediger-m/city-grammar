#include "Geometry/Grid.hpp"

#include "Geometry/Int128.hpp"
#include "GeometryTestPoints.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::Int128;
using CityGrammar::Detail::IsWithinGridLimit;
using CityGrammar::Detail::kGridLimitGu;
using CityGrammar::Detail::kGridUnitsPerMetre;
using CityGrammar::Detail::MetresFitGrid;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Multiply;
using CityGrammar::Detail::SquareMetresToTwiceArea;
using CityGrammar::Detail::TwiceAreaToSquareMetres;

namespace {

void ExpectRoundTrip(std::int64_t gu) {
    const double metres = GuToMetres(gu);
    ASSERT_EQ(MetresToGu(metres), gu);
    // Exact, not just rounded back: scaling by 1024 restores the integer.
    ASSERT_EQ(metres * static_cast<double>(kGridUnitsPerMetre), static_cast<double>(gu));
}

} // namespace

TEST(Grid, EveryGridPointRoundTripsThroughMetresExactly) {
    constexpr std::int64_t kSweep = std::int64_t{1} << 16;
    for (std::int64_t gu = -kGridLimitGu; gu <= -kGridLimitGu + kSweep; ++gu) {
        ExpectRoundTrip(gu);
    }
    for (std::int64_t gu = -kSweep; gu <= kSweep; ++gu) {
        ExpectRoundTrip(gu);
    }
    for (std::int64_t gu = kGridLimitGu - kSweep; gu <= kGridLimitGu; ++gu) {
        ExpectRoundTrip(gu);
    }
    for (std::uint64_t i = 0; i < 100000; ++i) {
        ExpectRoundTrip(GeometryTestPoints::DrawWithin(1, i, -kGridLimitGu, kGridLimitGu));
    }
    for (int bit = 0; bit <= 30; ++bit) {
        const std::int64_t power = std::int64_t{1} << bit;
        for (const std::int64_t gu : {power - 1, power, -power, 1 - power}) {
            ExpectRoundTrip(gu);
        }
    }
}

TEST(Grid, MetresRoundToTheNearestGridUnitHalfwayUp) {
    const double unit = 1.0 / static_cast<double>(kGridUnitsPerMetre);
    EXPECT_EQ(MetresToGu(1.0), 1024);
    EXPECT_EQ(MetresToGu(-2.25), -2304);
    EXPECT_EQ(MetresToGu(0.5 * unit), 1);
    EXPECT_EQ(MetresToGu(1.5 * unit), 2);
    EXPECT_EQ(MetresToGu(-0.5 * unit), 0);
    EXPECT_EQ(MetresToGu(-1.5 * unit), -1);
    EXPECT_EQ(MetresToGu(0.4 * unit), 0);
    EXPECT_EQ(MetresToGu(-0.6 * unit), -1);
    // The largest double below a half, where floor(x + 0.5) would round up.
    EXPECT_EQ(MetresToGu(std::nextafter(0.5, 0.0) * unit), 0);
    EXPECT_EQ(MetresToGu(-std::nextafter(0.5, 0.0) * unit), 0);
    EXPECT_EQ(MetresToGu((1.0 - std::nextafter(0.5, 0.0)) * unit), 1);
}

TEST(Grid, ChecksTheLimit) {
    EXPECT_TRUE(IsWithinGridLimit(GridPoint{.mEast = kGridLimitGu, .mNorth = -kGridLimitGu}));
    EXPECT_FALSE(IsWithinGridLimit(GridPoint{.mEast = kGridLimitGu + 1, .mNorth = 0}));
    EXPECT_FALSE(IsWithinGridLimit(GridPoint{.mEast = 0, .mNorth = -kGridLimitGu - 1}));

    const double limitM = GuToMetres(kGridLimitGu);
    const double unit = 1.0 / static_cast<double>(kGridUnitsPerMetre);
    EXPECT_TRUE(MetresFitGrid(limitM));
    EXPECT_TRUE(MetresFitGrid(-limitM));
    EXPECT_TRUE(MetresFitGrid(limitM + 0.4 * unit));
    EXPECT_FALSE(MetresFitGrid(limitM + 0.5 * unit));
    EXPECT_FALSE(MetresFitGrid(-limitM - 0.6 * unit));
    EXPECT_FALSE(MetresFitGrid(1e300));
    EXPECT_FALSE(MetresFitGrid(std::numeric_limits<double>::infinity()));
    EXPECT_FALSE(MetresFitGrid(std::numeric_limits<double>::quiet_NaN()));
}

TEST(Grid, OrdersPointsByNorthThenEast) {
    EXPECT_LT((GridPoint{.mEast = 5, .mNorth = 0}), (GridPoint{.mEast = -5, .mNorth = 1}));
    EXPECT_LT((GridPoint{.mEast = -5, .mNorth = 1}), (GridPoint{.mEast = 5, .mNorth = 1}));
    EXPECT_EQ((GridPoint{.mEast = 2, .mNorth = 3}), (GridPoint{.mEast = 2, .mNorth = 3}));
}

TEST(Grid, TurnsTwiceAnAreaInSquareGridUnitsIntoSquareMetresExactly) {
    const std::int64_t metreGu = kGridUnitsPerMetre;
    EXPECT_EQ(TwiceAreaToSquareMetres(Int128(0)), 0.0);
    EXPECT_EQ(TwiceAreaToSquareMetres(Int128(2 * metreGu * metreGu)), 1.0);
    EXPECT_EQ(TwiceAreaToSquareMetres(Int128(-3800 * metreGu * metreGu)), -1900.0);
    // One square grid unit, and half of one, which twice an area of grid points can hold.
    EXPECT_EQ(TwiceAreaToSquareMetres(Int128(2)), 1.0 / (1024.0 * 1024.0));
    EXPECT_EQ(TwiceAreaToSquareMetres(Int128(1)), 0.5 / (1024.0 * 1024.0));
    // Twice the largest area on the grid, a square of 2^31 units a side, is 2^63 square grid
    // units: beyond std::int64_t, but exact as a double.
    const Int128 twiceLargest = Multiply(std::int64_t{1} << 32, std::int64_t{1} << 31);
    EXPECT_EQ(TwiceAreaToSquareMetres(twiceLargest), 0x1p42);
}

TEST(Grid, TurnsWholeSquareMetresIntoTwiceAnAreaInSquareGridUnitsExactly) {
    EXPECT_EQ(SquareMetresToTwiceArea(0), Int128(0));
    EXPECT_EQ(SquareMetresToTwiceArea(1), Int128(std::int64_t{2} * 1024 * 1024));
    EXPECT_EQ(SquareMetresToTwiceArea(-1900), Int128(std::int64_t{-3800} * 1024 * 1024));
    // 2^40 square metres is twice 2^60 square grid units, beyond what a double holds exactly.
    EXPECT_EQ(SquareMetresToTwiceArea(std::int64_t{1} << 40),
              Multiply(std::int64_t{1} << 41, std::int64_t{1} << 20));
    for (const std::int64_t squareM : {std::int64_t{1}, std::int64_t{2'500}, std::int64_t{-7}}) {
        EXPECT_EQ(TwiceAreaToSquareMetres(SquareMetresToTwiceArea(squareM)),
                  static_cast<double>(squareM));
    }
}
