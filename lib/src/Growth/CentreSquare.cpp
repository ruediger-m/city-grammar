#include "Growth/CentreSquare.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/CentreForms.hpp"
#include "Growth/Directions.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The first Phase, whose Centre this is.
constexpr std::size_t kFirstPhase = 0;

} // namespace

CentreSquareSketch SketchCentreSquare(std::uint64_t seed, const GridPoint& centre) {
    const bool five = RollOf(seed, kFirstPhase, GrowthRoll::CentreStreetCount) >= 0.5;
    const std::size_t count = five ? 5 : 4;
    const double sqrt5 = std::sqrt(5.0);
    // A quarter turn, or a fifth of one round the circle, and the tangent of a quarter of it.
    const Direction step = five ? Direction{.mEast = (sqrt5 - 1.0) / 4.0,
                                            .mNorth = std::sqrt(10.0 + (2.0 * sqrt5)) / 4.0}
                                : Direction{.mEast = 0.0, .mNorth = 1.0};
    const double mostTurn = five ? std::sqrt(1.0 - (2.0 / sqrt5)) : std::sqrt(2.0) - 1.0;
    CentreSquareSketch sketch;
    Direction even = PickDirection(RollOf(seed, kFirstPhase, GrowthRoll::CentreStreetsDirection),
                                   kDirectionsRoundCircle);
    for (std::size_t street = 0; street < count; ++street) {
        const double roll = RollOf(seed, kFirstPhase, GrowthRoll::CentreStreetTurn, street);
        sketch.mStreets.push_back(Turn(even, ((2.0 * roll) - 1.0) * mostTurn));
        even = Rotate(even, step);
    }
    const Direction along = sketch.mStreets.front();
    const Direction across = LeftOf(along);
    const PointM middle = ToMetres(centre);
    const double halfM = kCentreSquareSideM / 2.0;
    Ring square;
    for (const auto& [alongSign, acrossSign] :
         {std::pair{1.0, 1.0}, std::pair{-1.0, 1.0}, std::pair{-1.0, -1.0}, std::pair{1.0, -1.0}}) {
        square.push_back(
            ToGrid(Moved(Moved(middle, along, alongSign * halfM), across, acrossSign * halfM)));
    }
    Rings rings{square};
    MakeCanonical(rings);
    sketch.mSquare = rings.front();
    return sketch;
}

} // namespace CityGrammar::Detail
