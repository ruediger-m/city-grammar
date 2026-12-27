// Writes the flat areas of tests/unit/Ground/ExampleAreas.hpp and both tree models side by side
// into one OBJ file, to look at in any 3D viewer. Not a test: run it by hand, with the file to
// write as its argument.
//
//     out/build/linux/tests/city-grammar-ground-obj ground.obj

#include "Geometry/Grid.hpp"
#include "Ground/FlatArea.hpp"
#include "Ground/GroundMesh.hpp"
#include "Ground/Trees.hpp"
#include "unit/Ground/ExampleAreas.hpp"

#include <algorithm>
#include <cstddef>
#include <exception>
#include <format>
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

// A name as an OBJ object's: letters and digits, the rest underscores.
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

// Writes the OBJ file piece by piece, from west to east.
class ObjWriter {
public:
    explicit ObjWriter(std::ofstream& file) : mFile(file) {}

    // Writes one object of pieces that stand together, each a group, moved east past the last one.
    void Object(const std::string& name,
                const std::vector<std::pair<std::string, const GroundMesh*>>& pieces) {
        float lowX = 0.0F;
        float highX = 0.0F;
        for (const auto& piece : pieces) {
            for (const auto& point : piece.second->mPoints) {
                lowX = std::min(lowX, point.mPosition[0]);
                highX = std::max(highX, point.mPosition[0]);
            }
        }
        const float shiftM = mEastM - lowX;
        mFile << std::format("o {}\n", ObjectName(name));
        for (const auto& [pieceName, mesh] : pieces) {
            mFile << std::format("g {}_{}\n", ObjectName(name), pieceName);
            for (const auto& point : mesh->mPoints) {
                mFile << std::format("v {} {} {}\nvn {} {} {}\n", point.mPosition[0] + shiftM,
                                     point.mPosition[1], point.mPosition[2], point.mNormal[0],
                                     point.mNormal[1], point.mNormal[2]);
            }
            for (const auto& triangle : mesh->mTriangles) {
                // OBJ counts from 1, over the whole file.
                mFile << std::format("f {0}//{0} {1}//{1} {2}//{2}\n", mWritten + triangle[0] + 1,
                                     mWritten + triangle[1] + 1, mWritten + triangle[2] + 1);
            }
            mWritten += mesh->mPoints.size();
        }
        mEastM += (highX - lowX) + kGapM;
    }

private:
    std::ofstream& mFile;
    float mEastM = 0.0F;
    std::size_t mWritten = 0;
};

int Run(const std::string& path) {
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        std::cerr << "Can't write " << path << "\n";
        return 1;
    }
    file << "# The flat areas and trees of City Grammar's tests, side by side from west to east.\n";
    ObjWriter writer(file);
    for (const auto& [name, area] : ExampleAreas::All()) {
        const std::optional<GroundMesh> mesh =
            CityGrammar::Detail::MakeFlatAreaMesh(area, 0.0, CityGrammar::Detail::GridPoint{});
        if (!mesh.has_value()) {
            std::cerr << "Can't cut " << name << " into triangles\n";
            return 1;
        }
        writer.Object(name, {{"area", &*mesh}});
    }
    for (const auto& [name, model] :
         {std::pair{"light tree", CityGrammar::Detail::TreeModel::Light},
          std::pair{"dark tree", CityGrammar::Detail::TreeModel::Dark}}) {
        const CityGrammar::Detail::TreeMesh tree = CityGrammar::Detail::MakeTreeMesh(model);
        writer.Object(name, {{"crown", &tree.mCrown}, {"trunk", &tree.mTrunk}});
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
