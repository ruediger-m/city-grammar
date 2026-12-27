#include "Buildings/Gables.hpp"

#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Roofs/StraightSkeleton.hpp"
#include "unit/Roofs/SkeletonOutlines.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

using CityGrammar::Detail::CornersOf;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::EdgeSpeed;
using CityGrammar::Detail::GabledSpeeds;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::HippedSpeeds;
using CityGrammar::Detail::IsDeeperThan;
using CityGrammar::Detail::kGridUnitsPerMetre;
using CityGrammar::Detail::kShortestRoundedEdgeGu;
using CityGrammar::Detail::Ridge;
using CityGrammar::Detail::RidgeOf;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::SidesAlongLines;
using SkeletonOutlines::At;
using SkeletonOutlines::Rectangle;

// Tests of the ridge, the depth and the gables: which way the ridge runs, and the thresholds of
// the rules, each on both sides of its edge.

namespace {

constexpr EdgeSide kStreet = EdgeSide::Street;
constexpr EdgeSide kShared = EdgeSide::SharedWall;
constexpr EdgeSide kOther = EdgeSide::Other;
constexpr EdgeSpeed kV = EdgeSpeed::Vertical;
constexpr EdgeSpeed kP = EdgeSpeed::Pitched;

std::vector<EdgeSide> Free(std::size_t count) {
    return std::vector<EdgeSide>(count, kOther);
}

// The gables of an outline with its sides.
std::vector<EdgeSpeed> Gables(const Ring& outline, const std::vector<EdgeSide>& sides) {
    const std::vector<EdgeSide> along = SidesAlongLines(outline, sides);
    return GabledSpeeds(outline, along, RidgeOf(outline, along));
}

// Whether a ridge runs along a direction, either way.
bool RunsAlong(const Ridge& ridge, std::int64_t east, std::int64_t north) {
    return ridge.mEast * north == ridge.mNorth * east;
}

constexpr std::int64_t kMetre = kGridUnitsPerMetre;

} // namespace

TEST(Gables, TheRidgeFollowsTheLongerSide) {
    const Ridge wide = RidgeOf(Rectangle(0, 0, 10, 8), Free(4));
    EXPECT_TRUE(RunsAlong(wide, 1, 0));
    EXPECT_FALSE(IsDeeperThan(wide, 8 * kMetre));
    EXPECT_TRUE(IsDeeperThan(wide, 8 * kMetre - 1));
    const Ridge deep = RidgeOf(Rectangle(0, 0, 8, 10), Free(4));
    EXPECT_TRUE(RunsAlong(deep, 0, 1));
    EXPECT_FALSE(IsDeeperThan(deep, 8 * kMetre));
}

TEST(Gables, TheRidgeOfASquareFollowsTheFirstEdgeAtTheStreet) {
    const Ring square = Rectangle(0, 0, 10, 10);
    EXPECT_TRUE(RunsAlong(RidgeOf(square, Free(4)), 1, 0));
    EXPECT_TRUE(RunsAlong(RidgeOf(square, std::vector{kOther, kStreet, kOther, kStreet}), 0, 1));
    EXPECT_TRUE(RunsAlong(RidgeOf(square, std::vector{kOther, kOther, kStreet, kStreet}), 1, 0));
}

TEST(Gables, TheSmallestRectangleCounts) {
    // A parallelogram 20 m along the street and 8 m deep, leaning by 3 in 4: the rectangle along
    // its leaning sides is larger.
    const Ring leaning{At(0, 0), At(20, 0), At(26, 8), At(6, 8)};
    const Ridge ridge = RidgeOf(leaning, Free(4));
    EXPECT_TRUE(RunsAlong(ridge, 1, 0));
    EXPECT_FALSE(IsDeeperThan(ridge, 8 * kMetre));
    EXPECT_TRUE(IsDeeperThan(ridge, 8 * kMetre - 1));
    // A triangle whose three rectangles are equally small takes its first edge's: 12 m by 9 m.
    const Ridge triangle = RidgeOf({At(0, 0), At(12, 0), At(0, 9)}, Free(3));
    EXPECT_TRUE(RunsAlong(triangle, 1, 0));
    EXPECT_FALSE(IsDeeperThan(triangle, 9 * kMetre));
    EXPECT_TRUE(IsDeeperThan(triangle, 9 * kMetre - 1));
    // Started at its hypotenuse, 15 m by 7.2 m, which is 7372.8 grid units.
    const Ridge started = RidgeOf({At(12, 0), At(0, 9), At(0, 0)}, Free(3));
    EXPECT_TRUE(RunsAlong(started, -12, 9));
    EXPECT_TRUE(IsDeeperThan(started, 7372));
    EXPECT_FALSE(IsDeeperThan(started, 7373));
}

TEST(Gables, EdgesAcrossTheRidgeAreGables) {
    EXPECT_EQ(Gables(Rectangle(0, 0, 10, 8), Free(4)), (std::vector{kP, kV, kP, kV}));
    EXPECT_EQ(Gables(Rectangle(0, 0, 8, 10), Free(4)), (std::vector{kV, kP, kV, kP}));
}

TEST(Gables, AnEdgeAtADotProductOfPointSixRunsAlong) {
    // A parallelogram 30 m long and 8 m deep, whose short sides lean by 3 in 4: their dot product
    // with the ridge is exactly 0.6. Leaning a grid unit less, they run across.
    const std::int64_t riseGu = 8 * kMetre;
    for (const std::int64_t leanGu : {6 * kMetre, (6 * kMetre) - 1}) {
        const Ring outline{{.mEast = 0, .mNorth = 0},
                           {.mEast = 30 * kMetre, .mNorth = 0},
                           {.mEast = (30 * kMetre) + leanGu, .mNorth = riseGu},
                           {.mEast = leanGu, .mNorth = riseGu}};
        const EdgeSpeed end = leanGu == 6 * kMetre ? kP : kV;
        EXPECT_EQ(Gables(outline, Free(4)), (std::vector{kP, end, kP, end})) << leanGu;
    }
}

TEST(Gables, StepsShorterThanPointFourFiveOfTheDepthAreNoGables) {
    // A rectangle 20 m by 10 m whose east end steps in by 1 m at 4.5 m, 0.45 of its depth.
    for (const std::int64_t stepGu :
         {(4 * kMetre) + (kMetre / 2), (4 * kMetre) + (kMetre / 2) - 1}) {
        const Ring outline{At(0, 0),
                           At(20, 0),
                           {.mEast = 20 * kMetre, .mNorth = stepGu},
                           {.mEast = 19 * kMetre, .mNorth = stepGu},
                           At(19, 10),
                           At(0, 10)};
        const EdgeSpeed step = stepGu % kMetre == kMetre / 2 ? kV : kP;
        EXPECT_EQ(Gables(outline, Free(6)), (std::vector{kP, step, kP, kV, kP, kV})) << stepGu;
    }
}

TEST(Gables, EdgesAlongOneLineAreOneSide) {
    // The west side of a rectangle 20 m by 8 m in pieces of 3, 2.5 and 2.5 m, each shorter than
    // 0.45 of the depth, 3.6 m, but 8 m together.
    const Ring pieces{At(0, 0), At(20, 0), At(20, 8), At(0, 8), At(0, 5), At(0, 2.5)};
    EXPECT_EQ(Gables(pieces, Free(6)), (std::vector{kP, kV, kP, kV, kV, kV}));
    const Ring outline{At(0, 0), At(20, 0), At(20, 10), At(0, 10), At(0, 5)};
    // A shared wall in one piece makes the whole side one.
    EXPECT_EQ(SidesAlongLines(outline, std::vector{kStreet, kOther, kOther, kStreet, kShared}),
              (std::vector{kStreet, kOther, kOther, kShared, kShared}));
    EXPECT_EQ(SidesAlongLines(outline, std::vector{kOther, kOther, kOther, kOther, kStreet}),
              (std::vector{kOther, kOther, kOther, kStreet, kStreet}));
    // Along the first edge, from the last.
    const Ring wrapped{At(10, 0), At(20, 0), At(20, 10), At(0, 10), At(0, 0)};
    EXPECT_EQ(SidesAlongLines(wrapped, std::vector{kOther, kOther, kOther, kOther, kShared}),
              (std::vector{kShared, kOther, kOther, kOther, kShared}));
}

TEST(Gables, ASideThatOnlyRoundingBendsIsOneSide) {
    // Whether a shared wall on the first piece of a bent side makes both pieces one.
    const auto isOneSide = [](const Ring& outline) {
        std::vector<EdgeSide> sides = Free(outline.size());
        sides[0] = kShared;
        return SidesAlongLines(outline, sides)[1] == kShared;
    };
    // The south side of a building 20 m wide, whose middle point lies off its line, outwards and
    // inwards: 1 grid unit is within sqrt(2), and 2 are not.
    for (const std::int64_t offGu : {-2, -1, 0, 1, 2}) {
        const Ring outline{
            At(0, 0), {.mEast = 10 * kMetre, .mNorth = offGu}, At(20, 0), At(20, 10), At(0, 10)};
        EXPECT_EQ(isOneSide(outline), offGu >= -1 && offGu <= 1) << offGu;
        EXPECT_EQ(CornersOf(outline), offGu >= -1 && offGu <= 1 ? 4U : 5U) << offGu;
    }
    // On a diagonal side, a point 1 grid unit off on both axes lies exactly sqrt(2) off the line.
    // One more to the east is farther.
    for (const std::int64_t eastGu : {1, 2}) {
        const Ring outline{At(0, 0),
                           {.mEast = (5 * kMetre) + eastGu, .mNorth = (5 * kMetre) - 1},
                           At(10, 10),
                           At(0, 20)};
        EXPECT_EQ(isOneSide(outline), eastGu == 1) << eastGu;
    }
    // A short edge that is bent is an edge of its own, whichever of the two it is, but a straight
    // one goes on.
    for (const std::int64_t shortGu : {kShortestRoundedEdgeGu, kShortestRoundedEdgeGu - 1}) {
        for (const std::int64_t eastGu : {shortGu, (20 * kMetre) - shortGu}) {
            for (const std::int64_t offGu : {-1, 0}) {
                const Ring outline{
                    At(0, 0), {.mEast = eastGu, .mNorth = offGu}, At(20, 0), At(20, 10), At(0, 10)};
                EXPECT_EQ(isOneSide(outline), offGu == 0 || shortGu == kShortestRoundedEdgeGu)
                    << eastGu << ", " << offGu;
            }
        }
    }
}

TEST(Gables, PointsInTheMiddleOfASideAreNoCorners) {
    EXPECT_EQ(CornersOf({At(0, 0), At(12, 0), At(0, 9)}), 3U);
    EXPECT_EQ(CornersOf({At(0, 0), At(6, 0), At(12, 0), At(0, 9)}), 3U);
    EXPECT_EQ(CornersOf({At(6, 0), At(12, 0), At(0, 9), At(0, 0)}), 3U);
    EXPECT_EQ(CornersOf(Rectangle(0, 0, 10, 8)), 4U);
}

TEST(Gables, SharedWallsAreAlwaysWallsAndGablesAcrossTheRidge) {
    // A terrace house with shared walls at its gable ends.
    EXPECT_EQ(Gables(Rectangle(0, 0, 10, 8), {kStreet, kShared, kOther, kShared}),
              (std::vector{kP, kV, kP, kV}));
    // A shared wall too short to count, at the back of a notch along the ridge, is still a wall,
    // and turns nothing. The notch's sides are too short to be gables.
    const Ring notched{At(0, 0),  At(20, 0), At(20, 10), At(12, 10),
                       At(12, 9), At(10, 9), At(10, 10), At(0, 10)};
    EXPECT_EQ(Gables(notched, {kStreet, kOther, kOther, kOther, kShared, kOther, kOther, kOther}),
              (std::vector{kP, kV, kP, kP, kV, kP, kP, kV}));
    // The same wall long enough turns the ridge, as ASharedWallAlongTheRidgeTurnsIt shows.
}

TEST(Gables, ASharedWallAlongTheRidgeTurnsIt) {
    // 9 m along the street and 12 m deep, with one 12 m side shared: as on a pair of houses, both
    // 12 m sides become gables.
    EXPECT_EQ(Gables(Rectangle(0, 0, 9, 12), {kStreet, kShared, kOther, kOther}),
              (std::vector{kP, kV, kP, kV}));
}

TEST(Gables, SharedWallsAlongAndAcrossTheRidgeAreTheOnlyGables) {
    // A corner house with shared walls to the north and the east.
    EXPECT_EQ(Gables(Rectangle(0, 0, 14, 10), {kStreet, kShared, kShared, kStreet}),
              (std::vector{kP, kV, kV, kP}));
}

TEST(Gables, AHippedRoofSlopesOnEveryEdgeButSharedWalls) {
    EXPECT_EQ(HippedSpeeds(std::vector{kStreet, kShared, kOther, kShared}),
              (std::vector{kP, kV, kP, kV}));
}
