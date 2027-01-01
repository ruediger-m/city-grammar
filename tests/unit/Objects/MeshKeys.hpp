#pragma once

#include <CityGrammar/Mesh.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

// What the tests of the Parts of the ground check on a mesh cut into parts: its triangles as keys
// that compare exactly, and that its runs of colour cover it in order and use every point (#362).
namespace MeshKeys {

/// A triangle as its colour and its three points, each as the bits of its position and normal, so
/// that two lists of them compare and sort exactly.
using TriangleKey = std::array<std::uint32_t, 19>;

/// Adds the triangles of one mesh, whose runs of colour are `runs`, a FacadePart or a
/// ColourTriangles each, to `keys`.
template <class Run>
void AddKeys(std::vector<TriangleKey>& keys, const std::vector<CityGrammar::MeshPoint>& points,
             const std::vector<std::array<std::uint32_t, 3>>& triangles,
             const std::vector<Run>& runs) {
    for (const Run& run : runs) {
        for (std::size_t t = run.mFirstTriangle; t < run.mFirstTriangle + run.mTriangleCount; ++t) {
            TriangleKey key{};
            key[0] = static_cast<std::uint32_t>(run.mColour);
            std::size_t next = 1;
            for (const std::uint32_t index : triangles.at(t)) {
                const CityGrammar::MeshPoint& point = points.at(index);
                for (const float value : point.mPosition) {
                    key.at(next++) = std::bit_cast<std::uint32_t>(value);
                }
                for (const float value : point.mNormal) {
                    key.at(next++) = std::bit_cast<std::uint32_t>(value);
                }
            }
            keys.push_back(key);
        }
    }
}

/// The first fault of the runs of colour `runs` of a mesh, or nothing: an index outside its run,
/// runs that don't cover the points and triangles in their order or whose colours don't rise, or a
/// point that no triangle uses.
template <class Run>
std::string RunsFault(const std::vector<CityGrammar::MeshPoint>& points,
                      const std::vector<std::array<std::uint32_t, 3>>& triangles,
                      const std::vector<Run>& runs) {
    std::vector<bool> used(points.size(), false);
    std::size_t pointsCovered = 0;
    std::size_t trianglesCovered = 0;
    for (std::size_t r = 0; r < runs.size(); ++r) {
        const Run& run = runs[r];
        if (run.mFirstPoint != pointsCovered || run.mFirstTriangle != trianglesCovered ||
            run.mTriangleCount == 0 || (r > 0 && runs[r - 1].mColour >= run.mColour)) {
            return std::format("run {} is out of order", r);
        }
        for (std::size_t t = run.mFirstTriangle; t < run.mFirstTriangle + run.mTriangleCount; ++t) {
            for (const std::uint32_t index : triangles.at(t)) {
                if (index < run.mFirstPoint || index >= run.mFirstPoint + run.mPointCount) {
                    return std::format("triangle {} uses a point outside its run", t);
                }
                used.at(index) = true;
            }
        }
        pointsCovered += run.mPointCount;
        trianglesCovered += run.mTriangleCount;
    }
    if (pointsCovered != points.size() || trianglesCovered != triangles.size()) {
        return "the runs don't cover the part";
    }
    if (std::ranges::find(used, false) != used.end()) {
        return "a point that no triangle uses";
    }
    return "";
}

} // namespace MeshKeys
