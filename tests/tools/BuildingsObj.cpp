// Writes the buildings of tests/unit/Buildings/ExampleBuildings.hpp side by side into one OBJ file,
// to look at in any 3D viewer. Not a test: run it by hand, with the file to write as its argument.
//
//     out/build/linux/tests/city-grammar-buildings-obj buildings.obj

#include "Buildings/BuildingMesh.hpp"
#include "tools/ObjWriter.hpp"
#include "unit/Buildings/ExampleBuildings.hpp"

#include <exception>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {

// The gap between two buildings, in metres.
constexpr float kGapM = 6.0F;

// The names of the kinds of piece, for the groups of the file.
const char* NameOf(CityGrammar::Detail::PieceKind kind) {
    using CityGrammar::Detail::PieceKind;
    switch (kind) {
    case PieceKind::WallBelowEaves:
        return "wall_below_eaves";
    case PieceKind::WallAboveEaves:
        return "wall_above_eaves";
    case PieceKind::Upright:
        return "upright";
    case PieceKind::FirstSlope:
        return "first_slope";
    case PieceKind::SecondSlope:
        return "second_slope";
    case PieceKind::FlatRoof:
        return "flat_roof";
    case PieceKind::Parapet:
        return "parapet";
    }
    return "unknown";
}

int Run(const std::string& path) {
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        std::cerr << "Can't write " << path << "\n";
        return 1;
    }
    file << "# The buildings of City Grammar's tests, side by side from west to east.\n";
    ObjTools::ObjWriter writer(file, kGapM);
    for (const auto& [name, building] : ExampleBuildings::All()) {
        const CityGrammar::Detail::BuildingMesh mesh =
            CityGrammar::Detail::MakeBuildingMesh(building);
        float lowXM = 0.0F;
        float highXM = 0.0F;
        ObjTools::ObjWriter::Reach(mesh.mPoints, lowXM, highXM);
        writer.Object(name, lowXM, highXM);
        writer.Points(mesh.mPoints);
        for (const CityGrammar::Detail::MeshPiece& piece : mesh.mPieces) {
            writer.Group(
                NameOf(piece.mKind),
                std::span(mesh.mTriangles).subspan(piece.mFirstTriangle, piece.mTriangleCount));
        }
    }
    if (!file.flush()) {
        std::cerr << "Can't write " << path << "\n";
        return 1;
    }
    std::cout << "Wrote " << ExampleBuildings::All().size() << " buildings to " << path << "\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        const std::vector<std::string> arguments(argv, argv + argc);
        if (arguments.size() != 2) {
            std::cerr << "Usage: city-grammar-buildings-obj <file.obj>\n";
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
