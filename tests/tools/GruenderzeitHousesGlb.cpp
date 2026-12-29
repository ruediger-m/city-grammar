// Writes the buildings of the Gründerzeit of tests/unit/Facades/GruenderzeitBuildings.hpp into one
// GLB file, as the Rule File of the Gründerzeit that ships says they look, with the heights,
// storeys and roofs of its `placement`: the tenements in a row, with the side wings and rear
// buildings behind three of them, the rows in a row behind it, then the villas, and last the
// public buildings. Not a test: run it by hand, with the file to write as its first argument.
//
//     out/build/linux/tests/city-grammar-gruenderzeit-houses-glb gruenderzeit-houses.glb
//
// With `pictures` and a beginning of a path after the file, it also draws each row from the street,
// looking north, and from the courtyard, looking south, with metres to the right and up, into PNG
// files: <beginning>-tenements-street.png, <beginning>-tenements-courtyard.png, and the same with
// `rows`, `villas` and `public` in place of `tenements`.
//
//     out/build/linux/tests/city-grammar-gruenderzeit-houses-glb houses.glb pictures /tmp/houses

#include "Rules/RuleFile.hpp"
#include "tools/BuildingRows.hpp"
#include "tools/FacadeTools.hpp"
#include "unit/Facades/GruenderzeitBuildings.hpp"

#include <CityGrammar/Result.hpp>

#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Detail::RuleFile;

RuleFile Shipped() {
    CityGrammar::Result<RuleFile> file = GruenderzeitBuildings::ReadShipped();
    if (!file) {
        throw std::runtime_error("rules/gruenderzeit.toml: " + file.error().mMessage);
    }
    return std::move(file).value();
}

int Run(const std::vector<std::string>& arguments) {
    const RuleFile file = Shipped();
    // The rows stand further apart than the rear buildings reach, and the pictures are large
    // enough to show the bays, cornices and dormers of a row about 250 m long.
    return BuildingRows::Run(
        arguments, file, GruenderzeitBuildings::All(file),
        {.mProgram = "city-grammar-gruenderzeit-houses-glb",
         .mObject = "Gründerzeit houses",
         .mRows = {GruenderzeitBuildings::kTenements, GruenderzeitBuildings::kRows,
                   GruenderzeitBuildings::kVillas, GruenderzeitBuildings::kPublic},
         .mRowsApartM = 70.0,
         .mPicturePx = 6000});
}

} // namespace

int main(int argc, char** argv) {
    return FacadeTools::RunTool("city-grammar-gruenderzeit-houses-glb", argc, argv, Run,
                                "[pictures <beginning>]");
}
