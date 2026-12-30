#include "Geometry/Polygon.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

using CityGrammar::Detail::Centroid;
using CityGrammar::Detail::DistanceM;
using CityGrammar::Detail::FindDefect;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Int128;
using CityGrammar::Detail::kGridLimitGu;
using CityGrammar::Detail::Locate;
using CityGrammar::Detail::LocateMiddle;
using CityGrammar::Detail::LongestEdge;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::PointNearerSegment;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RingDefect;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RingSide;
using CityGrammar::Detail::RingsNearer;
using CityGrammar::Detail::SegmentsNearer;
using CityGrammar::Detail::SquaredDistance;
using CityGrammar::Detail::SquaredDistanceToSegment;
using CityGrammar::Detail::SquaredLength;
using CityGrammar::Detail::TwiceSignedArea;

namespace {

constexpr GridPoint At(std::int64_t east, std::int64_t north) {
    return {.mEast = east, .mNorth = north};
}

// A square from (low, low) to (high, high), counter-clockwise from its south-west corner.
Ring Square(std::int64_t low, std::int64_t high) {
    return {At(low, low), At(high, low), At(high, high), At(low, high)};
}

Ring Reversed(Ring ring) {
    std::ranges::reverse(ring);
    return ring;
}

} // namespace

TEST(Polygon, LocatesPointsInsideOutsideAndOnTheEdge) {
    for (const Ring& ring : {Square(0, 10), Reversed(Square(0, 10))}) {
        EXPECT_EQ(Locate(ring, At(5, 5)), RingSide::Inside);
        EXPECT_EQ(Locate(ring, At(1, 9)), RingSide::Inside);
        EXPECT_EQ(Locate(ring, At(11, 5)), RingSide::Outside);
        EXPECT_EQ(Locate(ring, At(-1, 10)), RingSide::Outside);
        EXPECT_EQ(Locate(ring, At(5, 0)), RingSide::OnEdge);
        EXPECT_EQ(Locate(ring, At(10, 7)), RingSide::OnEdge);
        EXPECT_EQ(Locate(ring, At(10, 10)), RingSide::OnEdge);
        // In line with an edge, beyond its end.
        EXPECT_EQ(Locate(ring, At(15, 0)), RingSide::Outside);
    }
}

TEST(Polygon, LocatesPointsInAConcaveRingAtTheGridLimit) {
    // A U open to the north, as wide as the grid.
    const std::int64_t limit = kGridLimitGu;
    const Ring ring = {At(-limit, -limit), At(limit, -limit), At(limit, limit), At(1, limit),
                       At(1, 0),           At(-1, 0),         At(-1, limit),    At(-limit, limit)};
    EXPECT_EQ(Locate(ring, At(0, 1)), RingSide::Outside);
    EXPECT_EQ(Locate(ring, At(0, -1)), RingSide::Inside);
    EXPECT_EQ(Locate(ring, At(0, 0)), RingSide::OnEdge);
    EXPECT_EQ(Locate(ring, At(limit - 1, limit - 1)), RingSide::Inside);
    EXPECT_EQ(Locate(ring, At(-limit, 0)), RingSide::OnEdge);
}

TEST(Polygon, LocatesTheMiddleOfASegmentOffTheGrid) {
    for (const Ring& ring : {Square(0, 10), Reversed(Square(0, 10))}) {
        // Middles at (5.5, 5), (0, 4.5), (10.5, 3) and (10, 10).
        EXPECT_EQ(LocateMiddle(ring, At(5, 5), At(6, 5)), RingSide::Inside);
        EXPECT_EQ(LocateMiddle(ring, At(0, 4), At(0, 5)), RingSide::OnEdge);
        EXPECT_EQ(LocateMiddle(ring, At(10, 3), At(11, 3)), RingSide::Outside);
        EXPECT_EQ(LocateMiddle(ring, At(9, 9), At(11, 11)), RingSide::OnEdge);
        // A segment from outside to outside whose middle, half a unit in, lies inside.
        EXPECT_EQ(LocateMiddle(ring, At(-1, 5), At(2, 5)), RingSide::Inside);
        // Half a unit off the edge, either side: the middles (9.5, 0.5) and (10.5, -0.5).
        EXPECT_EQ(LocateMiddle(ring, At(9, 0), At(10, 1)), RingSide::Inside);
        EXPECT_EQ(LocateMiddle(ring, At(10, 0), At(11, -1)), RingSide::Outside);
    }
}

TEST(Polygon, LocatesTheMiddleOfASegmentAtTheGridLimit) {
    // The U of the test above, its notch's floor half a unit below the middle of a segment
    // spanning it.
    const std::int64_t limit = kGridLimitGu;
    const Ring ring = {At(-limit, -limit), At(limit, -limit), At(limit, limit), At(1, limit),
                       At(1, 0),           At(-1, 0),         At(-1, limit),    At(-limit, limit)};
    EXPECT_EQ(LocateMiddle(ring, At(0, 0), At(0, 1)), RingSide::Outside);
    EXPECT_EQ(LocateMiddle(ring, At(0, 0), At(0, -1)), RingSide::Inside);
    EXPECT_EQ(LocateMiddle(ring, At(-1, 0), At(1, 0)), RingSide::OnEdge);
    EXPECT_EQ(LocateMiddle(ring, At(-limit, -limit), At(limit, limit)), RingSide::OnEdge);
    EXPECT_EQ(LocateMiddle(ring, At(-limit, -limit), At(limit - 1, limit - 2)), RingSide::Inside);
    EXPECT_EQ(LocateMiddle(ring, At(limit, limit), At(limit, limit - 1)), RingSide::OnEdge);
}

TEST(Polygon, SumsTheAreasOfRingsWithHolesNegative) {
    const Rings rings = {Square(0, 10), Reversed(Square(2, 4))};
    EXPECT_EQ(TwiceSignedArea(rings), Int128(200 - 8));
    EXPECT_EQ(TwiceSignedArea(Rings{}), Int128(0));
}

TEST(Polygon, FindsTheCentroid) {
    EXPECT_EQ(Centroid(Rings{Square(0, 10)}), At(5, 5));
    // A hole to the west pushes the centroid east. Square 0-12 less 2-4 by 4-8: area 144 - 8, so
    // the centroid's east is (144 * 6 - 8 * 3) / 136 = 6.18, which rounds to 6, and its north
    // (144 * 6 - 8 * 6) / 136 = 6.
    const Rings withHole = {Square(0, 12), {At(2, 4), At(2, 8), At(4, 8), At(4, 4)}};
    EXPECT_EQ(Centroid(withHole), At(6, 6));
    // A right triangle's centroid is a third of the way in from its right angle: 30 / 3.
    EXPECT_EQ(Centroid(Rings{{At(0, 0), At(30, 0), At(0, 30)}}), At(10, 10));
    // Halves round up: (0 + 1 + 0) / 3 of 3 is 1, and a 1 by 1 square's centre is 0.5.
    EXPECT_EQ(Centroid(Rings{Square(0, 1)}), At(1, 1));
    EXPECT_EQ(Centroid(Rings{Square(-1, 0)}), At(0, 0));
}

TEST(Polygon, HasNoCentroidWithoutArea) {
    EXPECT_EQ(Centroid(Rings{}), std::nullopt);
    EXPECT_EQ(Centroid(Rings{{At(0, 0), At(5, 0), At(10, 0)}}), std::nullopt);
    EXPECT_EQ(Centroid(Rings{Reversed(Square(0, 10))}), std::nullopt);
}

TEST(Polygon, FindsNoDefectInASimpleRing) {
    EXPECT_EQ(FindDefect(Square(0, 10)), std::nullopt);
    EXPECT_EQ(FindDefect(Reversed(Square(0, 10))), std::nullopt);
    // Collinear points along an edge are fine.
    EXPECT_EQ(FindDefect(Ring{At(0, 0), At(5, 0), At(10, 0), At(10, 10)}), std::nullopt);
}

TEST(Polygon, FindsARepeatedPoint) {
    const std::optional<RingDefect> defect =
        FindDefect(Ring{At(0, 0), At(10, 0), At(10, 0), At(10, 10)});
    ASSERT_TRUE(defect.has_value());
    EXPECT_EQ(defect->mKind, RingDefect::Kind::RepeatedPoint);
    EXPECT_EQ(defect->mFirst, 1U);

    // The last point repeating the first is a repeat too.
    const std::optional<RingDefect> closed =
        FindDefect(Ring{At(0, 0), At(10, 0), At(10, 10), At(0, 0)});
    ASSERT_TRUE(closed.has_value());
    EXPECT_EQ(closed->mKind, RingDefect::Kind::RepeatedPoint);
    EXPECT_EQ(closed->mFirst, 3U);
}

TEST(Polygon, FindsEdgesThatCross) {
    // A bow tie: edges 0 and 2 cross in the middle.
    const std::optional<RingDefect> defect =
        FindDefect(Ring{At(0, 0), At(10, 10), At(10, 0), At(0, 10)});
    ASSERT_TRUE(defect.has_value());
    EXPECT_EQ(defect->mKind, RingDefect::Kind::EdgesMeet);
    EXPECT_EQ(defect->mFirst, 0U);
    EXPECT_EQ(defect->mSecond, 2U);
}

TEST(Polygon, FindsEdgesThatTouch) {
    // Point 3 lies on edge 0, which isn't its neighbour.
    const std::optional<RingDefect> defect =
        FindDefect(Ring{At(0, 0), At(10, 0), At(10, 10), At(5, 0), At(0, 10)});
    ASSERT_TRUE(defect.has_value());
    EXPECT_EQ(defect->mKind, RingDefect::Kind::EdgesMeet);
    EXPECT_EQ(defect->mFirst, 0U);
    EXPECT_EQ(defect->mSecond, 2U);
}

TEST(Polygon, FindsNeighboursThatFoldBack) {
    // Edge 1 runs back along edge 0.
    const std::optional<RingDefect> defect =
        FindDefect(Ring{At(0, 0), At(10, 0), At(5, 0), At(5, 10)});
    ASSERT_TRUE(defect.has_value());
    EXPECT_EQ(defect->mKind, RingDefect::Kind::EdgesMeet);
    EXPECT_EQ(defect->mFirst, 0U);
    EXPECT_EQ(defect->mSecond, 1U);

    // A ring with no area folds back on itself.
    const std::optional<RingDefect> line = FindDefect(Ring{At(0, 0), At(5, 0), At(10, 0)});
    ASSERT_TRUE(line.has_value());
    EXPECT_EQ(line->mKind, RingDefect::Kind::EdgesMeet);
}

TEST(Polygon, FindsDefectsInUnitsFinerThanTheGrid) {
    // Coordinates near 2^52, as Validate's units of 2^-32 m reach on the grid's edge.
    const std::int64_t far = std::int64_t{1} << 52;
    EXPECT_EQ(FindDefect(Ring{At(-far, -far), At(far, -far), At(far, far), At(-far, far)}),
              std::nullopt);
    const std::optional<RingDefect> defect =
        FindDefect(Ring{At(-far, -far), At(far, far), At(far, -far), At(-far, far)});
    ASSERT_TRUE(defect.has_value());
    EXPECT_EQ(defect->mKind, RingDefect::Kind::EdgesMeet);
}

TEST(Polygon, TellsWhetherRingsSideBySideComeNearerThanADistance) {
    // 60 apart along east.
    const Ring left = Square(0, 100);
    const Ring right{At(160, 0), At(260, 0), At(260, 100), At(160, 100)};
    EXPECT_FALSE(RingsNearer(left, right, 60));
    EXPECT_TRUE(RingsNearer(left, right, 61));
    // Either winding, and either order.
    EXPECT_TRUE(RingsNearer(Reversed(right), Reversed(left), 61));
    EXPECT_FALSE(RingsNearer(Reversed(right), left, 60));
}

TEST(Polygon, MeasuresBetweenCornersAndFromACornerToTheMiddleOfAnEdge) {
    // The nearest corners are 30 east and 40 north apart: 50.
    const Ring diagonal{At(130, 140), At(230, 140), At(230, 240), At(130, 240)};
    EXPECT_FALSE(RingsNearer(Square(0, 100), diagonal, 50));
    EXPECT_TRUE(RingsNearer(Square(0, 100), diagonal, 51));
    // A triangle whose tip lies 7 north of the middle of the square's top edge, which slants, so
    // that the nearest point is no corner.
    const Ring slanted{At(0, 0), At(100, 0), At(100, 100), At(0, 60)};
    // The top edge runs from (100, 100) to (0, 60): the distance of (50, 87) from it is
    // 7 * 100 / sqrt(100^2 + 40^2) = 6.499...
    const Ring tip{At(50, 87), At(40, 120), At(60, 120)};
    EXPECT_FALSE(RingsNearer(slanted, tip, 6));
    EXPECT_TRUE(RingsNearer(slanted, tip, 7));
}

TEST(Polygon, CountsTouchingCrossingAndHeldRingsAsNoDistanceApart) {
    const Ring touching{At(100, 0), At(200, 0), At(200, 100), At(100, 100)};
    EXPECT_TRUE(RingsNearer(Square(0, 100), touching, 1));
    EXPECT_FALSE(RingsNearer(Square(0, 100), touching, 0));
    // A bar across the square, no corner of either inside the other.
    const Ring bar{At(-50, 40), At(150, 40), At(150, 60), At(-50, 60)};
    EXPECT_TRUE(RingsNearer(Square(0, 100), bar, 1));
    // One inside the other, far from its edges.
    EXPECT_TRUE(RingsNearer(Square(0, 1000), Square(400, 600), 1));
    EXPECT_TRUE(RingsNearer(Square(400, 600), Square(0, 1000), 1));
    EXPECT_FALSE(RingsNearer(Square(400, 600), Square(0, 1000), 0));
}

TEST(Polygon, TellsWhetherAPointComesNearerToASegmentThanADistance) {
    // Beside the middle, 30 north of a segment along east: the distance is no corner's.
    EXPECT_FALSE(PointNearerSegment(At(50, 30), At(0, 0), At(100, 0), 30));
    EXPECT_TRUE(PointNearerSegment(At(50, 30), At(0, 0), At(100, 0), 31));
    // Beyond an end, 30 east and 40 north of it: 50 from that end.
    EXPECT_FALSE(PointNearerSegment(At(130, 40), At(0, 0), At(100, 0), 50));
    EXPECT_TRUE(PointNearerSegment(At(130, 40), At(0, 0), At(100, 0), 51));
    // A segment that is a single point.
    EXPECT_FALSE(PointNearerSegment(At(30, 40), At(0, 0), At(0, 0), 50));
    EXPECT_TRUE(PointNearerSegment(At(30, 40), At(0, 0), At(0, 0), 51));
    // On the segment, nothing is nearer than 0.
    EXPECT_FALSE(PointNearerSegment(At(50, 0), At(0, 0), At(100, 0), 0));
    EXPECT_TRUE(PointNearerSegment(At(50, 0), At(0, 0), At(100, 0), 1));
}

TEST(Polygon, GivesTheSquaredDistanceFromAPointToASegmentExactly) {
    const auto value = [](const SquaredDistance& squared) {
        return std::pair(squared.mNumerator, squared.mDenominator);
    };
    // Beyond an end, 30 east and 40 north of it: 50 squared.
    EXPECT_EQ(value(SquaredDistanceToSegment(At(130, 40), At(0, 0), At(100, 0))),
              std::pair(Int128(2500), Int128(1)));
    // Before the start, and to a segment that is a single point.
    EXPECT_EQ(value(SquaredDistanceToSegment(At(-30, -40), At(0, 0), At(100, 0))),
              std::pair(Int128(2500), Int128(1)));
    EXPECT_EQ(value(SquaredDistanceToSegment(At(30, 40), At(0, 0), At(0, 0))),
              std::pair(Int128(2500), Int128(1)));
    // Beside the middle of a slanted segment from (0, 0) to (3, 1), which is no whole number:
    // (1, 2) is |3 * 2 - 1 * 1|^2 / 10 = 25 / 10 away.
    EXPECT_EQ(value(SquaredDistanceToSegment(At(1, 2), At(0, 0), At(3, 1))),
              std::pair(Int128(25), Int128(10)));
}

TEST(Polygon, ComparesSquaredDistancesExactly) {
    const SquaredDistance fiveHalves{.mNumerator = Int128(25), .mDenominator = Int128(10)};
    const SquaredDistance twoAndAHalf{.mNumerator = Int128(5), .mDenominator = Int128(2)};
    const SquaredDistance two{.mNumerator = Int128(2)};
    EXPECT_FALSE(fiveHalves < twoAndAHalf);
    EXPECT_FALSE(twoAndAHalf < fiveHalves);
    EXPECT_TRUE(two < fiveHalves);
    EXPECT_FALSE(fiveHalves < two);
    // The same whole part, told apart by the remainders: 7/3 < 12/5.
    EXPECT_TRUE((SquaredDistance{.mNumerator = Int128(7), .mDenominator = Int128(3)}) <
                (SquaredDistance{.mNumerator = Int128(12), .mDenominator = Int128(5)}));
    // Near the bounds, 2^126 over 2^63 and one less over 2^63: products of the numerators and
    // denominators would not fit.
    const Int128 twoTo63 = Int128::FromWords(0, std::uint64_t{1} << 63);
    const SquaredDistance big{.mNumerator = twoTo63 * twoTo63, .mDenominator = twoTo63};
    const SquaredDistance less{.mNumerator = (twoTo63 * twoTo63) - Int128(1),
                               .mDenominator = twoTo63};
    EXPECT_TRUE(less < big);
    EXPECT_FALSE(big < less);
}

TEST(Polygon, TellsWhetherTwoSegmentsComeNearerThanADistance) {
    // Side by side, 20 apart, along east.
    EXPECT_FALSE(SegmentsNearer(At(0, 0), At(100, 0), At(50, 20), At(150, 20), 20));
    EXPECT_TRUE(SegmentsNearer(At(0, 0), At(100, 0), At(50, 20), At(150, 20), 21));
    // Nearest at an end of one, 30 east and 40 north beyond the other's end.
    EXPECT_FALSE(SegmentsNearer(At(0, 0), At(100, 0), At(130, 40), At(130, 140), 50));
    EXPECT_TRUE(SegmentsNearer(At(0, 0), At(100, 0), At(130, 40), At(130, 140), 51));
    // Segments that cross, with no end near the other, are 0 apart.
    EXPECT_TRUE(SegmentsNearer(At(0, 0), At(100, 100), At(0, 100), At(100, 0), 1));
    EXPECT_FALSE(SegmentsNearer(At(0, 0), At(100, 100), At(0, 100), At(100, 0), 0));
}

TEST(Polygon, MeasuresDistancesAcrossTheWholeGrid) {
    const Ring west{At(-kGridLimitGu, -kGridLimitGu), At(-kGridLimitGu + 10, -kGridLimitGu),
                    At(-kGridLimitGu + 10, kGridLimitGu), At(-kGridLimitGu, kGridLimitGu)};
    const Ring east{At(kGridLimitGu - 10, -kGridLimitGu), At(kGridLimitGu, -kGridLimitGu),
                    At(kGridLimitGu, kGridLimitGu), At(kGridLimitGu - 10, kGridLimitGu)};
    const std::int64_t apart = (2 * kGridLimitGu) - 20;
    EXPECT_FALSE(RingsNearer(west, east, apart));
    EXPECT_TRUE(RingsNearer(west, east, apart + 1));
}

TEST(Polygon, MeasuresTheSquaredLengthOfAnEdgeExactlyAcrossTheWholeGrid) {
    EXPECT_EQ(SquaredLength(At(0, 0), At(3, -4)), 25U);
    const std::int64_t limit = kGridLimitGu;
    const auto half = static_cast<std::uint64_t>(limit);
    EXPECT_EQ(SquaredLength(At(-limit, -limit), At(limit, limit)), 8U * half * half);
}

TEST(Polygon, FindsTheFirstOfTheLongestEdges) {
    EXPECT_EQ(LongestEdge(Ring{}), 0U);
    // Edges 1 and 3 are as long.
    EXPECT_EQ(LongestEdge(Ring{At(0, 0), At(10, 0), At(10, 20), At(0, 20)}), 1U);
    EXPECT_EQ(LongestEdge(Ring{At(0, 0), At(30, 0), At(30, 20), At(0, 20)}), 0U);
}

TEST(Polygon, MeasuresTheDistanceBetweenTwoPointsInMetres) {
    EXPECT_DOUBLE_EQ(DistanceM(At(0, 0), At(MetresToGu(3.0), MetresToGu(-4.0))), 5.0);
    EXPECT_DOUBLE_EQ(DistanceM(At(7, 7), At(7, 7)), 0.0);
}
