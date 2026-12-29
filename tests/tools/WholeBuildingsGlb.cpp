// Writes the buildings of tests/unit/Facades/WholeBuildings.hpp into one GLB file, each made whole
// by MakeWholeBuilding: walls, roof, what stands on them, eaves, plinth and the turret of a town
// hall, in their colours. The level `full` stands in a row, and `simpler` in a row 30 m behind it.
// Not a test: run it by hand, with the file to write as its first argument.
//
//     out/build/linux/tests/city-grammar-whole-buildings-glb buildings.glb
//
// With `pictures` and a beginning of a path after the file, it also draws the buildings side by
// side, with metres to the right and metres up, into PNG files: <beginning>-front-full.png and
// <beginning>-front-simpler.png from the south, and <beginning>-side-full.png and
// <beginning>-side-simpler.png from the east. With `time`, it says how long 10,000 tenements with a
// mansard take on one thread, each made whole, and how many triangles one has in each level.
//
//     out/build/linux/tests/city-grammar-whole-buildings-glb buildings.glb pictures /tmp/buildings
//     time

#include "Buildings/BuildingMesh.hpp"
#include "Export/Glb.hpp"
#include "Facades/Facade.hpp"
#include "Facades/WholeBuilding.hpp"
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
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Detail::Building;
using CityGrammar::Detail::Colours;
using CityGrammar::Detail::Evaluator;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::GlbMesh;
using CityGrammar::Detail::GlbPiece;
using CityGrammar::Detail::GlbScene;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::WholeBuilding;
using CityGrammar::Detail::WholeBuildingInput;
using FacadeTools::View;
using WholeBuildings::Example;

// The gap between two buildings side by side, and between the two rows of the GLB file, in metres.
constexpr double kGapM = 6.0;
constexpr double kRowsApartM = 30.0;
// The buildings the time is taken for, and the pixels along the longer side of each picture.
constexpr std::size_t kTimedBuildings = 10'000;
constexpr std::int32_t kPicturePx = 2400;

// A building made of its example, in each level.
struct MadeBuilding {
    Example mExample;
    FacadeMesh mFull;
    FacadeMesh mSimpler;
};

// What MakeWholeBuilding makes of `example` in `detail`, as the building numbered `number`, with
// `evaluator`, which is one for the only District Kind of `file`.
WholeBuilding Whole(const Example& example, const RuleFile& file, Evaluator& evaluator,
                    LevelOfDetail detail, std::size_t number = 0) {
    const WholeBuildingInput input{.mBuilding = example.mBuilding,
                                   .mFacts = WholeBuildings::FactsOf(example),
                                   .mPlace = WholeBuildings::BuildingPlace(number),
                                   .mTownHallTurret = example.mTownHallTurret,
                                   .mDetail = detail};
    CityGrammar::Result<WholeBuilding> made =
        CityGrammar::Detail::MakeWholeBuilding(input, evaluator, file.mDistrictKinds.at(0));
    if (!made) {
        throw std::runtime_error(example.mName + ": " + made.error().mMessage);
    }
    return std::move(made).value();
}

std::vector<Example> Examples() {
    std::vector<Example> examples = WholeBuildings::All();
    for (Example& example : WholeBuildings::More()) {
        examples.push_back(std::move(example));
    }
    return examples;
}

std::vector<MadeBuilding> MakeBuildings() {
    std::vector<MadeBuilding> buildings;
    for (const Example& example : Examples()) {
        const RuleFile file =
            FacadeTools::ReadExample(example.mName, WholeBuildings::RulesOf(example));
        Evaluator full(file, 0, ExampleWalls::kSeed);
        Evaluator simpler(file, 0, ExampleWalls::kSeed);
        buildings.push_back(
            {.mExample = example,
             .mFull = Whole(example, file, full, LevelOfDetail::Full).mMesh,
             .mSimpler = Whole(example, file, simpler, LevelOfDetail::Simpler).mMesh});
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

GlbMesh MeshOf(const std::string& name, const FacadeMesh& mesh) {
    GlbMesh glb{.mName = name};
    glb.mPoints = mesh.mPoints;
    glb.mTriangles = mesh.mTriangles;
    for (const FacadePart& part : mesh.mParts) {
        glb.mPieces.push_back(GlbPiece{.mFirstPoint = part.mFirstPoint,
                                       .mPointCount = part.mPointCount,
                                       .mFirstTriangle = part.mFirstTriangle,
                                       .mTriangleCount = part.mTriangleCount,
                                       .mMaterial = part.mColour});
    }
    return glb;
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
                                 FacadeMesh MadeBuilding::* level) {
    std::vector<FacadeTools::Seen> seen;
    double offsetM = 0.0;
    double highestM = 0.0;
    for (const MadeBuilding& building : buildings) {
        const auto [widthM, depthM] = SizeOf(building.mExample.mBuilding);
        const FacadeMesh& mesh = building.*level;
        for (const FacadePart& part : mesh.mParts) {
            for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
                 ++t) {
                const auto& triangle = mesh.mTriangles[t];
                const std::optional<double> highM = FacadeTools::See(
                    view, offsetM,
                    {mesh.mPoints[triangle[0]].mPosition, mesh.mPoints[triangle[1]].mPosition,
                     mesh.mPoints[triangle[2]].mPosition},
                    mesh.mPoints[triangle[0]].mNormal, Colours()[part.mColour].mRgb, seen);
                highestM = std::max(highestM, highM.value_or(highestM));
            }
        }
        offsetM += (view == View::Front ? widthM : depthM) + kGapM;
    }
    return FacadeTools::DrawSeen(seen, -kGapM / 2.0, -1.0, offsetM, highestM + 2.0, kPicturePx);
}

// Makes 10,000 tenements with a mansard whole in the level `full`, each as a building of its own
// with an Evaluator of its own, as each building of a Settlement would have, and says how long that
// took and how many triangles one has in each level.
void TimeBuildings() {
    const Example example = WholeBuildings::All().front();
    const RuleFile file = FacadeTools::ReadExample(example.mName, WholeBuildings::RulesOf(example));
    std::size_t triangles = 0;
    const auto start = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < kTimedBuildings; ++i) {
        Evaluator evaluator(file, 0, ExampleWalls::kSeed);
        triangles +=
            Whole(example, file, evaluator, LevelOfDetail::Full, i).mMesh.mTriangles.size();
    }
    const auto end = std::chrono::steady_clock::now();
    const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
    std::cout << "Made " << kTimedBuildings << " tenements with a mansard whole, with " << triangles
              << " triangles, in " << milliseconds.count() << " ms on one thread\n";
    for (const auto& [detail, name] :
         {std::pair{LevelOfDetail::Full, "full"}, std::pair{LevelOfDetail::Simpler, "simpler"},
          std::pair{LevelOfDetail::WallsAndRoofs, "walls_and_roofs"}}) {
        Evaluator evaluator(file, 0, ExampleWalls::kSeed);
        std::cout << "One tenement in " << name << ": "
                  << Whole(example, file, evaluator, detail).mMesh.mTriangles.size()
                  << " triangles\n";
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
            for (const auto& [view, name] :
                 {std::pair{View::Front, "-front"}, std::pair{View::Side, "-side"}}) {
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
