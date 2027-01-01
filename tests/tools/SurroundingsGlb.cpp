// Writes the ground of the Borough of SurroundingsLayouts, made by hand with two Districts, a river
// and a railway, with its Surroundings as plain grey boxes on pale grey Blocks and streets, into
// one GLB file, as MakeGroundObjects and SettlementScene make them, so that tools/check_glb.py runs
// the official glTF checker over the object `surroundings_01`. Not a test: run it by hand, with the
// file to write as its first argument.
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
#include "Layout/Layout.hpp"
#include "Layout/Surroundings.hpp"
#include "Objects/GroundObjects.hpp"
#include "Plan/DrawLayout.hpp"
#include "tools/FacadeTools.hpp"
#include "tools/LayoutTools.hpp"
#include "unit/Surroundings/SurroundingsLayouts.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Plan.hpp>

#include <array>
#include <cstddef>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::GroundObjects;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Surroundings;
using LayoutTools::Camera;
using SpaceVectors::Space;

constexpr std::string_view kProgram = "city-grammar-surroundings-glb";

// How far beyond the Districts the picture from above reaches, in metres: as far as the
// Surroundings are drawn.
constexpr double kAboveMarginM = 260.0;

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
    const Layout layout = SurroundingsLayouts::Borough();
    const Surroundings surroundings = SurroundingsLayouts::AroundBorough();
    CityGrammar::ThreadPool pool(8);
    const GroundObjects objects =
        CityGrammar::Detail::MakeGroundObjects(layout, &pool, nullptr, nullptr, &surroundings);
    const std::size_t triangles = FacadeTools::WriteGlb(
        CityGrammar::Detail::SettlementScene(layout, {}, objects, {}), arguments[1]);
    std::cout << "Wrote the ground of the Borough with its Surroundings, " << triangles
              << " triangles, to " << arguments[1] << "\n";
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
