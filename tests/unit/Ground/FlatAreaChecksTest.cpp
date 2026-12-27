#include "unit/Ground/FlatAreaChecks.hpp"

#include "Geometry/Grid.hpp"
#include "Ground/FlatArea.hpp"
#include "unit/Ground/ExampleAreas.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>

// The tests' own checks of a flat area, each with known mistakes that it must find.
namespace {

using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GroundMesh;
using CityGrammar::Detail::MakeFlatAreaMesh;
using CityGrammar::Detail::Rings;
using ExampleAreas::AtM;
using ExampleAreas::Square;
using FlatAreaChecks::Crosses;
using FlatAreaChecks::FaultOf;

constexpr GridPoint kOrigin{};

GroundMesh MeshOf(const Rings& area) {
    const std::optional<GroundMesh> mesh = MakeFlatAreaMesh(area, 1.0, kOrigin);
    return mesh.value_or(GroundMesh{});
}

TEST(FlatAreaChecks, PassAMeshThatCoversTheArea) {
    const Rings area = ExampleAreas::SquareWithHole();
    EXPECT_EQ(FaultOf(area, 1.0, kOrigin, MeshOf(area)), "");
}

TEST(FlatAreaChecks, FindAGap) {
    const Rings area = ExampleAreas::SquareWithHole();
    GroundMesh mesh = MeshOf(area);
    mesh.mTriangles.pop_back();
    EXPECT_NE(FaultOf(area, 1.0, kOrigin, mesh).find("is covered 0 times"), std::string::npos);
}

TEST(FlatAreaChecks, FindATriangleTwice) {
    const Rings area = ExampleAreas::SquareWithHole();
    GroundMesh mesh = MeshOf(area);
    mesh.mTriangles.push_back(mesh.mTriangles.front());
    EXPECT_NE(FaultOf(area, 1.0, kOrigin, mesh).find("is covered 2 times"), std::string::npos);
}

TEST(FlatAreaChecks, FindATriangleOverTheHole) {
    // The outer square in two triangles, over its hole.
    const Rings area = ExampleAreas::SquareWithHole();
    const GroundMesh whole = MeshOf({area.front()});
    EXPECT_NE(FaultOf(area, 1.0, kOrigin, whole).find("lies 0 times in the area"),
              std::string::npos);
}

TEST(FlatAreaChecks, FindAClockwiseTriangle) {
    const Rings area{Square(0.0, 0.0, 10.0)};
    GroundMesh mesh = MeshOf(area);
    std::swap(mesh.mTriangles.front()[1], mesh.mTriangles.front()[2]);
    EXPECT_EQ(FaultOf(area, 1.0, kOrigin, mesh), "a triangle isn't counter-clockwise from above");
}

TEST(FlatAreaChecks, FindAPointAtAnotherHeightOrOffTheArea) {
    const Rings area{Square(0.0, 0.0, 10.0)};
    GroundMesh mesh = MeshOf(area);
    EXPECT_EQ(FaultOf(area, 2.0, kOrigin, mesh), "a point isn't at the height");
    mesh.mPoints.front().mPosition[0] += 1.0F;
    EXPECT_EQ(FaultOf(area, 1.0, kOrigin, mesh), "a point isn't a point of the area");
    mesh = MeshOf(area);
    // Half a grid unit to the south: no longer on the grid.
    mesh.mPoints.front().mPosition[2] += 0.5F / 1024.0F;
    EXPECT_EQ(FaultOf(area, 1.0, kOrigin, mesh), "a point isn't a point of the area");
    mesh = MeshOf(area);
    mesh.mPoints.front().mNormal = {0.0F, -1.0F, 0.0F};
    EXPECT_EQ(FaultOf(area, 1.0, kOrigin, mesh), "a normal doesn't point straight up");
}

TEST(FlatAreaChecks, PassRingsThatTouchAtAPoint) {
    EXPECT_FALSE(Crosses(ExampleAreas::SquareWithHole()));
    EXPECT_FALSE(Crosses(ExampleAreas::HoleTouchingTheOuterRing()));
    EXPECT_FALSE(Crosses(ExampleAreas::OuterRingTouchingItself()));
    EXPECT_FALSE(Crosses(ExampleAreas::PointsOnStraightSides()));
    // A hole's corner on the middle of the outer ring's side, which has no point there.
    EXPECT_FALSE(
        Crosses(Rings{Square(0.0, 0.0, 20.0), {AtM(0.0, 10.0), AtM(6.0, 16.0), AtM(6.0, 4.0)}}));
}

TEST(FlatAreaChecks, FindHolesThatCross) {
    EXPECT_TRUE(Crosses(ExampleAreas::HolesThatCross()));
}

TEST(FlatAreaChecks, FindAHoleWhoseCornerCrossesTheOuterRing) {
    // Two corners of the hole lie on the outer ring's side, and it goes out between them, so no
    // two sides cross between their ends.
    EXPECT_TRUE(Crosses(
        Rings{Square(0.0, 0.0, 20.0),
              {AtM(0.0, 10.0), AtM(6.0, 4.0), AtM(6.0, 16.0), AtM(0.0, 14.0), AtM(-2.0, 12.0)}}));
}

TEST(FlatAreaChecks, WithAMarginPassAStripThatWideAndFindAWiderOne) {
    // The mesh of a square whose every side lies some grid units further out or in.
    const Rings area{Square(0.0, 0.0, 10.0)};
    const auto faultOff = [&](std::int64_t offGu) {
        const std::int64_t endGu = AtM(10.0, 0.0).mEast + offGu;
        const Rings grown{{{-offGu, -offGu}, {endGu, -offGu}, {endGu, endGu}, {-offGu, endGu}}};
        return FaultOf(area, 1.0, kOrigin, MeshOf(grown), 200, 2);
    };
    // A strip outside is larger at the corners by a few square grid units.
    EXPECT_EQ(faultOff(1), "");
    EXPECT_EQ(faultOff(-2), "");
    EXPECT_EQ(faultOff(3), "the area is off by more than a strip along the rings");
    EXPECT_EQ(faultOff(-3), "the area is off by more than a strip along the rings");
}

TEST(FlatAreaChecks, WithAMarginFindAGapAndATriangleTwice) {
    // Small enough beside the length of the rings that the areas alone don't tell.
    const Rings area = ExampleAreas::Comb(400);
    GroundMesh mesh = MeshOf(area);
    ASSERT_EQ(FaultOf(area, 1.0, kOrigin, mesh, 200, 2), "");
    const std::array<std::uint32_t, 3> last = mesh.mTriangles.back();
    mesh.mTriangles.push_back(last);
    EXPECT_NE(FaultOf(area, 1.0, kOrigin, mesh, 200, 2).find("is covered 2 times"),
              std::string::npos);
    const Rings square = ExampleAreas::SquareWithHole();
    GroundMesh gap = MeshOf(square);
    gap.mTriangles.pop_back();
    EXPECT_NE(FaultOf(square, 1.0, kOrigin, gap, 200, 2), "");
}

TEST(FlatAreaChecks, FindRingsThatRunAlongEachOther) {
    // A hole whose west side lies along the outer ring's.
    EXPECT_TRUE(Crosses(Rings{Square(0.0, 0.0, 20.0), Square(0.0, 5.0, 5.0, true)}));
}

} // namespace
