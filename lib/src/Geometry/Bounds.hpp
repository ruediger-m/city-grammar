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

/// The rectangle around every point of `rings`, such as the outer rings and holes of an area. For
/// no points, one that touches no other. Precondition: as for BoundsOf.
[[nodiscard]] Bounds BoundsOfRings(std::span<const Ring> rings) noexcept;

/// `bounds` grown by `byGu` on every side.
[[nodiscard]] Bounds Grown(const Bounds& bounds, std::int64_t byGu) noexcept;

/// Whether two rectangles share a point, their edges included.
[[nodiscard]] bool Touch(const Bounds& a, const Bounds& b) noexcept;

/// Every pair of indices whose rectangles share a point, each as (lower, higher), sorted. A sweep
/// from west to east, so that only rectangles that reach across each other's west edge are
/// compared.
[[nodiscard]] std::vector<std::array<std::size_t, 2>> TouchingPairs(std::span<const Bounds> bounds);

/// The rings of an area with their rectangles, to pick quickly those that may hold a point.
class BoundedRings {
public:
    /// Keeps `rings`, an area of outer rings and holes, with the rectangle of each.
    explicit BoundedRings(Rings rings);

    /// The rings whose rectangles touch `bounds`, in their order. A ring winds around no point
    /// outside its rectangle, so on `bounds` they make the same land as all of them.
    [[nodiscard]] Rings Near(const Bounds& bounds) const;

private:
    Rings mRings;
    std::vector<Bounds> mBounds;
};

} // namespace CityGrammar::Detail
