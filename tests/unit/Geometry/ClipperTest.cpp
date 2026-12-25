#include "Geometry/Clipper.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Rings.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <vector>

using CityGrammar::Detail::Boolean;
using CityGrammar::Detail::BooleanAreas;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::CallClipper;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::MakeCanonical;
using CityGrammar::Detail::MakeCanonicalArea;
using CityGrammar::Detail::OffsetJoin;
using CityGrammar::Detail::OffsetRings;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PathCap;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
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
