#include "Layout/Rounding.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/LayoutCheck.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <vector>

using CityGrammar::Detail::CutRoundingLoops;
using CityGrammar::Detail::FindDefect;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::IsRounding;
using CityGrammar::Detail::kRoundingGu;
using CityGrammar::Detail::MakeCanonical;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::PartsWhereItMeetsItself;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using CityGrammar::Detail::WithinRounding;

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

// The parts of `ring`, each in canonical form, sorted.
std::vector<Rings> SortedParts(const Ring& ring) {
    std::vector<Rings> parts;
    for (const Ring& part : PartsWhereItMeetsItself(ring)) {
        EXPECT_FALSE(FindDefect(part).has_value());
        Rings area = {part};
        MakeCanonical(area);
        parts.push_back(area);
    }
    std::ranges::sort(parts);
    return parts;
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

// The outline of a Lot of 110 m2 with a corner that only touches another edge, half a square grid
// unit off it. A union of the ring leaves it as it is.
TEST(Rounding, CutsOffARoundingLoopThatAUnionLeaves) {
    Ring ring = {
        GridPoint{328'999, 247'468}, GridPoint{330'157, 265'837}, GridPoint{323'820, 259'586},
        GridPoint{323'818, 259'586}, GridPoint{323'817, 259'585}, GridPoint{323'819, 259'586},
        GridPoint{321'132, 256'936}, GridPoint{321'130, 256'934}, GridPoint{320'568, 248'000}};
    ASSERT_TRUE(FindDefect(ring).has_value());
    CutRoundingLoops(ring);
    EXPECT_FALSE(FindDefect(ring).has_value());
    EXPECT_NEAR(TwiceAreaToSquareMetres(TwiceSignedArea(ring)), 110.2, 0.1);
}

// The triangle's side has a tip a grid unit across, where the edges still cross once a union has
// rounded their crossing to the grid.
TEST(Rounding, CutsOffARoundingLoopWhereTheRoundedCrossingCrossesAgain) {
    Ring ring = {GridPoint{9'636, -15},   GridPoint{4'799, 2'862}, GridPoint{4'800, 2'861},
                 GridPoint{4'801, 2'860}, GridPoint{103, 8'476},   GridPoint{0, 0}};
    ASSERT_TRUE(FindDefect(ring).has_value());
    CutRoundingLoops(ring);
    EXPECT_FALSE(FindDefect(ring).has_value());
    EXPECT_NEAR(TwiceAreaToSquareMetres(TwiceSignedArea(ring)), 32.44, 0.01);
}

// A loop 5 grid units across is more than rounding, so its corners stay.
TEST(Rounding, DropsNoCornerOfALoopThatIsMoreThanRounding) {
    const Ring looped = {GridPoint{0, 0},         GridPoint{9'426, 460},   GridPoint{4'946, 2'755},
                         GridPoint{4'947, 2'758}, GridPoint{4'952, 2'758}, GridPoint{4'952, 2'754},
                         GridPoint{4'947, 2'753}, GridPoint{276, 8'703}};
    Ring ring = looped;
    CutRoundingLoops(ring);
    EXPECT_TRUE(FindDefect(ring).has_value());
    EXPECT_EQ(ring, looped);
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

// Land falls apart where it hangs together by one point only: where a corner touches an edge, where
// the ring passes a point twice, and where two edges cross.
TEST(Rounding, TakesARingApartWhereItMeetsItself) {
    const std::int64_t sideGu = MetresToGu(10.0);
    const auto square = [sideGu](std::int64_t east, std::int64_t north) {
        return Rings{{GridPoint{east, north}, GridPoint{east + sideGu, north},
                      GridPoint{east + sideGu, north + sideGu}, GridPoint{east, north + sideGu}}};
    };
    // A triangle over the square, whose tip touches the middle of the edge that both share.
    const Ring tongue = {
        GridPoint{0, 0},          GridPoint{sideGu, 0},      GridPoint{sideGu, 2 * sideGu},
        GridPoint{0, 2 * sideGu}, GridPoint{sideGu, sideGu}, GridPoint{0, sideGu}};
    const std::vector<Rings> apart = {
        square(0, 0), Rings{{GridPoint{sideGu, sideGu}, GridPoint{sideGu, 2 * sideGu},
                             GridPoint{0, 2 * sideGu}}}};
    EXPECT_EQ(SortedParts(tongue), apart);

    // Two squares that touch at a corner, which the ring passes twice.
    const Ring twice = {GridPoint{0, 0},
                        GridPoint{sideGu, 0},
                        GridPoint{sideGu, sideGu},
                        GridPoint{2 * sideGu, sideGu},
                        GridPoint{2 * sideGu, 2 * sideGu},
                        GridPoint{sideGu, 2 * sideGu},
                        GridPoint{sideGu, sideGu},
                        GridPoint{0, sideGu}};
    EXPECT_EQ(SortedParts(twice), (std::vector<Rings>{square(0, 0), square(sideGu, sideGu)}));

    // A bow tie: of its two loops, the one that runs clockwise is left out.
    const Ring crossing = {GridPoint{0, 0}, GridPoint{2 * sideGu, 2 * sideGu},
                           GridPoint{2 * sideGu, 0}, GridPoint{0, 2 * sideGu}};
    EXPECT_EQ(SortedParts(crossing).size(), 1U);

    // A simple ring is its only part.
    EXPECT_EQ(SortedParts(Square()), (std::vector<Rings>{square(0, 0)}));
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

TEST(Rounding, TellsTwoPointsThatRoundingLeftFromTwoFurtherApart) {
    const GridPoint point{MetresToGu(10.0), MetresToGu(-20.0)};
    const auto moved = [&point](std::int64_t east, std::int64_t north) {
        return GridPoint{point.mEast + east, point.mNorth + north};
    };
    EXPECT_TRUE(WithinRounding(point, point));
    EXPECT_TRUE(WithinRounding(point, moved(kRoundingGu, -kRoundingGu)));
    EXPECT_FALSE(WithinRounding(point, moved(kRoundingGu + 1, 0)));
    EXPECT_FALSE(WithinRounding(point, moved(0, -kRoundingGu - 1)));
}
