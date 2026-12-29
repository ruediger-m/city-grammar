#include "Geometry/Predicates.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "GeometryTestPoints.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>

using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::InCircle;
using CityGrammar::Detail::Int128;
using CityGrammar::Detail::IntersectSegments;
using CityGrammar::Detail::kGridLimitGu;
using CityGrammar::Detail::Multiply;
using CityGrammar::Detail::Orientation;
using CityGrammar::Detail::SegmentContact;
using CityGrammar::Detail::SegmentIntersection;
using CityGrammar::Detail::SharpTurn;
using CityGrammar::Detail::TurnsSharply;
using CityGrammar::Detail::TwiceSignedArea;

namespace {

constexpr std::int64_t kL = kGridLimitGu;

constexpr GridPoint At(std::int64_t east, std::int64_t north) {
    return {.mEast = east, .mNorth = north};
}

// Whether a rounded crossing lies within half a grid unit of the exact crossing of p-q and r-s
// on each axis: |2 (x - p) (d1 - d2) - 2 (q - p) d1| <= |d1 - d2|, exactly.
bool IsNearestCrossing(const GridPoint& crossing, const GridPoint& p, const GridPoint& q,
                       const GridPoint& r, const GridPoint& s) {
    const std::int64_t d1 = TwiceSignedArea(r, s, p);
    const std::int64_t d2 = TwiceSignedArea(r, s, q);
    const Int128 denominator = Int128(d1) - Int128(d2);
    const Int128 magnitude = denominator.Sign() < 0 ? -denominator : denominator;
    const auto withinHalf = [&](std::int64_t offset, std::int64_t span) {
        Int128 error = Int128(2 * offset) * denominator - Int128(2 * span) * Int128(d1);
        if (error.Sign() < 0) {
            error = -error;
        }
        return error <= magnitude;
    };
    return withinHalf(crossing.mEast - p.mEast, q.mEast - p.mEast) &&
           withinHalf(crossing.mNorth - p.mNorth, q.mNorth - p.mNorth);
}

} // namespace

TEST(Predicates, OrientationIsExactForNearlyCollinearPointsAtTheLimit) {
    EXPECT_EQ(Orientation(At(-kL, -kL), At(kL, kL), At(0, 0)), 0);
    EXPECT_EQ(Orientation(At(-kL, -kL), At(kL, kL), At(kL - 1, kL - 1)), 0);
    EXPECT_EQ(Orientation(At(-kL, -kL), At(kL, kL), At(0, 1)), 1);
    EXPECT_EQ(Orientation(At(-kL, -kL), At(kL, kL), At(1, 0)), -1);
    // Two products of about 2^62 that differ by one.
    EXPECT_EQ(TwiceSignedArea(At(-kL, -kL), At(kL, kL - 1), At(kL - 1, kL - 2)), -1);
    EXPECT_EQ(Orientation(At(-kL, -kL), At(kL, kL - 1), At(kL - 1, kL - 2)), -1);
    EXPECT_EQ(Orientation(At(-kL, -kL), At(kL - 1, kL - 2), At(kL, kL - 1)), 1);
    // The largest area: half the square of side 2^31.
    EXPECT_EQ(TwiceSignedArea(At(-kL, -kL), At(kL, -kL), At(kL, kL)), std::int64_t{1} << 62);
    EXPECT_EQ(TwiceSignedArea(At(kL, kL), At(-kL, kL), At(-kL, -kL)), std::int64_t{1} << 62);
    EXPECT_EQ(TwiceSignedArea(At(-kL, -kL), At(kL, kL), At(kL, -kL)), -(std::int64_t{1} << 62));
}

TEST(Predicates, InCircleIsExactForCocircularPointsAtTheLimit) {
    // The square's corners at the limit lie on one circle; any other point of the square lies
    // inside it.
    const std::array square{At(-kL, -kL), At(kL, -kL), At(kL, kL), At(-kL, kL)};
    EXPECT_EQ(InCircle(square[0], square[1], square[2], square[3]), 0);
    EXPECT_EQ(InCircle(square[0], square[1], square[2], At(-kL + 1, kL)), 1);
    EXPECT_EQ(InCircle(square[0], square[1], square[2], At(-kL, kL - 1)), 1);
    EXPECT_EQ(InCircle(square[2], square[1], square[0], At(-kL, kL - 1)), -1);

    // A circle of radius 5 * 2^27 through (±R, 0), (0, ±R) and (3R/5, 4R/5).
    constexpr std::int64_t kR = 5 * (std::int64_t{1} << 27);
    constexpr std::int64_t kEast = 3 * kR / 5;
    constexpr std::int64_t kNorth = 4 * kR / 5;
    const GridPoint a = At(kR, 0);
    const GridPoint b = At(0, kR);
    const GridPoint c = At(-kR, 0);
    EXPECT_EQ(InCircle(a, b, c, At(0, -kR)), 0);
    EXPECT_EQ(InCircle(a, b, c, At(kEast, kNorth)), 0);
    EXPECT_EQ(InCircle(a, b, c, At(kEast, -kNorth)), 0);
    EXPECT_EQ(InCircle(a, b, c, At(kEast, kNorth - 1)), 1);
    EXPECT_EQ(InCircle(a, b, c, At(kEast, kNorth + 1)), -1);
    EXPECT_EQ(InCircle(a, b, c, At(1, -kR)), -1);
    EXPECT_EQ(InCircle(a, b, c, At(0, -kR + 1)), 1);
    EXPECT_EQ(InCircle(c, b, a, At(kEast, kNorth - 1)), -1);
    EXPECT_EQ(InCircle(a, b, c, At(kL, kL)), -1);
    EXPECT_EQ(InCircle(a, b, c, At(-kL, -kL)), -1);
}

TEST(Predicates, SegmentsCrossAtTheRoundedCrossingPoint) {
    const SegmentIntersection exact = IntersectSegments(At(0, 0), At(4, 4), At(0, 4), At(4, 0));
    EXPECT_EQ(exact.mContact, SegmentContact::Crossing);
    EXPECT_EQ(exact.mPoint, At(2, 2));

    // (1.5, 0.5) rounds halfway up on both axes, from either segment and either direction.
    const std::array<std::array<GridPoint, 4>, 4> orders{{
        {At(0, 0), At(3, 1), At(0, 1), At(3, 0)},
        {At(3, 1), At(0, 0), At(3, 0), At(0, 1)},
        {At(0, 1), At(3, 0), At(0, 0), At(3, 1)},
        {At(3, 0), At(0, 1), At(3, 1), At(0, 0)},
    }};
    for (const auto& [p, q, r, s] : orders) {
        const SegmentIntersection meeting = IntersectSegments(p, q, r, s);
        EXPECT_EQ(meeting.mContact, SegmentContact::Crossing);
        EXPECT_EQ(meeting.mPoint, At(2, 1));
    }
    // (-1.5, -0.5) rounds halfway up too, towards +∞ and not away from zero.
    const SegmentIntersection negative =
        IntersectSegments(At(0, 0), At(-3, -1), At(0, -1), At(-3, 0));
    EXPECT_EQ(negative.mContact, SegmentContact::Crossing);
    EXPECT_EQ(negative.mPoint, At(-1, 0));
}

TEST(Predicates, CrossingPointsAreNearestAndDontDependOnOrderOrDirection) {
    int crossings = 0;
    for (std::uint64_t i = 0; i < 4000; ++i) {
        const auto points = GeometryTestPoints::HashedPoints(100 + i, 4, -kL, kL);
        const GridPoint& p = points[0];
        const GridPoint& q = points[1];
        const GridPoint& r = points[2];
        const GridPoint& s = points[3];
        const SegmentIntersection meeting = IntersectSegments(p, q, r, s);
        if (meeting.mContact != SegmentContact::Crossing) {
            continue;
        }
        ++crossings;
        ASSERT_TRUE(IsNearestCrossing(meeting.mPoint, p, q, r, s));
        for (const auto& [a, b, c, d] : std::array<std::array<GridPoint, 4>, 7>{{
                 {q, p, r, s},
                 {p, q, s, r},
                 {q, p, s, r},
                 {r, s, p, q},
                 {s, r, p, q},
                 {r, s, q, p},
                 {s, r, q, p},
             }}) {
            const SegmentIntersection again = IntersectSegments(a, b, c, d);
            ASSERT_EQ(again.mContact, SegmentContact::Crossing);
            ASSERT_EQ(again.mPoint, meeting.mPoint);
        }
    }
    EXPECT_GT(crossings, 500);
}

TEST(Predicates, NearlyCollinearSegmentsAtTheLimitCrossOrMissExactly) {
    // Through (0, 0) both: the crossing is exact.
    const SegmentIntersection through =
        IntersectSegments(At(-kL, -kL), At(kL, kL), At(-kL, -kL + 1), At(kL, kL - 1));
    EXPECT_EQ(through.mContact, SegmentContact::Crossing);
    EXPECT_EQ(through.mPoint, At(0, 0));
    // A slope one unit flatter crosses far along, rounded to the nearest point.
    const GridPoint p = At(-kL, -kL);
    const GridPoint q = At(kL, kL);
    const GridPoint r = At(-kL, -kL + 1);
    const GridPoint s = At(kL, kL - 2);
    const SegmentIntersection flatter = IntersectSegments(p, q, r, s);
    EXPECT_EQ(flatter.mContact, SegmentContact::Crossing);
    EXPECT_TRUE(IsNearestCrossing(flatter.mPoint, p, q, r, s));
    // Parallel, one unit apart: they never meet.
    EXPECT_EQ(IntersectSegments(p, q, At(-kL + 1, -kL), At(kL, kL - 1)).mContact,
              SegmentContact::None);
    // One unit short of the other segment: no contact.
    EXPECT_EQ(IntersectSegments(p, q, At(kL, -kL), At(1, -1)).mContact, SegmentContact::None);
    EXPECT_EQ(IntersectSegments(p, q, At(kL, -kL), At(0, 0)).mContact, SegmentContact::Touching);
}

TEST(Predicates, SegmentsTouchAtAnEnd) {
    // A T-junction.
    const SegmentIntersection junction = IntersectSegments(At(0, 0), At(10, 0), At(5, 0), At(5, 5));
    EXPECT_EQ(junction.mContact, SegmentContact::Touching);
    EXPECT_EQ(junction.mPoint, At(5, 0));
    // A shared end.
    const SegmentIntersection shared = IntersectSegments(At(0, 0), At(1, 1), At(1, 1), At(2, 0));
    EXPECT_EQ(shared.mContact, SegmentContact::Touching);
    EXPECT_EQ(shared.mPoint, At(1, 1));
    // Collinear, end to end.
    const SegmentIntersection endToEnd = IntersectSegments(At(0, 0), At(2, 0), At(4, 0), At(2, 0));
    EXPECT_EQ(endToEnd.mContact, SegmentContact::Touching);
    EXPECT_EQ(endToEnd.mPoint, At(2, 0));
}

TEST(Predicates, CollinearSegmentsOverlap) {
    const SegmentIntersection overlap = IntersectSegments(At(0, 0), At(4, 0), At(6, 0), At(2, 0));
    EXPECT_EQ(overlap.mContact, SegmentContact::Overlapping);
    EXPECT_EQ(overlap.mPoint, At(2, 0));
    EXPECT_EQ(overlap.mOverlapEnd, At(4, 0));

    const SegmentIntersection inside =
        IntersectSegments(At(-3, -3), At(3, 3), At(2, 2), At(-1, -1));
    EXPECT_EQ(inside.mContact, SegmentContact::Overlapping);
    EXPECT_EQ(inside.mPoint, At(-1, -1));
    EXPECT_EQ(inside.mOverlapEnd, At(2, 2));

    EXPECT_EQ(IntersectSegments(At(0, 0), At(1, 0), At(2, 0), At(3, 0)).mContact,
              SegmentContact::None);
    EXPECT_EQ(IntersectSegments(At(0, 0), At(0, 1), At(0, 3), At(0, 2)).mContact,
              SegmentContact::None);
    EXPECT_EQ(IntersectSegments(At(0, 0), At(4, 0), At(0, 1), At(4, 1)).mContact,
              SegmentContact::None);
}

TEST(Predicates, TurnsSharplyOnBothSidesOf45DegreesToTheLeftAndRight) {
    const GridPoint east = At(1000, 0);
    // Just over and just under 45 degrees to the left: north 1001 and 999 for east 1000.
    EXPECT_EQ(TurnsSharply(east, At(1000, 1001)), SharpTurn::Left);
    EXPECT_EQ(TurnsSharply(east, At(1000, 999)), SharpTurn::None);
    EXPECT_EQ(TurnsSharply(east, At(1000, -1001)), SharpTurn::Right);
    EXPECT_EQ(TurnsSharply(east, At(1000, -999)), SharpTurn::None);
    // Just under and just over 135 degrees, still a turn to each side.
    EXPECT_EQ(TurnsSharply(east, At(-999, 1000)), SharpTurn::Left);
    EXPECT_EQ(TurnsSharply(east, At(-1001, 1000)), SharpTurn::Left);
    EXPECT_EQ(TurnsSharply(east, At(-999, -1000)), SharpTurn::Right);
    EXPECT_EQ(TurnsSharply(east, At(-1001, -1000)), SharpTurn::Right);
    // A right angle, and the same turn from another direction.
    EXPECT_EQ(TurnsSharply(At(0, 3), At(-7, 0)), SharpTurn::Left);
    EXPECT_EQ(TurnsSharply(At(0, 3), At(7, 0)), SharpTurn::Right);
    EXPECT_EQ(TurnsSharply(At(3, 4), At(-4, 3)), SharpTurn::Left);
}

TEST(Predicates, TurnsSharplyNotAtExactly45Degrees) {
    EXPECT_EQ(TurnsSharply(At(5, 0), At(3, 3)), SharpTurn::None);
    EXPECT_EQ(TurnsSharply(At(5, 0), At(3, -3)), SharpTurn::None);
    EXPECT_EQ(TurnsSharply(At(0, 2), At(-9, 9)), SharpTurn::None);
    EXPECT_EQ(TurnsSharply(At(1, 1), At(0, 1)), SharpTurn::None);
    EXPECT_EQ(TurnsSharply(At(1, 1), At(1, 0)), SharpTurn::None);
}

TEST(Predicates, TurnsSharplyStraightBackButNotStraightOn) {
    EXPECT_EQ(TurnsSharply(At(3, 4), At(6, 8)), SharpTurn::None);
    EXPECT_EQ(TurnsSharply(At(1, 0), At(1, 0)), SharpTurn::None);
    EXPECT_EQ(TurnsSharply(At(3, 4), At(-6, -8)), SharpTurn::Back);
    EXPECT_EQ(TurnsSharply(At(0, -1), At(0, 5)), SharpTurn::Back);
}

TEST(Predicates, TurnsSharplyIsExactForDirectionsAtTheGridLimit) {
    // Directions across the whole grid, from one side to the other: 2^31 along an axis.
    constexpr std::int64_t kD = 2 * kL;
    EXPECT_EQ(TurnsSharply(At(kD, 0), At(kD, kD)), SharpTurn::None);
    EXPECT_EQ(TurnsSharply(At(kD, 0), At(kD, -kD)), SharpTurn::None);
    EXPECT_EQ(TurnsSharply(At(kD, 0), At(kD - 1, kD)), SharpTurn::Left);
    EXPECT_EQ(TurnsSharply(At(kD, 0), At(kD - 1, -kD)), SharpTurn::Right);
    EXPECT_EQ(TurnsSharply(At(kD, -kD), At(-kD, kD)), SharpTurn::Back);
    EXPECT_EQ(TurnsSharply(At(kD, -kD), At(kD, -kD)), SharpTurn::None);
    // Just over 45 degrees between long directions: cross exceeds dot by 2, far less than the
    // products, so a double would round the difference away and find no turn.
    EXPECT_EQ(TurnsSharply(At(kD, kD - 2), At(1, kD)), SharpTurn::Left);
    // Just under 45 degrees between long directions, the second turned by 180 degrees.
    EXPECT_EQ(TurnsSharply(At(kD, 1), At(kD - 1, kD)), SharpTurn::None);
    EXPECT_EQ(TurnsSharply(At(-kD, -1), At(-kD + 1, -kD)), SharpTurn::None);
    // About 135 degrees to the right between long directions.
    EXPECT_EQ(TurnsSharply(At(-kD, 1), At(kD - 1, kD)), SharpTurn::Right);
}
