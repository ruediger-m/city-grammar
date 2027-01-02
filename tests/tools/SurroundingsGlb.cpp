// Writes the ground of the Borough of SurroundingsLayouts, made by hand with two Districts, a river
// and a railway, with its Surroundings as plain grey boxes on pale grey Blocks and streets, into
// one GLB file, as MakeGroundObjects and SettlementScene make them, so that tools/check_glb.py runs
// the official glTF checker over the object `surroundings_01`. Its Main Buildings are boxes too,
// and it has a wall and two trees, because the checker reports an object with nothing in it. Not a
// test: run it by hand, with the file to write as its first argument.
//
//     out/build/linux/tests/city-grammar-surroundings-glb surroundings.glb
//
// With `pictures` and a beginning of a path, it also draws the ground at an angle from above,
// <beginning>-above.png, and the Plan, coloured without Surroundings, <beginning>-plan-before.png,
// coloured with them, <beginning>-plan.png, and by Era with them, <beginning>-plan-by-era.png.
//
//     out/build/linux/tests/city-grammar-surroundings-glb surroundings.glb pictures /tmp/s

#include "Export/Glb.hpp"
#include "Export/SettlementGlb.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Ground/GroundMesh.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Surroundings.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Objects/GroundObjects.hpp"
#include "Objects/MeshParts.hpp"
#include "Objects/SurroundingsObjects.hpp"
#include "Plan/DrawLayout.hpp"
#include "Rules/Colours.hpp"
#include "tools/FacadeTools.hpp"
#include "tools/LayoutTools.hpp"
#include "unit/Surroundings/SurroundingsLayouts.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Plan.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Detail::BuildingObject;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GroundMesh;
using CityGrammar::Detail::GroundObjects;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Surroundings;
using LayoutTools::Camera;
using SpaceVectors::Space;

constexpr std::string_view kProgram = "city-grammar-surroundings-glb";

// How far beyond the Districts the picture from above reaches, in metres: as far as the
// Surroundings are drawn.
constexpr double kAboveMarginM = 260.0;

// The Borough with a wall along its first Main Building and a tree of each model beside it.
Layout BoroughWithWallAndTrees() {
    using namespace SurroundingsLayouts;
    Layout layout = Borough();
    layout.mWalls.push_back(
        {.mBlock = 0, .mLot = 0U, .mLine = {At(-180.0, -60.0), At(-150.0, -60.0)}});
    for (const auto& [east, model] : {std::pair{-130.0, CityGrammar::Detail::TreeModel::Light},
                                      std::pair{-115.0, CityGrammar::Detail::TreeModel::Dark}}) {
        layout.mTrees.push_back({.mPlace = At(east, -60.0),
                                 .mCrownRadiusGu = CityGrammar::Detail::MetresToGu(3.0),
                                 .mModel = model});
    }
    return layout;
}

// The Main Buildings of `layout`, all of them rectangles, as boxes that face south.
std::vector<BuildingObject> BoxesOf(const Layout& layout) {
    std::vector<BuildingObject> boxes;
    for (std::size_t i = 0; i < layout.mFootprints.size(); ++i) {
        const CityGrammar::Detail::Footprint& footprint = layout.mFootprints[i];
        const GridPoint& zero = footprint.mOutline.front();
        const std::optional<GroundMesh> box = CityGrammar::Detail::MakeBoxMesh(
            footprint.mOutline, CityGrammar::Detail::BoxHighM(footprint.mStoreys), zero);
        if (!box.has_value()) {
            continue;
        }
        BuildingObject object{.mFootprints = {static_cast<std::uint32_t>(i)},
                              .mZero = zero,
                              .mFacing = {.mEast = 0, .mNorth = -1}};
        CityGrammar::Detail::AddTo(object.mMesh, *box, CityGrammar::Detail::ColourIndex("ochre"));
        boxes.push_back(std::move(object));
    }
    return boxes;
}

// Every triangle of the ground that `camera` sees.
std::vector<FacadeTools::Seen> SeenFrom(const Camera& camera, const GroundObjects& objects) {
    std::vector<FacadeTools::Seen> seen;
    const auto see = [&](const FacadeMesh& mesh) {
        LayoutTools::SeeMeshFrom(
            camera, mesh, [](const std::array<float, 3>& at) { return SpaceVectors::SpaceOf(at); },
            [](const std::array<float, 3>& normal) { return normal; }, seen);
    };
    see(objects.mGround);
    see(objects.mRiver);
    see(objects.mRailway);
    if (objects.mSurroundings.has_value()) {
        see(*objects.mSurroundings);
    }
    return seen;
}

void WritePlan(const Layout& layout, const Surroundings* surroundings, CityGrammar::PlanStyle style,
               const std::string& path) {
    FacadeTools::WritePng(
        CityGrammar::RasterisePlan(CityGrammar::Detail::DrawLayout(
                                       layout, nullptr, {.mStyle = style}, nullptr, surroundings),
                                   LayoutTools::kPicturePx),
        path);
}

int Run(const std::vector<std::string>& arguments) {
    const Layout layout = BoroughWithWallAndTrees();
    const Surroundings surroundings = SurroundingsLayouts::AroundBorough();
    CityGrammar::ThreadPool pool(8);
    const GroundObjects objects =
        CityGrammar::Detail::MakeGroundObjects(layout, &pool, nullptr, nullptr, &surroundings)
            .value();
    const std::size_t triangles = FacadeTools::WriteGlb(
        CityGrammar::Detail::SettlementScene(layout, BoxesOf(layout), objects, {}), arguments[1]);
    std::cout << "Wrote the Borough with its Surroundings, " << triangles << " triangles, to "
              << arguments[1] << "\n";
    for (std::size_t next = 2; next < arguments.size(); ++next) {
        if (arguments[next] == "pictures" && next + 1 < arguments.size()) {
            const std::string& beginning = arguments[++next];
            const Space middle = LayoutTools::MiddleOf(layout, objects.mZero);
            const Camera above = LayoutTools::FromAbove(middle, 600.0, 630.0);
            FacadeTools::WritePng(LayoutTools::PictureOfDistricts(SeenFrom(above, objects), above,
                                                                  layout, objects.mZero,
                                                                  kAboveMarginM),
                                  beginning + "-above.png");
            WritePlan(layout, nullptr, CityGrammar::PlanStyle::Coloured,
                      beginning + "-plan-before.png");
            WritePlan(layout, &surroundings, CityGrammar::PlanStyle::Coloured,
                      beginning + "-plan.png");
            WritePlan(layout, &surroundings, CityGrammar::PlanStyle::ByEra,
                      beginning + "-plan-by-era.png");
        } else {
            std::cerr << "Unknown argument: " << arguments[next] << "\n";
            return 2;
        }
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    return FacadeTools::RunTool(kProgram, argc, argv, Run, "[pictures <beginning>]");
}
