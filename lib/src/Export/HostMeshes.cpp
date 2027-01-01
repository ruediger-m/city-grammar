#include "Export/HostMeshes.hpp"

#include "Basics/WordHash.hpp"
#include "Facades/Facade.hpp"
#include "Rules/Colours.hpp"

#include <CityGrammar/Buildings.hpp>
#include <CityGrammar/Mesh.hpp>

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace CityGrammar::Detail {

std::vector<MeshColour> MeshColours() {
    std::vector<MeshColour> colours;
    for (const NamedColour& colour : Colours()) {
        colours.push_back({.mName = std::string(colour.mName), .mRgb = colour.mRgb});
    }
    return colours;
}

std::vector<ColourTriangles> ColourRunsOf(std::span<const FacadePart> parts) {
    std::vector<ColourTriangles> runs;
    runs.reserve(parts.size());
    for (const FacadePart& colour : parts) {
        runs.push_back({.mColour = static_cast<std::uint32_t>(colour.mColour),
                        .mFirstPoint = colour.mFirstPoint,
                        .mPointCount = colour.mPointCount,
                        .mFirstTriangle = colour.mFirstTriangle,
                        .mTriangleCount = colour.mTriangleCount});
    }
    return runs;
}

void AddMesh(WordHash& hash, std::span<const MeshPoint> points,
             std::span<const std::array<std::uint32_t, 3>> triangles,
             std::span<const ColourTriangles> colours) noexcept {
    hash.Add(static_cast<std::uint64_t>(points.size()));
    for (const MeshPoint& point : points) {
        hash.Add(point.mPosition[0], point.mPosition[1]);
        hash.Add(point.mPosition[2], point.mNormal[0]);
        hash.Add(point.mNormal[1], point.mNormal[2]);
    }
    hash.Add(static_cast<std::uint64_t>(triangles.size()));
    for (const std::array<std::uint32_t, 3>& triangle : triangles) {
        hash.Add(triangle[0], triangle[1]);
        hash.Add(static_cast<std::uint64_t>(triangle[2]));
    }
    hash.Add(static_cast<std::uint64_t>(colours.size()));
    for (const ColourTriangles& colour : colours) {
        hash.Add(static_cast<std::uint64_t>(colour.mColour));
        hash.Add(static_cast<std::uint64_t>(colour.mFirstPoint));
        hash.Add(static_cast<std::uint64_t>(colour.mPointCount));
        hash.Add(static_cast<std::uint64_t>(colour.mFirstTriangle));
        hash.Add(static_cast<std::uint64_t>(colour.mTriangleCount));
    }
}

} // namespace CityGrammar::Detail
