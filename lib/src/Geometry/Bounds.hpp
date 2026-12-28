#pragma once

#include "Geometry/Grid.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Rectangles around points, to find quickly which rings may meet: a ring winds around no point
// outside its rectangle.

namespace CityGrammar::Detail {

/// The smallest rectangle around some points, in grid units.
struct Bounds {
    std::int64_t mWest = 0;
    std::int64_t mSouth = 0;
    std::int64_t mEast = 0;
    std::int64_t mNorth = 0;
};

/// The rectangle around `points`. For no points, one that touches no other. Precondition: every
/// point lies within the grid limit.
[[nodiscard]] Bounds BoundsOf(std::span<const GridPoint> points) noexcept;

/// `bounds` grown by `byGu` on every side.
[[nodiscard]] Bounds Grown(const Bounds& bounds, std::int64_t byGu) noexcept;

/// Whether two rectangles share a point, their edges included.
[[nodiscard]] bool Touch(const Bounds& a, const Bounds& b) noexcept;

/// Every pair of indices whose rectangles share a point, each as (lower, higher), sorted. A sweep
/// from west to east, so that only rectangles that reach across each other's west edge are
/// compared.
[[nodiscard]] std::vector<std::array<std::size_t, 2>> TouchingPairs(std::span<const Bounds> bounds);

} // namespace CityGrammar::Detail
