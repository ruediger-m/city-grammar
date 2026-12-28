#include "Ground/Trees.hpp"

#include "Ground/GroundMesh.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <utility>

namespace {

using CityGrammar::Detail::GroundMesh;
using CityGrammar::Detail::MakeTreeMesh;
using CityGrammar::Detail::TreeMesh;
using CityGrammar::Detail::TreeModel;

using Position = std::array<float, 3>;
using Vector = std::array<double, 3>;

Vector Minus(const Position& a, const Position& b) {
    return {static_cast<double>(a[0]) - static_cast<double>(b[0]),
            static_cast<double>(a[1]) - static_cast<double>(b[1]),
            static_cast<double>(a[2]) - static_cast<double>(b[2])};
}

Vector CrossOf(const Vector& a, const Vector& b) {
    return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]),
            (a[0] * b[1]) - (a[1] * b[0])};
}

double DotOf(const Vector& a, const Vector& b) {
    return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]);
}

// The volume a closed mesh encloses, in cubic metres, as the sum of the tetrahedra from the zero
// point to each triangle.
double VolumeOf(const GroundMesh& mesh) {
    double sixTimes = 0.0;
    for (const auto& triangle : mesh.mTriangles) {
        const Position& a = mesh.mPoints[triangle[0]].mPosition;
        const Vector origin{static_cast<double>(a[0]), static_cast<double>(a[1]),
                            static_cast<double>(a[2])};
        sixTimes += DotOf(origin, CrossOf(Minus(mesh.mPoints[triangle[1]].mPosition, a),
                                          Minus(mesh.mPoints[triangle[2]].mPosition, a)));
    }
    return sixTimes / 6.0;
}

// How many sides of triangles have no partner the other way round. Fails when a side runs twice the
// same way, or has more than one partner.
std::size_t OpenSides(const GroundMesh& mesh) {
    std::map<std::pair<Position, Position>, int> sides;
    for (const auto& triangle : mesh.mTriangles) {
        for (std::size_t k = 0; k < 3; ++k) {
            ++sides[{mesh.mPoints[triangle[k]].mPosition,
                     mesh.mPoints[triangle[(k + 1) % 3]].mPosition}];
        }
    }
    std::size_t open = 0;
    for (const auto& [side, count] : sides) {
        EXPECT_EQ(count, 1);
        const auto back = sides.find({side.second, side.first});
        if (back == sides.end()) {
            ++open;
        } else {
            EXPECT_EQ(back->second, 1);
        }
    }
    return open;
}

// Every normal is 1 long, agrees with the way its triangle runs, and points away from the middle.
void ExpectNormalsOutwards(const GroundMesh& mesh) {
    for (const auto& triangle : mesh.mTriangles) {
        const Position& a = mesh.mPoints[triangle[0]].mPosition;
        const Position& b = mesh.mPoints[triangle[1]].mPosition;
        const Position& c = mesh.mPoints[triangle[2]].mPosition;
        const Vector face = CrossOf(Minus(b, a), Minus(c, a));
        ASSERT_GT(DotOf(face, face), 0.0);
        // From the middle at the same height to the triangle's centroid.
        const Vector outwards{static_cast<double>(a[0] + b[0] + c[0]) / 3.0, 0.0,
                              static_cast<double>(a[2] + b[2] + c[2]) / 3.0};
        for (const std::uint32_t index : triangle) {
            const Position& n = mesh.mPoints[index].mNormal;
            const Vector normal{static_cast<double>(n[0]), static_cast<double>(n[1]),
                                static_cast<double>(n[2])};
            EXPECT_NEAR(std::sqrt(DotOf(normal, normal)), 1.0, 1e-6);
            // Parallel to the triangle's own normal, the same way round.
            EXPECT_NEAR(DotOf(normal, face) / std::sqrt(DotOf(face, face)), 1.0, 1e-6);
            EXPECT_GT(DotOf(normal, outwards), 0.0);
        }
    }
}

float HighestOf(const GroundMesh& mesh) {
    float highest = mesh.mPoints.front().mPosition[1];
    for (const auto& point : mesh.mPoints) {
        highest = std::max(highest, point.mPosition[1]);
    }
    return highest;
}

float LowestOf(const GroundMesh& mesh) {
    float lowest = mesh.mPoints.front().mPosition[1];
    for (const auto& point : mesh.mPoints) {
        lowest = std::min(lowest, point.mPosition[1]);
    }
    return lowest;
}

bool HasPoint(const GroundMesh& mesh, const Position& position) {
    return std::ranges::any_of(
        mesh.mPoints, [&position](const auto& point) { return point.mPosition == position; });
}

TEST(Trees, TheLightCrownHasSixtyFourTrianglesAndItsTipAt2_72) {
    const TreeMesh tree = MakeTreeMesh(TreeModel::Light);
    EXPECT_EQ(tree.mCrown.mTriangles.size(), 64U);
    EXPECT_NEAR(VolumeOf(tree.mCrown), 3.440, 0.0005);
    EXPECT_EQ(HighestOf(tree.mCrown), 2.72F);
    EXPECT_EQ(LowestOf(tree.mCrown), 0.62F);
    // The first corner of each polygon points east.
    EXPECT_TRUE(HasPoint(tree.mCrown, {0.98F, 1.35F, 0.0F}));
}

TEST(Trees, TheDarkCrownHasFortyEightTrianglesAndItsTipAt2_15) {
    const TreeMesh tree = MakeTreeMesh(TreeModel::Dark);
    EXPECT_EQ(tree.mCrown.mTriangles.size(), 48U);
    EXPECT_NEAR(VolumeOf(tree.mCrown), 2.433, 0.0005);
    EXPECT_EQ(HighestOf(tree.mCrown), 2.15F);
    EXPECT_EQ(LowestOf(tree.mCrown), 0.55F);
    EXPECT_TRUE(HasPoint(tree.mCrown, {1.0F, 1.2F, 0.0F}));
}

TEST(Trees, BothCrownsAreClosedWithTheirNormalsOutwards) {
    for (const TreeModel model : {TreeModel::Light, TreeModel::Dark}) {
        const TreeMesh tree = MakeTreeMesh(model);
        EXPECT_EQ(OpenSides(tree.mCrown), 0U);
        ASSERT_NO_FATAL_FAILURE(ExpectNormalsOutwards(tree.mCrown));
        EXPECT_GT(VolumeOf(tree.mCrown), 0.0);
    }
}

TEST(Trees, EachTrunkHasTwelveTrianglesAndIsOpenAtBothEnds) {
    for (const TreeModel model : {TreeModel::Light, TreeModel::Dark}) {
        const GroundMesh trunk = MakeTreeMesh(model).mTrunk;
        EXPECT_EQ(trunk.mTriangles.size(), 12U);
        // Six sides at the bottom and six at the top.
        EXPECT_EQ(OpenSides(trunk), 12U);
        ASSERT_NO_FATAL_FAILURE(ExpectNormalsOutwards(trunk));
        EXPECT_EQ(LowestOf(trunk), -0.5F);
        EXPECT_EQ(HighestOf(trunk), 0.9F);
        EXPECT_TRUE(HasPoint(trunk, {0.13F, -0.5F, 0.0F}));
        // The second corner, counter-clockwise from the east, at the top.
        EXPECT_TRUE(
            HasPoint(trunk, {0.045F, 0.9F, static_cast<float>(-0.09 * 0.86602540378443864676)}));
    }
}

TEST(Trees, EveryFlatFaceHasItsOwnPoints) {
    // 8 sides on each of 5 steps, cones of 3 points at both ends and 4 points between: no point is
    // shared between faces.
    const TreeMesh tree = MakeTreeMesh(TreeModel::Light);
    EXPECT_EQ(tree.mCrown.mPoints.size(), (2U * 8U * 3U) + (3U * 8U * 4U));
    EXPECT_EQ(tree.mTrunk.mPoints.size(), 6U * 4U);
}

} // namespace
