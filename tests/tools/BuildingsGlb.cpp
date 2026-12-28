// Writes the buildings of tests/unit/Buildings/ExampleBuildings.hpp side by side into one GLB file,
// one object each, all below one object, with walls in cream_wall and roofs in red_roof. Not a
// test: run it by hand, with the file to write as its argument.
//
//     out/build/linux/tests/city-grammar-buildings-glb buildings.glb
//
// With `large` after the file, it writes a file as large as the largest real one instead: 5,000
// buildings with a mesh each, in about 135 MB. Their triangles are cut into smaller ones until the
// file has that size. It says how long writing the bytes took and how much of them is JSON.
//
//     out/build/linux/tests/city-grammar-buildings-glb large.glb large

#include "Buildings/BuildingMesh.hpp"
#include "Export/Glb.hpp"
#include "unit/Buildings/ExampleBuildings.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::GlbMesh;
using CityGrammar::Detail::GlbObject;
using CityGrammar::Detail::GlbPiece;
using CityGrammar::Detail::GlbScene;
using CityGrammar::Detail::MeshPiece;
using CityGrammar::Detail::MeshPoint;
using CityGrammar::Detail::PieceKind;

// The gap between two buildings side by side, in metres.
constexpr double kGapM = 6.0;
// The large file: its buildings, how many stand in a row, how far apart, and its size in bytes.
constexpr std::size_t kLargeCount = 5000;
constexpr std::size_t kLargeRow = 70;
constexpr double kLargeSpacingM = 50.0;
constexpr double kLargeBytes = 135e6;
// About how many bytes of JSON each building of the large file adds, which the binary chunk leaves
// room for.
constexpr double kJsonBytesPerBuilding = 1000.0;

constexpr std::size_t kWall = 0;
constexpr std::size_t kRoof = 1;
// The object at the top, which every building is below.
constexpr std::size_t kTop = 0;

std::size_t MaterialOf(PieceKind kind) {
    switch (kind) {
    case PieceKind::WallBelowEaves:
    case PieceKind::WallAboveEaves:
    case PieceKind::Upright:
    case PieceKind::Parapet:
        return kWall;
    case PieceKind::FirstSlope:
    case PieceKind::SecondSlope:
    case PieceKind::FlatRoof:
        return kRoof;
    }
    return kWall;
}

GlbScene SceneWithMaterials() {
    GlbScene scene;
    scene.mMaterials = {{.mName = "cream_wall",
                         .mColour = {.mRed = 0xF0, .mGreen = 0xE2, .mBlue = 0xC0},
                         .mRoughness = 0.9},
                        {.mName = "red_roof",
                         .mColour = {.mRed = 0xBF, .mGreen = 0x5F, .mBlue = 0x40},
                         .mRoughness = 0.7}};
    scene.mObjects.push_back({.mName = "buildings"});
    scene.mExtras = {{.mName = "generator", .mValue = std::string("city-grammar-buildings-glb")}};
    return scene;
}

// The building's mesh, each triangle cut into `cuts` × `cuts` smaller ones with points of their
// own.
GlbMesh MeshOf(const std::string& name, const BuildingMesh& building, std::uint32_t cuts) {
    GlbMesh mesh{.mName = name};
    for (const MeshPiece& piece : building.mPieces) {
        GlbPiece glbPiece{.mFirstPoint = mesh.mPoints.size(),
                          .mPointCount = 0,
                          .mFirstTriangle = mesh.mTriangles.size(),
                          .mTriangleCount = 0,
                          .mMaterial = MaterialOf(piece.mKind)};
        for (std::size_t t = piece.mFirstTriangle; t < piece.mFirstTriangle + piece.mTriangleCount;
             ++t) {
            const auto& corners = building.mTriangles[t];
            const MeshPoint& a = building.mPoints[corners[0]];
            const MeshPoint& b = building.mPoints[corners[1]];
            const MeshPoint& c = building.mPoints[corners[2]];
            // Point (i, j) is a + (b − a) i / cuts + (c − a) j / cuts, for i + j ≤ cuts.
            std::vector<std::vector<std::uint32_t>> index(cuts + 1);
            for (std::uint32_t i = 0; i <= cuts; ++i) {
                for (std::uint32_t j = 0; i + j <= cuts; ++j) {
                    MeshPoint point{.mNormal = a.mNormal};
                    for (std::size_t axis = 0; axis < 3; ++axis) {
                        const double along = static_cast<double>(i) / cuts;
                        const double across = static_cast<double>(j) / cuts;
                        const auto start = static_cast<double>(a.mPosition[axis]);
                        const double toB = static_cast<double>(b.mPosition[axis]) - start;
                        const double toC = static_cast<double>(c.mPosition[axis]) - start;
                        point.mPosition[axis] =
                            static_cast<float>(start + (toB * along) + (toC * across));
                    }
                    index[i].push_back(static_cast<std::uint32_t>(mesh.mPoints.size()));
                    mesh.mPoints.push_back(point);
                }
            }
            for (std::uint32_t i = 0; i < cuts; ++i) {
                for (std::uint32_t j = 0; i + j < cuts; ++j) {
                    mesh.mTriangles.push_back({index[i][j], index[i + 1][j], index[i][j + 1]});
                    if (i + j + 1 < cuts) {
                        mesh.mTriangles.push_back(
                            {index[i + 1][j], index[i + 1][j + 1], index[i][j + 1]});
                    }
                }
            }
        }
        glbPiece.mPointCount = mesh.mPoints.size() - glbPiece.mFirstPoint;
        glbPiece.mTriangleCount = mesh.mTriangles.size() - glbPiece.mFirstTriangle;
        mesh.mPieces.push_back(glbPiece);
    }
    return mesh;
}

// About the bytes a building's mesh takes in the binary chunk, with its triangles cut so.
double BinaryBytesOf(const BuildingMesh& building, std::uint32_t cuts) {
    const auto triangles = static_cast<double>(building.mTriangles.size());
    const double points = triangles * (cuts + 1.0) * (cuts + 2.0) / 2.0;
    const double indexBytes = points > 65535.0 ? 4.0 : 2.0;
    return (24.0 * points) + (3.0 * indexBytes * triangles * cuts * cuts);
}

// The westernmost and easternmost x of a mesh.
std::pair<double, double> SpanOf(const BuildingMesh& mesh) {
    double low = 0.0;
    double high = 0.0;
    for (const MeshPoint& point : mesh.mPoints) {
        low = std::min(low, static_cast<double>(point.mPosition[0]));
        high = std::max(high, static_cast<double>(point.mPosition[0]));
    }
    return {low, high};
}

GlbScene ExampleScene() {
    GlbScene scene = SceneWithMaterials();
    double eastM = 0.0;
    for (const auto& [name, building] : ExampleBuildings::All()) {
        const BuildingMesh mesh = CityGrammar::Detail::MakeBuildingMesh(building);
        const auto [low, high] = SpanOf(mesh);
        scene.mObjects.push_back(
            {.mName = name,
             .mMesh = scene.mMeshes.size(),
             .mParent = kTop,
             .mPositionM = {eastM - low, 0.0, 0.0},
             .mExtras = {{.mName = "roof",
                          .mValue = std::string(CityGrammar::Detail::NameOf(mesh.mRoof))}}});
        scene.mMeshes.push_back(MeshOf(name, mesh, 1));
        eastM += (high - low) + kGapM;
    }
    return scene;
}

GlbScene LargeScene() {
    GlbScene scene = SceneWithMaterials();
    std::vector<BuildingMesh> meshes;
    for (const auto& [name, building] : ExampleBuildings::All()) {
        meshes.push_back(CityGrammar::Detail::MakeBuildingMesh(building));
    }
    const double targetBytes = kLargeBytes - (kJsonBytesPerBuilding * kLargeCount);
    double written = 0.0;
    for (std::size_t i = 0; i < kLargeCount; ++i) {
        const BuildingMesh& mesh = meshes[i % meshes.size()];
        // The cuts that bring the bytes so far nearest to this building's share of the target.
        const double target = targetBytes * static_cast<double>(i + 1) / kLargeCount;
        std::uint32_t cuts = 1;
        while (cuts < 1000 && written + BinaryBytesOf(mesh, cuts + 1) < target) {
            ++cuts;
        }
        if (written + BinaryBytesOf(mesh, cuts + 1) - target <
            target - (written + BinaryBytesOf(mesh, cuts))) {
            ++cuts;
        }
        written += BinaryBytesOf(mesh, cuts);
        const std::string name = "building " + std::to_string(i + 1);
        const std::size_t row = i / kLargeRow;
        scene.mObjects.push_back(
            {.mName = name,
             .mMesh = scene.mMeshes.size(),
             .mParent = kTop,
             .mPositionM = {kLargeSpacingM * static_cast<double>(i % kLargeRow), 0.0,
                            kLargeSpacingM * static_cast<double>(row)},
             .mExtras = {{.mName = "storeys", .mValue = std::int64_t{3}},
                         {.mName = "district", .mValue = std::string("Gründerzeit")}}});
        scene.mMeshes.push_back(MeshOf(name, mesh, cuts));
    }
    return scene;
}

int Run(const std::string& path, bool large) {
    const GlbScene scene = large ? LargeScene() : ExampleScene();
    const auto start = std::chrono::steady_clock::now();
    const CityGrammar::Result<std::vector<std::uint8_t>> bytes =
        CityGrammar::Detail::EncodeGlb(scene);
    const auto end = std::chrono::steady_clock::now();
    if (!bytes) {
        std::cerr << "Can't write the GLB file: " << bytes.error().mMessage << "\n";
        return 1;
    }
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes->data()),
               static_cast<std::streamsize>(bytes->size()));
    if (!file.flush()) {
        std::cerr << "Can't write " << path << "\n";
        return 1;
    }
    // The JSON chunk's length follows the header of 12 bytes.
    const std::uint32_t jsonBytes = static_cast<std::uint32_t>((*bytes)[12]) |
                                    (static_cast<std::uint32_t>((*bytes)[13]) << 8U) |
                                    (static_cast<std::uint32_t>((*bytes)[14]) << 16U) |
                                    (static_cast<std::uint32_t>((*bytes)[15]) << 24U);
    std::size_t points = 0;
    std::size_t triangles = 0;
    for (const GlbMesh& mesh : scene.mMeshes) {
        points += mesh.mPoints.size();
        triangles += mesh.mTriangles.size();
    }
    const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
    std::cout << "Wrote " << scene.mMeshes.size() << " buildings, " << points << " points and "
              << triangles << " triangles to " << path << ": " << bytes->size() << " bytes, "
              << jsonBytes << " of them JSON ("
              << (100.0 * jsonBytes / static_cast<double>(bytes->size())) << " %), in "
              << milliseconds.count() << " ms\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        const std::vector<std::string> arguments(argv, argv + argc);
        const bool large = arguments.size() == 3 && arguments[2] == "large";
        if (arguments.size() != 2 && !large) {
            std::cerr << "Usage: city-grammar-buildings-glb <file.glb> [large]\n";
            return 2;
        }
        return Run(arguments[1], large);
    } catch (const std::exception& error) {
        std::cerr << "Failed: " << error.what() << "\n";
        return 1;
    } catch (...) {
        std::cerr << "Failed\n";
        return 1;
    }
}
