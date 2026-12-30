#include "unit/Objects/GroundChecks.hpp"

#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Objects/GroundObjects.hpp"
#include "Rules/Colours.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The tests' own checks of the ground and the walls, each with a known mistake that it must
// reject.

using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::MakeWallMesh;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Path;

namespace {

// A square of 1 m at the height `upM`, facing up, in the colour `colour`.
FacadeMesh Square(float upM, const char* colour) {
    FacadeMesh mesh;
    const std::array<float, 3> up{0.0F, 1.0F, 0.0F};
    for (const auto& [east, south] : {std::array{0.0F, 0.0F}, std::array{1.0F, 0.0F},
                                      std::array{1.0F, -1.0F}, std::array{0.0F, -1.0F}}) {
        mesh.mPoints.push_back({.mPosition = {east, upM, south}, .mNormal = up});
    }
    mesh.mTriangles = {{0, 1, 2}, {0, 2, 3}};
    mesh.mParts.push_back(FacadePart{.mColour = CityGrammar::Detail::FindColour(colour).value(),
                                     .mFirstPoint = 0,
                                     .mPointCount = 4,
                                     .mFirstTriangle = 0,
                                     .mTriangleCount = 2});
    return mesh;
}

// A straight wall, 4 m long.
FacadeMesh Wall() {
    return MakeWallMesh(std::vector<Path>{{GridPoint{}, GridPoint{.mEast = MetresToGu(4.0)}}},
                        GridPoint{});
}

} // namespace

TEST(GroundChecks, PassesASquareOfTheGroundAndFindsItsLayerAndArea) {
    const GroundChecks::GroundLayers layers = GroundChecks::LayersOf(Square(0.03F, "land"), {});
    EXPECT_EQ(layers.mFault, "");
    const GroundChecks::Layer land{.mColour = "land", .mUpMm = 30};
    ASSERT_EQ(layers.mTriangles.size(), 1U);
    ASSERT_TRUE(layers.mTriangles.contains(land));
    EXPECT_EQ(GroundChecks::SquareMetresOf(layers.mTriangles.at(land)), 1.0);
}

TEST(GroundChecks, RejectsGroundThatDoesntFaceUpOrIsntFlatOrHasNoArea) {
    FacadeMesh down = Square(0.0F, "street");
    down.mPoints[1].mNormal = {0.0F, -1.0F, 0.0F};
    EXPECT_NE(GroundChecks::LayersOf(down, {}).mFault, "");

    FacadeMesh tilted = Square(0.0F, "street");
    tilted.mPoints[2].mPosition[1] = 0.5F;
    EXPECT_NE(GroundChecks::LayersOf(tilted, {}).mFault, "");

    FacadeMesh clockwise = Square(0.0F, "street");
    clockwise.mTriangles[1] = {0, 3, 2};
    EXPECT_NE(GroundChecks::LayersOf(clockwise, {}).mFault, "");

    FacadeMesh offGrid = Square(0.0F, "street");
    offGrid.mPoints[1].mPosition[0] = 1.0001F;
    EXPECT_NE(GroundChecks::LayersOf(offGrid, {}).mFault, "");

    FacadeMesh notGround = Square(0.0F, "plinth");
    EXPECT_NE(GroundChecks::LayersOf(notGround, {}).mFault, "");

    FacadeMesh outside = Square(0.0F, "street");
    outside.mParts[0].mPointCount = 3;
    EXPECT_NE(GroundChecks::LayersOf(outside, {}).mFault, "");
}

TEST(GroundChecks, PassesAWallAndRejectsOneThatIsOpenOrTurnedInside) {
    EXPECT_EQ(GroundChecks::WallFault(Wall(), -0.1), "");

    FacadeMesh open = Wall();
    open.mTriangles.pop_back();
    EXPECT_NE(GroundChecks::WallFault(open, -0.1), "");

    FacadeMesh inside = Wall();
    for (auto& point : inside.mPoints) {
        for (float& axis : point.mNormal) {
            axis = -axis;
        }
    }
    EXPECT_NE(GroundChecks::WallFault(inside, -0.1), "");

    FacadeMesh flat = Wall();
    flat.mPoints[flat.mTriangles[0][1]].mPosition = flat.mPoints[flat.mTriangles[0][0]].mPosition;
    EXPECT_NE(GroundChecks::WallFault(flat, -0.1), "");

    // The bottom of a wall is open only where it is in the ground.
    EXPECT_NE(GroundChecks::WallFault(Wall(), 0.0), "");
}

TEST(GroundChecks, FindsTheOverlapOfTwoAreasAndWhatIsLeftUncovered) {
    const auto rectangle = [](double westM, double southM, double eastM, double northM) {
        return CityGrammar::Detail::Ring{{MetresToGu(westM), MetresToGu(southM)},
                                         {MetresToGu(eastM), MetresToGu(southM)},
                                         {MetresToGu(eastM), MetresToGu(northM)},
                                         {MetresToGu(westM), MetresToGu(northM)}};
    };
    const std::vector<double> overlaps =
        GroundChecks::PairOverlapsSquareMetres({{rectangle(0.0, 0.0, 10.0, 10.0)},
                                                {rectangle(9.0, 0.0, 20.0, 2.0)},
                                                {rectangle(30.0, 0.0, 40.0, 10.0)}});
    ASSERT_EQ(overlaps.size(), 1U);
    EXPECT_EQ(overlaps[0], 2.0);

    const auto uncovered = GroundChecks::Uncovered({rectangle(0.0, 0.0, 10.0, 10.0)},
                                                   {rectangle(0.0, 0.0, 10.0, 9.0)});
    ASSERT_TRUE(uncovered.has_value());
    ASSERT_EQ(uncovered->size(), 1U);
    EXPECT_EQ(GroundChecks::SquareMetresOf(*uncovered), 10.0);
    EXPECT_EQ(GroundChecks::PerimeterM(uncovered->front().front()), 22.0);
}
