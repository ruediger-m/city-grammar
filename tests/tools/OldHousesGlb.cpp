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
#include "unit/Facades/EraBuildings.hpp"
#include "unit/Facades/PreIndustrialBuildings.hpp"

#include <string>
#include <vector>

namespace {

using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::RuleFile;
using EraBuildings::Shown;

int Run(const std::vector<std::string>& arguments) {
    const RuleFile file = BuildingRows::ShippedOrThrow(PreIndustrialBuildings::ReadShipped(),
                                                       "rules/pre_industrial.toml");
    const auto meshOf = [&](const Shown& shown, LevelOfDetail detail) {
        return EraBuildings::MeshOf(file, shown, detail);
    };
    // The names of the rows and their pictures, in the order of PreIndustrialBuildings' rows.
    const BuildingRows::Tool tool{.mProgram = "city-grammar-old-houses-glb",
                                  .mObject = "old houses",
                                  .mRowNames = {"village", "town", "outbuildings", "public"}};
    return BuildingRows::WriteAll(BuildingRows::MakeAll(PreIndustrialBuildings::All(file), meshOf),
                                  tool, arguments);
}

} // namespace

int main(int argc, char** argv) {
    return FacadeTools::RunTool("city-grammar-old-houses-glb", argc, argv, Run,
                                "[pictures <beginning>]");
}
