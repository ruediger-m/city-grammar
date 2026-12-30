#include "Facades/Solids.hpp"

#include "Facades/Facade.hpp"
#include "Facades/FacadeShapes.hpp"
#include "unit/Facades/FacadeChecks.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

using CityGrammar::Detail::ConvexFace;
using CityGrammar::Detail::FlatFace;
using CityGrammar::Detail::kBetterFanStart;
using CityGrammar::Detail::kLeastFaceSideM;
using CityGrammar::Detail::MeshOfFaces;
using CityGrammar::Detail::SolidFace;
using CityGrammar::Detail::SpacePoint;

namespace {

bool SameAt(const SpacePoint& a, const SpacePoint& b) {
    return a.mEast == b.mEast && a.mNorth == b.mNorth && a.mUp == b.mUp;
}

// A level square of 1 m, counter-clockwise from above, with a corner `sideM` after its first one,
// on its first side.
std::vector<SpacePoint> SquareWithCornerAfterFirst(double sideM) {
    return {{0.0, 0.0, 0.0}, {sideM, 0.0, 0.0}, {1.0, 0.0, 0.0}, {1.0, 1.0, 0.0}, {0.0, 1.0, 0.0}};
}

// A level kite, counter-clockwise from above: the fan from its first corner has a triangle of
// twice 2 `dentM` square metres, the fan from its second only ones of twice 1 + `dentM`.
std::vector<SpacePoint> Kite(double dentM) {
    return {{0.0, 0.0, 0.0}, {1.0, -dentM, 0.0}, {2.0, 0.0, 0.0}, {1.0, 1.0, 0.0}};
}

} // namespace

TEST(Solids, LeavesOutACornerOnlyLessThanKLeastFaceSideMAfterTheOneBefore) {
    for (const auto [share, left] : {std::pair{0.9, true}, std::pair{1.1, false}}) {
        const std::optional<SolidFace> face =
            FlatFace(0, SquareWithCornerAfterFirst(share * kLeastFaceSideM));
        ASSERT_TRUE(face.has_value());
        EXPECT_EQ(face->mPoints.size(), left ? 4U : 5U) << share;
    }
}

TEST(Solids, LeavesOutALastCornerOnlyLessThanKLeastFaceSideMBeforeTheFirst) {
    for (const auto [share, left] : {std::pair{0.9, true}, std::pair{1.1, false}}) {
        std::vector<SpacePoint> corners = SquareWithCornerAfterFirst(0.5);
        corners.push_back({0.0, share * kLeastFaceSideM, 0.0});
        const std::optional<SolidFace> face = FlatFace(0, corners);
        ASSERT_TRUE(face.has_value());
        EXPECT_EQ(face->mPoints.size(), left ? 5U : 6U) << share;
    }
}

TEST(Solids, GivesNoFlatFaceOfFewerThanThreeCornersLeft) {
    EXPECT_FALSE(FlatFace(0, std::vector<SpacePoint>{{0.0, 0.0, 0.0},
                                                     {1.0, 0.0, 0.0},
                                                     {1.0, 0.5 * kLeastFaceSideM, 0.0}})
                     .has_value());
}

TEST(Solids,
     StartsTheFanFromAnotherCornerOnlyWhereItsSmallestTriangleIsKBetterFanStartTimesAsLarge) {
    // The fan from the second corner has a smallest triangle (1 + dent) / (2 dent) times as large.
    for (const auto [ratio, moved] : {std::pair{0.95, false}, std::pair{1.05, true}}) {
        const double dentM = 1.0 / ((2.0 * kBetterFanStart * ratio) - 1.0);
        const std::vector<SpacePoint> corners = Kite(dentM);
        const std::optional<SolidFace> face = FlatFace(0, corners);
        ASSERT_TRUE(face.has_value());
        EXPECT_TRUE(SameAt(face->mPoints[0], corners[moved ? 1 : 0])) << ratio;
    }
}

TEST(Solids, CutsNoTriangleThatRoundingTurnsOverWhereACornerLiesAlmostOnTheLineOfItsNeighbours) {
    // Level, counter-clockwise from above: the second corner lies a nanometre outside the line from
    // the first to the third, so the triangle that cuts it off turns over as `float`s.
    const std::vector<SpacePoint> corners = {
        {4.0, 3.5, 0.0}, {4.003000001, 3.509, 0.0}, {4.3, 4.4, 0.0}, {3.4, 4.4, 0.0}};
    const std::array<SolidFace, 1> fromFirst{ConvexFace(0, corners)};
    EXPECT_EQ(FacadeChecks::FaultOf(MeshOfFaces(fromFirst)),
              "triangle 0 doesn't face the way of its normal");
    const std::optional<SolidFace> face = FlatFace(0, corners);
    ASSERT_TRUE(face.has_value());
    EXPECT_TRUE(SameAt(face->mPoints[0], corners[1]));
    const std::array<SolidFace, 1> flat{*face};
    EXPECT_EQ(FacadeChecks::FaultOf(MeshOfFaces(flat)), "");
}
