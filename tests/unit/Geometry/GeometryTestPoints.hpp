#pragma once

#include "Basics/Hash.hpp"
#include "Geometry/Grid.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

// Test points for the geometry, drawn from the library's hash so every run and every standard
// library sees the same ones.
namespace GeometryTestPoints {

using CityGrammar::Detail::GridPoint;

/// A value from the hash of a seed and an index.
inline std::uint64_t Draw(std::uint64_t seed, std::uint64_t index) {
    return CityGrammar::Detail::MixBits(CityGrammar::Detail::MixBits(seed) ^
                                        (index * CityGrammar::Detail::kGoldenGamma));
}

/// A value within [low, high].
inline std::int64_t DrawWithin(std::uint64_t seed, std::uint64_t index, std::int64_t low,
                               std::int64_t high) {
    const auto range = static_cast<std::uint64_t>(high - low) + 1;
    return low + static_cast<std::int64_t>(Draw(seed, index) % range);
}

/// `count` grid points with both coordinates within [low, high].
inline std::vector<GridPoint> HashedPoints(std::uint64_t seed, std::size_t count, std::int64_t low,
                                           std::int64_t high) {
    std::vector<GridPoint> points;
    points.reserve(count);
    for (std::uint64_t i = 0; i < count; ++i) {
        points.push_back({.mEast = DrawWithin(seed, 2 * i, low, high),
                          .mNorth = DrawWithin(seed, 2 * i + 1, low, high)});
    }
    return points;
}

} // namespace GeometryTestPoints
