// Writes the buildings of villages and old town centres of
// tests/unit/Facades/PreIndustrialBuildings.hpp into one GLB file, as the Rule File of the
// Pre-industrial Era that ships says they look, with the heights and slopes of its `placement`: the
// village houses in a row, the town houses in a row behind it, then the barns, stables and sheds,
// and last the old town hall and the two churches. Not a test: run it by hand, with the file to
// write as its first argument.
//
//     out/build/linux/tests/city-grammar-old-houses-glb old-houses.glb
//
// With `pictures` and a beginning of a path after the file, it also draws each row from the street,
// looking north, and from the courtyard, looking south, with metres to the right and up, into PNG
// files: <beginning>-village-street.png, <beginning>-village-courtyard.png, and the same with
// `town`, `outbuildings` and `public` in place of `village`.
//
//     out/build/linux/tests/city-grammar-old-houses-glb old-houses.glb pictures /tmp/old-houses

#include "Facades/Facade.hpp"
#include "Rules/RuleFile.hpp"
#include "tools/BuildingRows.hpp"
#include "tools/FacadeTools.hpp"
#include "unit/Facades/PreIndustrialBuildings.hpp"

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
using PreIndustrialBuildings::Shown;

// The names of the rows and their pictures, in the order of PreIndustrialBuildings::Group.
const std::vector<std::string> kRowNames = {"village", "town", "outbuildings", "public"};

RuleFile Shipped() {
    CityGrammar::Result<RuleFile> file = PreIndustrialBuildings::ReadShipped();
    if (!file) {
        throw std::runtime_error("rules/pre_industrial.toml: " + file.error().mMessage);
    }
    return std::move(file).value();
}

std::vector<BuildingRows::Made> MakeAll(const RuleFile& file, const std::vector<Shown>& shown) {
    std::vector<BuildingRows::Made> made;
    for (const Shown& one : shown) {
        CityGrammar::Result<FacadeMesh> mesh =
            PreIndustrialBuildings::MeshOf(file, one, LevelOfDetail::Full);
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
    const std::vector<Shown> shown = PreIndustrialBuildings::All(file);
    const std::vector<BuildingRows::Made> made = MakeAll(file, shown);
    const GlbScene scene = BuildingRows::SceneOf(made, "old houses", "city-grammar-old-houses-glb");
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
    return FacadeTools::RunTool("city-grammar-old-houses-glb", argc, argv, Run,
                                "[pictures <beginning>]");
}
