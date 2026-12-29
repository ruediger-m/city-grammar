#include "Growth/Directions.hpp"

#include "Geometry/Grid.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>

using CityGrammar::Detail::Cross;
using CityGrammar::Detail::Direction;
using CityGrammar::Detail::DirectionFrom;
using CityGrammar::Detail::DirectionRoundCircle;
using CityGrammar::Detail::Dot;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::kDirectionsRoundCircle;
using CityGrammar::Detail::LeftOf;
using CityGrammar::Detail::NearestOnSegment;
using CityGrammar::Detail::Normalised;
using CityGrammar::Detail::PickDirection;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::Rotate;
using CityGrammar::Detail::ToGrid;
using CityGrammar::Detail::ToMetres;
using CityGrammar::Detail::Turn;
using CityGrammar::Detail::TurnCounterClockwise;

TEST(Directions, RoundTheCircleComeEvery15DegreesWithLength1) {
    EXPECT_EQ(DirectionRoundCircle(0).mEast, 1.0);
    EXPECT_EQ(DirectionRoundCircle(0).mNorth, 0.0);
    EXPECT_EQ(DirectionRoundCircle(6).mEast, 0.0);
    EXPECT_EQ(DirectionRoundCircle(6).mNorth, 1.0);
    EXPECT_EQ(DirectionRoundCircle(12).mEast, -1.0);
    EXPECT_EQ(DirectionRoundCircle(2).mNorth, 0.5);
    EXPECT_DOUBLE_EQ(DirectionRoundCircle(2).mEast, std::sqrt(3.0) / 2.0);
    EXPECT_EQ(DirectionRoundCircle(kDirectionsRoundCircle + 5).mEast,
              DirectionRoundCircle(5).mEast);
    for (std::size_t step = 0; step < kDirectionsRoundCircle; ++step) {
        const Direction direction = DirectionRoundCircle(step);
        EXPECT_NEAR(Dot(direction, direction), 1.0, 1e-15) << step;
        // Each step turns 15 degrees, whose cosine is (√6 + √2) / 4.
        EXPECT_NEAR(Dot(direction, DirectionRoundCircle(step + 1)),
                    (std::sqrt(6.0) + std::sqrt(2.0)) / 4.0, 1e-15)
            << step;
        EXPECT_GT(Cross(direction, DirectionRoundCircle(step + 1)), 0.0) << step;
    }
}

TEST(Directions, TurnByAddingAPartOfTheirLeftHandDirection) {
    const Direction east{};
    const Direction turned = Turn(east, 1.0);
    EXPECT_DOUBLE_EQ(turned.mEast, std::sqrt(0.5));
    EXPECT_DOUBLE_EQ(turned.mNorth, std::sqrt(0.5));
    EXPECT_LT(Turn(east, -0.2).mNorth, 0.0);
    EXPECT_EQ(LeftOf(east).mNorth, 1.0);
    const Direction rotated = Rotate(DirectionRoundCircle(1), DirectionRoundCircle(5));
    EXPECT_NEAR(rotated.mEast, 0.0, 1e-15);
    EXPECT_NEAR(rotated.mNorth, 1.0, 1e-15);
    EXPECT_EQ(Normalised(0.0, 0.0).mEast, 1.0);
}

TEST(Directions, CompareTheirTurnsCounterClockwiseWithoutAngles) {
    const Direction east{};
    EXPECT_EQ(TurnCounterClockwise(east, east), 0.0);
    EXPECT_EQ(TurnCounterClockwise(east, DirectionRoundCircle(6)), 1.0);
    EXPECT_EQ(TurnCounterClockwise(east, DirectionRoundCircle(12)), 2.0);
    EXPECT_EQ(TurnCounterClockwise(east, DirectionRoundCircle(18)), 3.0);
    for (std::size_t step = 1; step < kDirectionsRoundCircle; ++step) {
        EXPECT_LT(TurnCounterClockwise(east, DirectionRoundCircle(step - 1)),
                  TurnCounterClockwise(east, DirectionRoundCircle(step)))
            << step;
        // The same from any direction.
        const Direction from = DirectionRoundCircle(7);
        EXPECT_NEAR(TurnCounterClockwise(from, DirectionRoundCircle(7 + step)),
                    TurnCounterClockwise(east, DirectionRoundCircle(step)), 1e-12)
            << step;
    }
}

TEST(Directions, ArePickedWithinTheStepsAsked) {
    const Direction east{};
    EXPECT_EQ(PickDirection(0.0, 12).mEast, 1.0);
    std::size_t southern = 0;
    for (std::size_t i = 0; i < 1000; ++i) {
        const double roll = static_cast<double>(i) / 1000.0;
        // Half the circle, from east counter-clockwise to west.
        const Direction half = PickDirection(roll, 12);
        EXPECT_GE(half.mNorth, 0.0) << roll;
        EXPECT_LT(TurnCounterClockwise(east, half), 2.0) << roll;
        southern += PickDirection(roll, kDirectionsRoundCircle).mNorth < 0.0 ? 1U : 0U;
    }
    EXPECT_NEAR(static_cast<double>(southern), 500.0, 10.0);
}

TEST(Directions, LeadFromOnePointToAnother) {
    const Direction northEast =
        DirectionFrom({.mEastM = 1.0, .mNorthM = 2.0}, {.mEastM = 4.0, .mNorthM = 6.0});
    EXPECT_DOUBLE_EQ(northEast.mEast, 0.6);
    EXPECT_DOUBLE_EQ(northEast.mNorth, 0.8);
    const Direction same =
        DirectionFrom({.mEastM = 1.0, .mNorthM = 2.0}, {.mEastM = 1.0, .mNorthM = 2.0});
    EXPECT_EQ(same.mEast, 1.0);
    EXPECT_EQ(same.mNorth, 0.0);
}

TEST(Directions, PointsInMetresGoToTheGridAndBack) {
    const PointM point{.mEastM = 12.5, .mNorthM = -3.25};
    EXPECT_EQ(ToGrid(point), (GridPoint{.mEast = 12'800, .mNorth = -3'328}));
    EXPECT_EQ(ToMetres(ToGrid(point)).mEastM, 12.5);
    EXPECT_EQ(ToMetres(ToGrid(point)).mNorthM, -3.25);
}

TEST(Directions, FindTheNearestPointOfASegmentWithinItsEnds) {
    const PointM a{.mEastM = 0.0, .mNorthM = 0.0};
    const PointM b{.mEastM = 10.0, .mNorthM = 0.0};
    const PointM middle = NearestOnSegment({.mEastM = 4.0, .mNorthM = 3.0}, a, b);
    EXPECT_EQ(middle.mEastM, 4.0);
    EXPECT_EQ(middle.mNorthM, 0.0);
    const PointM beyond = NearestOnSegment({.mEastM = 14.0, .mNorthM = -2.0}, a, b);
    EXPECT_EQ(beyond.mEastM, 10.0);
    EXPECT_EQ(beyond.mNorthM, 0.0);
    const PointM before = NearestOnSegment({.mEastM = -1.0, .mNorthM = 5.0}, a, b);
    EXPECT_EQ(before.mEastM, 0.0);
    const PointM point = NearestOnSegment({.mEastM = 3.0, .mNorthM = 3.0}, b, b);
    EXPECT_EQ(point.mEastM, 10.0);
}
