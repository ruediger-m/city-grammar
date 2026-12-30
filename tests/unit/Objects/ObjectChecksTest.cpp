#include "unit/Objects/ObjectChecks.hpp"

#include "Buildings/Gables.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"
#include "unit/SpaceVectors.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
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

// A Footprint with a right-angled corner at the grid's origin, between an edge from the north-east
// and one to the south-south-east, with an edge of `tinyGu` east between them, onto which the
// outline turns back by 162°, as the only one of a Layout. That edge is a shared wall with
// `sharedTiny`.
Layout TinyEdgeFootprint(std::int64_t tinyGu = 1, bool sharedTiny = false) {
    Layout layout;
    Footprint footprint;
    const std::int64_t tiny = tinyGu;
    footprint.mOutline = {{.mEast = 0, .mNorth = 0},
                          {.mEast = tiny, .mNorth = 0},
                          {.mEast = tiny + MetresToGu(3.0), .mNorth = MetresToGu(-9.0)},
                          {.mEast = tiny + MetresToGu(15.0), .mNorth = MetresToGu(-5.0)},
                          {.mEast = tiny + MetresToGu(12.0), .mNorth = MetresToGu(4.0)}};
    footprint.mSharedWalls.assign(5, false);
    footprint.mSharedWalls[0] = sharedTiny;
    layout.mFootprints.push_back(footprint);
    return layout;
}

// The object of the Footprint of TinyEdgeFootprint with strips of eaves 0.35 m wide, 5 m up,
// along its two long edges at the corner: they meet with `meet`, else each ends straight out of
// its edge at the corner. Its zero point is the grid's origin and its front looks south, so that
// the mesh is neither moved nor turned.
BuildingObject EavesAtTinyEdge(bool meet) {
    const double root = std::sqrt(10.0);
    const double widthM = 0.35;
    const double upM = 5.0;
    // East and north, out of the edge from the north-east, and out of the one to the
    // south-south-east.
    const std::array<double, 2> outFirst{-widthM / root, 3.0 * widthM / root};
    const std::array<double, 2> outSecond{-3.0 * widthM / root, -widthM / root};
    const auto at = [&](double east, double north) {
        return Space{east, upM, -north};
    };
    const Space mitre = at(outFirst[0] + outSecond[0], outFirst[1] + outSecond[1]);
    FacadeMesh mesh;
    AddFace(mesh,
            {at(12.0, 4.0), at(12.0 + outFirst[0], 4.0 + outFirst[1]),
             meet ? mitre : at(outFirst[0], outFirst[1]), at(0.0, 0.0)},
            {0.0, 1.0, 0.0});
    AddFace(mesh,
            {at(0.0, 0.0), meet ? mitre : at(outSecond[0], outSecond[1]),
             at(3.0 + outSecond[0], -9.0 + outSecond[1]), at(3.0, -9.0)},
            {0.0, 1.0, 0.0});
    mesh.mParts.push_back({.mColour = 0,
                           .mFirstPoint = 0,
                           .mPointCount = mesh.mPoints.size(),
                           .mFirstTriangle = 0,
                           .mTriangleCount = mesh.mTriangles.size()});
    return {.mFootprints = {0},
            .mZero = {.mEast = 0, .mNorth = 0},
            .mFacing = {.mEast = 0, .mNorth = -1},
            .mMesh = std::move(mesh)};
}

// A Footprint of 20 m by 16 m at the grid's origin, with a hipped roof, whose north-west corner is
// cut off by an edge `cutM` long, edge 3, as the only one of a Layout.
Layout CutCornerFootprint(double cutM) {
    const double alongM = cutM / std::sqrt(2.0);
    Layout layout;
    Footprint footprint;
    footprint.mOutline = {{.mEast = 0, .mNorth = 0},
                          {.mEast = MetresToGu(20.0), .mNorth = 0},
                          {.mEast = MetresToGu(20.0), .mNorth = MetresToGu(16.0)},
                          {.mEast = MetresToGu(alongM), .mNorth = MetresToGu(16.0)},
                          {.mEast = 0, .mNorth = MetresToGu(16.0 - alongM)}};
    footprint.mSharedWalls.assign(5, false);
    footprint.mFaces.assign(5, CityGrammar::Detail::WallFace::Courtyard);
    footprint.mFaces[0] = CityGrammar::Detail::WallFace::Street;
    footprint.mRoofType = CityGrammar::Detail::RoofType::Hipped;
    footprint.mRoofPitch = 1.0;
    footprint.mEavesHeightGu = MetresToGu(5.0);
    layout.mFootprints.push_back(footprint);
    return layout;
}

// The object of the only Footprint of `layout`, whose outline is convex: a roof 5 m up over its
// outline, and eaves 0.35 m wide along each of its edges, mitred where they meet, but along edge
// `narrower`, where they reach only `share` of the way out to the mitred ones, and are left out
// where that is 0. Its zero point is the grid's origin and its front looks south, so that the mesh
// is neither moved nor turned.
BuildingObject EavesAround(const Layout& layout, std::size_t narrower, double share) {
    const double widthM = 0.35;
    const double upM = 5.0;
    std::vector<std::array<double, 2>> corners;
    for (const CityGrammar::Detail::GridPoint& point : layout.mFootprints.front().mOutline) {
        corners.push_back({CityGrammar::Detail::GuToMetres(point.mEast),
                           CityGrammar::Detail::GuToMetres(point.mNorth)});
    }
    const std::size_t count = corners.size();
    // Out of each edge, and the outer corner of the eaves at each corner of the outline.
    std::vector<std::array<double, 2>> outs;
    for (std::size_t i = 0; i < count; ++i) {
        const std::array<double, 2>& from = corners[i];
        const std::array<double, 2>& to = corners[(i + 1) % count];
        const double lengthM = std::hypot(to[0] - from[0], to[1] - from[1]);
        outs.push_back({(to[1] - from[1]) / lengthM, -(to[0] - from[0]) / lengthM});
    }
    std::vector<std::array<double, 2>> outer;
    for (std::size_t i = 0; i < count; ++i) {
        const std::array<double, 2>& first = outs[(i + count - 1) % count];
        const std::array<double, 2>& second = outs[i];
        const double scaleM = widthM / (1.0 + (first[0] * second[0]) + (first[1] * second[1]));
        outer.push_back({corners[i][0] + (scaleM * (first[0] + second[0])),
                         corners[i][1] + (scaleM * (first[1] + second[1]))});
    }
    const auto at = [&](const std::array<double, 2>& point) {
        return Space{point[0], upM, -point[1]};
    };
    const Space up{0.0, 1.0, 0.0};
    FacadeMesh mesh;
    for (std::size_t i = 1; i + 1 < count; ++i) {
        AddFace(mesh, {at(corners[0]), at(corners[i]), at(corners[i + 1]), at(corners[i + 1])}, up);
    }
    // The point `times` of the way from the corner `i` of the outline to the outer one there.
    const auto outTo = [&](std::size_t i, double times) {
        return at({corners[i][0] + (times * (outer[i][0] - corners[i][0])),
                   corners[i][1] + (times * (outer[i][1] - corners[i][1]))});
    };
    for (std::size_t i = 0; i < count; ++i) {
        const double times = i == narrower ? share : 1.0;
        if (times > 0.0) {
            const std::size_t next = (i + 1) % count;
            AddFace(mesh, {at(corners[i]), at(corners[next]), outTo(next, times), outTo(i, times)},
                    up);
        }
    }
    mesh.mParts.push_back({.mColour = 0,
                           .mFirstPoint = 0,
                           .mPointCount = mesh.mPoints.size(),
                           .mFirstTriangle = 0,
                           .mTriangleCount = mesh.mTriangles.size()});
    return {.mFootprints = {0},
            .mZero = {.mEast = 0, .mNorth = 0},
            .mFacing = {.mEast = 0, .mNorth = -1},
            .mMesh = std::move(mesh)};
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

TEST(ObjectChecks, FindsStripsOfEavesThatDontMeetBesideATinyEdge) {
    std::size_t checked = 0;
    EXPECT_EQ(ObjectChecks::CornerFaultOf(TinyEdgeFootprint(), EavesAtTinyEdge(true), checked), "");
    EXPECT_EQ(checked, 1U);
    EXPECT_NE(ObjectChecks::CornerFaultOf(TinyEdgeFootprint(), EavesAtTinyEdge(false), checked)
                  .find("nothing covers"),
              std::string::npos);
    EXPECT_EQ(checked, 2U);
}

TEST(ObjectChecks, LeavesOutACornerWhoseTinyEdgeIsASharedWall) {
    std::size_t checked = 0;
    EXPECT_EQ(
        ObjectChecks::CornerFaultOf(TinyEdgeFootprint(1, true), EavesAtTinyEdge(false), checked),
        "");
    EXPECT_EQ(checked, 0U);
}

TEST(ObjectChecks, LooksAtTinyEdgesOfUpToTwoGridUnits) {
    // kCornerEdgeM: an edge of 2 grid units is tiny, and one of 3 is not.
    std::size_t checked = 0;
    EXPECT_NE(ObjectChecks::CornerFaultOf(TinyEdgeFootprint(2), EavesAtTinyEdge(false), checked),
              "");
    EXPECT_EQ(checked, 1U);
    EXPECT_EQ(ObjectChecks::CornerFaultOf(TinyEdgeFootprint(3), EavesAtTinyEdge(false), checked),
              "");
    EXPECT_EQ(checked, 1U);
}

TEST(ObjectChecks, FindsStripsOfEavesThatDontMeetBesideARunOfTinyEdges) {
    // A second tiny edge, of one grid unit to the south, follows the one to the east.
    Layout layout = TinyEdgeFootprint();
    Footprint& footprint = layout.mFootprints.front();
    footprint.mOutline.insert(footprint.mOutline.begin() + 2, {.mEast = 1, .mNorth = -1});
    footprint.mSharedWalls.assign(6, false);
    std::size_t checked = 0;
    EXPECT_EQ(ObjectChecks::CornerFaultOf(layout, EavesAtTinyEdge(true), checked), "");
    EXPECT_EQ(checked, 1U);
    EXPECT_NE(
        ObjectChecks::CornerFaultOf(layout, EavesAtTinyEdge(false), checked).find("nothing covers"),
        std::string::npos);
    EXPECT_EQ(checked, 2U);
    // With a shared wall in the run, the strips beside it needn't meet.
    footprint.mSharedWalls[1] = true;
    EXPECT_EQ(ObjectChecks::CornerFaultOf(layout, EavesAtTinyEdge(false), checked), "");
    EXPECT_EQ(checked, 2U);
}

TEST(ObjectChecks, CountsAPointAsCoveredUpToAMillimetreBesideATriangle) {
    // kCoverSlackM: 0.9 mm out of a side is covered, and 1.1 mm is not.
    ObjectChecks::TopView view;
    view.mTriangles.push_back({{{.mEast = 0.0, .mNorth = 0.0},
                                {.mEast = 4.0, .mNorth = 0.0},
                                {.mEast = 0.0, .mNorth = 3.0}}});
    EXPECT_TRUE(view.Covers({.mEast = 1.0, .mNorth = 1.0}));
    EXPECT_TRUE(view.Covers({.mEast = 1.0, .mNorth = -0.0009}));
    EXPECT_FALSE(view.Covers({.mEast = 1.0, .mNorth = -0.0011}));
}

TEST(ObjectChecks, FindsAShortEdgeWithoutEaves) {
    // Only the edge across the corner, 0.3 m long, is short.
    const Layout layout = CutCornerFootprint(0.3);
    std::size_t checked = 0;
    EXPECT_EQ(ObjectChecks::EdgeFaultOf(layout, EavesAround(layout, 3, 1.0), checked), "");
    EXPECT_EQ(checked, 1U);
    EXPECT_NE(ObjectChecks::EdgeFaultOf(layout, EavesAround(layout, 3, 0.0), checked)
                  .find("nothing covers"),
              std::string::npos);
    EXPECT_EQ(checked, 2U);
}

TEST(ObjectChecks, LooksOnlyAtEdgesShorterThanFourMetres) {
    // Twice kMostMitreReach times kWidestShippedEavesM: an edge of 3.9 m is short, and one of
    // 4.1 m is not.
    ASSERT_EQ(2.0 * CityGrammar::Detail::kMostMitreReach * ObjectChecks::kWidestShippedEavesM, 4.0);
    std::size_t checked = 0;
    const Layout shorter = CutCornerFootprint(3.9);
    EXPECT_NE(ObjectChecks::EdgeFaultOf(shorter, EavesAround(shorter, 3, 0.0), checked), "");
    EXPECT_EQ(checked, 1U);
    const Layout longer = CutCornerFootprint(4.1);
    EXPECT_EQ(ObjectChecks::EdgeFaultOf(longer, EavesAround(longer, 3, 0.0), checked), "");
    EXPECT_EQ(checked, 1U);
}

TEST(ObjectChecks, AsksForEavesOnAShortEdgeKEdgeShareOfTheWayOut) {
    // The middle of the outer line of the strip on the edge across the corner lies 0.35 m out of
    // it, so 2 % of the way are 7 mm, more than the millimetre that TopView::Covers allows.
    ASSERT_EQ(ObjectChecks::kEdgeShare, 0.8);
    const Layout layout = CutCornerFootprint(0.3);
    std::size_t checked = 0;
    EXPECT_EQ(ObjectChecks::EdgeFaultOf(layout, EavesAround(layout, 3, 0.82), checked), "");
    EXPECT_NE(ObjectChecks::EdgeFaultOf(layout, EavesAround(layout, 3, 0.78), checked), "");
    EXPECT_EQ(checked, 2U);
}
