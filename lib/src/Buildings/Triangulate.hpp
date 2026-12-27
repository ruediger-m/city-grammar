#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

// Cuts one flat piece of a building into triangles. The pieces are small, so a simple method of our
// own is enough, which takes O(n^3) time on n corners.

namespace CityGrammar::Detail {

/// A point in the plane of a piece, in metres.
struct PlanePoint {
    double mX = 0.0;
    double mY = 0.0;

    friend constexpr bool operator==(const PlanePoint&, const PlanePoint&) noexcept = default;
};

/// The triangles of a simple polygon, given counter-clockwise, as indices into `polygon`, each
/// counter-clockwise. Every corner stays a corner of a triangle, even one on a straight line
/// between its neighbours, so a piece next to it that has the same corner leaves no gap there. Each
/// triangle has an area above zero, and of all the ways to cut the polygon, this one has the
/// fattest thinnest triangle, by twice its area over the square of its longest side. Nothing when
/// the polygon has fewer than three corners, or can't be cut, as when it isn't simple, touches
/// itself or has no area: its piece can't be made.
[[nodiscard]] std::optional<std::vector<std::array<std::size_t, 3>>>
Triangulate(std::span<const PlanePoint> polygon);

} // namespace CityGrammar::Detail
