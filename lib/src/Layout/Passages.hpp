#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"

#include <cstdint>
#include <optional>
#include <vector>

// How the river and the railway of a Layout look, which follows from the Rank of its last Phase and
// isn't stored, and where its streets cross them: its Passages.

namespace CityGrammar::Detail {

/// The width of the railway on the ground, in metres, which streets cross.
inline constexpr double kRailwayOnGroundWidthM = 12.0;

/// The width of the railway on an embankment, in metres, which streets pass under.
inline constexpr double kEmbankmentWidthM = 26.0;

/// How far apart the middles of the railway's two tracks are, in metres.
inline constexpr double kTracksApartM = 4.5;

/// How the river and the railway of a Layout look.
struct LinesLook {
    /// Whether the Bank is a quay, where it lies near a District; else it is a green strip.
    bool mQuay = false;
    /// Whether the railway runs on an embankment, which streets pass under; else it runs on the
    /// ground, and streets cross it.
    bool mEmbankment = false;
    /// The width of the visible railway, in grid units: kEmbankmentWidthM on an embankment,
    /// kRailwayOnGroundWidthM on the ground.
    std::int64_t mRailwayWidthGu = 0;

    friend bool operator==(const LinesLook&, const LinesLook&) = default;
};

/// How the river and the railway of `layout` look: as in a village or a small town, with a green
/// Bank and the railway on the ground, or, from a middle-sized town on and in every Borough
/// (Layout::mLinesInBorough), with a quay and the railway on an embankment. The Rank is that of the
/// last Phase; a Layout without Phases looks like a village. Every step that asks this asks here.
[[nodiscard]] LinesLook LookOfLines(const Layout& layout) noexcept;

/// The visible railway of `layout`: its centre line widened by half LinesLook::mRailwayWidthGu on
/// each side, with mitred corners and flat ends, in canonical form. Empty without a railway, and
/// std::nullopt when Clipper2 fails, which on the grid is our bug. Throws std::bad_alloc when there
/// isn't enough memory. Precondition: the railway's centre line has at least two points, none twice
/// in a row, and the band lies within the grid limit.
[[nodiscard]] std::optional<Rings> VisibleRailway(const Layout& layout);

/// The Passages of `layout`: for each street, in their order, and for the river and then the
/// railway, each piece of the street's land (StreetLand of the street alone) that lies on the water
/// or on the railway at the width of the embankment, kEmbankmentWidthM, in the order of
/// BooleanAreas. That width holds at every Rank, so that a later Phase that raises the Rank finds
/// the same Passages: on the ground, only their part on VisibleRailway shows. A street that crosses
/// a line twice gives two Passages, and one that only touches the water or the embankment's width,
/// or ends before it, gives none. Returns std::nullopt when Clipper2 fails, which on the grid is
/// our bug. Preconditions: those of StreetLand for each street, and of VisibleRailway.
[[nodiscard]] std::optional<std::vector<Passage>> FindPassages(const Layout& layout) noexcept;

} // namespace CityGrammar::Detail
