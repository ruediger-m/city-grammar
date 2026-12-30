#include "Facades/BuildingAdditions.hpp"

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "unit/Buildings/MeshChecks.hpp"
#include "unit/Facades/ExampleAdditions.hpp"
#include "unit/Facades/ExampleWalls.hpp"
#include "unit/Facades/FacadeChecks.hpp"
#include "unit/Facades/WholeBuildings.hpp"
#include "unit/Roofs/SkeletonOutlines.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <numeric>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using CityGrammar::Detail::Building;
using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::kEavesMeetM;
using CityGrammar::Detail::kMostMitreReach;
using CityGrammar::Detail::kOnWallM;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::MakeBuildingAdditions;
using CityGrammar::Detail::MakeBuildingMesh;
using CityGrammar::Detail::MeshPiece;
using CityGrammar::Detail::MeshPoint;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::PieceKind;
using CityGrammar::Detail::RoofKind;
using ExampleAdditions::FlatHouse;
using ExampleAdditions::House;
using ExampleAdditions::LHouse;
using ExampleAdditions::Look;
using ExampleWalls::ColourIndex;
using FacadeChecks::Distance;
using FacadeChecks::Turned;
using SkeletonOutlines::At;

namespace {

constexpr std::array<LevelOfDetail, 3> kLevels{LevelOfDetail::Full, LevelOfDetail::Simpler,
                                               LevelOfDetail::WallsAndRoofs};

// What MakeBuildingAdditions makes of `building`, whose mesh is `buildingMesh`, failing the test
// on a fault of the mesh.
FacadeMesh MadeFrom(const Building& building, const BuildingMesh& buildingMesh,
                    const BuildingLook& look, LevelOfDetail detail = LevelOfDetail::Full) {
    const FacadeMesh mesh = MakeBuildingAdditions(building, buildingMesh, look, detail);
    const std::string fault = FacadeChecks::FaultOf(mesh);
    EXPECT_EQ(fault, "");
    return mesh;
}

// What MakeBuildingAdditions makes of `building`, failing the test on a fault of the mesh.
FacadeMesh Made(const Building& building, const BuildingLook& look,
                LevelOfDetail detail = LevelOfDetail::Full) {
    return MadeFrom(building, MakeBuildingMesh(building), look, detail);
}

// A point of a mesh: east, north and up, in metres.
struct Spot {
    double mEast = 0.0;
    double mNorth = 0.0;
    double mUp = 0.0;
};

Spot SpotOf(const std::array<float, 3>& position) {
    return {.mEast = static_cast<double>(position[0]),
            .mNorth = -static_cast<double>(position[2]),
            .mUp = static_cast<double>(position[1])};
}

const FacadePart* PartOf(const FacadeMesh& mesh, std::string_view colour) {
    for (const FacadePart& part : mesh.mParts) {
        if (part.mColour == ColourIndex(colour)) {
            return &part;
        }
    }
    return nullptr;
}

std::vector<Spot> SpotsOf(const FacadeMesh& mesh, std::string_view colour) {
    std::vector<Spot> spots;
    if (const FacadePart* part = PartOf(mesh, colour)) {
        for (std::size_t p = part->mFirstPoint; p < part->mFirstPoint + part->mPointCount; ++p) {
            spots.push_back(SpotOf(mesh.mPoints[p].mPosition));
        }
    }
    return spots;
}

std::set<std::string> ColoursOf(const FacadeMesh& mesh) {
    std::set<std::string> colours;
    for (const FacadePart& part : mesh.mParts) {
        colours.insert(std::string(CityGrammar::Detail::Colours()[part.mColour].mName));
    }
    return colours;
}

// The smallest box around points.
struct Box {
    Spot mLow{.mEast = 1e9, .mNorth = 1e9, .mUp = 1e9};
    Spot mHigh{.mEast = -1e9, .mNorth = -1e9, .mUp = -1e9};

    void Add(const Spot& spot) {
        mLow = {.mEast = std::min(mLow.mEast, spot.mEast),
                .mNorth = std::min(mLow.mNorth, spot.mNorth),
                .mUp = std::min(mLow.mUp, spot.mUp)};
        mHigh = {.mEast = std::max(mHigh.mEast, spot.mEast),
                 .mNorth = std::max(mHigh.mNorth, spot.mNorth),
                 .mUp = std::max(mHigh.mUp, spot.mUp)};
    }
    [[nodiscard]] double WidthM() const { return mHigh.mEast - mLow.mEast; }
    [[nodiscard]] double DepthM() const { return mHigh.mNorth - mLow.mNorth; }
};

Box BoxOf(const std::vector<Spot>& spots) {
    Box box;
    for (const Spot& spot : spots) {
        box.Add(spot);
    }
    return box;
}

// The box around the whole roof: the slopes of the building's mesh, and the eaves of the colours
// `colours` that were added.
Box RoofBox(const Building& building, const FacadeMesh& added,
            const std::vector<std::string_view>& colours) {
    Box box;
    const BuildingMesh mesh = MakeBuildingMesh(building);
    for (const MeshPiece& piece : mesh.mPieces) {
        if (piece.mKind == PieceKind::WallBelowEaves) {
            continue;
        }
        for (std::size_t p = piece.mFirstPoint; p < piece.mFirstPoint + piece.mPointCount; ++p) {
            box.Add(SpotOf(mesh.mPoints[p].mPosition));
        }
    }
    for (const std::string_view colour : colours) {
        for (const Spot& spot : SpotsOf(added, colour)) {
            box.Add(spot);
        }
    }
    return box;
}

// The faces of a part: groups of triangles that share points.
std::size_t FacesOf(const FacadeMesh& mesh, std::string_view colour) {
    const FacadePart* part = PartOf(mesh, colour);
    if (part == nullptr) {
        return 0;
    }
    std::vector<std::size_t> parent(part->mPointCount);
    std::iota(parent.begin(), parent.end(), std::size_t{0});
    const auto root = [&](std::size_t at) {
        while (parent[at] != at) {
            at = parent[at];
        }
        return at;
    };
    for (std::size_t t = part->mFirstTriangle; t < part->mFirstTriangle + part->mTriangleCount;
         ++t) {
        for (std::size_t k = 1; k < 3; ++k) {
            parent[root(mesh.mTriangles[t][k] - part->mFirstPoint)] =
                root(mesh.mTriangles[t][0] - part->mFirstPoint);
        }
    }
    std::size_t faces = 0;
    for (std::size_t p = 0; p < parent.size(); ++p) {
        faces += root(p) == p ? 1U : 0U;
    }
    return faces;
}

// How many triangles of `colour` have a normal whose up is within the limits.
std::size_t TrianglesFacing(const FacadeMesh& mesh, std::string_view colour, double lowestUp,
                            double highestUp) {
    const FacadePart* part = PartOf(mesh, colour);
    std::size_t count = 0;
    for (std::size_t t = part == nullptr ? 0 : part->mFirstTriangle;
         part != nullptr && t < part->mFirstTriangle + part->mTriangleCount; ++t) {
        const double up = static_cast<double>(mesh.mPoints[mesh.mTriangles[t][0]].mNormal[1]);
        count += up >= lowestUp && up <= highestUp ? 1U : 0U;
    }
    return count;
}

// The lowest point of `colour` on the line east = `atM` with `east`, or else north = `atM`.
double LowestAlong(const FacadeMesh& mesh, std::string_view colour, bool east, double atM) {
    double lowest = 1e9;
    for (const Spot& spot : SpotsOf(mesh, colour)) {
        if (std::fabs((east ? spot.mEast : spot.mNorth) - atM) < 1e-4) {
            lowest = std::min(lowest, spot.mUp);
        }
    }
    return lowest;
}

// How many top faces of `colours`, by default the roof's, cover `east`, `north`, seen from above.
std::size_t CoversAt(const FacadeMesh& mesh, double east, double north,
                     std::initializer_list<std::string_view> colours = {"red", "slate"}) {
    std::size_t count = 0;
    for (const std::string_view colour : colours) {
        const FacadePart* part = PartOf(mesh, colour);
        for (std::size_t t = part == nullptr ? 0 : part->mFirstTriangle;
             part != nullptr && t < part->mFirstTriangle + part->mTriangleCount; ++t) {
            std::array<Spot, 3> corners{};
            for (std::size_t k = 0; k < 3; ++k) {
                corners[k] = SpotOf(mesh.mPoints[mesh.mTriangles[t][k]].mPosition);
            }
            bool inside = true;
            for (std::size_t k = 0; k < 3; ++k) {
                const Spot& a = corners[k];
                const Spot& b = corners[(k + 1) % 3];
                const double cross = ((b.mEast - a.mEast) * (north - a.mNorth)) -
                                     ((b.mNorth - a.mNorth) * (east - a.mEast));
                inside = inside && cross > 0.0;
            }
            count += inside ? 1U : 0U;
        }
    }
    return count;
}

// How far the point of `mesh` furthest from the outline of `building` lies from it, seen from
// above, in metres: 0 for one inside.
double FurthestFromOutlineM(const FacadeMesh& mesh, const Building& building) {
    const std::vector<MeshChecks::GroundPoint> outline = MeshChecks::OutlineOf(building);
    double furthestM = 0.0;
    for (const MeshPoint& point : mesh.mPoints) {
        const Spot spot = SpotOf(point.mPosition);
        furthestM = std::max(furthestM, MeshChecks::DistanceToOutlineM(
                                            outline, {.mEast = spot.mEast, .mNorth = spot.mNorth}));
    }
    return furthestM;
}

// A right-angled corner at the grid's origin, with an edge of one grid unit east between the edge
// from the north-east and the one to the south-south-east, as rounding to the grid leaves it.
CityGrammar::Detail::Ring TinyEdgeOutline() {
    const auto plus = [](const GridPoint& point, double eastM, double northM) {
        return GridPoint{.mEast = point.mEast + MetresToGu(eastM),
                         .mNorth = point.mNorth + MetresToGu(northM)};
    };
    const GridPoint tinyEnd{.mEast = 1, .mNorth = 0};
    const GridPoint south = plus(tinyEnd, 3.0, -9.0);
    const GridPoint east = plus(south, 12.0, 4.0);
    const CityGrammar::Detail::Ring outline{GridPoint{}, tinyEnd, south, east,
                                            plus(east, -3.0, 9.0)};
    return outline;
}

// The look of the tests with a plinth `heightM` high and without eaves.
BuildingLook WithPlinth(double heightM) {
    return Look(0.0, heightM);
}

} // namespace

// ---- Eaves and the thickness of the roof

TEST(BuildingAdditions, GivesTheGabledHouseEavesThatEndLowerAndAThickRoof) {
    const Building house = House();
    const FacadeMesh full = Made(house, Look());
    // 5 m - 0.35 x 1.05 on top, and 0.14 lower underneath.
    EXPECT_NEAR(BoxOf(SpotsOf(full, "red")).mLow.mUp, 4.6325, 0.001);
    EXPECT_NEAR(BoxOf(SpotsOf(full, "roof_edge")).mLow.mUp, 4.4925, 0.001);
    const Box roof = RoofBox(house, full, {"red", "roof_edge"});
    EXPECT_NEAR(roof.WidthM(), 10.44, 0.001);
    EXPECT_NEAR(roof.DepthM(), 8.70, 0.001);
    EXPECT_NEAR(roof.mLow.mEast, -0.22, 0.001);
    EXPECT_NEAR(roof.mLow.mNorth, -0.35, 0.001);
}

TEST(BuildingAdditions, EndsTheEavesAtTheLineOfASharedWall) {
    Building house = House();
    house.mSides = {EdgeSide::Street, EdgeSide::Other, EdgeSide::Other, EdgeSide::SharedWall};
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        const FacadeMesh mesh = Made(house, Look(), detail);
        const Box roof = RoofBox(house, mesh, {"red", "roof_edge"});
        EXPECT_NEAR(roof.WidthM(), 10.22, 0.001);
        EXPECT_NEAR(roof.DepthM(), 8.70, 0.001);
        for (const FacadePart& part : mesh.mParts) {
            for (std::size_t p = part.mFirstPoint; p < part.mFirstPoint + part.mPointCount; ++p) {
                EXPECT_GE(SpotOf(mesh.mPoints[p].mPosition).mEast, -1e-5);
            }
        }
    }
}

TEST(BuildingAdditions, GivesAHippedRoofTheSameEavesOnAllFourSides) {
    const Building house = House(RoofKind::Hipped, 0.9);
    const FacadeMesh mesh = Made(house, Look(0.5));
    // 5 m - 0.5 x 0.9.
    EXPECT_NEAR(LowestAlong(mesh, "red", true, -0.5), 4.55, 0.001);
    EXPECT_NEAR(LowestAlong(mesh, "red", true, 10.5), 4.55, 0.001);
    EXPECT_NEAR(LowestAlong(mesh, "red", false, -0.5), 4.55, 0.001);
    EXPECT_NEAR(LowestAlong(mesh, "red", false, 8.5), 4.55, 0.001);
    EXPECT_NEAR(BoxOf(SpotsOf(mesh, "red")).mLow.mUp, 4.55, 0.001);
    const Box roof = RoofBox(house, mesh, {"red", "roof_edge"});
    EXPECT_NEAR(roof.WidthM(), 11.0, 0.001);
    EXPECT_NEAR(roof.DepthM(), 9.0, 0.001);
}

TEST(BuildingAdditions, StartsTheEavesOfAMansardAndOfARoofSteepToTheStreetWhereTheirSlopesDo) {
    // 5 m - 0.12 x 2.6.
    const FacadeMesh mansard = Made(House(RoofKind::Mansard), Look(0.12));
    EXPECT_NEAR(BoxOf(SpotsOf(mansard, "red")).mLow.mUp, 4.688, 0.001);
    EXPECT_TRUE(SpotsOf(mansard, "slate").empty());
    // 5 m - 0.2 x 1.7 at the street, and 5.9 m - 0.2 x 0.16 in the upper colour at the yard.
    const FacadeMesh steep = Made(House(RoofKind::SteepToStreet), Look(0.2));
    EXPECT_NEAR(LowestAlong(steep, "red", false, -0.2), 4.66, 0.001);
    EXPECT_NEAR(BoxOf(SpotsOf(steep, "red")).mLow.mUp, 4.66, 0.001);
    EXPECT_NEAR(LowestAlong(steep, "slate", false, 8.2), 5.868, 0.001);
    EXPECT_NEAR(BoxOf(SpotsOf(steep, "slate")).mLow.mUp, 5.868, 0.001);
}

TEST(BuildingAdditions, GivesAnLEavesWithoutAGapOrAnOverlap) {
    // The L turns inwards at (10, 10), and outwards at each of its other corners. Its gabled roof
    // has gables on the sides that face east and west, so its strips there are 0.22 m wide.
    const double overhangM = 0.35;
    for (const RoofKind roof : {RoofKind::Hipped, RoofKind::Gabled}) {
        const FacadeMesh mesh = Made(LHouse(roof), Look(overhangM));
        std::size_t checked = 0;
        for (const auto [cornerEast, cornerNorth, eastOut, northOut] :
             {std::array{10.0, 10.0, 1.0, 1.0}, std::array{30.0, 10.0, 1.0, 1.0},
              std::array{0.0, 0.0, -1.0, -1.0}, std::array{10.0, 20.0, 1.0, 1.0}}) {
            const bool inwards = cornerEast == 10.0 && cornerNorth == 10.0;
            for (int i = 0; i < 37; ++i) {
                for (int j = 0; j < 37; ++j) {
                    // Off every line the strips are cut along.
                    const double eastM = (static_cast<double>(i) * 0.0213) - 0.3866;
                    const double northM = (static_cast<double>(j) * 0.0219) - 0.3889;
                    const double east = cornerEast + (eastOut * eastM);
                    const double north = cornerNorth + (northOut * northM);
                    // Outside the L and within the overhang of it, seen from the corner.
                    const bool outside =
                        inwards ? (eastM > 0.0 && northM > 0.0) : (eastM > 0.0 || northM > 0.0);
                    const double gableM = roof == RoofKind::Gabled ? 0.22 : overhangM;
                    const bool covered = inwards ? (eastM < gableM || northM < overhangM)
                                                 : (eastM < gableM && northM < overhangM);
                    const std::size_t expected = outside && covered ? 1 : 0;
                    EXPECT_EQ(CoversAt(mesh, east, north), expected)
                        << CityGrammar::Detail::NameOf(roof) << " at " << east << ", " << north;
                    ++checked;
                }
            }
        }
        EXPECT_GT(checked, 4000U);
    }
}

TEST(BuildingAdditions, LaysTheTopOfTheEavesInThePlaneOfTheSlopeItGoesOnFrom) {
    std::vector<Building> buildings;
    for (const RoofKind roof :
         {RoofKind::Gabled, RoofKind::Hipped, RoofKind::Mansard, RoofKind::SteepToStreet}) {
        buildings.push_back(House(roof));
        buildings.push_back(LHouse(roof));
    }
    std::size_t checked = 0;
    for (const Building& building : buildings) {
        const BuildingMesh mesh = MakeBuildingMesh(building);
        const FacadeMesh added = Made(building, Look());
        // The planes of the slopes: a normal and a point.
        std::vector<std::array<Spot, 2>> planes;
        for (const MeshPiece& piece : mesh.mPieces) {
            if (piece.mKind == PieceKind::FirstSlope || piece.mKind == PieceKind::SecondSlope) {
                planes.push_back({SpotOf(mesh.mPoints[piece.mFirstPoint].mNormal),
                                  SpotOf(mesh.mPoints[piece.mFirstPoint].mPosition)});
            }
        }
        for (const std::string_view colour : {"red", "slate"}) {
            const FacadePart* part = PartOf(added, colour);
            for (std::size_t t = part == nullptr ? 0 : part->mFirstTriangle;
                 part != nullptr && t < part->mFirstTriangle + part->mTriangleCount; ++t) {
                const bool inPlane = std::ranges::any_of(planes, [&](const auto& plane) {
                    return std::ranges::all_of(added.mTriangles[t], [&](std::uint32_t index) {
                        const Spot spot = SpotOf(added.mPoints[index].mPosition);
                        const Spot& normal = plane[0];
                        const Spot& at = plane[1];
                        // How far above or below the plane, straight up.
                        const double offM = ((normal.mEast * (spot.mEast - at.mEast)) +
                                             (normal.mNorth * (spot.mNorth - at.mNorth)) +
                                             (normal.mUp * (spot.mUp - at.mUp))) /
                                            normal.mUp;
                        return std::fabs(offM) <= 0.001;
                    });
                });
                EXPECT_TRUE(inPlane) << "triangle " << t;
                ++checked;
            }
        }
    }
    EXPECT_GT(checked, 50U);
}

TEST(BuildingAdditions, TakesASlopeAsEndingOnAGableWhenItsCornersLieWithinKOnWallMOfItsLine) {
    // The whole mesh moved east: on both sides, the corners of the slopes lie that far off the
    // gables.
    const Building house = House();
    for (const auto [share, gable] : {std::pair{0.9, true}, std::pair{1.1, false}}) {
        BuildingMesh mesh = MakeBuildingMesh(house);
        for (MeshPoint& point : mesh.mPoints) {
            point.mPosition[0] += static_cast<float>(share * kOnWallM);
        }
        const Box top = BoxOf(SpotsOf(MadeFrom(house, mesh, Look()), "red"));
        EXPECT_NEAR(top.mLow.mEast, gable ? -0.22 : 0.0, 0.01) << share;
        EXPECT_NEAR(top.mHigh.mEast, gable ? 10.22 : 10.0, 0.01) << share;
    }
}

TEST(BuildingAdditions, SplitsTheEavesAtACornerWhereTheSlopesAreMoreThanKEavesMeetMApart) {
    // The slope at the street raised: at its two corners it is that much higher than the slopes
    // beside it.
    const Building house = House(RoofKind::Hipped, 0.9);
    const std::size_t meeting = FacesOf(Made(house, Look()), "red");
    for (const auto [share, split] : {std::pair{0.9, false}, std::pair{1.1, true}}) {
        BuildingMesh mesh = MakeBuildingMesh(house);
        std::size_t raised = 0;
        for (const MeshPiece& piece : mesh.mPieces) {
            if (piece.mKind != PieceKind::FirstSlope || piece.mEdge != std::size_t{0}) {
                continue;
            }
            for (std::size_t p = piece.mFirstPoint; p < piece.mFirstPoint + piece.mPointCount;
                 ++p) {
                mesh.mPoints[p].mPosition[1] += static_cast<float>(share * kEavesMeetM);
                ++raised;
            }
        }
        ASSERT_GT(raised, 0U);
        const std::size_t faces = FacesOf(MadeFrom(house, mesh, Look()), "red");
        // A split corner gives the lower slope a second face, beyond the mitre.
        EXPECT_EQ(faces, split ? meeting + 2 : meeting) << share;
    }
}

TEST(BuildingAdditions, KeepsTheEavesNearACornerWhereTwoEdgesAreAlmostParallel) {
    // The east side of the house turns by 50 grid units over its upper 4 m, about 1 in 80, and the
    // edge before or after the turn is a shared wall: the strip of 0.22 m over the gable, or of
    // 0.35 m under a hipped roof, meets a strip without width. Their outer lines would cross some
    // 18 or 28 m away. No point may lie further than the corner of eaves 0.35 m wide on both sides
    // where the outline turns by a little more than a right angle, 0.35 m / cos 45.7°.
    const double turnM = 50.0 / static_cast<double>(CityGrammar::Detail::kGridUnitsPerMetre);
    const CityGrammar::Detail::Ring outline{At(0.0, 0.0), At(10.0, 0.0), At(10.0, 4.0),
                                            At(10.0 + turnM, 8.0), At(0.0, 8.0)};
    for (const std::size_t shared : {std::size_t{1}, std::size_t{2}}) {
        std::vector<EdgeSide> sides(5, EdgeSide::Other);
        sides[0] = EdgeSide::Street;
        sides[shared] = EdgeSide::SharedWall;
        for (const RoofKind roof : {RoofKind::Gabled, RoofKind::Hipped}) {
            const Building house = WholeBuildings::Make(outline, sides, roof, 1.05, 5.0);
            for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
                const FacadeMesh mesh = Made(house, Look(), detail);
                ASSERT_FALSE(mesh.mTriangles.empty());
                EXPECT_LT(FurthestFromOutlineM(mesh, house), 0.51)
                    << "shared wall " << shared << ", " << CityGrammar::Detail::NameOf(roof);
            }
        }
    }
}

TEST(BuildingAdditions, EndsTheEavesAtTheLineOfASharedWallOnlyWithinKMostMitreReachOfTheCorner) {
    // The street edge, with eaves 0.35 m wide, meets a shared wall that turns from it by 1 in 4.12
    // or by 1 in 3.93, as the sine of the angle: their mitre lies 4.12 or 3.93 times 0.35 m away.
    for (const auto [east, north, mitre] :
         {std::tuple{4.0, 1.0, false}, std::tuple{19.0, 5.0, true}}) {
        const double reach = std::hypot(east, north) / north;
        ASSERT_EQ(reach <= kMostMitreReach, mitre) << reach;
        const double scale = 8.0 / north;
        const CityGrammar::Detail::Ring outline{At(0.0, 0.0), At(10.0, 0.0),
                                                At(10.0 + (scale * east), 8.0),
                                                At(10.0 + (scale * east), 12.0), At(0.0, 12.0)};
        const Building house =
            WholeBuildings::Make(outline,
                                 {EdgeSide::Street, EdgeSide::SharedWall, EdgeSide::Other,
                                  EdgeSide::Other, EdgeSide::Other},
                                 RoofKind::Hipped, 1.05, 5.0);
        // How far east the eaves at the street reach: to the line of the shared wall at their
        // mitre, which slants back west, else straight out of the street edge at the corner.
        double eastM = -1e9;
        for (const std::string_view colour : {"red", "roof_edge"}) {
            for (const Spot& spot : SpotsOf(Made(house, Look()), colour)) {
                if (spot.mNorth < -0.3) {
                    eastM = std::max(eastM, spot.mEast);
                }
            }
        }
        EXPECT_NEAR(eastM, mitre ? 10.0 - (0.35 * east / north) : 10.0, 0.001) << reach;
    }
}

TEST(BuildingAdditions, EndsAStripStraightOutWhereTheOutlineTurnsBackOnItself) {
    // The east side starts with an edge of one grid unit to the south, from which the outline turns
    // back to the north: the line halfway between them lies almost along the strips.
    const CityGrammar::Detail::Ring outline{
        At(0.0, 0.0), At(10.0, 0.0), GridPoint{.mEast = MetresToGu(10.0), .mNorth = -1},
        GridPoint{.mEast = MetresToGu(10.0) + 13, .mNorth = MetresToGu(8.0)}, At(0.0, 8.0)};
    for (const RoofKind roof : {RoofKind::Gabled, RoofKind::Hipped}) {
        const Building house =
            WholeBuildings::Make(outline, ExampleBuildings::StreetFirst(5), roof, 1.05, 5.0);
        const FacadeMesh mesh = Made(house, Look());
        ASSERT_FALSE(mesh.mTriangles.empty());
        EXPECT_LT(FurthestFromOutlineM(mesh, house), std::hypot(0.35, 0.35) + 0.001)
            << CityGrammar::Detail::NameOf(roof);
    }
}

TEST(BuildingAdditions, MeetsTheStripsBesideAVanishedOneAsAtACornerWithoutIt) {
    // A right-angled corner at the grid's origin, with an edge of one grid unit east between the
    // edge from the north-east and the one to the south-south-east, as rounding to the grid leaves
    // it: the outline turns back by 162° onto it, so its strip ends straight out there, and turns
    // inwards by 72° off it, so its strip is cut back there, and its ends cross. Seen from the
    // corner, the eaves cover what lies outside the outline, as far out of each long edge as its
    // strip is wide: the ridge of the gabled roof runs along the edge from the north-east, so its
    // strip is 0.35 m wide and the one over the gable 0.22 m, and under the hipped roof both are
    // 0.35 m wide.
    const CityGrammar::Detail::Ring outline = TinyEdgeOutline();
    // Out of the edge from the north-east, and out of the one to the south-south-east.
    const double root = std::sqrt(10.0);
    const std::array<double, 2> outFirst{-1.0 / root, 3.0 / root};
    const std::array<double, 2> outSecond{-3.0 / root, -1.0 / root};
    for (const auto [roof, secondM] :
         {std::pair{RoofKind::Gabled, 0.22}, std::pair{RoofKind::Hipped, 0.35}}) {
        const Building house =
            WholeBuildings::Make(outline, ExampleBuildings::StreetFirst(5), roof, 1.05, 5.0);
        for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
            const FacadeMesh mesh = Made(house, Look(), detail);
            std::size_t checked = 0;
            for (int i = 0; i < 37; ++i) {
                for (int j = 0; j < 37; ++j) {
                    // How far out of each long edge, off every line the strips are cut along.
                    const double firstM = (static_cast<double>(i) * 0.0213) - 0.2866;
                    const double secondOutM = (static_cast<double>(j) * 0.0219) - 0.2889;
                    const double eastM = (firstM * outFirst[0]) + (secondOutM * outSecond[0]);
                    const double northM = (firstM * outFirst[1]) + (secondOutM * outSecond[1]);
                    // Where the outline turns back onto the tiny edge, the inner ends of the
                    // strips overlap by up to its grid unit along the line from the corner to where
                    // they meet, so points within 2 mm of it aren't tried.
                    const double offCutM =
                        ((firstM * secondM) - (secondOutM * 0.35)) / std::hypot(0.35, secondM);
                    if (std::fabs(offCutM) < 0.002) {
                        continue;
                    }
                    const bool outside = firstM > 0.0 || secondOutM > 0.0;
                    const bool covered = firstM < 0.35 && secondOutM < secondM;
                    EXPECT_EQ(CoversAt(mesh, eastM, northM), outside && covered ? 1U : 0U)
                        << CityGrammar::Detail::NameOf(roof) << " " << firstM << " out of the "
                        << "first edge, " << secondOutM << " out of the second";
                    ++checked;
                }
            }
            EXPECT_GT(checked, 1000U);
            EXPECT_LT(FurthestFromOutlineM(mesh, house), std::hypot(0.35, secondM) + 0.001);
        }
    }
}

TEST(BuildingAdditions, KeepsTheEavesUpToATinyEdgeOfASharedWallBesideAVanishedStrip) {
    // Rounding to the grid leaves two edges of one grid unit each way between the shared wall in
    // the west and the street edge, which falls by 1 in 100: one of the shared wall, to the
    // south-east, and one to the east, whose strip vanishes. The direction of the first says
    // nothing about the shared wall, so the eaves aren't cut along its line, which would take a
    // triangle of 0.35 m by 0.35 m off them, and end with a rim where the wall is.
    const CityGrammar::Detail::Ring outline{
        GridPoint{.mEast = 0, .mNorth = 0},
        GridPoint{.mEast = MetresToGu(10.0), .mNorth = MetresToGu(-0.1)},
        At(10.0, 8.0),
        GridPoint{.mEast = -2, .mNorth = MetresToGu(8.0)},
        GridPoint{.mEast = -2, .mNorth = 1},
        GridPoint{.mEast = -1, .mNorth = 0}};
    const Building house =
        WholeBuildings::Make(outline,
                             {EdgeSide::Street, EdgeSide::Other, EdgeSide::Other,
                              EdgeSide::SharedWall, EdgeSide::SharedWall, EdgeSide::Street},
                             RoofKind::Hipped, 1.05, 5.0);
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        const FacadeMesh mesh = Made(house, Look(), detail);
        for (int i = 0; i < 20; ++i) {
            for (int j = 0; j < 16; ++j) {
                const double eastM = 0.0107 + (static_cast<double>(i) * 0.0213);
                const double outM = 0.0111 + (static_cast<double>(j) * 0.0209);
                EXPECT_EQ(CoversAt(mesh, eastM, (-0.01 * eastM) - outM), 1U)
                    << eastM << " east of the wall, " << outM << " out of the street edge";
            }
        }
    }
    // The rim at the end of the eaves looks west.
    const FacadeMesh full = Made(house, Look());
    const FacadePart* rims = PartOf(full, "roof_edge");
    ASSERT_NE(rims, nullptr);
    double furthestOutM = 0.0;
    for (std::size_t p = rims->mFirstPoint; p < rims->mFirstPoint + rims->mPointCount; ++p) {
        const Spot spot = SpotOf(full.mPoints[p].mPosition);
        if (full.mPoints[p].mNormal[0] < -0.99F && std::fabs(spot.mEast) < 0.01) {
            furthestOutM = std::max(furthestOutM, -spot.mNorth);
        }
    }
    EXPECT_NEAR(furthestOutM, 0.35, 0.001);
}

TEST(BuildingAdditions, KeepsTheEavesOfAShortEdgeWhereTheStripsBesideItCannotMeet) {
    // The corner of a house of a grown town, as rounding to the grid left it: the west side runs
    // south over 10.76 m, then 19 grid units, then 0.29 m, each turning a little further east, and
    // the outline turns east after one more grid unit. The ridge runs east, so the strip on the
    // west side is the gable's, 0.22 m wide, and the others are 0.35 m. The strip on the edge of
    // 19 grid units vanishes, and that on the west side would meet the one on the edge of 0.29 m
    // about 1.2 m away, which crosses the ends of the latter's strip. Those beside it, on the west
    // side and on the edge of one grid unit, are too close to parallel to meet, so the edge of
    // 0.29 m keeps its strip, and the one on the west side ends where it met the vanished one, as
    // it would without the join: over part of that of the edge of 0.29 m.
    const CityGrammar::Detail::Ring outline{
        GridPoint{.mEast = 405, .mNorth = 0},      GridPoint{.mEast = 10888, .mNorth = 1536},
        GridPoint{.mEast = 10888, .mNorth = 1537}, GridPoint{.mEast = 9254, .mNorth = 12681},
        GridPoint{.mEast = 0, .mNorth = 11325},    GridPoint{.mEast = 359, .mNorth = 311},
        GridPoint{.mEast = 362, .mNorth = 292},    GridPoint{.mEast = 405, .mNorth = 1}};
    const Building house = WholeBuildings::Make(
        outline,
        {EdgeSide::Street, EdgeSide::SharedWall, EdgeSide::SharedWall, EdgeSide::Other,
         EdgeSide::Other, EdgeSide::Other, EdgeSide::Other, EdgeSide::Other},
        RoofKind::Gabled, 1.2, 8.25);
    // Along the edge of 0.29 m, and out of it, to the west; and so along the edge of 19 grid units
    // before it, whose strip vanishes, so that the corner there stays closed too, as far out as
    // the gable's strip, 0.22 m.
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        const FacadeMesh mesh = Made(house, Look(), detail);
        for (const std::size_t edge : {5U, 6U}) {
            const GridPoint& start = outline[edge];
            const GridPoint& end = outline[edge + 1];
            const double eastM = GuToMetres(end.mEast - start.mEast);
            const double northM = GuToMetres(end.mNorth - start.mNorth);
            const double lengthM = std::hypot(eastM, northM);
            const double widestM = edge == 5 ? 0.21 : 0.3;
            for (int i = 0; i < 8; ++i) {
                for (int j = 0; j < 8; ++j) {
                    const double share = 0.0625 + (static_cast<double>(i) * 0.125);
                    const double outM = widestM * (0.0625 + (static_cast<double>(j) * 0.125));
                    EXPECT_GE(
                        CoversAt(
                            mesh,
                            GuToMetres(start.mEast) + (share * eastM) + (outM * northM / lengthM),
                            GuToMetres(start.mNorth) + (share * northM) - (outM * eastM / lengthM)),
                        1U)
                        << share << " of the way along edge " << edge << ", " << outM
                        << " out of it";
                }
            }
        }
    }
}

TEST(BuildingAdditions, GivesNoEavesToAFlatRoofOrWithoutAnOverhang) {
    EXPECT_TRUE(Made(House(RoofKind::Flat), Look(0.35)).mTriangles.empty());
    EXPECT_TRUE(Made(House(), Look(0.0)).mTriangles.empty());
}

// ---- The plinth

TEST(BuildingAdditions, RunsAPlinthRoundTheHouseButNotAlongASharedWall) {
    const FacadeMesh free = Made(House(), WithPlinth(0.55));
    const Box box = BoxOf(SpotsOf(free, "plinth"));
    EXPECT_NEAR(box.mLow.mUp, 0.0, 1e-6);
    EXPECT_NEAR(box.mHigh.mUp, 0.55, 1e-6);
    EXPECT_NEAR(box.mLow.mEast, -0.02, 1e-5);
    EXPECT_NEAR(box.mHigh.mEast, 10.02, 1e-5);
    EXPECT_NEAR(box.mLow.mNorth, -0.02, 1e-5);
    EXPECT_NEAR(box.mHigh.mNorth, 8.02, 1e-5);
    // Four fronts and four tops: one face each, as the strips meet at the corners.
    EXPECT_EQ(FacesOf(free, "plinth"), 8U);
    EXPECT_EQ(TrianglesFacing(free, "plinth", 0.999, 1.0), 8U);

    Building house = House();
    house.mSides = {EdgeSide::Street, EdgeSide::Other, EdgeSide::Other, EdgeSide::SharedWall};
    const FacadeMesh shared = Made(house, WithPlinth(0.55));
    EXPECT_NEAR(BoxOf(SpotsOf(shared, "plinth")).mLow.mEast, 0.0, 1e-5);
    // Three fronts, three tops, and an end against the shared wall at each end.
    EXPECT_EQ(FacesOf(shared, "plinth"), 8U);
    EXPECT_EQ(TrianglesFacing(shared, "plinth", 0.999, 1.0), 6U);

    // One of 6 m ends at the eaves.
    EXPECT_NEAR(BoxOf(SpotsOf(Made(House(), WithPlinth(6.0)), "plinth")).mHigh.mUp, 5.0, 1e-6);
    EXPECT_TRUE(Made(House(), WithPlinth(0.0)).mTriangles.empty());
}

TEST(BuildingAdditions, MeetsThePlinthBesideAVanishedStripAsAtACornerWithoutIt) {
    // The corner of TinyEdgeOutline: the plinth's strip on the tiny edge vanishes, as the eaves'
    // does, and its top covers what lies outside the outline, kPlinthOutM out of each long edge.
    const Building house = WholeBuildings::Make(TinyEdgeOutline(), ExampleBuildings::StreetFirst(5),
                                                RoofKind::Gabled, 1.05, 5.0);
    // Out of the edge from the north-east, and out of the one to the south-south-east.
    const double root = std::sqrt(10.0);
    const std::array<double, 2> outFirst{-1.0 / root, 3.0 / root};
    const std::array<double, 2> outSecond{-3.0 / root, -1.0 / root};
    const double widthM = CityGrammar::Detail::kPlinthOutM;
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        const FacadeMesh mesh = Made(house, WithPlinth(0.55), detail);
        std::size_t checked = 0;
        for (int i = 0; i < 24; ++i) {
            for (int j = 0; j < 24; ++j) {
                // How far out of each long edge, off every line the strips are cut along.
                const double firstM = (static_cast<double>(i) * 0.00213) - 0.01866;
                const double secondOutM = (static_cast<double>(j) * 0.00219) - 0.01889;
                // As for the eaves, the inner ends of the strips may overlap along the line from
                // the corner to where they meet, so points within 2 mm of it aren't tried.
                if (std::fabs(firstM - secondOutM) / std::sqrt(2.0) < 0.002) {
                    continue;
                }
                const double eastM = (firstM * outFirst[0]) + (secondOutM * outSecond[0]);
                const double northM = (firstM * outFirst[1]) + (secondOutM * outSecond[1]);
                const bool outside = firstM > 0.0 || secondOutM > 0.0;
                const bool covered = firstM < widthM && secondOutM < widthM;
                EXPECT_EQ(CoversAt(mesh, eastM, northM, {"plinth"}), outside && covered ? 1U : 0U)
                    << firstM << " out of the first edge, " << secondOutM << " out of the second";
                ++checked;
            }
        }
        EXPECT_GT(checked, 400U);
    }
}

// ---- The floor that is set back

TEST(BuildingAdditions, SetsAFloorBackFromTheFreeWallsOfAFlatRoof) {
    const FacadeMesh shared = Made(FlatHouse(true), Look(0.0, 0.0, 2.2));
    const Box floor = BoxOf(SpotsOf(shared, "white"));
    EXPECT_NEAR(floor.mLow.mEast, 0.0, 1e-5);
    EXPECT_NEAR(floor.mHigh.mEast, 18.0, 1e-5);
    EXPECT_NEAR(floor.mLow.mNorth, 2.2, 1e-5);
    EXPECT_NEAR(floor.mHigh.mNorth, 9.8, 1e-5);
    EXPECT_NEAR(floor.mLow.mUp, 14.0, 1e-5);
    EXPECT_NEAR(floor.mHigh.mUp, 17.0, 1e-5);
    // The slab sticks out 0.5 m over the free walls alone.
    const Box slab = BoxOf(SpotsOf(shared, "gravel"));
    EXPECT_NEAR(slab.mHigh.mUp, 17.3, 1e-5);
    EXPECT_NEAR(slab.mLow.mEast, 0.0, 1e-5);
    EXPECT_NEAR(slab.mHigh.mEast, 18.0, 1e-5);
    EXPECT_NEAR(slab.mLow.mNorth, 1.7, 1e-5);
    EXPECT_NEAR(slab.mHigh.mNorth, 10.3, 1e-5);
    EXPECT_NEAR(BoxOf(SpotsOf(shared, "dark_frame")).mLow.mUp, 17.0, 1e-5);
    // In `simpler`, a window away from the street is its pane alone: 6 on each long side.
    EXPECT_EQ(FacesOf(Made(FlatHouse(true), Look(0.0, 0.0, 2.2), LevelOfDetail::Simpler), "glass"),
              12U);

    const FacadeMesh free = Made(FlatHouse(false), Look(0.0, 0.0, 2.2), LevelOfDetail::Simpler);
    const Box freeFloor = BoxOf(SpotsOf(free, "white"));
    EXPECT_NEAR(freeFloor.WidthM(), 13.6, 1e-5);
    EXPECT_NEAR(freeFloor.DepthM(), 7.6, 1e-5);
    // 5 on each long side and 2 on each short one.
    EXPECT_EQ(FacesOf(free, "glass"), 14U);
}

TEST(BuildingAdditions, LeavesTheFloorOutWhereItWouldBeSmallOrTheOutlineTurnsInwards) {
    EXPECT_TRUE(Made(House(RoofKind::Flat), Look(0.0, 0.0, 2.2)).mTriangles.empty());
    EXPECT_TRUE(Made(LHouse(RoofKind::Flat), Look(0.0, 0.0, 2.2)).mTriangles.empty());
    // Nor on a roof that isn't flat.
    Building gabled = FlatHouse(false);
    gabled.mRoof = RoofKind::Gabled;
    EXPECT_TRUE(Made(gabled, Look(0.0, 0.0, 2.2)).mTriangles.empty());
}

// ---- Levels and colours

TEST(BuildingAdditions, GivesEachPartItsColoursInEachLevel) {
    for (const LevelOfDetail detail : kLevels) {
        const bool any = detail != LevelOfDetail::WallsAndRoofs;
        const bool full = detail == LevelOfDetail::Full;
        // The eaves: a top, an underside and, in `full`, a rim, which stands upright.
        const FacadeMesh eavesIn = Made(House(RoofKind::SteepToStreet), Look(0.35), detail);
        const std::set<std::string> eaves =
            any ? std::set<std::string>{"red", "slate", "roof_edge"} : std::set<std::string>{};
        EXPECT_EQ(ColoursOf(eavesIn), eaves);
        EXPECT_EQ(TrianglesFacing(eavesIn, "roof_edge", -0.01, 0.01) > 0, full);
        EXPECT_EQ(TrianglesFacing(eavesIn, "roof_edge", -1.0, -0.1) > 0, any);

        // The plinth.
        const std::set<std::string> plinth =
            any ? std::set<std::string>{"plinth"} : std::set<std::string>{};
        EXPECT_EQ(ColoursOf(Made(House(), Look(0.0, 0.55), detail)), plinth);

        // The floor that is set back, with grey walls when the building's are white.
        BuildingLook look = Look(0.0, 0.0, 2.2);
        const FacadeMesh floor = Made(FlatHouse(false), look, detail);
        std::set<std::string> colours{"white", "gravel", "dark_frame"};
        if (any) {
            colours.insert({"glass", "white_frame"});
        }
        EXPECT_EQ(ColoursOf(floor), colours);
        look.mWallColour = ColourIndex("white");
        colours.erase("white");
        colours.insert("grey");
        EXPECT_EQ(ColoursOf(Made(FlatHouse(false), look, detail)), colours);
    }
}

// ---- Geometry

TEST(BuildingAdditions,
     GivesABuildingAt45DegreesAndOneFarFromTheZeroPointTheMeshOfOneAlongTheGrid) {
    // An exact rectangle at 45 degrees, its sides within half a grid unit of the house's.
    const auto side = [](double metres) {
        return std::llround(static_cast<double>(MetresToGu(metres)) / std::sqrt(2.0));
    };
    const auto length = [](std::int64_t gu) {
        return CityGrammar::Detail::GuToMetres(
            std::llround(static_cast<double>(gu) * std::sqrt(2.0)));
    };
    const double half = std::sqrt(0.5);
    for (const auto& [roof, widthM, depthM, look] :
         {std::tuple{RoofKind::Gabled, 10.0, 8.0, Look(0.35, 0.55)},
          std::tuple{RoofKind::Hipped, 10.0, 8.0, Look(0.35, 0.55)},
          std::tuple{RoofKind::SteepToStreet, 10.0, 8.0, Look(0.35, 0.55)},
          std::tuple{RoofKind::Flat, 18.0, 12.0, Look(0.35, 0.55, 2.2)}}) {
        const std::int64_t a = side(widthM);
        const std::int64_t b = side(depthM);
        Building along = House(roof);
        along.mOutline = SkeletonOutlines::Rectangle(0.0, 0.0, length(a), length(b));
        Building slanted = along;
        slanted.mOutline = {GridPoint{.mEast = 0, .mNorth = 0}, GridPoint{.mEast = a, .mNorth = a},
                            GridPoint{.mEast = a - b, .mNorth = a + b},
                            GridPoint{.mEast = -b, .mNorth = b}};
        const FacadeMesh alongMesh = Made(along, look);
        ASSERT_FALSE(alongMesh.mTriangles.empty());
        EXPECT_LT(Distance(Made(slanted, look), Turned(alongMesh, half, half, 0.0, 0.0)), 0.001)
            << CityGrammar::Detail::NameOf(roof);
        // 1,500 m east and 900 m south of the zero point.
        Building far = along;
        far.mOutline =
            SkeletonOutlines::Moved(along.mOutline, MetresToGu(1500.0), MetresToGu(-900.0));
        EXPECT_LT(Distance(Made(far, look), Turned(alongMesh, 1.0, 0.0, 1500.0, -900.0)), 0.001)
            << CityGrammar::Detail::NameOf(roof);
    }
}

TEST(BuildingAdditions, MakesEveryExampleWithoutAFaultInEachLevel) {
    for (const ExampleAdditions::Example& example : ExampleAdditions::All()) {
        for (const LevelOfDetail detail : kLevels) {
            const FacadeMesh mesh = Made(example.mBuilding, example.mLook, detail);
            EXPECT_EQ(mesh.mTriangles.empty(),
                      detail == LevelOfDetail::WallsAndRoofs && example.mLook.mSetBackFloorM == 0.0)
                << example.mName;
        }
    }
}
