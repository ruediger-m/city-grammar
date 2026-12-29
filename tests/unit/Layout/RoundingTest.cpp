#include "Layout/Rounding.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/LayoutCheck.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>

using CityGrammar::Detail::CutRoundingLoops;
using CityGrammar::Detail::FindDefect;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::IsRounding;
using CityGrammar::Detail::kRoundingGu;
using CityGrammar::Detail::MakeCanonical;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;

namespace {

// A square of 10 m with a loop 2 grid units across at its north-east corner, which the ring
// passes twice, as Clipper2 can leave one where land touches itself after rounding.
Ring SquareWithRoundingLoop() {
    const std::int64_t sideGu = MetresToGu(10.0);
    return {GridPoint{0, 0},
            GridPoint{sideGu, 0},
            GridPoint{sideGu, sideGu},
            GridPoint{sideGu + 2, sideGu},
            GridPoint{sideGu + 2, sideGu + 2},
            GridPoint{sideGu, sideGu},
            GridPoint{0, sideGu}};
}

// The square of 10 m without the loop.
Ring Square() {
    const std::int64_t sideGu = MetresToGu(10.0);
    return {GridPoint{0, 0}, GridPoint{sideGu, 0}, GridPoint{sideGu, sideGu}, GridPoint{0, sideGu}};
}

} // namespace

TEST(Rounding, CutsOffALoopThatRoundingExplains) {
    Ring ring = SquareWithRoundingLoop();
    CutRoundingLoops(ring);
    EXPECT_EQ(ring, Square());
}

// Where the ring starts inside the small loop, the points from the repeated one to its next visit
// are the larger loop, and the small loop is still the one that goes.
TEST(Rounding, CutsOffTheSmallerLoopWhereverTheRingStarts) {
    Ring ring = SquareWithRoundingLoop();
    std::ranges::rotate(ring, ring.begin() + 3);
    CutRoundingLoops(ring);
    Rings area = {ring};
    MakeCanonical(area);
    EXPECT_EQ(area, Rings{Square()});
}

// A loop 2 grid units across that runs clockwise, twisted against the ring, is rounding too.
TEST(Rounding, CutsOffATwistedLoopThatRoundingExplains) {
    const std::int64_t sideGu = MetresToGu(10.0);
    Ring ring = {GridPoint{0, 0},
                 GridPoint{sideGu, 0},
                 GridPoint{sideGu, sideGu},
                 GridPoint{sideGu, sideGu + 2},
                 GridPoint{sideGu + 2, sideGu + 2},
                 GridPoint{sideGu, sideGu},
                 GridPoint{0, sideGu}};
    CutRoundingLoops(ring);
    EXPECT_EQ(ring, Square());
}

// Rounding can move a corner across an edge near it. The ring then crosses itself, but passes no
// point twice: here its last edge crosses the one along y = 2.
TEST(Rounding, CutsOffARoundingLoopWhereEdgesCross) {
    const std::int64_t sideGu = MetresToGu(10.0);
    Ring ring = {GridPoint{0, 0}, GridPoint{-2, 2}, GridPoint{sideGu, 2}, GridPoint{sideGu, sideGu},
                 GridPoint{0, sideGu}};
    CutRoundingLoops(ring);
    EXPECT_EQ(ring, (Ring{GridPoint{0, 2}, GridPoint{sideGu, 2}, GridPoint{sideGu, sideGu},
                          GridPoint{0, sideGu}}));
}

// Rounding can also move a corner onto an edge: here (0, 2) onto the last one.
TEST(Rounding, CutsOffARoundingLoopWhereACornerTouchesAnEdge) {
    const std::int64_t sideGu = MetresToGu(10.0);
    Ring ring = {GridPoint{0, 0},      GridPoint{-2, 1},          GridPoint{0, 2},
                 GridPoint{sideGu, 0}, GridPoint{sideGu, sideGu}, GridPoint{0, sideGu}};
    CutRoundingLoops(ring);
    Rings area = {ring};
    MakeCanonical(area);
    EXPECT_EQ(area, (Rings{{GridPoint{sideGu, 0}, GridPoint{sideGu, sideGu}, GridPoint{0, sideGu},
                            GridPoint{0, 2}}}));
}

// The outline of a building in an inner city, 316 m2, whose last edge crosses its first corner by
// less than a grid unit. It was left out as a whole before such a loop was cut off.
TEST(Rounding, KeepsABuildingWhoseEdgesCrossByLessThanAGridUnit) {
    Ring ring = {GridPoint{0, 0},          GridPoint{0, 2},           GridPoint{19'470, 4'212},
                 GridPoint{24'875, 5'380}, GridPoint{21'968, 18'822}, GridPoint{21'076, 19'227},
                 GridPoint{1'432, 14'979}};
    ASSERT_TRUE(FindDefect(ring).has_value());
    CutRoundingLoops(ring);
    EXPECT_FALSE(FindDefect(ring).has_value());
    EXPECT_EQ(ring.size(), 6U);
    EXPECT_NEAR(TwiceAreaToSquareMetres(TwiceSignedArea(ring)), 316.5, 0.1);
}

// Two triangles whose edges cross: each is more than rounding, so the ring stays as it is.
TEST(Rounding, KeepsEdgesThatCrossByMoreThanRounding) {
    const std::int64_t sideGu = MetresToGu(10.0);
    const Ring bowTie = {GridPoint{0, 0}, GridPoint{sideGu, sideGu}, GridPoint{sideGu, 0},
                         GridPoint{0, sideGu}};
    Ring ring = bowTie;
    CutRoundingLoops(ring);
    EXPECT_EQ(ring, bowTie);
}

// Two squares of 10 m that touch at a corner: neither loop is rounding, so the ring stays as it
// is, and a building of that shape is left out because its outline isn't simple.
TEST(Rounding, KeepsALoopThatIsMoreThanRounding) {
    const std::int64_t sideGu = MetresToGu(10.0);
    const Ring figureEight = {GridPoint{0, 0},
                              GridPoint{sideGu, 0},
                              GridPoint{sideGu, sideGu},
                              GridPoint{2 * sideGu, sideGu},
                              GridPoint{2 * sideGu, 2 * sideGu},
                              GridPoint{sideGu, 2 * sideGu},
                              GridPoint{sideGu, sideGu},
                              GridPoint{0, sideGu}};
    Ring ring = figureEight;
    CutRoundingLoops(ring);
    EXPECT_EQ(ring, figureEight);
}

TEST(Rounding, TellsAStripNoWiderThanTwiceTheRoundingFromOneWider) {
    const std::int64_t lengthGu = MetresToGu(10.0);
    const auto strip = [lengthGu](std::int64_t widthGu) {
        return Rings{{GridPoint{0, 0}, GridPoint{lengthGu, 0}, GridPoint{lengthGu, widthGu},
                      GridPoint{0, widthGu}}};
    };
    EXPECT_TRUE(IsRounding(Rings{}));
    EXPECT_TRUE(IsRounding(strip(2 * kRoundingGu)));
    EXPECT_FALSE(IsRounding(strip((2 * kRoundingGu) + 1)));
}
