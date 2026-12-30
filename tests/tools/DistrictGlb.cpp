// Writes the buildings of a whole District into one GLB file: bent net 1 of BentNet as a District
// of a District Kind of the Rule Files that ship, cut into Lots and placed, with every Main
// Building made 3D by MakeBuildingObjects in the level `full`, one glTF object each, at its zero
// point and turned to its front. Its streets and Blocks lie under them as flat areas in plain
// colours. Not a test: run it by hand, with the file to write as its first argument, and the
// District Kind after it, `tenements` without one.
//
//     out/build/linux/tests/city-grammar-district-glb district.glb grown_town
//
// With `pictures` and a beginning of a path, it also draws the District at an angle from above,
// <beginning>-above.png, and from a street at the height of a person's eyes,
// <beginning>-street.png. With `stats`, it says for each level how many objects and triangles it
// makes, how long that takes on 1 and on 8 threads, and how many roofs were simpler.
//
//     out/build/linux/tests/city-grammar-district-glb district.glb villas pictures /tmp/villas

#include "Export/Glb.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Ground/FlatArea.hpp"
#include "Ground/GroundMesh.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Objects/BuildingObjects.hpp"
#include "tools/FacadeTools.hpp"
#include "tools/LayoutTools.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Detail::BuildingObject;
using CityGrammar::Detail::GlbMesh;
using CityGrammar::Detail::GlbScene;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::Rings;
using FacadeTools::Camera;
using FacadeTools::Space;
using LayoutTools::LayoutToShow;

constexpr std::string_view kProgram = "city-grammar-district-glb";
constexpr std::string_view kDefaultKind = "tenements";
// How far below the buildings the streets and the Blocks lie, in metres, so that they don't flicker
// where they meet.
constexpr double kStreetsDownM = 0.06;
constexpr double kBlocksDownM = 0.02;

const CityGrammar::Rgb8 kStreetColour{.mRed = 0x8C, .mGreen = 0x8C, .mBlue = 0x88};
const CityGrammar::Rgb8 kBlockColour{.mRed = 0xA9, .mGreen = 0xC2, .mBlue = 0x8E};

// Keeps the number of buildings that got a simpler roof, from the one record that
// MakeBuildingObjects logs then, which begins with it. Other records count for nothing.
class SimplerRoofsSink final : public CityGrammar::LogSink {
public:
    [[nodiscard]] CityGrammar::LogLevel HighestLevel() const noexcept override {
        return CityGrammar::LogLevel::Info;
    }
    void Write(const CityGrammar::LogRecord& record) noexcept override {
        const std::string_view message = record.mMessage;
        if (message.find("simpler roof") == std::string_view::npos) {
            return;
        }
        std::size_t count = 0;
        const auto [end, error] =
            std::from_chars(message.data(), message.data() + message.size(), count);
        if (error == std::errc{}) {
            mSimplerRoofs = count;
        }
    }
    // The number of the last such record, 0 without one.
    [[nodiscard]] std::size_t SimplerRoofs() const noexcept { return mSimplerRoofs; }

private:
    std::size_t mSimplerRoofs = 0;
};

// The ground: one mesh for the streets and one for the Blocks, measured from the grid's origin,
// with `material` and the next one.
std::vector<GlbMesh> GroundOf(const Layout& layout, std::size_t material) {
    std::vector<GlbMesh> meshes;
    const auto add = [&](const std::string& name, const std::vector<Rings>& areas, double upM,
                         std::size_t areaMaterial) {
        GlbMesh mesh{.mName = name};
        for (const Rings& area : areas) {
            if (area.empty()) {
                continue;
            }
            const std::optional<CityGrammar::Detail::GroundMesh> flat =
                CityGrammar::Detail::MakeFlatAreaMesh(area, upM, GridPoint{});
            if (!flat.has_value()) {
                std::cerr << "A flat area of " << name << " was left out\n";
                continue;
            }
            const auto first = static_cast<std::uint32_t>(mesh.mPoints.size());
            mesh.mPoints.insert(mesh.mPoints.end(), flat->mPoints.begin(), flat->mPoints.end());
            for (std::array<std::uint32_t, 3> triangle : flat->mTriangles) {
                for (std::uint32_t& index : triangle) {
                    index += first;
                }
                mesh.mTriangles.push_back(triangle);
            }
        }
        if (!mesh.mTriangles.empty()) {
            mesh.mPieces.push_back({.mFirstPoint = 0,
                                    .mPointCount = mesh.mPoints.size(),
                                    .mFirstTriangle = 0,
                                    .mTriangleCount = mesh.mTriangles.size(),
                                    .mMaterial = areaMaterial});
            meshes.push_back(std::move(mesh));
        }
    };
    std::vector<Rings> streets;
    if (const std::optional<Rings> land = CityGrammar::Detail::StreetLand(layout.mStreets)) {
        // Each piece by itself: its outer ring, then its holes.
        streets = CityGrammar::Detail::BooleanAreas(CityGrammar::Detail::BooleanOperation::Union,
                                                    *land, {})
                      .value_or(std::vector<Rings>{});
    }
    add("streets", streets, -kStreetsDownM, material);
    std::vector<Rings> blocks;
    for (const CityGrammar::Detail::Block& block : layout.mBlocks) {
        blocks.push_back(block.mArea);
    }
    add("blocks", blocks, -kBlocksDownM, material + 1);
    return meshes;
}

GlbScene SceneOf(std::string_view kind, const Layout& layout,
                 const std::vector<BuildingObject>& objects) {
    GlbScene scene;
    scene.mMaterials = FacadeTools::ColourMaterials();
    const std::size_t groundMaterial = scene.mMaterials.size();
    scene.mMaterials.push_back(
        {.mName = "street land", .mColour = kStreetColour, .mRoughness = 1.0});
    scene.mMaterials.push_back({.mName = "block land", .mColour = kBlockColour, .mRoughness = 1.0});
    scene.mObjects.push_back({.mName = "district"});
    scene.mExtras = {{.mName = "generator", .mValue = std::string(kProgram)},
                     {.mName = "district kind", .mValue = std::string(kind)}};
    for (GlbMesh& mesh : GroundOf(layout, groundMaterial)) {
        scene.mObjects.push_back(
            {.mName = mesh.mName, .mMesh = scene.mMeshes.size(), .mParent = std::size_t{0}});
        scene.mMeshes.push_back(std::move(mesh));
    }
    LayoutTools::AddBuildings(scene, objects, GridPoint{});
    return scene;
}

// Everything `camera` sees of the District: its streets, Blocks and buildings.
std::vector<FacadeTools::Seen> SeenFrom(const Camera& camera, const Layout& layout,
                                        const std::vector<BuildingObject>& objects) {
    std::vector<FacadeTools::Seen> seen;
    for (const GlbMesh& mesh : GroundOf(layout, 0)) {
        const CityGrammar::Rgb8 colour = mesh.mName == "streets" ? kStreetColour : kBlockColour;
        for (const auto& triangle : mesh.mTriangles) {
            std::array<Space, 3> corners{};
            for (std::size_t k = 0; k < 3; ++k) {
                const auto& position = mesh.mPoints[triangle.at(k)].mPosition;
                corners.at(k) = {static_cast<double>(position[0]), static_cast<double>(position[1]),
                                 static_cast<double>(position[2])};
            }
            FacadeTools::SeeFrom(camera, corners, mesh.mPoints[triangle[0]].mNormal, colour, seen);
        }
    }
    LayoutTools::SeeBuildings(camera, objects, GridPoint{}, seen);
    return seen;
}

// A picture of everything in `seen`, with a margin.
CityGrammar::PlanImage PictureOf(const std::vector<FacadeTools::Seen>& seen, double marginShare) {
    double left = std::numeric_limits<double>::infinity();
    double right = -left;
    double bottom = left;
    double top = -left;
    for (const FacadeTools::Seen& one : seen) {
        for (const CityGrammar::Point& corner : one.mCorners) {
            left = std::min(left, corner.mEast);
            right = std::max(right, corner.mEast);
            bottom = std::min(bottom, corner.mNorth);
            top = std::max(top, corner.mNorth);
        }
    }
    const double margin = marginShare * std::max(right - left, top - bottom);
    return FacadeTools::DrawSeen(seen, left - margin, bottom - margin,
                                 right - left + (2.0 * margin), top - bottom + (2.0 * margin),
                                 LayoutTools::kPicturePx);
}

// From the south-west, high above the District, looking down at it at an angle.
CityGrammar::PlanImage FromAbove(const Layout& layout, const std::vector<BuildingObject>& objects) {
    const Camera camera =
        LayoutTools::FromAbove(LayoutTools::MiddleOf(layout, GridPoint{}), 400.0, 420.0);
    return PictureOf(SeenFrom(camera, layout, objects), 0.02);
}

// From the street nearest the middle of the District, at the height of a person's eyes.
CityGrammar::PlanImage FromStreet(const Layout& layout,
                                  const std::vector<BuildingObject>& objects) {
    const Camera camera =
        LayoutTools::FromStreet(layout, GridPoint{}, LayoutTools::MiddleOf(layout, GridPoint{}));
    return LayoutTools::StreetPicture(SeenFrom(camera, layout, objects));
}

std::size_t TrianglesOf(const std::vector<BuildingObject>& objects) {
    std::size_t triangles = 0;
    for (const BuildingObject& object : objects) {
        triangles += object.mMesh.mTriangles.size();
    }
    return triangles;
}

// Says for each level how many objects and triangles the District has, how long they take on 1 and
// on 8 threads, and how many roofs were simpler.
void Stats(const LayoutToShow& district) {
    for (const auto& [detail, name] :
         {std::pair{LevelOfDetail::Full, "full"}, std::pair{LevelOfDetail::Simpler, "simpler"},
          std::pair{LevelOfDetail::WallsAndRoofs, "walls_and_roofs"}}) {
        std::array<long long, 2> milliseconds{};
        std::size_t objects = 0;
        std::size_t triangles = 0;
        SimplerRoofsSink sink;
        for (std::size_t i = 0; i < 2; ++i) {
            CityGrammar::ThreadPool pool(i == 0 ? 1 : 8);
            const auto start = std::chrono::steady_clock::now();
            const std::vector<BuildingObject> made =
                LayoutTools::BuildingsOf(district, detail, &pool, &sink);
            const auto end = std::chrono::steady_clock::now();
            milliseconds.at(i) =
                std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();
            objects = made.size();
            triangles = TrianglesOf(made);
        }
        std::cout << name << ": " << objects << " objects, " << triangles << " triangles, "
                  << milliseconds[0] << " ms on 1 thread, " << milliseconds[1]
                  << " ms on 8 threads, " << sink.SimplerRoofs() << " simpler roofs\n";
    }
}

int Run(const std::vector<std::string>& arguments) {
    std::size_t next = 2;
    std::string kind(kDefaultKind);
    if (next < arguments.size() && arguments[next] != "pictures" && arguments[next] != "stats") {
        kind = arguments[next++];
    }
    CityGrammar::ThreadPool pool(8);
    const LayoutToShow district = LayoutTools::NetToShow(kind, &pool);
    const std::vector<BuildingObject> objects =
        LayoutTools::BuildingsOf(district, LevelOfDetail::Full, &pool);
    const GlbScene scene = SceneOf(kind, district.mLayout, objects);
    const std::size_t triangles = FacadeTools::WriteGlb(scene, arguments[1]);
    std::cout << "Wrote " << objects.size() << " buildings of "
              << district.mLayout.mFootprints.size() << " Footprints, " << triangles
              << " triangles with the ground, to " << arguments[1] << "\n";
    for (; next < arguments.size(); ++next) {
        if (arguments[next] == "pictures" && next + 1 < arguments.size()) {
            const std::string& beginning = arguments[++next];
            FacadeTools::WritePng(FromAbove(district.mLayout, objects), beginning + "-above.png");
            FacadeTools::WritePng(FromStreet(district.mLayout, objects), beginning + "-street.png");
        } else if (arguments[next] == "stats") {
            Stats(district);
        } else {
            std::cerr << "Unknown argument: " << arguments[next] << "\n";
            return 2;
        }
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    return FacadeTools::RunTool(kProgram, argc, argv, Run,
                                "[<district kind>] [pictures <beginning>] [stats]");
}
