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

#include "Facades/Facade.hpp"
#include "Rules/RuleFile.hpp"
#include "tools/BuildingRows.hpp"
#include "tools/FacadeTools.hpp"
#include "unit/Facades/EraBuildings.hpp"
#include "unit/Facades/GruenderzeitBuildings.hpp"

#include <string>
#include <vector>

namespace {

using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::RuleFile;
using EraBuildings::Shown;

int Run(const std::vector<std::string>& arguments) {
    const RuleFile file = BuildingRows::ShippedOrThrow(GruenderzeitBuildings::ReadShipped(),
                                                       "rules/gruenderzeit.toml");
    const auto meshOf = [&](const Shown& shown, LevelOfDetail detail) {
        return EraBuildings::MeshOf(file, shown, detail);
    };
    // The names of the rows and their pictures, in the order of GruenderzeitBuildings' rows. The
    // rows stand further apart than the rear buildings reach, and the pictures are large enough to
    // show the bays, cornices and dormers of a row about 250 m long.
    const BuildingRows::Tool tool{.mProgram = "city-grammar-gruenderzeit-houses-glb",
                                  .mObject = "Gründerzeit houses",
                                  .mRowNames = {"tenements", "rows", "villas", "public"},
                                  .mRowsApartM = 70.0,
                                  .mPicturePx = 6000};
    return BuildingRows::WriteAll(BuildingRows::MakeAll(GruenderzeitBuildings::All(file), meshOf),
                                  tool, arguments);
}

} // namespace

int main(int argc, char** argv) {
    return FacadeTools::RunTool("city-grammar-gruenderzeit-houses-glb", argc, argv, Run,
                                "[pictures <beginning>]");
}
