// Writes a whole Layout into one GLB file: the ground, the walls on open land and the trees, as
// MakeGroundObjects makes them, the trees as objects that share the two models, and every Main
// Building, as MakeBuildingObjects makes it in the level `full`. Not a test: run it by hand, with
// the file to write as its first argument, and the Settlement after it: `village`, a village of 150
// and the one without a name, `green_village` of 20, `grown_town` or `planned_town` of 130, each
// made by MakeSettlement with the seed 1; or another District Kind of WholeDistricts, such as
// `tenements` or `apartments`, as bent net 1 of BentNet, cut into Lots and placed.
//
//     out/build/linux/tests/city-grammar-ground-of-layout-glb ground.glb grown_town
//
// With `pictures` and a beginning of a path, it also draws it at an angle from above,
// <beginning>-above.png, and from a street at the height of a person's eyes,
// <beginning>-street.png. With `stats`, it says how many triangles the ground and the walls have,
// and how long they take on 1 and on 8 threads, without the buildings.
//
//     out/build/linux/tests/city-grammar-ground-of-layout-glb ground.glb village pictures /tmp/v

#include "Export/Glb.hpp"
#include "Facades/Facade.hpp"
#include "Ground/Trees.hpp"
#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Objects/GroundObjects.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "tools/FacadeTools.hpp"
#include "tools/LayoutTools.hpp"
#include "unit/Objects/GroundLayouts.hpp"
#include "unit/Objects/WholeDistricts.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Detail::BuildingObject;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::GlbScene;
using CityGrammar::Detail::GroundObjects;
using CityGrammar::Detail::Layout;
using FacadeTools::Camera;
using FacadeTools::Space;
using LayoutTools::LayoutToShow;

constexpr std::string_view kProgram = "city-grammar-ground-of-layout-glb";
constexpr std::string_view kDefault = "village";
constexpr std::uint64_t kSeed = 1;

// The Layout called `name`: one of the four Settlements, or a net of a District Kind.
LayoutToShow LayoutCalled(std::string_view name, CityGrammar::Executor* executor) {
    const std::optional<GroundLayouts::SettlementCase> settlement =
        GroundLayouts::FindSettlement(name);
    if (!settlement.has_value()) {
        return LayoutTools::NetToShow(name, executor);
    }
    std::optional<CityGrammar::Detail::RuleFile> file =
        WholeDistricts::ShippedFile(GroundLayouts::kEra);
    if (!file.has_value()) {
        throw std::runtime_error("no Rule File ships for the Era " +
                                 std::string(GroundLayouts::kEra));
    }
    const CityGrammar::Result<CityGrammar::Settlement> made =
        GroundLayouts::MakeOne(*settlement, kSeed, executor);
    if (!made.has_value()) {
        throw std::runtime_error("the Settlement can't be made: " + made.error().mMessage);
    }
    return {.mLayout = CityGrammar::Detail::LayoutOf(*made),
            .mFile = std::move(*file),
            .mSeed = kSeed,
            .mRegion = GroundLayouts::kRegion};
}

// The names of the tree models' meshes, in the order of TreeModel.
constexpr std::array<std::string_view, 2> kTreeModelNames = {"light tree", "dark tree"};

GlbScene SceneOf(std::string_view name, const GroundObjects& objects,
                 const std::vector<BuildingObject>& buildings) {
    GlbScene scene;
    scene.mMaterials = FacadeTools::ColourMaterials();
    scene.mObjects.push_back({.mName = "layout"});
    scene.mExtras = {{.mName = "generator", .mValue = std::string(kProgram)},
                     {.mName = "layout", .mValue = std::string(name)}};
    const auto add = [&](const std::string& meshName, const FacadeMesh& mesh) {
        if (mesh.mTriangles.empty()) {
            return;
        }
        scene.mObjects.push_back(
            {.mName = meshName, .mMesh = scene.mMeshes.size(), .mParent = std::size_t{0}});
        scene.mMeshes.push_back(FacadeTools::GlbMeshOf(meshName, mesh));
    };
    add("ground", objects.mGround);
    add("walls", objects.mWalls);
    LayoutTools::AddBuildings(scene, buildings, objects.mZero);
    // Each model that a tree has, once.
    std::array<std::optional<std::size_t>, 2> models{};
    for (const auto& tree : objects.mTrees) {
        const auto model = static_cast<std::size_t>(tree.mModel);
        if (!models.at(model).has_value()) {
            models.at(model) = scene.mMeshes.size();
            scene.mMeshes.push_back(FacadeTools::GlbMeshOf(std::string(kTreeModelNames.at(model)),
                                                           objects.mTreeModels.at(model)));
        }
    }
    if (!objects.mTrees.empty()) {
        scene.mObjects.push_back({.mName = "trees", .mParent = std::size_t{0}});
    }
    const std::size_t trees = scene.mObjects.size() - 1;
    for (std::size_t i = 0; i < objects.mTrees.size(); ++i) {
        const auto& tree = objects.mTrees[i];
        scene.mObjects.push_back({.mName = "tree " + std::to_string(i),
                                  .mMesh = models.at(static_cast<std::size_t>(tree.mModel)),
                                  .mParent = trees,
                                  .mPositionM = tree.mPositionM,
                                  .mSize = tree.mSize});
    }
    return scene;
}

// Everything `camera` sees: the ground, the walls, the trees and the buildings.
std::vector<FacadeTools::Seen> SeenFrom(const Camera& camera, const GroundObjects& objects,
                                        const std::vector<BuildingObject>& buildings) {
    std::vector<FacadeTools::Seen> seen;
    const auto see = [&](const FacadeMesh& mesh, double size, const Space& offset) {
        LayoutTools::SeeMeshFrom(
            camera, mesh,
            [&](const std::array<float, 3>& at) {
                const Space position = SpaceVectors::SpaceOf(at);
                return Space{offset[0] + (size * position[0]), offset[1] + (size * position[1]),
                             offset[2] + (size * position[2])};
            },
            [](const std::array<float, 3>& normal) { return normal; }, seen);
    };
    see(objects.mGround, 1.0, {});
    see(objects.mWalls, 1.0, {});
    for (const auto& tree : objects.mTrees) {
        see(objects.mTreeModels.at(static_cast<std::size_t>(tree.mModel)), tree.mSize,
            tree.mPositionM);
    }
    LayoutTools::SeeBuildings(camera, buildings, objects.mZero, seen);
    return seen;
}

// Says how many triangles the ground and the walls have, and how long they take on 1 and on 8
// threads, the shortest of 5 tries.
void Stats(const Layout& layout) {
    std::array<long long, 2> microseconds{};
    std::size_t groundTriangles = 0;
    std::size_t wallTriangles = 0;
    for (std::size_t i = 0; i < 2; ++i) {
        CityGrammar::ThreadPool pool(i == 0 ? 1 : 8);
        microseconds.at(i) = -1;
        for (int attempt = 0; attempt < 5; ++attempt) {
            const auto start = std::chrono::steady_clock::now();
            const GroundObjects objects =
                CityGrammar::Detail::MakeGroundObjects(layout, &pool, nullptr);
            const auto end = std::chrono::steady_clock::now();
            const long long taken =
                std::chrono::duration_cast<std::chrono::microseconds>(end - start).count();
            if (microseconds.at(i) < 0 || taken < microseconds.at(i)) {
                microseconds.at(i) = taken;
            }
            groundTriangles = objects.mGround.mTriangles.size();
            wallTriangles = objects.mWalls.mTriangles.size();
        }
    }
    std::cout << groundTriangles << " ground triangles, " << wallTriangles << " wall triangles, "
              << static_cast<double>(microseconds[0]) / 1000.0 << " ms on 1 thread, "
              << static_cast<double>(microseconds[1]) / 1000.0 << " ms on 8 threads\n";
}

int Run(const std::vector<std::string>& arguments) {
    std::size_t next = 2;
    std::string name(kDefault);
    if (next < arguments.size() && arguments[next] != "pictures" && arguments[next] != "stats") {
        name = arguments[next++];
    }
    CityGrammar::ThreadPool pool(8);
    const LayoutToShow shown = LayoutCalled(name, &pool);
    const Layout& layout = shown.mLayout;
    const GroundObjects objects = CityGrammar::Detail::MakeGroundObjects(layout, &pool, nullptr);
    const std::vector<BuildingObject> buildings =
        LayoutTools::BuildingsOf(shown, CityGrammar::Detail::LevelOfDetail::Full, &pool);
    const std::size_t triangles =
        FacadeTools::WriteGlb(SceneOf(name, objects, buildings), arguments[1]);
    std::cout << "Wrote the ground, the walls, " << objects.mTrees.size() << " trees and "
              << buildings.size() << " buildings of " << name << ", " << triangles
              << " triangles, to " << arguments[1] << "\n";
    for (; next < arguments.size(); ++next) {
        if (arguments[next] == "pictures" && next + 1 < arguments.size()) {
            const std::string& beginning = arguments[++next];
            const Space middle = LayoutTools::MiddleOf(layout, objects.mZero);
            const Camera above = LayoutTools::FromAbove(middle, 400.0, 420.0);
            FacadeTools::WritePng(
                LayoutTools::PictureOfDistricts(SeenFrom(above, objects, buildings), above, layout,
                                                objects.mZero, 30.0),
                beginning + "-above.png");
            FacadeTools::WritePng(
                LayoutTools::StreetPicture(SeenFrom(
                    LayoutTools::FromStreet(layout, objects.mZero, middle), objects, buildings)),
                beginning + "-street.png");
        } else if (arguments[next] == "stats") {
            Stats(layout);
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
                                "[<settlement>] [pictures <beginning>] [stats]");
}
