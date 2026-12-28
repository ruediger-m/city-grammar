// Writes the flat areas of tests/unit/Ground/ExampleAreas.hpp and both tree models side by side
// into one OBJ file, to look at in any 3D viewer. Not a test: run it by hand, with the file to
// write as its argument.
//
//     out/build/linux/tests/city-grammar-ground-obj ground.obj

#include "Geometry/Grid.hpp"
#include "Ground/FlatArea.hpp"
#include "Ground/GroundMesh.hpp"
#include "Ground/Trees.hpp"
#include "tools/ObjWriter.hpp"
#include "unit/Ground/ExampleAreas.hpp"

#include <exception>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Detail::GroundMesh;

// The gap between two meshes, in metres.
constexpr float kGapM = 4.0F;

// Writes one object of pieces that stand together, each a group.
void WriteObject(ObjTools::ObjWriter& writer, const std::string& name,
                 const std::vector<std::pair<std::string, const GroundMesh*>>& pieces) {
    float lowXM = 0.0F;
    float highXM = 0.0F;
    for (const auto& piece : pieces) {
        ObjTools::ObjWriter::Reach(piece.second->mPoints, lowXM, highXM);
    }
    writer.Object(name, lowXM, highXM);
    for (const auto& [pieceName, mesh] : pieces) {
        writer.Points(mesh->mPoints);
        writer.Group(pieceName, mesh->mTriangles);
    }
}

int Run(const std::string& path) {
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        std::cerr << "Can't write " << path << "\n";
        return 1;
    }
    file << "# The flat areas and trees of City Grammar's tests, side by side from west to east.\n";
    ObjTools::ObjWriter writer(file, kGapM);
    for (const auto& [name, area] : ExampleAreas::All()) {
        const std::optional<GroundMesh> mesh =
            CityGrammar::Detail::MakeFlatAreaMesh(area, 0.0, CityGrammar::Detail::GridPoint{});
        if (!mesh.has_value()) {
            std::cerr << "Can't cut " << name << " into triangles\n";
            return 1;
        }
        WriteObject(writer, name, {{"area", &*mesh}});
    }
    for (const auto& [name, model] :
         {std::pair{"light tree", CityGrammar::Detail::TreeModel::Light},
          std::pair{"dark tree", CityGrammar::Detail::TreeModel::Dark}}) {
        const CityGrammar::Detail::TreeMesh tree = CityGrammar::Detail::MakeTreeMesh(model);
        WriteObject(writer, name, {{"crown", &tree.mCrown}, {"trunk", &tree.mTrunk}});
    }
    if (!file.flush()) {
        std::cerr << "Can't write " << path << "\n";
        return 1;
    }
    std::cout << "Wrote " << ExampleAreas::All().size() << " areas and 2 trees to " << path << "\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        const std::vector<std::string> arguments(argv, argv + argc);
        if (arguments.size() != 2) {
            std::cerr << "Usage: city-grammar-ground-obj <file.obj>\n";
            return 2;
        }
        return Run(arguments[1]);
    } catch (const std::exception& error) {
        std::cerr << "Failed: " << error.what() << "\n";
        return 1;
    } catch (...) {
        std::cerr << "Failed\n";
        return 1;
    }
}
