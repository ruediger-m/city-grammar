#include "Facades/RoofSide.hpp"

#include "Facades/FacadeShapes.hpp"
#include "Facades/SurfaceRules.hpp"
#include "Geometry/Grid.hpp"

#include <gtest/gtest.h>

#include <array>
#include <optional>
#include <vector>

using CityGrammar::Detail::CutToTriangle;
using CityGrammar::Detail::FlatPoint;
using CityGrammar::Detail::FlatRect;
using CityGrammar::Detail::FlatRings;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::kFacadeRoundingGu;
using CityGrammar::Detail::kLimitRoundingM;
using CityGrammar::Detail::RoofSide;
using CityGrammar::Detail::SidePoint;

namespace {

constexpr double kNear = 1e-9;

// The square from (0, 0) to (sizeM, sizeM).
FlatRect Square(double sizeM) {
    return {.mMinX = 0.0, .mMaxX = sizeM, .mMinY = 0.0, .mMaxY = sizeM};
}

// Two squares of 4 m side by side, which share an edge: 8 m along x and 4 m along y.
FlatRings TwoSquares() {
    FlatRings rings;
    rings.Add({{.mX = 0.0, .mY = 0.0},
               {.mX = 4.0, .mY = 0.0},
               {.mX = 4.0, .mY = 4.0},
               {.mX = 0.0, .mY = 4.0}});
    rings.Add({{.mX = 4.0, .mY = 0.0},
               {.mX = 8.0, .mY = 0.0},
               {.mX = 8.0, .mY = 4.0},
               {.mX = 4.0, .mY = 4.0}});
    rings.Finish();
    return rings;
}

// One side of a gabled roof above an edge of 10 m: from the eaves at 5 m, rising 0.75 m for each
// metre in, to the ridge 4 m in.
RoofSide GabledSide() {
    RoofSide side;
    const std::array<SidePoint, 4> slope{SidePoint{.mAcrossM = 0.0, .mInM = 0.0, .mUpM = 5.0},
                                         SidePoint{.mAcrossM = 10.0, .mInM = 0.0, .mUpM = 5.0},
                                         SidePoint{.mAcrossM = 10.0, .mInM = 4.0, .mUpM = 8.0},
                                         SidePoint{.mAcrossM = 0.0, .mInM = 4.0, .mUpM = 8.0}};
    side.Add(slope, true);
    side.Finish();
    return side;
}

} // namespace

TEST(FlatRect, HoldsARectangleThatIsOutByNoMoreThanTheRoundingOfALimit) {
    const FlatRect square = Square(1.0);
    EXPECT_TRUE(square.Holds(square));
    EXPECT_TRUE(square.Holds(Square(0.5)));
    // The edge of kLimitRoundingM, on both sides.
    EXPECT_TRUE(square.Holds(square.Grown(kLimitRoundingM * 0.9)));
    EXPECT_FALSE(square.Holds(square.Grown(kLimitRoundingM * 1.1)));
    EXPECT_FALSE(square.Holds(Square(1.0 + (kLimitRoundingM * 1.1))));
}

TEST(FlatRings, HoldsARectangleAcrossTheEdgeThatTwoRingsShare) {
    const FlatRings rings = TwoSquares();
    const FlatRect across{.mMinX = 3.0, .mMaxX = 5.0, .mMinY = 1.0, .mMaxY = 3.0};
    EXPECT_TRUE(rings.Holds(across, 0.0));
    // The shared edge isn't an edge of the whole, so it keeps no room either.
    EXPECT_TRUE(rings.Holds(across, 1.0));
    EXPECT_FALSE(rings.Holds(across, 1.01));
    // A rectangle that reaches out of the rings.
    EXPECT_FALSE(rings.Holds({.mMinX = 7.0, .mMaxX = 9.0, .mMinY = 1.0, .mMaxY = 3.0}, 0.0));
}

TEST(FlatRings, HoldsARectangleThatIsOutByNoMoreThanTheRoundingOfTheGrid) {
    const FlatRings rings = TwoSquares();
    const FlatRect whole{.mMinX = 0.0, .mMaxX = 8.0, .mMinY = 0.0, .mMaxY = 4.0};
    const FlatRect inside{.mMinX = 1.0, .mMaxX = 3.0, .mMinY = 1.0, .mMaxY = 3.0};
    const double roundingM = GuToMetres(kFacadeRoundingGu);
    EXPECT_TRUE(rings.Holds(whole, 0.0));
    EXPECT_TRUE(rings.Holds(whole.Grown(0.9 * roundingM), 0.0));
    EXPECT_FALSE(rings.Holds(whole.Grown(1.1 * roundingM), 0.0));
    EXPECT_TRUE(rings.Holds(inside, 1.0 + (0.9 * roundingM)));
    EXPECT_FALSE(rings.Holds(inside, 1.0 + (1.1 * roundingM)));
}

TEST(FlatRings, CoversThePointsOnItsEdgesButNotBeyond) {
    const FlatRings rings = TwoSquares();
    EXPECT_TRUE(rings.Covers({.mX = 0.0, .mY = 0.0}));
    EXPECT_TRUE(rings.Covers({.mX = 8.0, .mY = 2.0}));
    EXPECT_TRUE(rings.Covers({.mX = 4.0, .mY = 2.0}));
    EXPECT_FALSE(rings.Covers({.mX = 8.001, .mY = 2.0}));
    EXPECT_FALSE(rings.Covers({.mX = 2.0, .mY = -0.001}));
}

TEST(FlatRings, ScalesTheSecondCoordinateOnly) {
    const FlatRings scaled = TwoSquares().Scaled(0.5);
    EXPECT_TRUE(scaled.Covers({.mX = 8.0, .mY = 2.0}));
    EXPECT_FALSE(scaled.Covers({.mX = 8.0, .mY = 2.001}));
}

TEST(CutToTriangle, KeepsWhatOfARingLiesInsideATriangleEitherWayRound) {
    const std::array<FlatPoint, 4> square{
        FlatPoint{.mX = 0.0, .mY = 0.0}, FlatPoint{.mX = 2.0, .mY = 0.0},
        FlatPoint{.mX = 2.0, .mY = 2.0}, FlatPoint{.mX = 0.0, .mY = 2.0}};
    // The triangle under the diagonal from (0, 0) to (2, 2), and beyond the square.
    for (const std::array<FlatPoint, 3>& triangle :
         {std::array<FlatPoint, 3>{FlatPoint{.mX = 0.0, .mY = 0.0}, FlatPoint{.mX = 4.0, .mY = 0.0},
                                   FlatPoint{.mX = 4.0, .mY = 4.0}},
          std::array<FlatPoint, 3>{FlatPoint{.mX = 0.0, .mY = 0.0}, FlatPoint{.mX = 4.0, .mY = 4.0},
                                   FlatPoint{.mX = 4.0, .mY = 0.0}}}) {
        const std::vector<FlatPoint> inside = CutToTriangle(square, triangle);
        ASSERT_EQ(inside.size(), 3U);
        double twiceArea = 0.0;
        for (std::size_t i = 0; i < inside.size(); ++i) {
            const FlatPoint& a = inside[i];
            const FlatPoint& b = inside[(i + 1) % inside.size()];
            twiceArea += (a.mX * b.mY) - (b.mX * a.mY);
        }
        EXPECT_NEAR(twiceArea, 4.0, kNear);
    }
    // A triangle beside the square leaves nothing.
    EXPECT_LT(
        CutToTriangle(square, {FlatPoint{.mX = 3.0, .mY = 0.0}, FlatPoint{.mX = 5.0, .mY = 0.0},
                               FlatPoint{.mX = 4.0, .mY = 2.0}})
            .size(),
        3U);
}

TEST(RoofSide, KnowsItsHeightWhereItMeetsAHeightAndItsFurthestPoint) {
    const RoofSide side = GabledSide();
    EXPECT_NEAR(side.DepthM(), 4.0, kNear);
    EXPECT_NEAR(side.Lower().mFromM, 0.0, kNear);
    EXPECT_NEAR(side.Lower().mToM, 4.0, kNear);
    ASSERT_TRUE(side.Lower().mPlane.has_value());
    EXPECT_FALSE(side.Upper().mPlane.has_value());

    const std::optional<double> up = side.UpAt({.mX = 3.0, .mY = 2.0});
    ASSERT_TRUE(up.has_value());
    EXPECT_NEAR(*up, 6.5, kNear);
    EXPECT_FALSE(side.UpAt({.mX = 3.0, .mY = 4.5}).has_value());
    // Beside it by no more than the rounding of the grid, it has the height of its slope.
    const double roundingM = GuToMetres(kFacadeRoundingGu);
    const std::optional<double> beside = side.UpAt({.mX = -0.9 * roundingM, .mY = 2.0});
    ASSERT_TRUE(beside.has_value());
    EXPECT_NEAR(*beside, 6.5, kNear);
    EXPECT_FALSE(side.UpAt({.mX = -1.1 * roundingM, .mY = 2.0}).has_value());

    const std::optional<double> meet = side.MeetAt(3.0, 0.0, 7.25);
    ASSERT_TRUE(meet.has_value());
    EXPECT_NEAR(*meet, 3.0, kNear);
    // Above the ridge, and nearer than where the search starts, it meets nothing.
    EXPECT_FALSE(side.MeetAt(3.0, 0.0, 8.5).has_value());
    EXPECT_FALSE(side.MeetAt(3.0, 3.5, 7.25).has_value());

    const std::optional<SidePoint> furthest = side.FurthestAt(3.0);
    ASSERT_TRUE(furthest.has_value());
    EXPECT_NEAR(furthest->mInM, 4.0, kNear);
    EXPECT_NEAR(furthest->mUpM, 8.0, kNear);
    EXPECT_FALSE(side.FurthestAt(11.0).has_value());
}

TEST(RoofSide, LeavesOutASlopeWithoutAnAreaSeenFromAbove) {
    RoofSide side;
    const std::array<SidePoint, 4> upright{SidePoint{.mAcrossM = 0.0, .mInM = 0.0, .mUpM = 5.0},
                                           SidePoint{.mAcrossM = 10.0, .mInM = 0.0, .mUpM = 5.0},
                                           SidePoint{.mAcrossM = 10.0, .mInM = 0.0, .mUpM = 8.0},
                                           SidePoint{.mAcrossM = 0.0, .mInM = 0.0, .mUpM = 8.0}};
    side.Add(upright, true);
    side.Finish();
    EXPECT_EQ(side.DepthM(), 0.0);
    EXPECT_FALSE(side.Lower().mPlane.has_value());
}
