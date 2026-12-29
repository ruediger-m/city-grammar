// Writes the buildings of apartment estates, the inner city and the village edge of
// tests/unit/Facades/ContemporaryBuildings.hpp into one GLB file, as the Rule File of the
// Contemporary Era that ships says they look, with the heights, storeys and roofs of its
// `placement`: the apartment buildings in a row, the buildings of the inner city in a row behind
// it, then the village edge, and last the school and the kindergarten. Not a test: run it by hand,
// with the file to write as its first argument.
//
//     out/build/linux/tests/city-grammar-contemporary-houses-glb contemporary-houses.glb
//
// With `pictures` and a beginning of a path after the file, it also draws each row from the street,
// looking north, and from the courtyard, looking south, with metres to the right and up, into PNG
// files: <beginning>-apartments-street.png, <beginning>-apartments-courtyard.png, and the same with
// `inner-city`, `village-edge` and `public` in place of `apartments`.
//
//     out/build/linux/tests/city-grammar-contemporary-houses-glb houses.glb pictures /tmp/houses

#include "Facades/Facade.hpp"
#include "Rules/RuleFile.hpp"
#include "tools/BuildingRows.hpp"
#include "tools/FacadeTools.hpp"
#include "unit/Facades/ContemporaryBuildings.hpp"

#include <CityGrammar/Result.hpp>

#include <cstddef>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::GlbScene;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::RuleFile;
using ContemporaryBuildings::Shown;

// The names of the rows and their pictures, in the order of ContemporaryBuildings::Group.
const std::vector<std::string> kRowNames = {"apartments", "inner-city", "village-edge", "public"};

RuleFile Shipped() {
    CityGrammar::Result<RuleFile> file = ContemporaryBuildings::ReadShipped();
    if (!file) {
        throw std::runtime_error("rules/contemporary.toml: " + file.error().mMessage);
    }
    return std::move(file).value();
}

std::vector<BuildingRows::Made> MakeAll(const RuleFile& file, const std::vector<Shown>& shown) {
    std::vector<BuildingRows::Made> made;
    for (const Shown& one : shown) {
        CityGrammar::Result<FacadeMesh> mesh =
            ContemporaryBuildings::MeshOf(file, one, LevelOfDetail::Full);
        if (!mesh) {
            throw std::runtime_error(one.mName + ": " + mesh.error().mMessage);
        }
        made.push_back(BuildingRows::MadeOf(one.mName, static_cast<std::size_t>(one.mGroup),
                                            one.mGapAfterM, std::move(mesh).value()));
    }
    return made;
}

int Run(const std::vector<std::string>& arguments) {
    const RuleFile file = Shipped();
    const std::vector<Shown> shown = ContemporaryBuildings::All(file);
    const std::vector<BuildingRows::Made> made = MakeAll(file, shown);
    const GlbScene scene =
        BuildingRows::SceneOf(made, "contemporary houses", "city-grammar-contemporary-houses-glb");
    const std::size_t triangles = FacadeTools::WriteGlb(scene, arguments[1]);
    std::cout << "Wrote " << scene.mMeshes.size() << " buildings, " << triangles
              << " triangles, to " << arguments[1] << "\n";
    for (std::size_t i = 2; i < arguments.size(); ++i) {
        if (arguments[i] == "pictures" && i + 1 < arguments.size()) {
            BuildingRows::WritePictures(made, kRowNames, arguments[++i]);
        } else {
            std::cerr << "Unknown argument: " << arguments[i] << "\n";
            return 2;
        }
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    return FacadeTools::RunTool("city-grammar-contemporary-houses-glb", argc, argv, Run,
                                "[pictures <beginning>]");
}
