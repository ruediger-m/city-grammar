#pragma once

#include "Layout/Layout.hpp"

#include <cstdint>
#include <optional>
#include <vector>

// Numbers that describe a Layout, District by District and for the whole Settlement. They only
// report: nothing here judges whether a number is good. Areas are summed exactly in grid units
// (ADR 0001) and turned into square metres only at the end.

namespace CityGrammar::Detail {

/// A part of an area: its land, and its share of the area.
struct Land {
    /// The land in square metres, 0 when there is none.
    double mSquareM = 0.0;
    /// The land divided by the area it lies in, from 0 to 1; std::nullopt when that area is 0.
    std::optional<double> mShare = std::nullopt;

    friend bool operator==(const Land&, const Land&) = default;
};

/// What a District, or the whole Settlement, holds.
struct Measures {
    /// The Footprints that are Main Buildings.
    std::uint32_t mMainBuildings = 0;
    /// The other Footprints: sheds, annexes, side wings and rear buildings.
    std::uint32_t mOtherBuildings = 0;
    /// The area, holes taken off, in square metres.
    double mAreaSquareM = 0.0;
    /// The land of the streets.
    Land mStreets = {};
    /// The land of the Blocks.
    Land mBlocks = {};
    /// The land of the Footprints.
    Land mFootprints = {};

    friend bool operator==(const Measures&, const Measures&) = default;
};

/// The Measures of each District and of the Settlement.
struct LayoutMeasures {
    /// Entry i measures District i of Layout::mDistricts.
    std::vector<Measures> mDistricts = {};
    /// The whole Settlement: each value the sum of the Districts' values, and each share taken
    /// from those sums.
    Measures mSettlement = {};

    friend bool operator==(const LayoutMeasures&, const LayoutMeasures&) = default;
};

/// Measures `layout`, District by District and for the whole Settlement.
/// - A Block belongs to the District that Block::mDistrict names, a Lot to its Block's District and
///   a Footprint to its Lot's District, through the indices, not the geometry.
/// - The area of a District is that of its outline, holes taken off.
/// - The land of the streets in a District is the part of StreetLand inside its outline. Street
///   land outside every District counts for none of them, nor for the Settlement.
/// - The land of the Blocks, or of the Footprints, is the sum of their areas.
/// - The Settlement's area, land and counts are the sums of the Districts'.
/// Areas are summed exactly, as twice square grid units, and each share is the quotient of two such
/// sums, so the numbers are the same on every system. An empty Layout gives no District entries and
/// a Settlement of zeros, with every share missing.
///
/// Returns std::nullopt when Clipper2 fails, which on the grid is our bug (Geometry/Clipper.hpp).
/// Precondition: CheckLayout (Layout/LayoutCheck.hpp) finds no mistakes in `layout`.
[[nodiscard]] std::optional<LayoutMeasures> MeasureLayout(const Layout& layout) noexcept;

} // namespace CityGrammar::Detail
