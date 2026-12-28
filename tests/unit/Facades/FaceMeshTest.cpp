#include "Facades/FaceMesh.hpp"

#include "Facades/Facade.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::kLeastTwiceAreaSquareM;
using CityGrammar::Detail::MeshFace;
using CityGrammar::Detail::MeshOf;

using Triangle = std::array<std::uint32_t, 3>;

// A level triangle with a right angle, 1 m long, whose twice area is `twiceAreaSquareM`.
MeshFace Sliver(double twiceAreaSquareM) {
    const auto wide = static_cast<float>(twiceAreaSquareM);
    return {.mColour = 0,
            .mPositions = {{0.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F}, {0.0F, wide, 0.0F}},
            .mNormal = {0.0F, 0.0F, 1.0F}};
}

// A level square with sides of 1 m.
MeshFace Square(std::size_t colour) {
    return {.mColour = colour,
            .mPositions = {{0.0F, 0.0F, 0.0F},
                           {1.0F, 0.0F, 0.0F},
                           {1.0F, 1.0F, 0.0F},
                           {0.0F, 1.0F, 0.0F}},
            .mNormal = {0.0F, 0.0F, 1.0F}};
}

TEST(FaceMesh, LeavesOutATriangleBelowTheLeastAreaAndKeepsOneAboveIt) {
    EXPECT_EQ(MeshOf({Sliver(1.01 * kLeastTwiceAreaSquareM)}).mTriangles.size(), 1U);

    const FacadeMesh below = MeshOf({Sliver(0.99 * kLeastTwiceAreaSquareM)});
    EXPECT_TRUE(below.mTriangles.empty());
    EXPECT_TRUE(below.mPoints.empty());
    EXPECT_TRUE(below.mParts.empty());
}

TEST(FaceMesh, LeavesOutOnlyTheTooSmallTrianglesOfAFace) {
    // A corner just beside the first side makes the first triangle of the fan a sliver.
    MeshFace face = Square(0);
    const auto below = static_cast<float>(0.99 * kLeastTwiceAreaSquareM);
    face.mPositions.insert(face.mPositions.begin() + 1, {0.5F, -below, 0.0F});
    const FacadeMesh mesh = MeshOf({face});
    EXPECT_EQ(mesh.mPoints.size(), 5U);
    EXPECT_EQ(mesh.mTriangles, (std::vector<Triangle>{{0, 2, 3}, {0, 3, 4}}));
}

TEST(FaceMesh, JoinsFacesByColour) {
    const FacadeMesh mesh = MeshOf({Square(2), Square(1), Square(2)});
    ASSERT_EQ(mesh.mParts.size(), 2U);
    EXPECT_EQ(mesh.mParts[0].mColour, 1U);
    EXPECT_EQ(mesh.mParts[0].mTriangleCount, 2U);
    EXPECT_EQ(mesh.mParts[1].mColour, 2U);
    EXPECT_EQ(mesh.mParts[1].mFirstPoint, 4U);
    EXPECT_EQ(mesh.mParts[1].mPointCount, 8U);
    EXPECT_EQ(mesh.mParts[1].mTriangleCount, 4U);
}

} // namespace
