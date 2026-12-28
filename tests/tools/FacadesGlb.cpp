// Writes the walls of tests/unit/Facades/ExampleWalls.hpp into one GLB file, each in front of a
// plain wall of its building's colour, in the colours of what stands on it: the level `full` in a
// row, and `simpler` in a row 20 m behind it. Not a test: run it by hand, with the file to write
// as its argument.
//
//     out/build/linux/tests/city-grammar-facades-glb facades.glb
//
// With `pictures` and a beginning of a path after the file, it also draws the walls with metres to
// the right and metres up, from the front into three PNG files: <beginning>-plain.png with the
// plain walls only, <beginning>-full.png and <beginning>-simpler.png; and from the side, the east,
// each wall in a room of its own, into <beginning>-side-plain.png, <beginning>-side-full.png and
// <beginning>-side-simpler.png. With `time`, it says how long 10,000 walls like the wall of the
// ticket take on one thread.
//
//     out/build/linux/tests/city-grammar-facades-glb facades.glb pictures /tmp/facades time

#include "Buildings/BuildingMesh.hpp"
#include "Export/Glb.hpp"
#include "Facades/Facade.hpp"
#include "Rules/Colours.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"
#include "tools/FacadeTools.hpp"
#include "unit/Facades/ExampleWalls.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <chrono>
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

using CityGrammar::Detail::Colours;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::GlbMesh;
using CityGrammar::Detail::GlbPiece;
using CityGrammar::Detail::GlbScene;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::MeshPoint;
using CityGrammar::Detail::RuleFile;
using ExampleWalls::Example;

// The gap between two walls side by side, and between the two rows of the GLB file, in metres.
constexpr double kGapM = 4.0;
constexpr double kRowsApartM = 20.0;
// The walls the time is taken for, and the pixels along the longer side of each picture.
constexpr std::size_t kTimedWalls = 10'000;
constexpr std::int32_t kPicturePx = 2400;

// A wall made of its example: the plain wall and what stands on it, in each level.
struct MadeWall {
    Example mExample;
    FacadeMesh mFull;
    FacadeMesh mSimpler;
};

// The Rule File of an example. Throws when it has a mistake, which ends the program.
RuleFile FileOf(const Example& example) {
    return FacadeTools::ReadExample(example.mName, example.mBuildings);
}

FacadeMesh FacadeOf(const Example& example, const RuleFile& file, LevelOfDetail detail) {
    CityGrammar::Result<FacadeMesh> made = ExampleWalls::FacadeOf(
        file, ExampleWalls::WallAlongEast(example.mLengthM, example.mEavesM),
        ExampleWalls::BuildingFacts(example.mHeights), example.mLook, detail);
    if (!made) {
        throw std::runtime_error(example.mName + ": " + made.error().mMessage);
    }
    return std::move(made).value();
}

std::vector<MadeWall> MakeWalls() {
    std::vector<MadeWall> walls;
    for (const Example& example : ExampleWalls::All()) {
        const RuleFile file = FileOf(example);
        walls.push_back({.mExample = example,
                         .mFull = FacadeOf(example, file, LevelOfDetail::Full),
                         .mSimpler = FacadeOf(example, file, LevelOfDetail::Simpler)});
    }
    return walls;
}

// The mesh of the plain wall of `example`, facing south, and of `facade` in front of it.
GlbMesh MeshOf(const std::string& name, const Example& example, const FacadeMesh& facade) {
    GlbMesh mesh{.mName = name};
    const auto lengthM = static_cast<float>(example.mLengthM);
    const auto eavesM = static_cast<float>(example.mEavesM);
    const std::array<float, 3> south = {0.0F, 0.0F, 1.0F};
    mesh.mPoints = {MeshPoint{.mPosition = {0.0F, 0.0F, 0.0F}, .mNormal = south},
                    MeshPoint{.mPosition = {lengthM, 0.0F, 0.0F}, .mNormal = south},
                    MeshPoint{.mPosition = {lengthM, eavesM, 0.0F}, .mNormal = south},
                    MeshPoint{.mPosition = {0.0F, eavesM, 0.0F}, .mNormal = south}};
    mesh.mTriangles = {{0, 1, 2}, {0, 2, 3}};
    mesh.mPieces.push_back(GlbPiece{.mFirstPoint = 0,
                                    .mPointCount = 4,
                                    .mFirstTriangle = 0,
                                    .mTriangleCount = 2,
                                    .mMaterial = example.mLook.mWallColour});
    for (const FacadePart& part : facade.mParts) {
        const auto firstPoint = static_cast<std::uint32_t>(mesh.mPoints.size());
        GlbPiece piece{.mFirstPoint = mesh.mPoints.size(),
                       .mPointCount = part.mPointCount,
                       .mFirstTriangle = mesh.mTriangles.size(),
                       .mTriangleCount = part.mTriangleCount,
                       .mMaterial = part.mColour};
        for (std::size_t p = part.mFirstPoint; p < part.mFirstPoint + part.mPointCount; ++p) {
            mesh.mPoints.push_back(facade.mPoints[p]);
        }
        for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
             ++t) {
            std::array<std::uint32_t, 3> triangle = facade.mTriangles[t];
            for (std::uint32_t& index : triangle) {
                index = index - static_cast<std::uint32_t>(part.mFirstPoint) + firstPoint;
            }
            mesh.mTriangles.push_back(triangle);
        }
        mesh.mPieces.push_back(piece);
    }
    return mesh;
}

GlbScene SceneOf(const std::vector<MadeWall>& walls) {
    GlbScene scene;
    scene.mMaterials = FacadeTools::ColourMaterials();
    scene.mObjects.push_back({.mName = "walls"});
    scene.mExtras = {{.mName = "generator", .mValue = std::string("city-grammar-facades-glb")}};
    double eastM = 0.0;
    for (const MadeWall& wall : walls) {
        for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
            const bool full = detail == LevelOfDetail::Full;
            const std::string name = wall.mExample.mName + (full ? ", full" : ", simpler");
            scene.mObjects.push_back({.mName = name,
                                      .mMesh = scene.mMeshes.size(),
                                      .mParent = std::size_t{0},
                                      .mPositionM = {eastM, 0.0, full ? 0.0 : -kRowsApartM}});
            scene.mMeshes.push_back(MeshOf(name, wall.mExample, full ? wall.mFull : wall.mSimpler));
        }
        eastM += wall.mExample.mLengthM + kGapM;
    }
    return scene;
}

// How wide the room for each wall is in a picture from the side, in metres.
constexpr double kSideSlotM = 8.0;
// How far into its building the plain wall reaches in a picture from the side, in metres.
constexpr double kWallThicknessM = 0.4;

// Adds the rectangle from `a` over `b` to `c` and the fourth corner, in metres x east, y up and
// z south, as two triangles of `colour` with `normal`, to `seen` as `view` sees it, moved
// `offsetM` to the right.
void SeeRectangle(FacadeTools::View view, double offsetM, const std::array<float, 3>& a,
                  const std::array<float, 3>& b, const std::array<float, 3>& c,
                  const std::array<float, 3>& normal, CityGrammar::Rgb8 colour,
                  std::vector<FacadeTools::Seen>& seen) {
    const std::array<float, 3> d = {a[0] + c[0] - b[0], a[1] + c[1] - b[1], a[2] + c[2] - b[2]};
    (void)FacadeTools::See(view, offsetM, {a, b, c}, normal, colour, seen);
    (void)FacadeTools::See(view, offsetM, {a, c, d}, normal, colour, seen);
}

// The walls as `view` sees them, in `detail`, with metres to the right and up: from the front side
// by side, from the side each in a room of its own, kSideSlotM wide. With
// LevelOfDetail::WallsAndRoofs, the plain walls only.
CityGrammar::PlanImage PictureOf(const std::vector<MadeWall>& walls, FacadeTools::View view,
                                 LevelOfDetail detail) {
    const bool front = view == FacadeTools::View::Front;
    std::vector<FacadeTools::Seen> seen;
    double offsetM = 0.0;
    double highestM = 0.0;
    for (const MadeWall& wall : walls) {
        const Example& example = wall.mExample;
        const auto lengthM = static_cast<float>(example.mLengthM);
        const auto eavesM = static_cast<float>(example.mEavesM);
        const auto thicknessM = static_cast<float>(kWallThicknessM);
        const CityGrammar::Rgb8 wallColour = Colours()[example.mLook.mWallColour].mRgb;
        // From the side, the plain wall stands kGapM / 2 into the room of its wall.
        const double wallOffsetM = front ? offsetM : offsetM + (kGapM / 2.0);
        SeeRectangle(view, wallOffsetM, {0.0F, 0.0F, 0.0F}, {lengthM, 0.0F, 0.0F},
                     {lengthM, eavesM, 0.0F}, {0.0F, 0.0F, 1.0F}, wallColour, seen);
        SeeRectangle(view, wallOffsetM, {lengthM, 0.0F, 0.0F}, {lengthM, 0.0F, -thicknessM},
                     {lengthM, eavesM, -thicknessM}, {1.0F, 0.0F, 0.0F}, wallColour, seen);
        highestM = std::max(highestM, example.mEavesM);
        if (detail != LevelOfDetail::WallsAndRoofs) {
            const FacadeMesh& mesh = detail == LevelOfDetail::Full ? wall.mFull : wall.mSimpler;
            for (const FacadePart& part : mesh.mParts) {
                for (std::size_t t = part.mFirstTriangle;
                     t < part.mFirstTriangle + part.mTriangleCount; ++t) {
                    const auto& triangle = mesh.mTriangles[t];
                    const std::optional<double> highM = FacadeTools::See(
                        view, wallOffsetM,
                        {mesh.mPoints[triangle[0]].mPosition, mesh.mPoints[triangle[1]].mPosition,
                         mesh.mPoints[triangle[2]].mPosition},
                        mesh.mPoints[triangle[0]].mNormal, Colours()[part.mColour].mRgb, seen);
                    highestM = std::max(highestM, highM.value_or(highestM));
                }
            }
        }
        offsetM += front ? example.mLengthM + kGapM : kSideSlotM;
    }
    return FacadeTools::DrawSeen(seen, front ? -kGapM / 2.0 : 0.0, -1.0, offsetM, highestM + 2.0,
                                 kPicturePx);
}

// Makes 10,000 walls like the wall of the ticket, each with an Evaluator of its own as each
// building would have, and says how long that took.
void TimeWalls() {
    const Example example = ExampleWalls::TicketWall();
    const RuleFile file = FileOf(example);
    const auto wall = ExampleWalls::WallAlongEast(example.mLengthM, example.mEavesM);
    const auto facts = ExampleWalls::BuildingFacts(example.mHeights);
    std::size_t triangles = 0;
    const auto start = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < kTimedWalls; ++i) {
        CityGrammar::Detail::Evaluator evaluator(file, 0, ExampleWalls::kSeed);
        const CityGrammar::Result<FacadeMesh> made = CityGrammar::Detail::MakeFacade(
            wall, evaluator, file.mDistrictKinds.at(0), facts, example.mLook,
            ExampleWalls::WallPlace(i % 4, i / 4), LevelOfDetail::Full);
        triangles += made ? made->mTriangles.size() : 0;
    }
    const auto end = std::chrono::steady_clock::now();
    const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
    std::cout << "Made " << kTimedWalls << " walls like the wall of the ticket, with " << triangles
              << " triangles, in " << milliseconds.count() << " ms on one thread\n";
}

int Run(const std::vector<std::string>& arguments) {
    const std::vector<MadeWall> walls = MakeWalls();
    const GlbScene scene = SceneOf(walls);
    const std::size_t triangles = FacadeTools::WriteGlb(scene, arguments[1]);
    std::cout << "Wrote " << scene.mMeshes.size() << " walls, " << triangles << " triangles, to "
              << arguments[1] << "\n";
    for (std::size_t i = 2; i < arguments.size(); ++i) {
        if (arguments[i] == "pictures" && i + 1 < arguments.size()) {
            const std::string& beginning = arguments[++i];
            for (const auto& [view, name] : {std::pair{FacadeTools::View::Front, ""},
                                             std::pair{FacadeTools::View::Side, "-side"}}) {
                const std::string start = beginning + name;
                FacadeTools::WritePng(PictureOf(walls, view, LevelOfDetail::WallsAndRoofs),
                                      start + "-plain.png");
                FacadeTools::WritePng(PictureOf(walls, view, LevelOfDetail::Full),
                                      start + "-full.png");
                FacadeTools::WritePng(PictureOf(walls, view, LevelOfDetail::Simpler),
                                      start + "-simpler.png");
            }
        } else if (arguments[i] == "time") {
            TimeWalls();
        } else {
            std::cerr << "Unknown argument: " << arguments[i] << "\n";
            return 2;
        }
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    return FacadeTools::RunTool("city-grammar-facades-glb", argc, argv, Run);
}
