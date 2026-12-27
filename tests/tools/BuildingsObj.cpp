// Writes the buildings of tests/unit/Buildings/ExampleBuildings.hpp side by side into one OBJ file,
// to look at in any 3D viewer. Not a test: run it by hand, with the file to write as its argument.
//
//     out/build/linux/tests/city-grammar-buildings-obj buildings.obj

#include "Buildings/BuildingMesh.hpp"
#include "unit/Buildings/ExampleBuildings.hpp"

#include <algorithm>
#include <cstddef>
#include <exception>
#include <format>
#include <fstream>
#include <iostream>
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

// One building's name as an OBJ object's: letters and digits, the rest underscores.
std::string ObjectName(const std::string& name) {
    std::string object = name;
    std::replace_if(
        object.begin(), object.end(),
        [](char c) {
            return !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'));
        },
        '_');
    return object;
}

int Run(const std::string& path) {
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        std::cerr << "Can't write " << path << "\n";
        return 1;
    }
    file << "# The buildings of City Grammar's tests, side by side from west to east.\n";
    float eastM = 0.0F;
    std::size_t written = 0;
    for (const auto& [name, building] : ExampleBuildings::All()) {
        const CityGrammar::Detail::BuildingMesh mesh =
            CityGrammar::Detail::MakeBuildingMesh(building, nullptr);
        float lowX = 0.0F;
        float highX = 0.0F;
        for (const CityGrammar::Detail::MeshPoint& point : mesh.mPoints) {
            lowX = std::min(lowX, point.mPosition[0]);
            highX = std::max(highX, point.mPosition[0]);
        }
        const float shiftM = eastM - lowX;
        file << std::format("o {}\n", ObjectName(name));
        for (const CityGrammar::Detail::MeshPoint& point : mesh.mPoints) {
            file << std::format("v {} {} {}\nvn {} {} {}\n", point.mPosition[0] + shiftM,
                                point.mPosition[1], point.mPosition[2], point.mNormal[0],
                                point.mNormal[1], point.mNormal[2]);
        }
        for (const CityGrammar::Detail::MeshPiece& piece : mesh.mPieces) {
            file << std::format("g {}_{}\n", ObjectName(name), NameOf(piece.mKind));
            for (std::size_t t = piece.mFirstTriangle;
                 t < piece.mFirstTriangle + piece.mTriangleCount; ++t) {
                // OBJ counts from 1, over the whole file.
                const auto& triangle = mesh.mTriangles[t];
                file << std::format("f {0}//{0} {1}//{1} {2}//{2}\n", written + triangle[0] + 1,
                                    written + triangle[1] + 1, written + triangle[2] + 1);
            }
        }
        written += mesh.mPoints.size();
        eastM += (highX - lowX) + kGapM;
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
