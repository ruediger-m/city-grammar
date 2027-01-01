#pragma once

#include "Layout/Layout.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// Numbers that describe a Layout, District by District and for the whole Settlement. They only
// report: nothing here judges whether a number is good, and nothing sets a limit. Areas are summed
// exactly in grid units (ADR 0001) and turned into square metres only at the end.

namespace CityGrammar::Detail {

/// A part of an area: its land, and its share of the area.
struct Land {
    /// The land in square metres, 0 when there is none.
    double mSquareM = 0.0;
    /// The land divided by the area it lies in, from 0 to 1; std::nullopt when that area is 0.
    std::optional<double> mShare = std::nullopt;

    friend bool operator==(const Land&, const Land&) = default;
};

/// The smallest, middle and largest of some values.
template <typename T>
struct Spread {
    /// The smallest value.
    T mSmallest = {};
    /// The middle value: index (n - 1) / 2 of the n values sorted, so with an even number the lower
    /// of the two in the middle. It is always one of the values.
    T mMiddle = {};
    /// The largest value.
    T mLargest = {};

    friend bool operator==(const Spread&, const Spread&) = default;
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
    /// The open land of the kind OpenLandKind::Green.
    Land mGreen = {};
    /// The open land of the kind OpenLandKind::Courtyard.
    Land mCourtyards = {};
    /// The open land of the kind OpenLandKind::Playground.
    Land mPlaygrounds = {};
    /// The open land of the kind OpenLandKind::Garden.
    Land mGardens = {};
    /// The open land of the kind OpenLandKind::Square.
    Land mSquares = {};
    /// The area of each Block, in square metres; std::nullopt when there is no Block.
    std::optional<Spread<double>> mBlockSquareM = std::nullopt;
    /// The Main Buildings on each Block of Lots, 0 for one without any. A Block that an Amenity
    /// takes whole (Block::mAmenity), such as a square, a park or a churchyard, is left out;
    /// std::nullopt when there is no Block of Lots. MeasuresTable leaves it out.
    std::optional<Spread<std::uint32_t>> mMainBuildingsPerBlock = std::nullopt;
    /// The area of each Lot, in square metres; std::nullopt when there is no Lot.
    std::optional<Spread<double>> mLotSquareM = std::nullopt;
    /// The share of each Lot that its Footprints cover, 0 for a Lot without any; std::nullopt when
    /// there is no Lot.
    std::optional<Spread<double>> mLotBuiltShare = std::nullopt;
    /// The storeys of each Main Building; std::nullopt when there is no Main Building.
    std::optional<Spread<std::int32_t>> mMainBuildingStoreys = std::nullopt;

    friend bool operator==(const Measures&, const Measures&) = default;
};

/// The Measures of each District and of the Settlement.
struct LayoutMeasures {
    /// Entry i measures District i of Layout::mDistricts.
    std::vector<Measures> mDistricts = {};
    /// The whole Settlement: each count, area and land the sum of the Districts', and each share
    /// taken from those sums. Each Spread is taken from the values of all Districts together.
    Measures mSettlement = {};

    friend bool operator==(const LayoutMeasures&, const LayoutMeasures&) = default;
};

/// Measures `layout`, District by District and for the whole Settlement.
/// - A Block belongs to the District that Block::mDistrict names, a Lot to its Block's District and
///   a Footprint to its Lot's District, through the indices, not the geometry.
/// - The area of a District is that of its outline, holes taken off.
/// - The land of the streets in a District is the part of StreetLandOf, Corner land included,
///   inside its outline. Street land outside every District counts for none of them, nor for the
///   Settlement.
/// - The land of the Blocks, or of the Footprints, is the sum of their areas. Open land belongs to
///   the District of the Block that OpenLand::mBlock names, and its land of each OpenLandKind is
///   the sum of the areas of that kind.
/// - A Block with an Amenity counts as the land of a Block, like any other. What it is, such as a
///   green or a market square, is counted from the open land on it alone, so that no land counts
///   twice.
/// - The Settlement's area, land and counts are the sums of the Districts'.
/// - The Spreads cover the areas of the Blocks and of the Lots, the Main Buildings on each Block of
///   Lots, the built share of each Lot and the storeys of each Main Building. The built share of a
///   Lot is the summed area of the Footprints whose Footprint::mLot names it, divided by the Lot's
///   area, and 0 when no Footprint does. Only Footprints that are Main Buildings give storeys. The
///   Settlement's Spreads are taken from the values of all Districts together, not from the
///   Districts' Spreads. A Spread with no value to take is std::nullopt, never 0.
/// Areas are summed exactly, as twice square grid units, and each share is the quotient of two such
/// sums, so the numbers are the same on every system. An empty Layout gives no District entries and
/// a Settlement of zeros, with every share and every Spread missing.
///
/// Returns std::nullopt when Clipper2 fails, which on the grid is our bug (Geometry/Clipper.hpp).
/// Precondition: CheckLayout (Layout/LayoutCheck.hpp) finds no mistakes in `layout`.
[[nodiscard]] std::optional<LayoutMeasures> MeasureLayout(const Layout& layout) noexcept;

/// Writes `measures` as a short text table: a header line, a row for each District, labelled
/// `District 0`, `District 1`, … in the order of LayoutMeasures::mDistricts, and a last row
/// labelled `Settlement`. The columns, with their headers, are:
/// - the label, whose header is empty;
/// - `Area m2`, the area;
/// - `Streets m2`, `Streets %`, `Blocks m2`, `Blocks %`, `Footprints m2`, `Footprints %`,
///   `Green m2`, `Green %`, `Courtyards m2`, `Courtyards %`, `Playgrounds m2`, `Playgrounds %`,
///   `Gardens m2`, `Gardens %`, `Squares m2`, `Squares %`, each land and its share of the area;
/// - `Main`, `Other`, the counts of Main Buildings and of other buildings;
/// - `Block sizes m2`, `Lot sizes m2`, `Lot built %`, `Storeys`, the Spreads.
/// Square metres are whole numbers and shares are percent with one decimal, without a `%` sign.
/// Counts and storeys are plain integers. A Spread is written `smallest/middle/largest`, such as
/// `1020/1020/5040`, its parts in the same formats. A missing share or Spread is the cell `-`.
/// Cells are separated by two spaces. The label column is left-aligned, and every other column is
/// right-aligned to the width of its widest cell, header included. The text is ASCII, so `m2`
/// stands for square metres. No line has trailing spaces, and each ends with `\n`. Only std::format
/// turns numbers into text, so the table is the same on every system (ADR 0001).
[[nodiscard]] std::string MeasuresTable(const LayoutMeasures& measures);

} // namespace CityGrammar::Detail
