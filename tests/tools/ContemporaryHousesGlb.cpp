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

#include <string>
#include <vector>

namespace {

using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::RuleFile;
using ContemporaryBuildings::Shown;

int Run(const std::vector<std::string>& arguments) {
    const RuleFile file = BuildingRows::ShippedOrThrow(ContemporaryBuildings::ReadShipped(),
                                                       "rules/contemporary.toml");
    const auto meshOf = [&](const Shown& shown, LevelOfDetail detail) {
        return ContemporaryBuildings::MeshOf(file, shown, detail);
    };
    // The names of the rows and their pictures, in the order of ContemporaryBuildings::Group.
    const BuildingRows::Tool tool{
        .mProgram = "city-grammar-contemporary-houses-glb",
        .mObject = "contemporary houses",
        .mRowNames = {"apartments", "inner-city", "village-edge", "public"}};
    return BuildingRows::WriteAll(BuildingRows::MakeAll(ContemporaryBuildings::All(file), meshOf),
                                  tool, arguments);
}

} // namespace

int main(int argc, char** argv) {
    return FacadeTools::RunTool("city-grammar-contemporary-houses-glb", argc, argv, Run,
                                "[pictures <beginning>]");
}
