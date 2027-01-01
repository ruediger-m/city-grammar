#include "Objects/PartsOfGround.hpp"

#include "Facades/Facade.hpp"
#include "Objects/PartsOfBuildings.hpp"

#include <CityGrammar/Mesh.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <utility>
#include <vector>

// Cutting the ground, the walls, the river and the railway into Parts of the ground of at most
// 2 MB, by CutIntoParts (#362).

namespace {

using CityGrammar::MeshPoint;
using CityGrammar::Detail::CutIntoParts;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::kLeastPartBytes;
using CityGrammar::Detail::PartBytesOf;

// A triangle as its colour and its three points, each as the bits of its position and normal, so
// that two lists of them compare and sort exactly.
using TriangleKey = std::array<std::uint32_t, 19>;

// The triangles of a mesh as keys, sorted.
std::vector<TriangleKey> KeysOf(const std::vector<FacadeMesh>& meshes) {
    std::vector<TriangleKey> keys;
    for (const FacadeMesh& mesh : meshes) {
        for (const FacadePart& run : mesh.mParts) {
            for (std::size_t t = run.mFirstTriangle; t < run.mFirstTriangle + run.mTriangleCount;
                 ++t) {
                TriangleKey key{};
                key[0] = static_cast<std::uint32_t>(run.mColour);
                std::size_t next = 1;
                for (const std::uint32_t index : mesh.mTriangles[t]) {
                    const MeshPoint& point = mesh.mPoints[index];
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
    std::ranges::sort(keys);
    return keys;
}

// The first fault of a part, or nothing: more than `mostBytes`, a point that no triangle uses, an
// index outside the points or outside its run, or runs that don't cover the points and triangles
// in their order or whose colours don't rise.
std::string PartFault(const FacadeMesh& part, std::uint64_t mostBytes) {
    if (PartBytesOf(part) > mostBytes) {
        return std::format("{} bytes", PartBytesOf(part));
    }
    std::vector<bool> used(part.mPoints.size(), false);
    std::size_t points = 0;
    std::size_t triangles = 0;
    for (std::size_t r = 0; r < part.mParts.size(); ++r) {
        const FacadePart& run = part.mParts[r];
        if (run.mFirstPoint != points || run.mFirstTriangle != triangles ||
            run.mTriangleCount == 0 || (r > 0 && part.mParts[r - 1].mColour >= run.mColour)) {
            return std::format("run {} is out of order", r);
        }
        for (std::size_t t = run.mFirstTriangle; t < run.mFirstTriangle + run.mTriangleCount; ++t) {
            for (const std::uint32_t index : part.mTriangles.at(t)) {
                if (index < run.mFirstPoint || index >= run.mFirstPoint + run.mPointCount) {
                    return std::format("triangle {} uses a point outside its run", t);
                }
                used.at(index) = true;
            }
        }
        points += run.mPointCount;
        triangles += run.mTriangleCount;
    }
    if (points != part.mPoints.size() || triangles != part.mTriangles.size()) {
        return "the runs don't cover the part";
    }
    if (std::ranges::find(used, false) != used.end()) {
        return "a point that no triangle uses";
    }
    return "";
}

// A mesh of `runs` colours, each a strip of `triangles` triangles that share their points, at a
// height of its own, with a point that no triangle uses after each strip when `unused` is set.
FacadeMesh Strips(std::size_t runs, std::size_t triangles, bool unused) {
    FacadeMesh mesh;
    for (std::size_t r = 0; r < runs; ++r) {
        FacadePart run{.mColour = (r * 3) + 1,
                       .mFirstPoint = mesh.mPoints.size(),
                       .mPointCount = 0,
                       .mFirstTriangle = mesh.mTriangles.size(),
                       .mTriangleCount = triangles};
        const auto first = static_cast<std::uint32_t>(mesh.mPoints.size());
        for (std::size_t p = 0; p < triangles + 2; ++p) {
            // Two points at each step along the strip, one on each side.
            const std::size_t step = p / 2;
            mesh.mPoints.push_back({.mPosition = {static_cast<float>(step), static_cast<float>(r),
                                                  static_cast<float>(p % 2)},
                                    .mNormal = {0.0F, 1.0F, 0.0F}});
        }
        if (unused) {
            // A point beside the strip, which no triangle names.
            mesh.mPoints.push_back(
                {.mPosition = {-1.0F, static_cast<float>(r), 0.0F}, .mNormal = {0.0F, 1.0F, 0.0F}});
        }
        for (std::uint32_t t = 0; t < triangles; ++t) {
            // Every other triangle turns the other way, so that all face up.
            if (t % 2 == 0) {
                mesh.mTriangles.push_back({first + t, first + t + 1, first + t + 2});
            } else {
                mesh.mTriangles.push_back({first + t + 1, first + t, first + t + 2});
            }
        }
        run.mPointCount = mesh.mPoints.size() - run.mFirstPoint;
        mesh.mParts.push_back(run);
    }
    return mesh;
}

TEST(CutIntoParts, CutsAMeshAboveTheLimitIntoPartsWithinItThatHoldOnlyThePointsTheyUse) {
    for (const bool unused : {false, true}) {
        SCOPED_TRACE(std::format("a point unused: {}", unused));
        const FacadeMesh mesh = Strips(3, 200, unused);
        const std::vector<TriangleKey> keys = KeysOf({mesh});
        // One byte less than the points that the triangles use, and the triangles.
        const std::uint64_t usedBytes = PartBytesOf(Strips(3, 200, false));
        for (const std::uint64_t mostBytes :
             {kLeastPartBytes, std::uint64_t{1000}, std::uint64_t{4000}, usedBytes - 1}) {
            SCOPED_TRACE(std::format("at most {} bytes", mostBytes));
            FacadeMesh copy = mesh;
            const std::vector<FacadeMesh> parts = CutIntoParts(std::move(copy), mostBytes);
            ASSERT_GE(parts.size(), 2U);
            std::size_t triangles = 0;
            for (std::size_t p = 0; p < parts.size(); ++p) {
                EXPECT_EQ(PartFault(parts[p], mostBytes), "") << "part " << p;
                triangles += parts[p].mTriangles.size();
                // Each part but the last is full: the next triangle, with three points of its own
                // at most, would not have fitted.
                if (p + 1 < parts.size()) {
                    EXPECT_GT(PartBytesOf(parts[p]) + kLeastPartBytes, mostBytes);
                }
            }
            EXPECT_EQ(triangles, mesh.mTriangles.size());
            // Every triangle once, in its colour and place.
            EXPECT_EQ(KeysOf(parts), keys);
        }
    }
}

TEST(CutIntoParts, FillsThePartsInTheOrderOfTheTrianglesAndGivesTheSamePartsAgain) {
    const FacadeMesh mesh = Strips(2, 50, true);
    FacadeMesh copy = mesh;
    const std::vector<FacadeMesh> parts = CutIntoParts(std::move(copy), 500);
    ASSERT_GE(parts.size(), 3U);
    // The first triangle of each part comes straight after the last of the one before it, so the
    // first points of the strip are those of the first part.
    EXPECT_EQ(parts.front().mParts.front().mColour, mesh.mParts.front().mColour);
    EXPECT_EQ(parts.back().mParts.back().mColour, mesh.mParts.back().mColour);
    using PointBits = std::array<std::uint32_t, 6>;
    const std::array<std::uint32_t, 3>& first = parts.front().mTriangles.front();
    for (std::size_t corner = 0; corner < 3; ++corner) {
        const auto made = std::bit_cast<PointBits>(parts.front().mPoints[first[corner]]);
        const auto expected =
            std::bit_cast<PointBits>(mesh.mPoints[mesh.mTriangles.front()[corner]]);
        EXPECT_EQ(made, expected);
    }
    // Its points come in the order in which the triangles first use them.
    EXPECT_EQ(first, (std::array<std::uint32_t, 3>{0, 1, 2}));

    FacadeMesh again = mesh;
    const std::vector<FacadeMesh> second = CutIntoParts(std::move(again), 500);
    ASSERT_EQ(second.size(), parts.size());
    for (std::size_t p = 0; p < parts.size(); ++p) {
        EXPECT_EQ(second[p].mTriangles, parts[p].mTriangles);
        EXPECT_EQ(KeysOf({second[p]}), KeysOf({parts[p]}));
    }
}

TEST(CutIntoParts, KeepsAMeshThatFitsAndUsesEveryPointAsItIs) {
    const FacadeMesh mesh = Strips(2, 20, false);
    FacadeMesh copy = mesh;
    const std::vector<FacadeMesh> parts = CutIntoParts(std::move(copy), PartBytesOf(mesh));
    ASSERT_EQ(parts.size(), 1U);
    EXPECT_EQ(parts[0].mTriangles, mesh.mTriangles);
    ASSERT_EQ(parts[0].mPoints.size(), mesh.mPoints.size());
    EXPECT_EQ(KeysOf(parts), KeysOf({mesh}));
    ASSERT_EQ(parts[0].mParts.size(), mesh.mParts.size());
    for (std::size_t r = 0; r < mesh.mParts.size(); ++r) {
        EXPECT_EQ(parts[0].mParts[r].mColour, mesh.mParts[r].mColour);
        EXPECT_EQ(parts[0].mParts[r].mPointCount, mesh.mParts[r].mPointCount);
    }
}

TEST(CutIntoParts, LeavesOutThePointsThatNoTriangleUsesFromAMeshThatFits) {
    const FacadeMesh mesh = Strips(2, 20, true);
    FacadeMesh copy = mesh;
    const std::vector<FacadeMesh> parts = CutIntoParts(std::move(copy));
    ASSERT_EQ(parts.size(), 1U);
    EXPECT_EQ(PartFault(parts[0], PartBytesOf(mesh)), "");
    EXPECT_EQ(parts[0].mPoints.size(), mesh.mPoints.size() - 2);
    EXPECT_EQ(KeysOf(parts), KeysOf({mesh}));
}

TEST(CutIntoParts, CountsAPointThatATriangleNamesTwiceOnce) {
    FacadeMesh mesh;
    // The last point is used by no triangle, so the mesh is cut, not kept as it is.
    for (std::uint32_t p = 0; p < 5; ++p) {
        mesh.mPoints.push_back({.mPosition = {static_cast<float>(p), 0.0F, 0.0F}, .mNormal = {}});
    }
    // Two triangles without area, each with two points: 2 × (2 points + 1 triangle) bytes.
    mesh.mTriangles = {{0, 1, 1}, {2, 3, 3}};
    mesh.mParts = {{.mColour = 2,
                    .mFirstPoint = 0,
                    .mPointCount = 5,
                    .mFirstTriangle = 0,
                    .mTriangleCount = 2}};
    const std::uint64_t oneBytes = (2 * sizeof(MeshPoint)) + 12;
    FacadeMesh copy = mesh;
    // Both fit into one part only when each counts two points, not three.
    const std::vector<FacadeMesh> parts = CutIntoParts(std::move(copy), 2 * oneBytes + 1);
    ASSERT_EQ(parts.size(), 1U);
    EXPECT_EQ(parts[0].mPoints.size(), 4U);
    EXPECT_EQ(parts[0].mTriangles, mesh.mTriangles);
}

TEST(CutIntoParts, GivesNoPartForAMeshWithoutTriangles) {
    EXPECT_TRUE(CutIntoParts(FacadeMesh{}).empty());
    FacadeMesh points = Strips(1, 5, false);
    points.mTriangles.clear();
    points.mParts.clear();
    EXPECT_TRUE(CutIntoParts(std::move(points)).empty());
}

} // namespace
