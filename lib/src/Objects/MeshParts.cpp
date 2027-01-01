#include "Objects/MeshParts.hpp"

#include "Facades/Facade.hpp"
#include "Ground/GroundMesh.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace CityGrammar::Detail {

void AddTo(FacadeMesh& mesh, const GroundMesh& piece, std::size_t colour) {
    if (mesh.mParts.empty() || mesh.mParts.back().mColour != colour) {
        mesh.mParts.push_back(FacadePart{.mColour = colour,
                                         .mFirstPoint = mesh.mPoints.size(),
                                         .mFirstTriangle = mesh.mTriangles.size()});
    }
    FacadePart& part = mesh.mParts.back();
    const auto first = static_cast<std::uint32_t>(mesh.mPoints.size());
    mesh.mPoints.insert(mesh.mPoints.end(), piece.mPoints.begin(), piece.mPoints.end());
    for (std::array<std::uint32_t, 3> triangle : piece.mTriangles) {
        for (std::uint32_t& index : triangle) {
            index += first;
        }
        mesh.mTriangles.push_back(triangle);
    }
    part.mPointCount += piece.mPoints.size();
    part.mTriangleCount += piece.mTriangles.size();
}

} // namespace CityGrammar::Detail
