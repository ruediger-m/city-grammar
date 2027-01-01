#include "Geometry/Clipper.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "GeometryTestPoints.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <new>
#include <optional>
#include <stdexcept>
#include <vector>

using CityGrammar::Detail::Boolean;
using CityGrammar::Detail::BooleanAreas;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::CallClipper;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Int128;
using CityGrammar::Detail::LocateMiddle;
using CityGrammar::Detail::MakeCanonical;
using CityGrammar::Detail::MakeCanonicalArea;
using CityGrammar::Detail::OffsetJoin;
using CityGrammar::Detail::OffsetRings;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PathCap;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RingSide;
using CityGrammar::Detail::TidyArea;
using CityGrammar::Detail::TwiceSignedArea;
using CityGrammar::Detail::WidenPaths;

namespace {

constexpr GridPoint At(std::int64_t east, std::int64_t north) {
    return {.mEast = east, .mNorth = north};
}

// A square of side `size` from (east, north), clockwise and starting at its north-east corner,
// the opposite of the canonical form.
Ring ClockwiseSquare(std::int64_t east, std::int64_t north, std::int64_t size) {
    return {At(east + size, north + size), At(east + size, north), At(east, north),
            At(east, north + size)};
}

// A strip 10 wide, from east `from` on north 0 to east `to` on north 120.
Ring Strip(std::int64_t from, std::int64_t to) {
    return {At(from, 0), At(from + 10, 0), At(to + 10, 120), At(to, 120)};
}

// How many of `areas` cover the middle of the segment from `from` to `to`.
int CountAround(const std::vector<Rings>& areas, const GridPoint& from, const GridPoint& to) {
    return static_cast<int>(std::ranges::count_if(areas, [&](const Rings& area) {
        // Inside the outer ring and in none of the holes.
        return std::ranges::count_if(area, [&](const Ring& ring) {
                   return LocateMiddle(ring, from, to) == RingSide::Inside;
               }) == 1;
    }));
}

} // namespace

TEST(Clipper, ReturnsOuterRingsCounterClockwiseAndHolesClockwise) {
    const std::vector<Ring> outer{ClockwiseSquare(0, 0, 10)};
    const std::vector<Ring> hole{ClockwiseSquare(3, 3, 3)};
    const std::optional<Rings> rings = Boolean(BooleanOperation::Difference, outer, hole);
    ASSERT_TRUE(rings.has_value());
    // Each starts at its lowest north, then lowest east, and they are sorted by that point.
    EXPECT_EQ(*rings, (Rings{{At(0, 0), At(10, 0), At(10, 10), At(0, 10)},
                             {At(3, 3), At(3, 6), At(6, 6), At(6, 3)}}));
    EXPECT_GT(TwiceSignedArea((*rings)[0]).Sign(), 0);
    EXPECT_LT(TwiceSignedArea((*rings)[1]).Sign(), 0);
}

TEST(Clipper, SortsRingsByTheirFirstPoints) {
    const std::vector<Ring> squares{ClockwiseSquare(20, 5, 4), ClockwiseSquare(0, 9, 2),
                                    ClockwiseSquare(-7, 5, 3)};
    const std::optional<Rings> rings = Boolean(BooleanOperation::Union, squares, {});
    ASSERT_TRUE(rings.has_value());
    EXPECT_EQ(*rings, (Rings{{At(-7, 5), At(-4, 5), At(-4, 8), At(-7, 8)},
                             {At(20, 5), At(24, 5), At(24, 9), At(20, 9)},
                             {At(0, 9), At(2, 9), At(2, 11), At(0, 11)}}));
}

TEST(Clipper, IntersectsAndCutsAwayExactly) {
    const std::vector<Ring> a{ClockwiseSquare(0, 0, 10)};
    const std::vector<Ring> b{ClockwiseSquare(5, -5, 10)};
    EXPECT_EQ(Boolean(BooleanOperation::Intersection, a, b),
              (Rings{{At(5, 0), At(10, 0), At(10, 5), At(5, 5)}}));
    EXPECT_EQ(Boolean(BooleanOperation::Difference, a, b),
              (Rings{{At(0, 0), At(5, 0), At(5, 5), At(10, 5), At(10, 10), At(0, 10)}}));
    const std::optional<Rings> apart =
        Boolean(BooleanOperation::Intersection, a, std::vector<Ring>{ClockwiseSquare(20, 0, 5)});
    ASSERT_TRUE(apart.has_value());
    EXPECT_TRUE(apart->empty());
}

// The strips cross at more than 32 places between the same two norths, several of them at the same
// point after rounding. Clipper2 sorts the crossings by their points alone, and the order of equal
// ones shows in the ring. std::sort leaves that order open: with it, MSVC's library loses the
// corner (55, 60), and GCC's has one at (45, 60) instead, so a Layout would differ between systems
// (ADR 0001). Our port of Clipper2 keeps them in the order found (cmake/ports/clipper2).
TEST(Clipper, KeepsCrossingsAtTheSamePointInTheOrderFound) {
    const std::vector<Ring> first{Strip(50, 40), Strip(10, 40), Strip(0, 70)};
    const std::vector<Ring> second{Strip(70, 20), Strip(90, 20)};
    const std::optional<Rings> rings = Boolean(BooleanOperation::Intersection, first, second);
    ASSERT_TRUE(rings.has_value());
    EXPECT_EQ(*rings, (Rings{{At(57, 30), At(55, 60), At(53, 75), At(55, 77), At(37, 108),
                              At(32, 90), At(38, 75), At(42, 90), At(43, 75), At(40, 70)}}));
}

// The slanted sides cross at (1, 1), a point of the grid. Clipper2 works the crossing out in
// doubles and cuts off the fraction, so a Clipper2 built with multiplications and additions merged
// into one step misses it, and finds no land at all. cmake/triplets/x64-linux-exact.cmake builds
// it without that merging on Linux.
TEST(Clipper, FindsACrossingOnAGridPointWithoutMergedOperations) {
    const std::vector<Ring> first{{At(-1, 0), At(3, 2), At(-1, 2)}};
    const std::vector<Ring> second{{At(3, 0), At(3, 3), At(-3, 3)}};
    const std::optional<Rings> rings = Boolean(BooleanOperation::Intersection, first, second);
    ASSERT_TRUE(rings.has_value());
    EXPECT_EQ(*rings, (Rings{{At(1, 1), At(3, 2), At(-1, 2)}}));
}

TEST(Clipper, BooleanAreasKeepsEachPiecesHolesWithItAndAnIslandApart) {
    const auto counterClockwise = [](Ring ring) {
        std::ranges::reverse(ring);
        return ring;
    };
    // A square with a hole, an island in the hole, and a square apart from them, by the non-zero
    // rule: the hole winds the other way.
    const std::vector<Ring> subjects{
        counterClockwise(ClockwiseSquare(0, 0, 30)), ClockwiseSquare(10, 10, 10),
        counterClockwise(ClockwiseSquare(12, 12, 4)), counterClockwise(ClockwiseSquare(50, 0, 5))};
    const std::optional<std::vector<Rings>> areas =
        BooleanAreas(BooleanOperation::Union, subjects, {});
    ASSERT_TRUE(areas.has_value());
    // Each piece's outer ring first, then its holes, each canonical; the pieces sorted by their
    // outer rings, so the island, whose lowest point lies furthest north, comes last.
    EXPECT_EQ(*areas, (std::vector<Rings>{
                          {{At(0, 0), At(30, 0), At(30, 30), At(0, 30)},
                           {At(10, 10), At(10, 20), At(20, 20), At(20, 10)}},
                          {{At(50, 0), At(55, 0), At(55, 5), At(50, 5)}},
                          {{At(12, 12), At(16, 12), At(16, 16), At(12, 16)}},
                      }));
    // Nothing gives no pieces.
    const std::optional<std::vector<Rings>> none = BooleanAreas(
        BooleanOperation::Difference, std::vector<Ring>{ClockwiseSquare(0, 0, 10)}, subjects);
    ASSERT_TRUE(none.has_value());
    EXPECT_TRUE(none->empty());
}

TEST(Clipper, PutsAHoleInItsOuterRingWhereLandTouchesAtCorners) {
    // The square in the middle touches the ring of land around it only at its corners. Clipper2
    // nests the hole between them beside the outer ring.
    const std::vector<std::vector<int>> eastOfRow{{1, 2, 3}, {0, 1, 3, 4}, {0, 2, 4}};
    std::vector<Ring> squares;
    for (const std::size_t row : {0U, 1U, 2U, 3U, 4U}) {
        for (const int east : eastOfRow[std::min(row, 4 - row)]) {
            squares.push_back(
                ClockwiseSquare(std::int64_t{10} * east, 10 * static_cast<std::int64_t>(row), 10));
        }
    }
    const std::optional<Rings> rings = Boolean(BooleanOperation::Union, squares, {});
    ASSERT_TRUE(rings.has_value());
    EXPECT_EQ(TwiceSignedArea(*rings), Int128(3400));

    const std::optional<std::vector<Rings>> areas =
        BooleanAreas(BooleanOperation::Union, squares, {});
    ASSERT_TRUE(areas.has_value());
    ASSERT_EQ(areas->size(), 2U);
    ASSERT_EQ((*areas)[0].size(), 2U);
    EXPECT_EQ(TwiceSignedArea((*areas)[0]), Int128(3200));
    EXPECT_EQ(TwiceSignedArea((*areas)[0][1]), Int128(-1000));
    EXPECT_EQ((*areas)[1], (Rings{{At(20, 20), At(30, 20), At(30, 30), At(20, 30)}}));
}

TEST(Clipper, PutsAHoleInItsOuterRingWhereRoundingMovesItsCornersOntoIt) {
    // A turned Lot and a building across its whole width, whose corners were rounded to the grid
    // and so lie up to a grid unit beside the Lot's sides. Clipper2 nests the building's outline
    // beside the Lot's.
    const std::vector<Ring> lot{{At(0, 0), At(3737, 1866), At(-3436, 16235), At(-7173, 14369)}};
    const std::vector<Ring> building{
        {At(-875, 1752), At(2863, 3617), At(1808, 5731), At(-1929, 3865)}};
    Ring hole = building.front();
    std::ranges::reverse(hole);
    Rings expected{lot.front(), hole};
    MakeCanonicalArea(expected);
    EXPECT_EQ(BooleanAreas(BooleanOperation::Difference, lot, building),
              std::vector<Rings>{expected});
    EXPECT_EQ(Boolean(BooleanOperation::Difference, lot, building), expected);
}

TEST(Clipper, KeepsAHoleOutOfANeighbourWhoseEdgeRoundingMovesOverIt) {
    // The cut leaves two pieces beside each other. The hole lies in the larger one, and the edge of
    // the smaller one, once rounded, covers a small part of it.
    const std::vector<Ring> land{{At(21, 8), At(15, 23), At(12, 4)},
                                 {At(7, 18), At(11, 8), At(13, 9)}};
    const std::vector<Ring> cut{{At(1, 3), At(14, 8), At(3, 24)}};
    const std::optional<std::vector<Rings>> areas = BooleanAreas(BooleanOperation::Xor, land, cut);
    ASSERT_TRUE(areas.has_value());
    EXPECT_EQ(*areas,
              (std::vector<Rings>{
                  {{At(1, 3), At(12, 7), At(12, 9), At(3, 24)}, {At(11, 8), At(7, 18), At(13, 9)}},
                  {{At(12, 4), At(21, 8), At(15, 23), At(12, 9), At(14, 8), At(12, 7)}},
              }));
}

TEST(Clipper, LeavesOutASliverWithNoLandAroundIt) {
    // What is left of the first triangle is thinner than the grid, and rounding turns it round.
    const std::vector<Ring> land{{At(4, 0), At(3, 2), At(0, 6)}};
    const std::vector<Ring> cut{{At(1, 4), At(6, 2), At(4, 5)}};
    EXPECT_EQ(Boolean(BooleanOperation::Difference, land, cut), Rings{});
    EXPECT_EQ(BooleanAreas(BooleanOperation::Difference, land, cut), std::vector<Rings>{});
}

TEST(Clipper, ShrinksLandBesideASliverThatRoundingTurnedRound) {
    // The sliver of the test above lies lowest, north of the square. Were it kept, clockwise, the
    // offset would take every ring for turned round and grow the square's hole instead.
    const std::vector<Ring> land{{At(4, 0), At(3, 2), At(0, 6)},
                                 {At(0, -100), At(90, -100), At(90, -10), At(0, -10)}};
    const std::vector<Ring> cut{{At(1, 4), At(6, 2), At(4, 5)}};
    const std::optional<Rings> rest = Boolean(BooleanOperation::Difference, land, cut);
    ASSERT_TRUE(rest.has_value());
    EXPECT_EQ(rest, (Rings{{At(0, -100), At(90, -100), At(90, -10), At(0, -10)}}));
    EXPECT_EQ(OffsetRings(*rest, -1, OffsetJoin::Mitre),
              (Rings{{At(1, -99), At(89, -99), At(89, -11), At(1, -11)}}));
}

TEST(Clipper, CoversEverySquareOfRandomBoardsOnce) {
    constexpr int kSize = 12;
    // A turned board, so its sides aren't parallel to the grid. Its corners lie on the grid, so
    // nothing is rounded.
    const auto corner = [](int east, int north) {
        return At((30 * east) + (10 * north), (30 * north) - (10 * east));
    };
    int withHoles = 0;
    for (std::uint64_t board = 0; board < 200; ++board) {
        std::vector<bool> isLand(std::size_t{kSize} * kSize);
        std::vector<Ring> squares;
        for (std::size_t i = 0; i < isLand.size(); ++i) {
            isLand[i] = GeometryTestPoints::DrawWithin(board, i, 1, 10) <= 7;
            if (isLand[i]) {
                const int east = static_cast<int>(i) % kSize;
                const int north = static_cast<int>(i) / kSize;
                squares.push_back({corner(east, north), corner(east + 1, north),
                                   corner(east + 1, north + 1), corner(east, north + 1)});
            }
        }
        const std::optional<std::vector<Rings>> areas =
            BooleanAreas(BooleanOperation::Union, squares, {});
        ASSERT_TRUE(areas.has_value());
        withHoles += std::ranges::any_of(*areas, [](const Rings& a) { return a.size() > 1; });
        for (std::size_t i = 0; i < isLand.size(); ++i) {
            const int east = static_cast<int>(i) % kSize;
            const int north = static_cast<int>(i) / kSize;
            ASSERT_EQ(CountAround(*areas, corner(east, north), corner(east + 1, north + 1)),
                      isLand[i] ? 1 : 0)
                << "board " << board << ", square " << east << ", " << north;
        }
    }
    EXPECT_GT(withHoles, 150);
}

TEST(Clipper, BooleanAndBooleanAreasKeepTheSameRings) {
    // Small triangles on a coarse grid, where rounding leaves slivers of every shape.
    for (std::uint64_t seed = 0; seed < 2000; ++seed) {
        std::vector<Ring> land;
        std::vector<Ring> cut;
        for (std::uint64_t i = 0; i < 6; ++i) {
            Ring triangle = GeometryTestPoints::HashedPoints((seed * 6) + i, 3, 0, 30);
            if (TwiceSignedArea(triangle).Sign() < 0) {
                std::ranges::reverse(triangle);
            }
            (i % 2 == 0 ? land : cut).push_back(triangle);
        }
        const std::optional<Rings> rings = Boolean(BooleanOperation::Xor, land, cut);
        const std::optional<std::vector<Rings>> areas =
            BooleanAreas(BooleanOperation::Xor, land, cut);
        ASSERT_TRUE(rings.has_value() && areas.has_value());
        Rings together;
        for (const Rings& area : *areas) {
            together.insert(together.end(), area.begin(), area.end());
        }
        MakeCanonical(together);
        ASSERT_EQ(*rings, together) << "seed " << seed;
    }
}

TEST(Clipper, MakeCanonicalIsATotalOrder) {
    Rings rings{
        // Repeated points go, and a ring left with two points goes.
        {At(4, 4), At(4, 4), At(6, 4), At(6, 4)},
        // Two triangles touching at their lowest point, (0, 0): the ring starts at the visit
        // whose next point, (4, 2), runs lower than (-2, 4).
        {At(-2, 4), At(-4, 2), At(0, 0), At(4, 2), At(2, 4), At(0, 0)},
        // The first point repeated at the end goes.
        {At(1, 0), At(2, 0), At(1, 1), At(1, 0)},
    };
    MakeCanonical(rings);
    EXPECT_EQ(rings, (Rings{{At(0, 0), At(4, 2), At(2, 4), At(0, 0), At(-2, 4), At(-4, 2)},
                            {At(1, 0), At(2, 0), At(1, 1)}}));
}

TEST(Clipper, MakeCanonicalAreaKeepsTheOuterRingFirst) {
    // No ring starts at its lowest point, and the holes come out of order.
    Rings area{
        {At(10, 10), At(0, 10), At(0, 2), At(10, 2)},
        {At(4, 7), At(6, 7), At(6, 5), At(4, 5)},
        {At(3, 4), At(3, 3), At(2, 3), At(2, 4)},
    };
    MakeCanonicalArea(area);
    EXPECT_EQ(area, (Rings{{At(0, 2), At(10, 2), At(10, 10), At(0, 10)},
                           {At(2, 3), At(2, 4), At(3, 4), At(3, 3)},
                           {At(4, 5), At(4, 7), At(6, 7), At(6, 5)}}));

    // When the outer ring goes, so do its holes.
    Rings degenerate{{At(0, 0), At(0, 0), At(5, 0)}, {At(1, 1), At(1, 2), At(2, 2)}};
    MakeCanonicalArea(degenerate);
    EXPECT_EQ(degenerate, Rings{});
}

TEST(Clipper, TidyAreaDropsStraightPointsAndKeepsTheAreaCanonical) {
    // The outer ring's lowest point, (0, 0), lies straight between its neighbours, and the hole has
    // a straight point at (5, 4).
    Rings area{
        {At(0, 0), At(10, 0), At(10, 10), At(-10, 10), At(-10, 0)},
        {At(4, 4), At(4, 6), At(6, 6), At(6, 4), At(5, 4)},
    };
    TidyArea(area);
    EXPECT_EQ(area, (Rings{{At(-10, 0), At(10, 0), At(10, 10), At(-10, 10)},
                           {At(4, 4), At(4, 6), At(6, 6), At(6, 4)}}));

    // When the outer ring has nothing left but straight points, the area goes.
    Rings flat{{At(0, 0), At(5, 0), At(10, 0)}, {At(1, 1), At(1, 2), At(2, 2)}};
    TidyArea(flat);
    EXPECT_EQ(flat, Rings{});
}

TEST(Clipper, OffsetsWithMitreSquareAndBevelJoins) {
    const std::vector<Ring> square{{At(0, 0), At(100, 0), At(100, 100), At(0, 100)}};
    EXPECT_EQ(OffsetRings(square, 10, OffsetJoin::Mitre),
              (Rings{{At(-10, -10), At(110, -10), At(110, 110), At(-10, 110)}}));
    EXPECT_EQ(OffsetRings(square, -10, OffsetJoin::Mitre),
              (Rings{{At(10, 10), At(90, 10), At(90, 90), At(10, 90)}}));
    for (const OffsetJoin join : {OffsetJoin::Square, OffsetJoin::Bevel}) {
        const std::optional<Rings> grown = OffsetRings(square, 10, join);
        ASSERT_TRUE(grown.has_value());
        ASSERT_EQ(grown->size(), 1U);
        // Each corner is cut off, so the ring has eight corners, and its sides stay put.
        EXPECT_EQ(grown->front().size(), 8U);
        for (const GridPoint& corner : grown->front()) {
            EXPECT_GE(corner.mEast, -10);
            EXPECT_LE(corner.mEast, 110);
            EXPECT_GE(corner.mNorth, -10);
            EXPECT_LE(corner.mNorth, 110);
        }
    }
}

TEST(Clipper, WidensAPathWithButtAndSquareCaps) {
    const std::vector<Path> street{{At(0, 0), At(100, 0)}};
    EXPECT_EQ(WidenPaths(street, 10, OffsetJoin::Mitre, PathCap::Butt),
              (Rings{{At(0, -10), At(100, -10), At(100, 10), At(0, 10)}}));
    EXPECT_EQ(WidenPaths(street, 10, OffsetJoin::Mitre, PathCap::Square),
              (Rings{{At(-10, -10), At(110, -10), At(110, 10), At(-10, 10)}}));
}

TEST(Clipper, PassesAResultThrough) {
    const Rings rings{{At(0, 0), At(1, 0), At(0, 1)}};
    EXPECT_EQ(CallClipper([&]() -> std::optional<Rings> { return rings; }), rings);
}

// Memory that runs out is no bug of ours, so the caller can report it (#377). Any other exception
// still is, as the tests below show.
TEST(Clipper, LetsStdBadAllocThrough) {
    const auto noMemory = []() -> std::optional<Rings> {
        throw std::bad_alloc();
    };
    EXPECT_THROW(static_cast<void>(CallClipper(noMemory)), std::bad_alloc);
}

#if CITY_GRAMMAR_ASSERTIONS

TEST(ClipperDeathTest, AThrowFailsTheAssertion) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    const auto throwing = []() -> std::optional<Rings> {
        throw std::runtime_error("Clipper2");
    };
    EXPECT_DEATH(static_cast<void>(CallClipper(throwing)), "Clipper2 threw or failed");
    const auto failing = []() -> std::optional<Rings> {
        return std::nullopt;
    };
    EXPECT_DEATH(static_cast<void>(CallClipper(failing)), "Clipper2 threw or failed");
}

#else

TEST(Clipper, AThrowReturnsNothing) {
    const auto throwing = []() -> std::optional<Rings> {
        throw std::runtime_error("Clipper2");
    };
    EXPECT_FALSE(CallClipper(throwing).has_value());
    const auto failing = []() -> std::optional<Rings> {
        return std::nullopt;
    };
    EXPECT_FALSE(CallClipper(failing).has_value());
}

#endif
