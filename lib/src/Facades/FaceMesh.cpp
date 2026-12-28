#include "Facades/FaceMesh.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace CityGrammar::Detail {

namespace {

// Twice the area of the triangle `a`, `b`, `c` of a mesh, in square metres.
double TwiceArea(const std::array<float, 3>& a, const std::array<float, 3>& b,
                 const std::array<float, 3>& c) noexcept {
    std::array<double, 3> ab{};
    std::array<double, 3> ac{};
    for (std::size_t axis = 0; axis < 3; ++axis) {
        ab[axis] = static_cast<double>(b[axis]) - static_cast<double>(a[axis]);
        ac[axis] = static_cast<double>(c[axis]) - static_cast<double>(a[axis]);
    }
    const double x = (ab[1] * ac[2]) - (ab[2] * ac[1]);
    const double y = (ab[2] * ac[0]) - (ab[0] * ac[2]);
    const double z = (ab[0] * ac[1]) - (ab[1] * ac[0]);
    return std::sqrt((x * x) + (y * y) + (z * z));
}

} // namespace

FacadeMesh MeshOf(std::vector<MeshFace> faces) {
    std::ranges::stable_sort(faces, {}, &MeshFace::mColour);
    FacadeMesh mesh;
    for (const MeshFace& face : faces) {
        std::vector<std::array<std::uint32_t, 3>> triangles;
        const auto first = static_cast<std::uint32_t>(mesh.mPoints.size());
        for (std::size_t i = 1; i + 1 < face.mPositions.size(); ++i) {
            if (TwiceArea(face.mPositions[0], face.mPositions[i], face.mPositions[i + 1]) >=
                kLeastTwiceAreaSquareM) {
                triangles.push_back({first, first + static_cast<std::uint32_t>(i),
                                     first + static_cast<std::uint32_t>(i + 1)});
            }
        }
        if (triangles.empty()) {
            continue;
        }
        if (mesh.mParts.empty() || mesh.mParts.back().mColour != face.mColour) {
            mesh.mParts.push_back(FacadePart{.mColour = face.mColour,
                                             .mFirstPoint = mesh.mPoints.size(),
                                             .mFirstTriangle = mesh.mTriangles.size()});
        }
        for (const std::array<float, 3>& position : face.mPositions) {
            mesh.mPoints.push_back(MeshPoint{.mPosition = position, .mNormal = face.mNormal});
        }
        mesh.mTriangles.insert(mesh.mTriangles.end(), triangles.begin(), triangles.end());
        FacadePart& part = mesh.mParts.back();
        part.mPointCount += face.mPositions.size();
        part.mTriangleCount += triangles.size();
    }
    return mesh;
}

} // namespace CityGrammar::Detail
