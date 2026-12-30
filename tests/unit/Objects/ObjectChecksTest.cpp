#include "unit/Objects/ObjectChecks.hpp"

#include "Buildings/Gables.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"
#include "unit/SpaceVectors.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

// The tests' own checks of the objects of a whole Layout, each shown to reject a known mistake,
// and their tolerances pinned on both sides of their edges.

using CityGrammar::Detail::BuildingObject;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::MetresToGu;
using SpaceVectors::Space;

namespace {

// Adds the flat face with the corners `corners`, in their order around it, to `mesh`, its two
// triangles counter-clockwise as seen from the side that `outwards` points to.
void AddFace(FacadeMesh& mesh, std::array<Space, 4> corners, const Space& outwards) {
    using SpaceVectors::CrossOf;
    using SpaceVectors::DotOf;
    using SpaceVectors::Minus;
    if (DotOf(CrossOf(Minus(corners[1], corners[0]), Minus(corners[2], corners[0])), outwards) <
        0.0) {
        std::swap(corners[1], corners[3]);
    }
    const auto first = static_cast<std::uint32_t>(mesh.mPoints.size());
    for (const Space& corner : corners) {
        mesh.mPoints.push_back(
            {.mPosition = {static_cast<float>(corner[0]), static_cast<float>(corner[1]),
                           static_cast<float>(corner[2])},
             .mNormal = {static_cast<float>(outwards[0]), static_cast<float>(outwards[1]),
                         static_cast<float>(outwards[2])}});
    }
    mesh.mTriangles.push_back({first, first + 1, first + 2});
    mesh.mTriangles.push_back({first, first + 2, first + 3});
}

// What a box has.
struct BoxSides {
    bool mRoof = true;
    bool mBottom = false;
    bool mSouthWall = true;
};

// A box from `west` to `east` and from `north` to `south`, in metres east and north, and from
// `bottom` to `top` metres up, in x east, y up and z south, its faces looking out.
FacadeMesh Box(double west, double south, double east, double north, double bottom, double top,
               const BoxSides& sides = {}) {
    FacadeMesh mesh;
    const double zNorth = -north;
    const double zSouth = -south;
    if (sides.mSouthWall) {
        AddFace(mesh,
                {Space{west, bottom, zSouth}, Space{east, bottom, zSouth}, Space{east, top, zSouth},
                 Space{west, top, zSouth}},
                {0.0, 0.0, 1.0});
    }
    AddFace(mesh,
            {Space{west, bottom, zNorth}, Space{east, bottom, zNorth}, Space{east, top, zNorth},
             Space{west, top, zNorth}},
            {0.0, 0.0, -1.0});
    AddFace(mesh,
            {Space{east, bottom, zSouth}, Space{east, bottom, zNorth}, Space{east, top, zNorth},
             Space{east, top, zSouth}},
            {1.0, 0.0, 0.0});
    AddFace(mesh,
            {Space{west, bottom, zSouth}, Space{west, bottom, zNorth}, Space{west, top, zNorth},
             Space{west, top, zSouth}},
            {-1.0, 0.0, 0.0});
    if (sides.mRoof) {
        AddFace(mesh,
                {Space{west, top, zSouth}, Space{east, top, zSouth}, Space{east, top, zNorth},
                 Space{west, top, zNorth}},
                {0.0, 1.0, 0.0});
    }
    if (sides.mBottom) {
        AddFace(mesh,
                {Space{west, bottom, zSouth}, Space{east, bottom, zSouth},
                 Space{east, bottom, zNorth}, Space{west, bottom, zNorth}},
                {0.0, -1.0, 0.0});
    }
    mesh.mParts.push_back({.mColour = 0,
                           .mFirstPoint = 0,
                           .mPointCount = mesh.mPoints.size(),
                           .mFirstTriangle = 0,
                           .mTriangleCount = mesh.mTriangles.size()});
    return mesh;
}

// `second` added to `first`, as one part.
FacadeMesh Joined(FacadeMesh first, const FacadeMesh& second) {
    const auto offset = static_cast<std::uint32_t>(first.mPoints.size());
    first.mPoints.insert(first.mPoints.end(), second.mPoints.begin(), second.mPoints.end());
    for (std::array<std::uint32_t, 3> triangle : second.mTriangles) {
        for (std::uint32_t& index : triangle) {
            index += offset;
        }
        first.mTriangles.push_back(triangle);
    }
    first.mParts = {{.mColour = 0,
                     .mFirstPoint = 0,
                     .mPointCount = first.mPoints.size(),
                     .mFirstTriangle = 0,
                     .mTriangleCount = first.mTriangles.size()}};
    return first;
}

// `mesh` with every triangle turned the other way round.
FacadeMesh InsideOut(FacadeMesh mesh) {
    for (std::array<std::uint32_t, 3>& triangle : mesh.mTriangles) {
        std::swap(triangle[1], triangle[2]);
    }
    return mesh;
}

// Walls, open at the top, of 4 m by 4 m and 3 m high, under a slab whose bottom lies `gapM` above
// them and reaches 1 m further out on each side: the walls of a floor that is set back.
FacadeMesh UnderSlab(double gapM) {
    return Joined(Box(0.0, 0.0, 4.0, 4.0, 0.0, 3.0, {.mRoof = false}),
                  Box(-1.0, -1.0, 5.0, 5.0, 3.0 + gapM, 3.3, {.mBottom = true}));
}

// One Footprint of 8 m by 6 m at the grid's origin, as the only one of a Layout.
Layout OneFootprint() {
    Layout layout;
    Footprint footprint;
    footprint.mOutline = {{.mEast = 0, .mNorth = 0},
                          {.mEast = MetresToGu(8.0), .mNorth = 0},
                          {.mEast = MetresToGu(8.0), .mNorth = MetresToGu(6.0)},
                          {.mEast = 0, .mNorth = MetresToGu(6.0)}};
    footprint.mSharedWalls.assign(4, false);
    layout.mFootprints.push_back(footprint);
    return layout;
}

// The object of the Footprint of OneFootprint with `mesh`, its zero point at its middle and its
// front looking south, so that the mesh is only moved.
BuildingObject ObjectOf(FacadeMesh mesh) {
    return {.mFootprints = {0},
            .mZero = {.mEast = MetresToGu(4.0), .mNorth = MetresToGu(3.0)},
            .mFacing = {.mEast = 0, .mNorth = -1},
            .mMesh = std::move(mesh)};
}

// The walls of the Footprint of OneFootprint, measured from its zero point, each `outM` further
// out, from `bottomM` to 3 m up. Their corners on the ground lie √2 times `outM` from the outline.
FacadeMesh WallsOf(double outM, double bottomM = 0.0) {
    return Box(-4.0 - outM, -3.0 - outM, 4.0 + outM, 3.0 + outM, bottomM, 3.0);
}

} // namespace

TEST(ObjectChecks, CallsABoxOpenAtTheBottomClosed) {
    EXPECT_EQ(ObjectChecks::ClosedFaultOf(Box(0.0, 0.0, 4.0, 3.0, 0.0, 3.0)), "");
}

TEST(ObjectChecks, CallsABoxWithAWallMissingOpen) {
    EXPECT_NE(ObjectChecks::ClosedFaultOf(Box(0.0, 0.0, 4.0, 3.0, 0.0, 3.0, {.mSouthWall = false})),
              "");
}

TEST(ObjectChecks, CallsABoxWithoutItsRoofOpen) {
    EXPECT_NE(ObjectChecks::ClosedFaultOf(Box(0.0, 0.0, 4.0, 3.0, 0.0, 3.0, {.mRoof = false})), "");
}

TEST(ObjectChecks, CallsABoxTurnedInsideOutInwards) {
    EXPECT_EQ(ObjectChecks::ClosedFaultOf(InsideOut(Box(0.0, 0.0, 4.0, 3.0, 0.0, 3.0))),
              "a body looks inwards");
}

TEST(ObjectChecks, CallsTheTopOfWallsClosedOnlyWithinAMillimetreOfASlab) {
    EXPECT_EQ(ObjectChecks::ClosedFaultOf(UnderSlab(0.0)), "");
    EXPECT_EQ(ObjectChecks::ClosedFaultOf(UnderSlab(0.0009)), "");
    EXPECT_NE(ObjectChecks::ClosedFaultOf(UnderSlab(0.0011)), "");
}

TEST(ObjectChecks, CallsTheBottomOpenOnlyWithinATenthOfAMillimetreOfTheLowestHeight) {
    for (const auto& [raisedM, closed] : {std::pair{0.00005, true}, std::pair{0.0002, false}}) {
        FacadeMesh mesh = Box(0.0, 0.0, 4.0, 3.0, 0.0, 3.0);
        // The bottom of the south wall's west end, where the west wall has it too.
        for (auto& point : mesh.mPoints) {
            if (point.mPosition[0] == 0.0F && point.mPosition[1] == 0.0F &&
                point.mPosition[2] == 0.0F) {
                point.mPosition[1] = static_cast<float>(raisedM);
            }
        }
        EXPECT_EQ(ObjectChecks::ClosedFaultOf(mesh) == "", closed) << raisedM;
    }
}

TEST(ObjectChecks, FindsWallsOnTheOutlineOnlyWithinTheTolerance) {
    const Layout layout = OneFootprint();
    EXPECT_EQ(ObjectChecks::WallsFaultOf(layout, ObjectOf(WallsOf(0.0)), 0.01), "");
    EXPECT_EQ(ObjectChecks::WallsFaultOf(layout, ObjectOf(WallsOf(0.007)), 0.01), "");
    EXPECT_NE(ObjectChecks::WallsFaultOf(layout, ObjectOf(WallsOf(0.011)), 0.01), "");
}

TEST(ObjectChecks, FindsAPointOnTheGroundAwayFromTheOutline) {
    const Layout layout = OneFootprint();
    const FacadeMesh stray = Box(10.0, 10.0, 11.0, 11.0, 0.0, 1.0);
    EXPECT_NE(ObjectChecks::WallsFaultOf(layout, ObjectOf(Joined(WallsOf(0.0), stray)), 0.01)
                  .find("lies on no wall"),
              std::string::npos);
}

TEST(ObjectChecks, FindsTheWallsOfABayAtTheBottomItIsGiven) {
    const Layout layout = OneFootprint();
    const std::map<std::uint32_t, double> bayBottomsM = {{0, 2.0}};
    EXPECT_EQ(ObjectChecks::WallsFaultOf(layout, ObjectOf(WallsOf(0.0, 2.0)), 0.01, bayBottomsM),
              "");
    EXPECT_NE(ObjectChecks::WallsFaultOf(layout, ObjectOf(WallsOf(0.0)), 0.01, bayBottomsM), "");
}

TEST(ObjectChecks, FindsAPointFurtherThanTheLimitFromTheOutline) {
    const Layout layout = OneFootprint();
    const FacadeMesh stray = Box(10.0, 10.0, 11.0, 11.0, 0.0, 1.0);
    EXPECT_NE(ObjectChecks::ReachFaultOf(layout, ObjectOf(Joined(WallsOf(0.0), stray)), 2.0)
                  .find("m from the outline"),
              std::string::npos);
}

TEST(ObjectChecks, LetsAnObjectReachOnlyAsFarAsTheLimitFromItsOutline) {
    // The corners of walls `outM` further out lie √2 times that from the outline.
    const Layout layout = OneFootprint();
    EXPECT_EQ(ObjectChecks::ReachFaultOf(layout, ObjectOf(WallsOf(-1.0)), 0.0), "");
    EXPECT_EQ(ObjectChecks::ReachFaultOf(layout, ObjectOf(WallsOf(1.41)), 2.0), "");
    EXPECT_NE(ObjectChecks::ReachFaultOf(layout, ObjectOf(WallsOf(1.42)), 2.0), "");
}
