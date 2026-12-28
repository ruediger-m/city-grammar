// Writes the walls of tests/unit/Facades/ExampleWalls.hpp into one GLB file, each in front of a
// plain wall of its building's colour, in the colours of what stands on it: the level `full` in a
// row, and `simpler` in a row 20 m behind it. Not a test: run it by hand, with the file to write
// as its argument.
//
//     out/build/linux/tests/city-grammar-facades-glb facades.glb
//
// With `pictures` and a beginning of a path after the file, it also draws the walls from the front
// as Plans, with metres along the wall in place of east and metres up in place of north, into
// three PNG files: <beginning>-plain.png with the plain walls only, <beginning>-full.png and
// <beginning>-simpler.png. With `time`, it says how long 10,000 walls like the wall of the ticket
// take on one thread.
//
//     out/build/linux/tests/city-grammar-facades-glb facades.glb pictures /tmp/facades time

#include "Buildings/BuildingMesh.hpp"
#include "Export/Glb.hpp"
#include "Facades/Facade.hpp"
#include "Rules/Colours.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"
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
    CityGrammar::Result<RuleFile> file =
        CityGrammar::Detail::ReadRuleFile(ExampleWalls::RuleFileText(example.mBuildings));
    if (!file) {
        throw std::runtime_error(example.mName + ": " + file.error().mMessage);
    }
    return std::move(file).value();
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
    for (const auto& colour : Colours()) {
        // Glass shines a little.
        scene.mMaterials.push_back({.mName = std::string(colour.mName),
                                    .mColour = colour.mRgb,
                                    .mRoughness = colour.mName == "glass" ? 0.2 : 0.85});
    }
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

// Adds an area of `colour` with the ring `points` to `plan`.
void AddArea(CityGrammar::Plan& plan, CityGrammar::Rgb8 colour,
             const std::vector<CityGrammar::Point>& points) {
    const auto line = static_cast<std::uint32_t>(plan.mLines.size());
    plan.mLines.push_back({.mFirst = static_cast<std::uint32_t>(plan.mPoints.size()),
                           .mCount = static_cast<std::uint32_t>(points.size())});
    plan.mPoints.insert(plan.mPoints.end(), points.begin(), points.end());
    plan.mShapes.push_back({.mKind = CityGrammar::ShapeKind::Area,
                            .mColour = colour,
                            .mLines = {.mFirst = line, .mCount = 1}});
}

// The walls from the front, side by side, in `detail`: the faces that look out, the nearer over
// the further. With LevelOfDetail::WallsAndRoofs, the plain walls only.
CityGrammar::Plan PictureOf(const std::vector<MadeWall>& walls, LevelOfDetail detail) {
    CityGrammar::Plan plan;
    plan.mPaper = {.mRed = 0xEE, .mGreen = 0xEE, .mBlue = 0xEA};
    double eastM = 0.0;
    double highestM = 0.0;
    for (const MadeWall& wall : walls) {
        const Example& example = wall.mExample;
        const double westM = eastM;
        AddArea(plan, Colours()[example.mLook.mWallColour].mRgb,
                {{westM, 0.0},
                 {westM + example.mLengthM, 0.0},
                 {westM + example.mLengthM, example.mEavesM},
                 {westM, example.mEavesM}});
        highestM = std::max(highestM, example.mEavesM);
        eastM += example.mLengthM + kGapM;
        if (detail == LevelOfDetail::WallsAndRoofs) {
            continue;
        }
        const FacadeMesh& mesh = detail == LevelOfDetail::Full ? wall.mFull : wall.mSimpler;
        // Each face has four points of its own. Those that look out, from the back to the front.
        std::vector<std::pair<float, std::size_t>> faces;
        for (const FacadePart& part : mesh.mParts) {
            for (std::size_t p = part.mFirstPoint; p < part.mFirstPoint + part.mPointCount;
                 p += 4) {
                if (mesh.mPoints[p].mNormal[2] > 0.5F) {
                    faces.emplace_back(mesh.mPoints[p].mPosition[2], p);
                }
            }
        }
        std::ranges::stable_sort(faces, {}, &std::pair<float, std::size_t>::first);
        for (const auto& [out, first] : faces) {
            const FacadePart* part = nullptr;
            for (const FacadePart& candidate : mesh.mParts) {
                if (first >= candidate.mFirstPoint &&
                    first < candidate.mFirstPoint + candidate.mPointCount) {
                    part = &candidate;
                }
            }
            std::vector<CityGrammar::Point> ring;
            for (std::size_t p = first; p < first + 4; ++p) {
                ring.push_back({westM + static_cast<double>(mesh.mPoints[p].mPosition[0]),
                                static_cast<double>(mesh.mPoints[p].mPosition[1])});
            }
            AddArea(plan, Colours()[part != nullptr ? part->mColour : 0].mRgb, ring);
        }
    }
    plan.mArea = {
        .mEast = -kGapM / 2.0, .mNorth = -1.0, .mWidthM = eastM, .mHeightM = highestM + 2.0};
    return plan;
}

void WritePicture(const CityGrammar::Plan& plan, const std::string& path) {
    const CityGrammar::PlanImage image = CityGrammar::RasterisePlan(plan, kPicturePx);
    const CityGrammar::Result<std::vector<std::uint8_t>> png = CityGrammar::EncodePng(image);
    if (!png) {
        throw std::runtime_error("Can't encode " + path + ": " + png.error().mMessage);
    }
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(png->data()),
               static_cast<std::streamsize>(png->size()));
    if (!file.flush()) {
        throw std::runtime_error("Can't write " + path);
    }
    std::cout << "Wrote " << path << "\n";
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
    const CityGrammar::Result<std::vector<std::uint8_t>> bytes =
        CityGrammar::Detail::EncodeGlb(scene);
    if (!bytes) {
        std::cerr << "Can't write the GLB file: " << bytes.error().mMessage << "\n";
        return 1;
    }
    std::ofstream file(arguments[1], std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes->data()),
               static_cast<std::streamsize>(bytes->size()));
    if (!file.flush()) {
        std::cerr << "Can't write " << arguments[1] << "\n";
        return 1;
    }
    std::size_t triangles = 0;
    for (const GlbMesh& mesh : scene.mMeshes) {
        triangles += mesh.mTriangles.size();
    }
    std::cout << "Wrote " << scene.mMeshes.size() << " walls, " << triangles << " triangles, to "
              << arguments[1] << "\n";
    for (std::size_t i = 2; i < arguments.size(); ++i) {
        if (arguments[i] == "pictures" && i + 1 < arguments.size()) {
            const std::string& beginning = arguments[++i];
            WritePicture(PictureOf(walls, LevelOfDetail::WallsAndRoofs), beginning + "-plain.png");
            WritePicture(PictureOf(walls, LevelOfDetail::Full), beginning + "-full.png");
            WritePicture(PictureOf(walls, LevelOfDetail::Simpler), beginning + "-simpler.png");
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
    try {
        const std::vector<std::string> arguments(argv, argv + argc);
        if (arguments.size() < 2) {
            std::cerr
                << "Usage: city-grammar-facades-glb <file.glb> [pictures <beginning>] [time]\n";
            return 2;
        }
        return Run(arguments);
    } catch (const std::exception& error) {
        std::cerr << "city-grammar-facades-glb: " << error.what() << "\n";
        return 1;
    } catch (...) {
        std::cerr << "city-grammar-facades-glb: failed\n";
        return 1;
    }
}
