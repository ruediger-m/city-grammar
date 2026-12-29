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

#include "Rules/RuleFile.hpp"
#include "tools/BuildingRows.hpp"
#include "tools/FacadeTools.hpp"
#include "unit/Facades/PreIndustrialBuildings.hpp"

#include <CityGrammar/Result.hpp>

#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Detail::RuleFile;

RuleFile Shipped() {
    CityGrammar::Result<RuleFile> file = PreIndustrialBuildings::ReadShipped();
    if (!file) {
        throw std::runtime_error("rules/pre_industrial.toml: " + file.error().mMessage);
    }
    return std::move(file).value();
}

int Run(const std::vector<std::string>& arguments) {
    const RuleFile file = Shipped();
    return BuildingRows::Run(
        arguments, file, PreIndustrialBuildings::All(file),
        {.mProgram = "city-grammar-old-houses-glb",
         .mObject = "old houses",
         .mRows = {PreIndustrialBuildings::kVillageHouses, PreIndustrialBuildings::kTownHouses,
                   PreIndustrialBuildings::kOutbuildings, PreIndustrialBuildings::kPublic},
         .mRowsApartM = 50.0,
         .mPicturePx = 3600});
}

} // namespace

int main(int argc, char** argv) {
    return FacadeTools::RunTool("city-grammar-old-houses-glb", argc, argv, Run,
                                "[pictures <beginning>]");
}
