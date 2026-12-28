#include "Ground/FlatArea.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "unit/Geometry/GeometryTestPoints.hpp"
#include "unit/Ground/ExampleAreas.hpp"
#include "unit/Ground/FlatAreaChecks.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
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
using CityGrammar::Detail::MeshPoint;
using CityGrammar::Detail::MetresToGu;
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

// Checks the mesh of an area that earcut can't cut as it is, near its rings only to
// kCrossingMarginGu.
void ExpectCoveredWithinMargin(const Rings& area) {
    const std::optional<GroundMesh> mesh = MakeFlatAreaMesh(area, 0.5, area.front().front());
    ASSERT_TRUE(mesh.has_value());
    EXPECT_EQ(FlatAreaChecks::FaultOf(area, 0.5, area.front().front(), *mesh, 200,
                                      FlatAreaChecks::kCrossingMarginGu),
              "");
}

TEST(FlatArea, CoversAnAreaWhoseHolesCrossByRounding) {
    EXPECT_TRUE(FlatAreaChecks::Crosses(ExampleAreas::HolesThatCross()));
    ASSERT_NO_FATAL_FAILURE(ExpectCoveredWithinMargin(ExampleAreas::HolesThatCross()));
}

TEST(FlatArea, CoversAnAreaWhoseHoleReachesThroughItsOuterRingByRounding) {
    EXPECT_TRUE(FlatAreaChecks::Crosses(ExampleAreas::HoleThroughTheOuterRing()));
    ASSERT_NO_FATAL_FAILURE(ExpectCoveredWithinMargin(ExampleAreas::HoleThroughTheOuterRing()));
}

TEST(FlatArea, CoversAnAreaWhoseOuterRingRunsBackBesideItself) {
    ASSERT_NO_FATAL_FAILURE(ExpectCoveredWithinMargin(ExampleAreas::OuterRingRunningBack()));
}

TEST(FlatArea, CoversAnAreaWhoseRingsCrossTheSameWayAtTheEdgeOfTheGrid) {
    const Rings here = ExampleAreas::HoleThroughTheOuterRing();
    Rings there = here;
    for (Ring& ring : there) {
        for (GridPoint& point : ring) {
            point = {.mEast = point.mEast + kGridLimitGu - 91241,
                     .mNorth = point.mNorth + kGridLimitGu - 137725};
        }
    }
    const std::optional<GroundMesh> meshHere = MakeFlatAreaMesh(here, 0.0, here[0][0]);
    const std::optional<GroundMesh> meshThere = MakeFlatAreaMesh(there, 0.0, there[0][0]);
    ASSERT_TRUE(meshHere.has_value());
    ASSERT_TRUE(meshThere.has_value());
    EXPECT_EQ(meshThere->mTriangles, meshHere->mTriangles);
    EXPECT_TRUE(std::ranges::equal(meshThere->mPoints, meshHere->mPoints, {}, &MeshPoint::mPosition,
                                   &MeshPoint::mPosition));
}

TEST(FlatArea, GivesNothingForAnAreaWithoutLand) {
    // A hole as large as the outer ring.
    EXPECT_EQ(
        MakeFlatAreaMesh(Rings{Square(0.0, 0.0, 10.0), Square(0.0, 0.0, 10.0, true)}, 0.0, kOrigin)
            .has_value(),
        false);
}

// A square of 100 m, turned, without `count` buildings of whole metres along its sides, which may
// overlap: the land of a Block that is built on as a whole. Corners that lie on slanted sides of
// others are rounded beside them, so in many of these areas rings cross.
std::vector<Rings> BlockWithoutBuildings(std::uint64_t seed, int count) {
    using GeometryTestPoints::DrawWithin;
    std::uint64_t index = 0;
    const auto draw = [&](std::int64_t low, std::int64_t high) {
        return static_cast<double>(DrawWithin(seed, index++, low, high));
    };
    const double sine = draw(0, 1000) / 1000.0;
    const double cosine = std::sqrt(1.0 - (sine * sine));
    const auto at = [&](double acrossM, double backM) {
        return GridPoint{.mEast = MetresToGu((acrossM * cosine) - (backM * sine)),
                         .mNorth = MetresToGu((acrossM * sine) + (backM * cosine))};
    };
    const auto rectangle = [&](double leftM, double frontM, double widthM, double depthM) {
        return Ring{at(leftM, frontM), at(leftM + widthM, frontM),
                    at(leftM + widthM, frontM + depthM), at(leftM, frontM + depthM)};
    };
    std::vector<Ring> buildings;
    for (int i = 0; i < count; ++i) {
        const double leftM = draw(0, 95);
        const double frontM = draw(0, 95);
        const double widthM = draw(3, 20);
        const double depthM = draw(3, 12);
        buildings.push_back(rectangle(leftM, frontM, widthM, depthM));
    }
    return BooleanAreas(BooleanOperation::Difference, Rings{rectangle(0.0, 0.0, 100.0, 100.0)},
                        buildings)
        .value_or(std::vector<Rings>{});
}

TEST(FlatArea, CoversTurnedBlocksWithoutTheirBuildings) {
    std::size_t crossing = 0;
    for (std::uint64_t seed = 1; seed <= 100; ++seed) {
        for (const Rings& area : BlockWithoutBuildings(seed, 30)) {
            const bool crosses = FlatAreaChecks::Crosses(area);
            crossing += crosses ? 1 : 0;
            const std::optional<GroundMesh> mesh = MakeFlatAreaMesh(area, 0.5, kOrigin);
            ASSERT_TRUE(mesh.has_value()) << "seed " << seed;
            ASSERT_EQ(FlatAreaChecks::FaultOf(area, 0.5, kOrigin, *mesh, 50,
                                              crosses ? FlatAreaChecks::kCrossingMarginGu : 0),
                      "")
                << "seed " << seed;
        }
    }
    // The areas this test is for.
    EXPECT_GE(crossing, 20U);
}

// Every system cuts an area into the same triangles, in the same order. Above 80 points earcut
// sorts them with std::sort, which leaves points of the same rank in another order on Windows than
// on Linux, and these areas have thousands of those. If this fails on one system only, that order
// shows; if it fails on all, earcut, Clipper2 or our code cuts differently than before.
TEST(FlatArea, CutsLargeAreasTheSameOnEverySystem) {
    using CityGrammar::Detail::MixBits;
    std::vector<Rings> areas{ExampleAreas::ManyHoles(), ExampleAreas::Holes(20),
                             ExampleAreas::Comb(1000), ExampleAreas::Jagged(4000)};
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        for (Rings& area : BlockWithoutBuildings(seed, 30)) {
            areas.push_back(std::move(area));
        }
    }
    std::uint64_t hash = 0;
    for (const Rings& area : areas) {
        const std::optional<GroundMesh> mesh = MakeFlatAreaMesh(area, 0.0, kOrigin);
        ASSERT_TRUE(mesh.has_value());
        for (const auto& point : mesh->mPoints) {
            for (const float value : point.mPosition) {
                hash = MixBits(hash ^ std::bit_cast<std::uint32_t>(value));
            }
        }
        for (const auto& triangle : mesh->mTriangles) {
            for (const std::uint32_t corner : triangle) {
                hash = MixBits(hash ^ corner);
            }
        }
    }
    EXPECT_EQ(hash, 14261482387049124901ULL);
}

// Random areas with holes, cut out by Clipper2, of which none is given up on.
TEST(FlatArea, CoversAThousandRandomAreasWithHolesExactlyOnce) {
    using GeometryTestPoints::DrawWithin;
    std::size_t withHoles = 0;
    std::size_t givenUp = 0;
    // Areas whose rings Clipper2 made cross by rounding. A Layout keeps what Clipper2 gives, and
    // CheckLayout doesn't look for two rings that cross, so these count like all others.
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
            const bool crosses = FlatAreaChecks::Crosses(area);
            crossing += crosses ? 1 : 0;
            ++withHoles;
            const GridPoint zero{draw(-kFlatAreaReachGu / 2, kFlatAreaReachGu / 2), draw(0, 5000)};
            const std::optional<GroundMesh> mesh = MakeFlatAreaMesh(area, 0.5, zero);
            if (!mesh.has_value()) {
                ++givenUp;
                continue;
            }
            ASSERT_EQ(FlatAreaChecks::FaultOf(area, 0.5, zero, *mesh, 50,
                                              crosses ? FlatAreaChecks::kCrossingMarginGu : 0),
                      "")
                << "seed " << seed;
        }
    }
    EXPECT_EQ(givenUp, 0U);
    // Crossings are rare here, so few areas are checked with a margin along their rings.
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
