#include "Ground/FlatArea.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "unit/Geometry/GeometryTestPoints.hpp"
#include "unit/Ground/ExampleAreas.hpp"
#include "unit/Ground/FlatAreaChecks.hpp"

#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace {

using CityGrammar::Detail::BooleanAreas;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::CoverFault;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GroundMesh;
using CityGrammar::Detail::kFlatAreaReachGu;
using CityGrammar::Detail::kGridLimitGu;
using CityGrammar::Detail::MakeFlatAreaMesh;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::TrianglesCoverArea;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using ExampleAreas::AtM;
using ExampleAreas::Square;

constexpr GridPoint kOrigin{};

// The area of a mesh's triangles seen from above, in square metres.
double AreaSquareM(const GroundMesh& mesh) {
    double twice = 0.0;
    for (const auto& triangle : mesh.mTriangles) {
        const auto& a = mesh.mPoints[triangle[0]].mPosition;
        const auto& b = mesh.mPoints[triangle[1]].mPosition;
        const auto& c = mesh.mPoints[triangle[2]].mPosition;
        // East is x and north is -z.
        twice += (static_cast<double>(b[0] - a[0]) * static_cast<double>(a[2] - c[2])) -
                 (static_cast<double>(a[2] - b[2]) * static_cast<double>(c[0] - a[0]));
    }
    return twice / 2.0;
}

// How many triangles of a mesh cover a point, given in metres east and north of its zero point,
// seen from above. The positions are exact, and so are the products for these small areas.
int TimesCovered(const GroundMesh& mesh, double eastM, double northM) {
    int covered = 0;
    for (const auto& triangle : mesh.mTriangles) {
        bool inside = true;
        for (std::size_t k = 0; k < 3; ++k) {
            const auto& from = mesh.mPoints[triangle[k]].mPosition;
            const auto& to = mesh.mPoints[triangle[(k + 1) % 3]].mPosition;
            const double side =
                (static_cast<double>(to[0] - from[0]) * (northM + static_cast<double>(from[2]))) -
                (static_cast<double>(from[2] - to[2]) * (eastM - static_cast<double>(from[0])));
            inside = inside && side > 0.0;
        }
        covered += inside ? 1 : 0;
    }
    return covered;
}

// Makes the mesh and checks it with the tests' own points; the mesh goes into `mesh`.
void ExpectCovered(const Rings& area, double heightM, const GridPoint& zero,
                   std::optional<GroundMesh>& mesh) {
    mesh = MakeFlatAreaMesh(area, heightM, zero);
    ASSERT_TRUE(mesh.has_value());
    EXPECT_EQ(FlatAreaChecks::FaultOf(area, heightM, zero, *mesh), "");
    EXPECT_EQ(AreaSquareM(*mesh), TwiceAreaToSquareMetres(TwiceSignedArea(area)));
}

TEST(FlatArea, ASquareWithASquareHoleGivesEightTrianglesAtItsHeight) {
    const Rings area = ExampleAreas::SquareWithHole();
    std::optional<GroundMesh> mesh;
    ASSERT_NO_FATAL_FAILURE(ExpectCovered(area, 1.5, kOrigin, mesh));
    EXPECT_EQ(mesh->mTriangles.size(), 8U);
    EXPECT_EQ(AreaSquareM(*mesh), 84.0);
    for (const auto& point : mesh->mPoints) {
        EXPECT_EQ(point.mPosition[1], 1.5F);
    }
    // No point of the hole is covered, at the corners of a lattice 0.5 m apart, its edge left out.
    for (int i = 1; i < 8; ++i) {
        for (int j = 1; j < 8; ++j) {
            EXPECT_EQ(TimesCovered(*mesh, 3.0 + (0.5 * i), 3.0 + (0.5 * j)), 0);
        }
    }
    EXPECT_EQ(TimesCovered(*mesh, 1.0, 2.0), 1);
}

TEST(FlatArea, LiesBelowTheGroundAtAHeightBelowZero) {
    std::optional<GroundMesh> mesh;
    ASSERT_NO_FATAL_FAILURE(ExpectCovered(ExampleAreas::SquareWithHole(), -0.25, kOrigin, mesh));
    EXPECT_EQ(mesh->mPoints.front().mPosition[1], -0.25F);
}

TEST(FlatArea, CoversAnAreaWithoutHolesExactlyOnce) {
    std::optional<GroundMesh> mesh;
    ASSERT_NO_FATAL_FAILURE(ExpectCovered({Square(0.0, 0.0, 10.0)}, 0.0, kOrigin, mesh));
    EXPECT_EQ(mesh->mTriangles.size(), 2U);
}

TEST(FlatArea, CoversAnAreaWithManyHolesExactlyOnce) {
    std::optional<GroundMesh> mesh;
    ASSERT_NO_FATAL_FAILURE(ExpectCovered(ExampleAreas::ManyHoles(), 0.0, kOrigin, mesh));
    // 4 + 25 * 4 points and 25 holes give n + 2h - 2 triangles, fewer where earcut leaves out a
    // point that its cuts to the holes put on a straight line.
    EXPECT_LE(mesh->mTriangles.size(), 104U + 50U - 2U);
}

TEST(FlatArea, CoversAnAreaWhoseHoleTouchesTheOuterRingExactlyOnce) {
    std::optional<GroundMesh> mesh;
    ASSERT_NO_FATAL_FAILURE(
        ExpectCovered(ExampleAreas::HoleTouchingTheOuterRing(), 0.0, kOrigin, mesh));
}

TEST(FlatArea, CoversAnAreaWhoseOuterRingTouchesItselfExactlyOnce) {
    std::optional<GroundMesh> mesh;
    ASSERT_NO_FATAL_FAILURE(
        ExpectCovered(ExampleAreas::OuterRingTouchingItself(), 0.0, kOrigin, mesh));
    EXPECT_EQ(AreaSquareM(*mesh), 200.0);
}

TEST(FlatArea, GivesTheRightAreaWithPointsInTheMiddleOfStraightSides) {
    std::optional<GroundMesh> mesh;
    ASSERT_NO_FATAL_FAILURE(
        ExpectCovered(ExampleAreas::PointsOnStraightSides(), 0.0, kOrigin, mesh));
    EXPECT_EQ(AreaSquareM(*mesh), (12.0 * 4.0) + (8.0 * 4.0));
}

TEST(FlatArea, CoversATriangle) {
    std::optional<GroundMesh> mesh;
    ASSERT_NO_FATAL_FAILURE(
        ExpectCovered({{AtM(0.0, 0.0), AtM(7.0, 1.0), AtM(2.0, 5.0)}}, 0.0, kOrigin, mesh));
    EXPECT_EQ(mesh->mTriangles.size(), 1U);
}

TEST(FlatArea, CoversAnAreaWithAPartOneGridUnitWide) {
    // Two squares of 10 m joined by a strip 5 m long and 1 grid unit wide.
    const auto above = [](GridPoint point) {
        return GridPoint{.mEast = point.mEast, .mNorth = point.mNorth + 1};
    };
    const Rings area{{AtM(0.0, 0.0), AtM(10.0, 0.0), AtM(10.0, 5.0), AtM(15.0, 5.0), AtM(15.0, 0.0),
                      AtM(25.0, 0.0), AtM(25.0, 10.0), AtM(15.0, 10.0), above(AtM(15.0, 5.0)),
                      above(AtM(10.0, 5.0)), AtM(10.0, 10.0), AtM(0.0, 10.0)}};
    std::optional<GroundMesh> mesh;
    ASSERT_NO_FATAL_FAILURE(ExpectCovered(area, 0.0, kOrigin, mesh));
}

TEST(FlatArea, CoversAnAreaWithSeveralThousandPoints) {
    std::optional<GroundMesh> mesh;
    ASSERT_NO_FATAL_FAILURE(ExpectCovered(ExampleAreas::Comb(4000), 0.0, kOrigin, mesh));
}

TEST(FlatArea, CoversAJaggedRingWithSeveralThousandPoints) {
    std::optional<GroundMesh> mesh;
    ASSERT_NO_FATAL_FAILURE(ExpectCovered(ExampleAreas::Jagged(4000), 0.0, kOrigin, mesh));
}

TEST(FlatArea, CoversAnAreaWithSeveralHundredHoles) {
    std::optional<GroundMesh> mesh;
    ASSERT_NO_FATAL_FAILURE(ExpectCovered(ExampleAreas::Holes(20), 0.0, kOrigin, mesh));
}

// How long these take is in the pull request, from the times the tests print.
TEST(FlatArea, CoversRingsOfTenThousandPoints) {
    for (const Rings& area :
         {ExampleAreas::Comb(10000), ExampleAreas::Jagged(10000), ExampleAreas::Holes(50)}) {
        std::size_t points = 0;
        for (const Ring& ring : area) {
            points += ring.size();
        }
        EXPECT_GE(points, 10000U);
        const std::optional<GroundMesh> mesh = MakeFlatAreaMesh(area, 0.0, kOrigin);
        ASSERT_TRUE(mesh.has_value());
        EXPECT_EQ(AreaSquareM(*mesh), TwiceAreaToSquareMetres(TwiceSignedArea(area)));
    }
}

TEST(FlatArea, GivesTheSameMeshAtTheEdgeOfTheGridBitForBit) {
    const Rings here = ExampleAreas::ManyHoles();
    const GridPoint zeroHere = AtM(15.0, 15.0);
    const std::optional<GroundMesh> meshHere = MakeFlatAreaMesh(here, 2.0, zeroHere);
    ASSERT_TRUE(meshHere.has_value());
    // Moved so that the area's north-east corner lies on the grid's limit.
    const GridPoint shift{.mEast = kGridLimitGu - AtM(30.0, 0.0).mEast,
                          .mNorth = kGridLimitGu - AtM(0.0, 30.0).mNorth};
    Rings there = here;
    for (Ring& ring : there) {
        for (GridPoint& point : ring) {
            point = {.mEast = point.mEast + shift.mEast, .mNorth = point.mNorth + shift.mNorth};
        }
    }
    const GridPoint zeroThere{.mEast = zeroHere.mEast + shift.mEast,
                              .mNorth = zeroHere.mNorth + shift.mNorth};
    const std::optional<GroundMesh> meshThere = MakeFlatAreaMesh(there, 2.0, zeroThere);
    ASSERT_TRUE(meshThere.has_value());
    EXPECT_EQ(meshThere->mTriangles, meshHere->mTriangles);
    ASSERT_EQ(meshThere->mPoints.size(), meshHere->mPoints.size());
    for (std::size_t i = 0; i < meshHere->mPoints.size(); ++i) {
        for (std::size_t k = 0; k < 3; ++k) {
            EXPECT_EQ(std::bit_cast<std::uint32_t>(meshThere->mPoints[i].mPosition[k]),
                      std::bit_cast<std::uint32_t>(meshHere->mPoints[i].mPosition[k]));
        }
    }
}

TEST(FlatArea, ReachesSixteenKilometresFromItsZeroPoint) {
    const Rings area{Square(0.0, 0.0, 16384.0)};
    const GridPoint zero{.mEast = kFlatAreaReachGu, .mNorth = 0};
    std::optional<GroundMesh> mesh;
    ASSERT_NO_FATAL_FAILURE(ExpectCovered(area, 0.0, zero, mesh));
    EXPECT_EQ(mesh->mPoints.front().mPosition[0], -16384.0F);
}

// Random areas with holes, cut out by Clipper2, of which none is given up on.
TEST(FlatArea, CoversAThousandRandomAreasWithHolesExactlyOnce) {
    using GeometryTestPoints::DrawWithin;
    std::size_t withHoles = 0;
    std::size_t givenUp = 0;
    // Areas whose rings Clipper2 made cross by rounding, which a Layout never holds.
    std::size_t crossing = 0;
    for (std::uint64_t seed = 1; withHoles < 1000; ++seed) {
        // Overlapping triangles and squares, with small triangles and squares taken out of them.
        std::vector<Ring> subjects;
        std::vector<Ring> clips;
        std::uint64_t index = 0;
        const auto draw = [&](std::int64_t low, std::int64_t high) {
            return DrawWithin(seed, index++, low, high);
        };
        for (int i = 0; i < 4; ++i) {
            const std::int64_t east = draw(0, 3000);
            const std::int64_t north = draw(0, 3000);
            const std::int64_t size = draw(500, 2500);
            if (i % 2 == 0) {
                subjects.push_back({{east, north},
                                    {east + size, north},
                                    {east + size, north + size},
                                    {east, north + size}});
            } else {
                const GridPoint a{draw(0, 5000), draw(0, 5000)};
                const GridPoint b{draw(0, 5000), draw(0, 5000)};
                const GridPoint c{draw(0, 5000), draw(0, 5000)};
                subjects.push_back({a, b, c});
            }
        }
        for (int i = 0; i < 12; ++i) {
            const std::int64_t east = draw(0, 5000);
            const std::int64_t north = draw(0, 5000);
            const std::int64_t size = draw(20, 400);
            if (i % 2 == 0) {
                clips.push_back({{east, north},
                                 {east + size, north},
                                 {east + size, north + size},
                                 {east, north + size}});
            } else {
                clips.push_back({{east, north},
                                 {east + size, north + draw(-size, size)},
                                 {east + draw(-size, size), north + size}});
            }
        }
        const auto areas = BooleanAreas(BooleanOperation::Difference, subjects, clips);
        ASSERT_TRUE(areas.has_value());
        for (const Rings& area : *areas) {
            if (area.size() < 2) {
                continue;
            }
            if (FlatAreaChecks::Crosses(area)) {
                ++crossing;
                continue;
            }
            ++withHoles;
            const GridPoint zero{draw(-kFlatAreaReachGu / 2, kFlatAreaReachGu / 2), draw(0, 5000)};
            const std::optional<GroundMesh> mesh = MakeFlatAreaMesh(area, 0.5, zero);
            if (!mesh.has_value()) {
                ++givenUp;
                continue;
            }
            ASSERT_EQ(FlatAreaChecks::FaultOf(area, 0.5, zero, *mesh, 50), "") << "seed " << seed;
        }
    }
    EXPECT_EQ(givenUp, 0U);
    // The crossings are rare, but the check finds them.
    EXPECT_GT(crossing, 0U);
    EXPECT_LT(crossing, 50U);
}

// The exact check on earcut's result, with a known mistake for each thing it checks.
TEST(FlatArea, TheCheckPassesTrianglesThatCoverTheArea) {
    const Rings area{Square(0.0, 0.0, 10.0)};
    const std::vector<std::array<std::uint32_t, 3>> triangles{{0, 1, 2}, {0, 2, 3}};
    EXPECT_EQ(TrianglesCoverArea(area, triangles), std::nullopt);
}

TEST(FlatArea, TheCheckFindsACornerThatIsntAPointOfTheArea) {
    const Rings area{Square(0.0, 0.0, 10.0)};
    const std::vector<std::array<std::uint32_t, 3>> triangles{{0, 1, 2}, {0, 2, 4}};
    EXPECT_EQ(TrianglesCoverArea(area, triangles), CoverFault::IndexOutside);
}

TEST(FlatArea, TheCheckFindsATriangleWithoutArea) {
    // The area is right, but one triangle has none: two corners at the same point.
    const Rings area{Square(0.0, 0.0, 10.0)};
    const std::vector<std::array<std::uint32_t, 3>> triangles{{0, 1, 2}, {0, 2, 3}, {0, 0, 2}};
    EXPECT_EQ(TrianglesCoverArea(area, triangles), CoverFault::NoArea);
}

TEST(FlatArea, TheCheckFindsAClockwiseTriangle) {
    // A triangle and the same one clockwise add up to nothing, so only their direction is wrong.
    const Rings area{Square(0.0, 0.0, 10.0)};
    const std::vector<std::array<std::uint32_t, 3>> triangles{
        {0, 1, 2}, {0, 2, 3}, {0, 1, 3}, {0, 3, 1}};
    EXPECT_EQ(TrianglesCoverArea(area, triangles), CoverFault::NoArea);
}

TEST(FlatArea, TheCheckFindsTrianglesWithTheWrongArea) {
    const Rings area = ExampleAreas::SquareWithHole();
    // The outer square in two triangles, over its hole.
    const std::vector<std::array<std::uint32_t, 3>> triangles{{0, 1, 2}, {0, 2, 3}};
    EXPECT_EQ(TrianglesCoverArea(area, triangles), CoverFault::WrongArea);
}

} // namespace
