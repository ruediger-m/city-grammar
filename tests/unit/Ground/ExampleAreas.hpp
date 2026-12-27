#pragma once

#include "Geometry/Grid.hpp"
#include "unit/Geometry/GeometryTestPoints.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// Flat areas the ticket names, which the tests check and the OBJ tool writes side by side. Each is
// measured from the Settlement's origin, near it.
namespace ExampleAreas {

using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::kGridUnitsPerMetre;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;

/// A grid point at metres east and north.
inline GridPoint AtM(double eastM, double northM) {
    return {.mEast = static_cast<std::int64_t>(eastM * kGridUnitsPerMetre),
            .mNorth = static_cast<std::int64_t>(northM * kGridUnitsPerMetre)};
}

/// A square counter-clockwise from its south-west corner, or clockwise for a hole.
inline Ring Square(double westM, double southM, double sideM, bool hole = false) {
    Ring ring{AtM(westM, southM), AtM(westM + sideM, southM), AtM(westM + sideM, southM + sideM),
              AtM(westM, southM + sideM)};
    if (hole) {
        ring = {ring[0], ring[3], ring[2], ring[1]};
    }
    return ring;
}

/// A square of 10 x 10 m with a square hole of 4 x 4 m in its middle.
inline Rings SquareWithHole() {
    return {Square(0.0, 0.0, 10.0), Square(3.0, 3.0, 4.0, true)};
}

/// A square of 30 x 30 m with 5 x 5 square holes of 2 x 2 m.
inline Rings ManyHoles() {
    Rings area{Square(0.0, 0.0, 30.0)};
    for (int i = 0; i < 5; ++i) {
        for (int j = 0; j < 5; ++j) {
            area.push_back(Square(3.0 + (5.0 * i), 3.0 + (5.0 * j), 2.0, true));
        }
    }
    return area;
}

/// A square of 20 x 20 m with a triangular hole whose corner lies on the middle of its west side,
/// which is a point of the outer ring too.
inline Rings HoleTouchingTheOuterRing() {
    return {{AtM(0.0, 0.0), AtM(20.0, 0.0), AtM(20.0, 20.0), AtM(0.0, 20.0), AtM(0.0, 10.0)},
            {AtM(0.0, 10.0), AtM(6.0, 16.0), AtM(6.0, 4.0)}};
}

/// Two squares of 10 x 10 m in one outer ring, which touches itself where their corners meet.
inline Rings OuterRingTouchingItself() {
    return {{AtM(0.0, 0.0), AtM(10.0, 0.0), AtM(10.0, 10.0), AtM(20.0, 10.0), AtM(20.0, 20.0),
             AtM(10.0, 20.0), AtM(10.0, 10.0), AtM(0.0, 10.0)}};
}

/// An L of 12 x 12 m, 4 m wide, with extra points in the middle of each straight side.
inline Rings PointsOnStraightSides() {
    return {{AtM(0.0, 0.0), AtM(3.0, 0.0), AtM(6.0, 0.0), AtM(12.0, 0.0), AtM(12.0, 2.0),
             AtM(12.0, 4.0), AtM(8.0, 4.0), AtM(4.0, 4.0), AtM(4.0, 8.0), AtM(4.0, 12.0),
             AtM(2.0, 12.0), AtM(0.0, 12.0), AtM(0.0, 5.0)}};
}

/// A ring of `count` points, at least 8 and a multiple of 4: a comb of teeth 0.25 m wide, 10 m long
/// and 1 m apart, on a back 1 m wide. Every tooth adds 4 points.
inline Rings Comb(int count) {
    Ring ring;
    const int teeth = (count - 4) / 4;
    for (int i = 0; i < teeth; ++i) {
        ring.push_back(AtM(i * 1.0, 1.0));
        ring.push_back(AtM(i * 1.0, 11.0));
        ring.push_back(AtM((i * 1.0) + 0.25, 11.0));
        ring.push_back(AtM((i * 1.0) + 0.25, 1.0));
    }
    ring.push_back(AtM(teeth * 1.0, 1.0));
    ring.push_back(AtM(teeth * 1.0, 0.0));
    ring.push_back(AtM(-1.0, 0.0));
    ring.push_back(AtM(-1.0, 1.0));
    // Along the teeth to the east and back along the bottom runs clockwise.
    return {Ring(ring.rbegin(), ring.rend())};
}

/// A ring of `count` points, a multiple of 4: a square of 100 m whose sides are jagged, each point
/// set in by a random amount of up to 2 m, which it takes from the hash of `seed`. The first and
/// last 10 m of each side stay straight, so that the sides don't cross at the corners.
inline Rings Jagged(int count, std::uint64_t seed = 1) {
    const int perSide = count / 4;
    const std::int64_t sideGu = 100 * kGridUnitsPerMetre;
    Ring ring;
    for (int side = 0; side < 4; ++side) {
        for (int i = 0; i < perSide; ++i) {
            const std::int64_t along = sideGu * i / perSide;
            const std::int64_t in =
                i < perSide / 10 || i > perSide - (perSide / 10)
                    ? 0
                    : GeometryTestPoints::DrawWithin(
                          seed, static_cast<std::uint64_t>((side * perSide) + i), 0,
                          2 * kGridUnitsPerMetre);
            // Counter-clockwise: east along the south side, north along the east side, and so on.
            const GridPoint points[] = {{.mEast = along, .mNorth = in},
                                        {.mEast = sideGu - in, .mNorth = along},
                                        {.mEast = sideGu - along, .mNorth = sideGu - in},
                                        {.mEast = in, .mNorth = sideGu - along}};
            ring.push_back(points[side]);
        }
    }
    return {ring};
}

/// A square of `side` x `side` holes of 1 x 1 m, 2 m apart, in a square ring around them.
inline Rings Holes(int side) {
    Rings area{Square(0.0, 0.0, (2.0 * side) + 1.0)};
    for (int i = 0; i < side; ++i) {
        for (int j = 0; j < side; ++j) {
            area.push_back(Square(1.0 + (2.0 * i), 1.0 + (2.0 * j), 1.0, true));
        }
    }
    return area;
}

/// The areas, with their names, for the OBJ tool.
inline std::vector<std::pair<std::string, Rings>> All() {
    return {{"square with a hole", SquareWithHole()},
            {"many holes", ManyHoles()},
            {"hole touching the outer ring", HoleTouchingTheOuterRing()},
            {"outer ring touching itself", OuterRingTouchingItself()},
            {"points on straight sides", PointsOnStraightSides()},
            {"comb", Comb(400)},
            {"jagged", Jagged(400)},
            {"holes", Holes(10)}};
}

} // namespace ExampleAreas
