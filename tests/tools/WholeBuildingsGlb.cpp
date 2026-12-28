// Writes the buildings of tests/unit/Facades/WholeBuildings.hpp into one GLB file, whole, in their
// colours: walls, roof, what stands on the walls, and what stands on the gables and the roof. The
// level `full` stands in a row, and `simpler` in a row 30 m behind it. Not a test: run it by hand,
// with the file to write as its argument.
//
//     out/build/linux/tests/city-grammar-whole-buildings-glb buildings.glb
//
// With `pictures` and a beginning of a path after the file, it also draws the buildings side by
// side, with metres to the right and metres up, into PNG files: <beginning>-front-full.png and
// <beginning>-front-simpler.png from the south, <beginning>-side-full.png and
// <beginning>-side-simpler.png from the east, and <beginning>-front-before.png and
// <beginning>-side-before.png in `full` without the gables and the roof's Shapes. With `time`, it
// says how long the gables and roofs of 10,000 buildings of the ticket with 4 dormers and a chimney
// take on one thread.
//
//     out/build/linux/tests/city-grammar-whole-buildings-glb buildings.glb pictures /tmp/buildings
//     time

#include "Buildings/BuildingMesh.hpp"
#include "Export/Glb.hpp"
#include "Facades/Facade.hpp"
#include "Facades/GablesAndRoof.hpp"
#include "Rules/Colours.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"
#include "tools/FacadeTools.hpp"
#include "unit/Facades/ExampleWalls.hpp"
#include "unit/Facades/WholeBuildings.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Detail::Building;
using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::Colours;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::FacadeWall;
using CityGrammar::Detail::GlbMesh;
using CityGrammar::Detail::GlbPiece;
using CityGrammar::Detail::GlbScene;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::MeshPiece;
using CityGrammar::Detail::MeshPoint;
using CityGrammar::Detail::PieceKind;
using CityGrammar::Detail::RuleFile;
using FacadeTools::View;
using WholeBuildings::Example;

// The gap between two buildings side by side, and between the two rows of the GLB file, in metres.
constexpr double kGapM = 6.0;
constexpr double kRowsApartM = 30.0;
// The buildings the time is taken for, and the pixels along the longer side of each picture.
constexpr std::size_t kTimedBuildings = 10'000;
constexpr std::int32_t kPicturePx = 2400;

// One flat piece of a building, in one colour.
struct Piece {
    std::size_t mColour = 0;
    std::vector<MeshPoint> mPoints;
    std::vector<std::array<std::uint32_t, 3>> mTriangles;
};

// A building made of its example: its pieces in each level, and without what this tool shows new.
struct MadeBuilding {
    Example mExample;
    std::vector<Piece> mFull;
    std::vector<Piece> mSimpler;
    std::vector<Piece> mBefore;
};

RuleFile FileOf(const Example& example) {
    return FacadeTools::ReadExample(example.mName, example.mBuildings);
}

// The colour of a piece of the building's mesh.
std::size_t ColourOf(const Example& example, PieceKind kind) {
    switch (kind) {
    case PieceKind::FirstSlope:
    case PieceKind::FlatRoof:
        return example.mLook.mRoofColour;
    case PieceKind::SecondSlope:
    case PieceKind::Upright:
        return example.mLook.mUpperRoofColour;
    case PieceKind::WallBelowEaves:
    case PieceKind::WallAboveEaves:
    case PieceKind::Parapet:
        break;
    }
    return example.mLook.mWallColour;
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

void AddBuilding(const Example& example, const BuildingMesh& mesh, std::vector<Piece>& pieces) {
    for (const MeshPiece& piece : mesh.mPieces) {
        AddPiece(ColourOf(example, piece.mKind), mesh, piece, pieces);
    }
}

void AddFacade(const FacadeMesh& mesh, std::vector<Piece>& pieces) {
    for (const FacadePart& part : mesh.mParts) {
        AddPiece(part.mColour, mesh, part, pieces);
    }
}

template <class T>
T Checked(CityGrammar::Result<T> made, const std::string& name) {
    if (!made) {
        throw std::runtime_error(name + ": " + made.error().mMessage);
    }
    return std::move(made).value();
}

// The pieces of `example` in `detail`: its walls and roof, what stands on its walls, and with
// `withRoof` what stands on its gables and roof.
std::vector<Piece> PiecesOf(const Example& example, const RuleFile& file, LevelOfDetail detail,
                            bool withRoof) {
    const Building& building = example.mBuilding;
    const BuildingMesh mesh = CityGrammar::Detail::MakeBuildingMesh(building);
    const auto facts = ExampleWalls::BuildingFacts(example.mHeights);
    std::vector<Piece> pieces;
    AddBuilding(example, mesh, pieces);
    for (std::size_t edge = 0; edge < building.mOutline.size(); ++edge) {
        const FacadeWall wall{.mStart = building.mOutline[edge],
                              .mEnd = building.mOutline[(edge + 1) % building.mOutline.size()],
                              .mZero = building.mZero,
                              .mEavesM = building.mEavesM,
                              .mSide = building.mSides[edge]};
        AddFacade(Checked(ExampleWalls::FacadeOf(file, wall, facts, example.mLook, detail,
                                                 ExampleWalls::WallPlace(edge)),
                          example.mName),
                  pieces);
    }
    if (withRoof) {
        AddFacade(Checked(WholeBuildings::GablesAndRoofOf(file, building, mesh, facts,
                                                          example.mLook, detail),
                          example.mName),
                  pieces);
    }
    return pieces;
}

std::vector<MadeBuilding> MakeBuildings() {
    std::vector<MadeBuilding> buildings;
    for (const Example& example : WholeBuildings::All()) {
        const RuleFile file = FileOf(example);
        buildings.push_back({.mExample = example,
                             .mFull = PiecesOf(example, file, LevelOfDetail::Full, true),
                             .mSimpler = PiecesOf(example, file, LevelOfDetail::Simpler, true),
                             .mBefore = PiecesOf(example, file, LevelOfDetail::Full, false)});
    }
    return buildings;
}

// How wide a building is, east, and how deep, north, in metres.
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
    scene.mExtras = {
        {.mName = "generator", .mValue = std::string("city-grammar-whole-buildings-glb")}};
    double eastM = 0.0;
    for (const MadeBuilding& building : buildings) {
        for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
            const bool full = detail == LevelOfDetail::Full;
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

// The buildings side by side, as `view` sees them, with metres to the right and up, drawn as
// FacadeTools::DrawSeen draws.
CityGrammar::PlanImage PictureOf(const std::vector<MadeBuilding>& buildings, View view,
                                 const std::vector<Piece> MadeBuilding::* pieces) {
    std::vector<FacadeTools::Seen> seen;
    double offsetM = 0.0;
    double highestM = 0.0;
    for (const MadeBuilding& building : buildings) {
        const auto [widthM, depthM] = SizeOf(building.mExample.mBuilding);
        for (const Piece& piece : building.*pieces) {
            for (const auto& triangle : piece.mTriangles) {
                const std::optional<double> highM = FacadeTools::See(
                    view, offsetM,
                    {piece.mPoints[triangle[0]].mPosition, piece.mPoints[triangle[1]].mPosition,
                     piece.mPoints[triangle[2]].mPosition},
                    piece.mPoints[triangle[0]].mNormal, Colours()[piece.mColour].mRgb, seen);
                highestM = std::max(highestM, highM.value_or(highestM));
            }
        }
        offsetM += (view == View::Front ? widthM : depthM) + kGapM;
    }
    return FacadeTools::DrawSeen(seen, -kGapM / 2.0, -1.0, offsetM, highestM + 2.0, kPicturePx);
}

// Makes the gables and roofs of 10,000 buildings of the ticket with 4 dormers at the street and a
// chimney behind, each with an Evaluator of its own as each building would have, and says how long
// that took. The mesh of the walls and the roof is made once, before the clock starts.
void TimeBuildings() {
    const Example example{.mName = "building of the ticket",
                          .mBuilding = WholeBuildings::TicketBuilding(1.05),
                          .mBuildings = WholeBuildings::DormersAndChimney(),
                          .mHeights = WholeBuildings::TicketHeights(),
                          .mLook = ExampleWalls::Look()};
    const RuleFile file = FileOf(example);
    const BuildingMesh mesh = CityGrammar::Detail::MakeBuildingMesh(example.mBuilding);
    const auto facts = ExampleWalls::BuildingFacts(example.mHeights);
    std::size_t triangles = 0;
    const auto start = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < kTimedBuildings; ++i) {
        CityGrammar::Detail::Evaluator evaluator(file, 0, ExampleWalls::kSeed);
        const CityGrammar::Result<FacadeMesh> made = CityGrammar::Detail::MakeGablesAndRoof(
            example.mBuilding, mesh, evaluator, file.mDistrictKinds.at(0), facts, example.mLook,
            WholeBuildings::BuildingPlace(i), LevelOfDetail::Full);
        triangles += made ? made->mTriangles.size() : 0;
    }
    const auto end = std::chrono::steady_clock::now();
    const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
    std::cout << "Made the gables and roofs of " << kTimedBuildings
              << " buildings of the ticket with 4 dormers and a chimney, with " << triangles
              << " triangles, in " << milliseconds.count() << " ms on one thread\n";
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
            for (const auto& [view, name] :
                 {std::pair{View::Front, "-front"}, std::pair{View::Side, "-side"}}) {
                FacadeTools::WritePng(PictureOf(buildings, view, &MadeBuilding::mBefore),
                                      beginning + name + "-before.png");
                FacadeTools::WritePng(PictureOf(buildings, view, &MadeBuilding::mFull),
                                      beginning + name + "-full.png");
                FacadeTools::WritePng(PictureOf(buildings, view, &MadeBuilding::mSimpler),
                                      beginning + name + "-simpler.png");
            }
        } else if (arguments[i] == "time") {
            TimeBuildings();
        } else {
            std::cerr << "Unknown argument: " << arguments[i] << "\n";
            return 2;
        }
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    return FacadeTools::RunTool("city-grammar-whole-buildings-glb", argc, argv, Run);
}
