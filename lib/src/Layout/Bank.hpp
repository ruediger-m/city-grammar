#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"

#include <optional>
#include <span>

// Which part of the Bank of a Layout's river is a green strip and which a quay, which the Plan and
// the river in 3D both ask.

namespace CityGrammar::Detail {

/// How far beyond the half width of the river's land a District makes its Bank a quay, in metres.
inline constexpr double kQuayBeyondHalfLandM = 4.0;

/// The Bank of a Layout's river, split into a green strip and a quay.
struct Bank {
    /// The Bank that is a green strip: the river's land without the water, the land of the streets
    /// and the quay.
    Rings mGreen = {};
    /// The Bank that is a quay: the part of it within mQuayReach.
    Rings mQuay = {};
    /// With LinesLook::mQuay, the land within which the Bank is a quay: the Districts joined and
    /// grown by the half width of the river's land plus kQuayBeyondHalfLandM, with mitred corners;
    /// else empty. It isn't cut off at `within`.
    Rings mQuayReach = {};
};

/// The Bank of `layout`'s river, cut off at `within`, with `streetLand` the land of its streets and
/// `halfLandM` the half width of the river's land in metres (RiverValues of Growth). Empty without
/// a river. Returns std::nullopt when Clipper2 fails, which on the grid is our bug, and throws
/// std::bad_alloc when there isn't enough memory. Preconditions: the rings are canonical, and the
/// Districts grown lie within the grid limit.
[[nodiscard]] std::optional<Bank> BankOf(const Layout& layout, std::span<const Ring> streetLand,
                                         double halfLandM, std::span<const Ring> within);

} // namespace CityGrammar::Detail
