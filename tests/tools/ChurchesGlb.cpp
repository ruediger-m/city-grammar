// Writes the churches of tests/unit/Facades/ExampleChurches.hpp, each of the three with each of the
// four tops, and a town hall with its turret into one GLB file: the level `full` in a row of rows,
// and `simpler` 150 m to the north of it. Not a test: run it by hand, with the file to write as
// its argument.
//
//     out/build/linux/tests/city-grammar-churches-glb churches.glb
//
// With `pictures` and a beginning of a path after the file, it also draws them as Plans, with
// metres to the right and metres up in place of east and north, from the front, looking along the
// church, and from the side, looking north, in each level: <beginning>-front-full.png,
// <beginning>-front-simpler.png, <beginning>-side-full.png and <beginning>-side-simpler.png.
//
//     out/build/linux/tests/city-grammar-churches-glb churches.glb pictures /tmp/churches

#include "Buildings/BuildingMesh.hpp"
#include "Export/Glb.hpp"
#include "Facades/Church.hpp"
#include "Facades/Facade.hpp"
#include "Facades/Turret.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/Colours.hpp"
#include "unit/Facades/ExampleChurches.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Detail::Building;
using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::Colours;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::GlbMesh;
using CityGrammar::Detail::GlbPiece;
using CityGrammar::Detail::GlbScene;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::MeshPoint;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::PieceKind;
using CityGrammar::Detail::RoofKind;

// How far apart the churches stand in the GLB file, east and north, and the rows of the levels.
constexpr double kEastApartM = 70.0;
constexpr double kNorthApartM = 40.0;
constexpr double kLevelsApartM = 150.0;
// The pixels along the longer side of each picture.
constexpr std::int32_t kPicturePx = 2400;

// One thing to show: its name and its mesh in each level.
struct Shown {
    std::string mName;
    FacadeMesh mFull;
    FacadeMesh mSimpler;
};

// The town hall: 20 x 12 m, a gabled roof of slope 1 above walls of 10 m.
Building TownHall() {
    const std::int64_t halfLong = MetresToGu(10.0);
    const std::int64_t halfDeep = MetresToGu(6.0);
    return Building{.mOutline = {{-halfLong, -halfDeep},
                                 {halfLong, -halfDeep},
                                 {halfLong, halfDeep},
                                 {-halfLong, halfDeep}},
                    .mSides = {EdgeSide::Street, EdgeSide::Other, EdgeSide::Other, EdgeSide::Other},
                    .mWallBottomM = 0.0,
                    .mEavesM = 10.0,
                    .mRoof = RoofKind::Gabled,
                    .mSlope = 1.0,
                    .mParapetM = 0.0,
                    .mZero = {}};
}

// The town hall's walls and roof in its colours, and its turret, as one mesh.
FacadeMesh TownHallMesh() {
    const Building building = TownHall();
    const BuildingMesh mesh = CityGrammar::Detail::MakeBuildingMesh(building);
    const FacadeMesh turret = CityGrammar::Detail::MakeTownHallTurret(building, mesh);
    FacadeMesh all;
    const std::size_t walls = ExampleChurches::Colour("ochre");
    const std::size_t roof = ExampleChurches::Colour("red_brown");
    for (const std::size_t colour : {walls, roof}) {
        FacadePart part{.mColour = colour,
                        .mFirstPoint = all.mPoints.size(),
                        .mPointCount = 0,
                        .mFirstTriangle = all.mTriangles.size(),
                        .mTriangleCount = 0};
        for (const auto& piece : mesh.mPieces) {
            const bool wall = piece.mKind == PieceKind::WallBelowEaves ||
                              piece.mKind == PieceKind::WallAboveEaves;
            if (wall != (colour == walls)) {
                continue;
            }
            const auto shift = static_cast<std::uint32_t>(all.mPoints.size() - piece.mFirstPoint);
            for (std::size_t p = piece.mFirstPoint; p < piece.mFirstPoint + piece.mPointCount;
                 ++p) {
                all.mPoints.push_back(mesh.mPoints[p]);
            }
            for (std::size_t t = piece.mFirstTriangle;
                 t < piece.mFirstTriangle + piece.mTriangleCount; ++t) {
                auto triangle = mesh.mTriangles[t];
                for (std::uint32_t& index : triangle) {
                    index += shift;
                }
                all.mTriangles.push_back(triangle);
            }
        }
        part.mPointCount = all.mPoints.size() - part.mFirstPoint;
        part.mTriangleCount = all.mTriangles.size() - part.mFirstTriangle;
        all.mParts.push_back(part);
    }
    const auto shift = static_cast<std::uint32_t>(all.mPoints.size());
    for (FacadePart part : turret.mParts) {
        part.mFirstPoint += shift;
        part.mFirstTriangle += all.mTriangles.size();
        all.mParts.push_back(part);
    }
    all.mPoints.insert(all.mPoints.end(), turret.mPoints.begin(), turret.mPoints.end());
    for (auto triangle : turret.mTriangles) {
        for (std::uint32_t& index : triangle) {
            index += shift;
        }
        all.mTriangles.push_back(triangle);
    }
    return all;
}

std::vector<Shown> MakeAll() {
    std::vector<Shown> shown;
    for (const ExampleChurches::Named& named : ExampleChurches::All()) {
        shown.push_back(
            {.mName = named.mName,
             .mFull = CityGrammar::Detail::MakeChurch(named.mChurch, LevelOfDetail::Full),
             .mSimpler = CityGrammar::Detail::MakeChurch(named.mChurch, LevelOfDetail::Simpler)});
    }
    const FacadeMesh townHall = TownHallMesh();
    shown.push_back(
        {.mName = "town hall with its turret", .mFull = townHall, .mSimpler = townHall});
    return shown;
}

GlbMesh GlbMeshOf(const std::string& name, const FacadeMesh& mesh) {
    GlbMesh glb{.mName = name, .mPoints = mesh.mPoints, .mTriangles = mesh.mTriangles};
    for (const FacadePart& part : mesh.mParts) {
        glb.mPieces.push_back(GlbPiece{.mFirstPoint = part.mFirstPoint,
                                       .mPointCount = part.mPointCount,
                                       .mFirstTriangle = part.mFirstTriangle,
                                       .mTriangleCount = part.mTriangleCount,
                                       .mMaterial = part.mColour});
    }
    return glb;
}

// Where the thing at `index` stands in a grid of rows of three.
std::array<double, 2> SlotOf(std::size_t index) {
    return {static_cast<double>(std::size_t{index / 3}) * kEastApartM,
            static_cast<double>(index % 3) * kNorthApartM};
}

GlbScene SceneOf(const std::vector<Shown>& shown) {
    GlbScene scene;
    for (const auto& colour : Colours()) {
        scene.mMaterials.push_back({.mName = std::string(colour.mName),
                                    .mColour = colour.mRgb,
                                    .mRoughness = colour.mName == "glass" ? 0.2 : 0.85});
    }
    scene.mObjects.push_back({.mName = "churches"});
    scene.mExtras = {{.mName = "generator", .mValue = std::string("city-grammar-churches-glb")}};
    for (std::size_t i = 0; i < shown.size(); ++i) {
        for (const bool full : {true, false}) {
            const std::string name = shown[i].mName + (full ? ", full" : ", simpler");
            const auto [east, north] = SlotOf(i);
            scene.mObjects.push_back(
                {.mName = name,
                 .mMesh = scene.mMeshes.size(),
                 .mParent = std::size_t{0},
                 .mPositionM = {east, 0.0, -(north + (full ? 0.0 : kLevelsApartM))}});
            scene.mMeshes.push_back(GlbMeshOf(name, full ? shown[i].mFull : shown[i].mSimpler));
        }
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

// The things seen from the front, looking east along the church, with the south to the right, or
// from the side, looking north, with the east to the right: the triangles that face the viewer,
// the furthest first.
CityGrammar::Plan PictureOf(const std::vector<Shown>& shown, bool front, LevelOfDetail detail) {
    CityGrammar::Plan plan;
    plan.mPaper = {.mRed = 0xF2, .mGreen = 0xF2, .mBlue = 0xEE};
    const double slotM = front ? 45.0 : 62.0;
    constexpr std::size_t kPerRow = 4;
    constexpr double kRowM = 80.0;
    for (std::size_t i = 0; i < shown.size(); ++i) {
        const FacadeMesh& mesh = detail == LevelOfDetail::Full ? shown[i].mFull : shown[i].mSimpler;
        const double rightM = static_cast<double>(i % kPerRow) * slotM;
        const double upM = -static_cast<double>(std::size_t{i / kPerRow}) * kRowM;
        struct Seen {
            double mDepth = 0.0;
            std::size_t mTriangle = 0;
            std::size_t mColour = 0;
        };
        std::vector<Seen> seen;
        for (const FacadePart& part : mesh.mParts) {
            for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
                 ++t) {
                const auto& triangle = mesh.mTriangles[t];
                const auto& normal = mesh.mPoints[triangle[0]].mNormal;
                // The viewer looks along +x from the front, along -z from the side.
                const double towards =
                    front ? -static_cast<double>(normal[0]) : static_cast<double>(normal[2]);
                if (towards <= 0.0) {
                    continue;
                }
                double depth = 0.0;
                for (const std::uint32_t index : triangle) {
                    const auto& position = mesh.mPoints[index].mPosition;
                    depth += front ? static_cast<double>(position[0])
                                   : -static_cast<double>(position[2]);
                }
                seen.push_back({.mDepth = depth, .mTriangle = t, .mColour = part.mColour});
            }
        }
        std::ranges::stable_sort(seen,
                                 [](const Seen& a, const Seen& b) { return a.mDepth > b.mDepth; });
        for (const Seen& one : seen) {
            const auto& triangle = mesh.mTriangles[one.mTriangle];
            std::vector<CityGrammar::Point> ring;
            for (const std::uint32_t index : triangle) {
                const auto& position = mesh.mPoints[index].mPosition;
                const double across =
                    front ? static_cast<double>(position[2]) : static_cast<double>(position[0]);
                ring.push_back({rightM + across, upM + static_cast<double>(position[1])});
            }
            AddArea(plan, Lit(Colours()[one.mColour].mRgb, mesh.mPoints[triangle[0]].mNormal),
                    ring);
        }
    }
    const double rows = std::ceil(static_cast<double>(shown.size()) / kPerRow);
    plan.mArea = {.mEast = -slotM / 2.0,
                  .mNorth = (-(rows - 1.0) * kRowM) - 3.0,
                  .mWidthM = slotM * kPerRow,
                  .mHeightM = rows * kRowM};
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

int Run(const std::vector<std::string>& arguments) {
    const std::vector<Shown> shown = MakeAll();
    const GlbScene scene = SceneOf(shown);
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
    std::cout << "Wrote " << scene.mMeshes.size() << " meshes, " << triangles << " triangles, to "
              << arguments[1] << "\n";
    for (std::size_t i = 2; i < arguments.size(); ++i) {
        if (arguments[i] == "pictures" && i + 1 < arguments.size()) {
            const std::string& beginning = arguments[++i];
            for (const bool front : {true, false}) {
                for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
                    WritePicture(PictureOf(shown, front, detail),
                                 beginning + (front ? "-front-" : "-side-") +
                                     (detail == LevelOfDetail::Full ? "full" : "simpler") + ".png");
                }
            }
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
            std::cerr << "Usage: city-grammar-churches-glb <file.glb> [pictures <beginning>]\n";
            return 2;
        }
        return Run(arguments);
    } catch (const std::exception& error) {
        std::cerr << "city-grammar-churches-glb: " << error.what() << "\n";
        return 1;
    } catch (...) {
        std::cerr << "city-grammar-churches-glb: failed\n";
        return 1;
    }
}
