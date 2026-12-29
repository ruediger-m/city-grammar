// Writes the buildings of tests/unit/Facades/ExampleAdditions.hpp into one GLB file, whole, with
// their walls and roof and what MakeBuildingAdditions adds: eaves, the plinth and a floor that is
// set back. The level `full` stands in a row, and `simpler` in a row 40 m behind it. Not a test:
// run it by hand, with the file to write as its argument.
//
//     out/build/linux/tests/city-grammar-additions-glb additions.glb
//
// With `pictures` and a beginning of a path after the file, it also draws the buildings side by
// side as Plans, with metres to the right and metres up in place of east and north, from the south
// and from the east: <beginning>-front-<level>.png and <beginning>-side-<level>.png, where the
// level is `before`, the walls and roof alone, `full` or `simpler`. With `time`, it says how long
// the additions of 10,000 houses of the ticket take on one thread in each level, and how many
// triangles one gets.
//
//     out/build/linux/tests/city-grammar-additions-glb additions.glb pictures /tmp/additions time

#include "Buildings/BuildingMesh.hpp"
#include "Export/Glb.hpp"
#include "Facades/BuildingAdditions.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Colours.hpp"
#include "tools/FacadeTools.hpp"
#include "unit/Facades/ExampleAdditions.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Detail::Building;
using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::Colours;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::GlbMesh;
using CityGrammar::Detail::GlbPiece;
using CityGrammar::Detail::GlbScene;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::MeshPiece;
using CityGrammar::Detail::MeshPoint;
using CityGrammar::Detail::PieceKind;
using CityGrammar::Detail::RoofKind;
using ExampleAdditions::Example;

// The gap between two buildings side by side, and between the two rows of the GLB file, in metres.
constexpr double kGapM = 6.0;
constexpr double kRowsApartM = 40.0;
// The houses the time is taken for, and the pixels along the longer side of each picture.
constexpr std::size_t kTimedHouses = 10'000;
constexpr std::int32_t kPicturePx = 2400;

// One flat piece of a building, in one colour.
struct Piece {
    std::size_t mColour = 0;
    std::vector<MeshPoint> mPoints;
    std::vector<std::array<std::uint32_t, 3>> mTriangles;
};

// A building made of its example: its pieces before anything is added, and in each level.
struct MadeBuilding {
    Example mExample;
    std::vector<Piece> mBefore;
    std::vector<Piece> mFull;
    std::vector<Piece> mSimpler;
};

// The colour of a piece of the building's mesh above an edge at `side`.
std::size_t ColourOf(const BuildingLook& look, RoofKind roof, PieceKind kind, EdgeSide side) {
    switch (kind) {
    case PieceKind::FirstSlope:
        return roof == RoofKind::SteepToStreet && side != EdgeSide::Street ? look.mUpperRoofColour
                                                                           : look.mRoofColour;
    case PieceKind::FlatRoof:
        return look.mRoofColour;
    case PieceKind::SecondSlope:
    case PieceKind::Upright:
        return look.mUpperRoofColour;
    case PieceKind::WallBelowEaves:
    case PieceKind::WallAboveEaves:
    case PieceKind::Parapet:
        break;
    }
    return look.mWallColour;
}

// Adds `part` of `mesh` as a piece of `colour`: a MeshPiece of a BuildingMesh, or a FacadePart of
// a FacadeMesh, which both say where their points and triangles are.
template <class Mesh, class Part>
void AddPiece(std::size_t colour, const Mesh& mesh, const Part& part, std::vector<Piece>& pieces) {
    Piece made{.mColour = colour, .mPoints = {}, .mTriangles = {}};
    made.mPoints.assign(mesh.mPoints.begin() + static_cast<std::ptrdiff_t>(part.mFirstPoint),
                        mesh.mPoints.begin() +
                            static_cast<std::ptrdiff_t>(part.mFirstPoint + part.mPointCount));
    for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount; ++t) {
        std::array<std::uint32_t, 3> triangle = mesh.mTriangles[t];
        for (std::uint32_t& index : triangle) {
            index -= static_cast<std::uint32_t>(part.mFirstPoint);
        }
        made.mTriangles.push_back(triangle);
    }
    pieces.push_back(std::move(made));
}

std::vector<Piece> PiecesOf(const Example& example, const BuildingMesh& mesh) {
    std::vector<Piece> pieces;
    for (const MeshPiece& piece : mesh.mPieces) {
        const EdgeSide side = example.mBuilding.mSides[piece.mEdge.value_or(0)];
        AddPiece(ColourOf(example.mLook, mesh.mRoof, piece.mKind, side), mesh, piece, pieces);
    }
    return pieces;
}

std::vector<Piece> WithAdditions(const Example& example, const BuildingMesh& mesh,
                                 LevelOfDetail detail) {
    std::vector<Piece> pieces = PiecesOf(example, mesh);
    const FacadeMesh added =
        CityGrammar::Detail::MakeBuildingAdditions(example.mBuilding, mesh, example.mLook, detail);
    for (const auto& part : added.mParts) {
        AddPiece(part.mColour, added, part, pieces);
    }
    return pieces;
}

std::vector<MadeBuilding> MakeBuildings() {
    std::vector<MadeBuilding> buildings;
    for (const Example& example : ExampleAdditions::All()) {
        const BuildingMesh mesh = CityGrammar::Detail::MakeBuildingMesh(example.mBuilding);
        buildings.push_back({.mExample = example,
                             .mBefore = PiecesOf(example, mesh),
                             .mFull = WithAdditions(example, mesh, LevelOfDetail::Full),
                             .mSimpler = WithAdditions(example, mesh, LevelOfDetail::Simpler)});
    }
    return buildings;
}

// How far a building reaches east, and north, in metres.
std::pair<double, double> SizeOf(const Building& building) {
    double east = 0.0;
    double north = 0.0;
    for (const auto& point : building.mOutline) {
        east = std::max(east, CityGrammar::Detail::GuToMetres(point.mEast));
        north = std::max(north, CityGrammar::Detail::GuToMetres(point.mNorth));
    }
    return {east, north};
}

GlbMesh MeshOf(const std::string& name, const std::vector<Piece>& pieces) {
    GlbMesh mesh{.mName = name};
    for (const Piece& piece : pieces) {
        const auto first = static_cast<std::uint32_t>(mesh.mPoints.size());
        mesh.mPieces.push_back(GlbPiece{.mFirstPoint = mesh.mPoints.size(),
                                        .mPointCount = piece.mPoints.size(),
                                        .mFirstTriangle = mesh.mTriangles.size(),
                                        .mTriangleCount = piece.mTriangles.size(),
                                        .mMaterial = piece.mColour});
        mesh.mPoints.insert(mesh.mPoints.end(), piece.mPoints.begin(), piece.mPoints.end());
        for (std::array<std::uint32_t, 3> triangle : piece.mTriangles) {
            for (std::uint32_t& index : triangle) {
                index += first;
            }
            mesh.mTriangles.push_back(triangle);
        }
    }
    return mesh;
}

GlbScene SceneOf(const std::vector<MadeBuilding>& buildings) {
    GlbScene scene;
    scene.mMaterials = FacadeTools::ColourMaterials();
    scene.mObjects.push_back({.mName = "buildings"});
    scene.mExtras = {{.mName = "generator", .mValue = std::string("city-grammar-additions-glb")}};
    double eastM = 0.0;
    for (const MadeBuilding& building : buildings) {
        for (const bool full : {true, false}) {
            const std::string name = building.mExample.mName + (full ? ", full" : ", simpler");
            scene.mObjects.push_back({.mName = name,
                                      .mMesh = scene.mMeshes.size(),
                                      .mParent = std::size_t{0},
                                      .mPositionM = {eastM, 0.0, full ? 0.0 : -kRowsApartM}});
            scene.mMeshes.push_back(MeshOf(name, full ? building.mFull : building.mSimpler));
        }
        eastM += SizeOf(building.mExample.mBuilding).first + kGapM;
    }
    return scene;
}

// A colour lit by a light from the south-west and above, as a face of `normal` gets it.
CityGrammar::Rgb8 Lit(CityGrammar::Rgb8 colour, const std::array<float, 3>& normal) {
    // The light, in x east, y up, z south.
    const std::array<double, 3> light = {-0.45, 0.75, 0.48};
    double dot = 0.0;
    for (std::size_t axis = 0; axis < 3; ++axis) {
        dot += light.at(axis) * static_cast<double>(normal.at(axis));
    }
    const double share = 0.62 + (0.38 * std::max(dot, 0.0));
    const auto scale = [share](std::uint8_t channel) {
        return static_cast<std::uint8_t>(std::min(255.0, static_cast<double>(channel) * share));
    };
    return {
        .mRed = scale(colour.mRed), .mGreen = scale(colour.mGreen), .mBlue = scale(colour.mBlue)};
}

// The buildings side by side, seen from the south, with the east to the right, or from the east,
// with the north to the right: the triangles that face the viewer, the furthest first.
CityGrammar::Plan PictureOf(const std::vector<MadeBuilding>& buildings, bool front,
                            const std::vector<Piece> MadeBuilding::* pieces) {
    CityGrammar::Plan plan;
    plan.mPaper = {.mRed = 0xF2, .mGreen = 0xF2, .mBlue = 0xEE};
    struct Seen {
        double mDepth = 0.0;
        std::size_t mColour = 0;
        std::array<float, 3> mNormal{};
        std::vector<CityGrammar::Point> mRing;
    };
    std::vector<Seen> seen;
    double offsetM = 0.0;
    double highestM = 0.0;
    for (const MadeBuilding& building : buildings) {
        for (const Piece& piece : building.*pieces) {
            for (const auto& triangle : piece.mTriangles) {
                const std::array<float, 3>& normal = piece.mPoints[triangle[0]].mNormal;
                // From the south the viewer looks along -z, from the east along -x.
                const double towards = static_cast<double>(front ? normal[2] : normal[0]);
                if (towards <= 1e-6) {
                    continue;
                }
                Seen one{.mDepth = 0.0, .mColour = piece.mColour, .mNormal = normal, .mRing = {}};
                for (const std::uint32_t index : triangle) {
                    const auto& position = piece.mPoints[index].mPosition;
                    const double across = front ? static_cast<double>(position[0])
                                                : -static_cast<double>(position[2]);
                    one.mDepth -= static_cast<double>(front ? position[2] : position[0]);
                    one.mRing.push_back({offsetM + across, static_cast<double>(position[1])});
                    highestM = std::max(highestM, static_cast<double>(position[1]));
                }
                seen.push_back(std::move(one));
            }
        }
        const auto [widthM, depthM] = SizeOf(building.mExample.mBuilding);
        offsetM += (front ? widthM : depthM) + kGapM;
    }
    std::ranges::stable_sort(seen,
                             [](const Seen& a, const Seen& b) { return a.mDepth > b.mDepth; });
    for (const Seen& one : seen) {
        FacadeTools::AddArea(plan, Lit(Colours()[one.mColour].mRgb, one.mNormal), one.mRing);
    }
    plan.mArea = {
        .mEast = -kGapM / 2.0, .mNorth = -1.0, .mWidthM = offsetM, .mHeightM = highestM + 2.0};
    return plan;
}

// Makes the additions of 10,000 houses of the ticket in each level, with eaves of 0.35 m and a
// plinth of 0.55 m, and says how long that took and how many triangles one house gets. The mesh of
// the walls and the roof is made once, before the clock starts.
void TimeHouses() {
    const Building house = ExampleAdditions::House();
    const BuildingLook look = ExampleAdditions::Look(0.35, 0.55);
    const BuildingMesh mesh = CityGrammar::Detail::MakeBuildingMesh(house);
    std::cout << "The house of the ticket has " << mesh.mTriangles.size()
              << " triangles of walls and roof.\n";
    for (const auto& [detail, name] :
         {std::pair{LevelOfDetail::Full, "full"}, std::pair{LevelOfDetail::Simpler, "simpler"},
          std::pair{LevelOfDetail::WallsAndRoofs, "walls_and_roofs"}}) {
        std::size_t triangles = 0;
        const auto start = std::chrono::steady_clock::now();
        for (std::size_t i = 0; i < kTimedHouses; ++i) {
            triangles += CityGrammar::Detail::MakeBuildingAdditions(house, mesh, look, detail)
                             .mTriangles.size();
        }
        const auto end = std::chrono::steady_clock::now();
        const auto milliseconds =
            std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
        std::cout << name << ": the additions of " << kTimedHouses << " houses took "
                  << milliseconds.count() << " ms on one thread, " << triangles / kTimedHouses
                  << " triangles a house\n";
    }
}

int Run(const std::vector<std::string>& arguments) {
    const std::vector<MadeBuilding> buildings = MakeBuildings();
    const GlbScene scene = SceneOf(buildings);
    const std::size_t triangles = FacadeTools::WriteGlb(scene, arguments[1]);
    std::cout << "Wrote " << scene.mMeshes.size() << " buildings, " << triangles
              << " triangles, to " << arguments[1] << "\n";
    for (std::size_t i = 2; i < arguments.size(); ++i) {
        if (arguments[i] == "pictures" && i + 1 < arguments.size()) {
            const std::string& beginning = arguments[++i];
            for (const auto& [front, view] :
                 {std::pair{true, "-front-"}, std::pair{false, "-side-"}}) {
                for (const auto& [pieces, level] :
                     {std::pair{&MadeBuilding::mBefore, "before"},
                      std::pair{&MadeBuilding::mFull, "full"},
                      std::pair{&MadeBuilding::mSimpler, "simpler"}}) {
                    FacadeTools::WritePng(
                        CityGrammar::RasterisePlan(PictureOf(buildings, front, pieces), kPicturePx),
                        beginning + view + level + ".png");
                }
            }
        } else if (arguments[i] == "time") {
            TimeHouses();
        } else {
            std::cerr << "Unknown argument: " << arguments[i] << "\n";
            return 2;
        }
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    return FacadeTools::RunTool("city-grammar-additions-glb", argc, argv, Run);
}
