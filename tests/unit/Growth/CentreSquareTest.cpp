#include "Growth/CentreSquare.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/Directions.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

// The Centre of a first Phase that grows as a later one: four or five Main Streets spread evenly
// and turned a little, and the square of 80 m round the Centre, lined up with the first of them.

using CityGrammar::Detail::CentreSquareSketch;
using CityGrammar::Detail::Cross;
using CityGrammar::Detail::Direction;
using CityGrammar::Detail::DirectionFrom;
using CityGrammar::Detail::DistanceBetweenM;
using CityGrammar::Detail::Dot;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::kCentreSquareSideM;
using CityGrammar::Detail::Locate;
using CityGrammar::Detail::RingSide;
using CityGrammar::Detail::SketchCentreSquare;
using CityGrammar::Detail::ToMetres;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;

namespace {

constexpr std::uint64_t kSeeds = 200;

// How far a side of the square may differ from 80 m by rounding its corners to the grid, in metres.
constexpr double kRoundingM = 0.002;

} // namespace

TEST(CentreSquare, HasFourOrFiveMainStreetsAsTheSeedDecides) {
    std::size_t four = 0;
    std::size_t five = 0;
    for (std::uint64_t seed = 1; seed <= kSeeds; ++seed) {
        const std::size_t count = SketchCentreSquare(seed, {}).mStreets.size();
        four += count == 4 ? 1U : 0U;
        five += count == 5 ? 1U : 0U;
    }
    EXPECT_EQ(four + five, kSeeds);
    EXPECT_GT(four, kSeeds / 4);
    EXPECT_GT(five, kSeeds / 4);
}

TEST(CentreSquare, SpreadsTheMainStreetsEvenlyAndTurnsEachByUpToAQuarterOfTheGap) {
    // Two neighbours lie between half a gap and one and a half gaps apart, counter-clockwise: the
    // cosines of 45 and 135 degrees for four, of 36 and 108 degrees for five.
    const double sqrt5 = std::sqrt(5.0);
    std::size_t nearHalf = 0;
    for (std::uint64_t seed = 1; seed <= kSeeds; ++seed) {
        const CentreSquareSketch sketch = SketchCentreSquare(seed, {.mEast = 5000, .mNorth = -300});
        const std::size_t count = sketch.mStreets.size();
        const double halfGapCos = count == 4 ? std::sqrt(0.5) : (1.0 + sqrt5) / 4.0;
        const double gapAndHalfCos = count == 4 ? -std::sqrt(0.5) : (1.0 - sqrt5) / 4.0;
        for (std::size_t i = 0; i < count; ++i) {
            const Direction& a = sketch.mStreets[i];
            const Direction& b = sketch.mStreets[(i + 1) % count];
            EXPECT_NEAR(Dot(a, a), 1.0, 1e-12);
            EXPECT_GT(Cross(a, b), 0.0) << "seed " << seed << ", street " << i;
            EXPECT_LE(Dot(a, b), halfGapCos + 1e-12) << "seed " << seed << ", street " << i;
            EXPECT_GE(Dot(a, b), gapAndHalfCos - 1e-12) << "seed " << seed << ", street " << i;
            // Turns of a quarter each way come near half a gap.
            nearHalf += Dot(a, b) > halfGapCos - 0.05 ? 1U : 0U;
        }
    }
    EXPECT_GT(nearHalf, 0U);
}

TEST(CentreSquare, IsASquareOf80MRoundTheCentreLinedUpWithTheFirstMainStreet) {
    for (std::uint64_t seed = 1; seed <= kSeeds; ++seed) {
        const GridPoint centre{.mEast = 123'456, .mNorth = -98'765};
        const CentreSquareSketch sketch = SketchCentreSquare(seed, centre);
        ASSERT_EQ(sketch.mSquare.size(), 4U) << seed;
        EXPECT_GT(TwiceAreaToSquareMetres(TwiceSignedArea(sketch.mSquare)), 0.0) << seed;
        EXPECT_EQ(Locate(sketch.mSquare, centre), RingSide::Inside) << seed;
        const Direction& first = sketch.mStreets.front();
        for (std::size_t i = 0; i < 4; ++i) {
            const auto from = ToMetres(sketch.mSquare[i]);
            const auto to = ToMetres(sketch.mSquare[(i + 1) % 4]);
            EXPECT_NEAR(DistanceBetweenM(from, to), kCentreSquareSideM, kRoundingM) << seed;
            EXPECT_NEAR(DistanceBetweenM(from, ToMetres(centre)),
                        kCentreSquareSideM * std::sqrt(0.5), kRoundingM)
                << seed;
            const Direction side = DirectionFrom(from, to);
            EXPECT_LT(std::min(std::abs(Dot(side, first)), std::abs(Cross(side, first))), 1e-4)
                << seed;
        }
    }
}

TEST(CentreSquare, IsTheSameForTheSameSeed) {
    const CentreSquareSketch a = SketchCentreSquare(7, {});
    const CentreSquareSketch b = SketchCentreSquare(7, {});
    ASSERT_EQ(a.mStreets.size(), b.mStreets.size());
    for (std::size_t i = 0; i < a.mStreets.size(); ++i) {
        EXPECT_EQ(a.mStreets[i].mEast, b.mStreets[i].mEast);
        EXPECT_EQ(a.mStreets[i].mNorth, b.mStreets[i].mNorth);
    }
    EXPECT_EQ(a.mSquare, b.mSquare);
}
