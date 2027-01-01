#pragma once

#include "Layout/Layout.hpp"

#include <cstdint>
#include <optional>
#include <vector>

// What each side of a Block of a finished Layout faces: a park, a street, a Bank, the railway or
// nothing (#345). The Contemporary Era needs it for the facts `block.park` and `street.park`, and
// the river and the railway for what lies behind a street. Nothing here changes a Layout or rolls
// anything.

namespace CityGrammar::Detail {

/// What a side of a Block faces, the first that holds of these, in this order.
enum class SideFaces : std::uint8_t {
    /// A park: the side lies at the land of a street and, for more than half its length, a park
    /// lies straight across that street; or a park lies right beside it, with no street between.
    Park,
    /// A street: the middle of the side lies at the land of a street or of the Corner land.
    Street,
    /// A Bank: the middle of the side lies at the land of the river.
    Bank,
    /// The railway: the middle of the side lies at the land of the railway.
    Railway,
    /// Nothing: open land, another Block or District without a street between, or no land at all.
    Nothing,
};

/// One side of a Block: one edge of one of the rings of its area.
struct BlockSide {
    /// What it faces.
    SideFaces mFaces = SideFaces::Nothing;
    /// The index of its street in Layout::mStreets, where its middle lies at the land of the
    /// streets: the street whose own land lies at that middle, the one whose centre line lies
    /// nearest of them, then the one with the lowest index. A street's own land ends flat at the
    /// ends of its centre line, so a side opposite a street that ends at another one gets the other
    /// one. In the corner that StreetLand fills where streets share a point, where no street's own
    /// land lies, the same goes for the streets wide enough to reach there, each run on past its
    /// ends by its half width. Where none does, as beside Corner land, it is the street whose
    /// centre line lies nearest, then the one with the lowest index. Set for every side that faces
    /// a street, and for a side that faces a park and lies at the land of the streets, unless the
    /// Layout has Corner land but no street; std::nullopt for any other side.
    std::optional<std::uint32_t> mStreet = std::nullopt;
    /// Its length, in metres.
    double mLengthM = 0.0;
    /// For a side that faces a street, whether a Bank lies behind that street: the land of the
    /// river lies straight across it for more than half the side's length, or at the side itself,
    /// because the street runs on it. false for every other side.
    bool mBankBehind = false;
    /// For a side that faces a street, whether the railway lies behind it, as for mBankBehind.
    bool mRailwayBehind = false;

    friend bool operator==(const BlockSide&, const BlockSide&) = default;
};

/// The sides of one Block.
struct SidesOfBlock {
    /// For each ring of Block::mArea, in its order, one side for each of its edges, in the order of
    /// its points: side i runs from point i to point i + 1, the last one back to point 0.
    std::vector<std::vector<BlockSide>> mRings = {};
    /// Whether any of its sides faces a park.
    bool mAtPark = false;

    friend bool operator==(const SidesOfBlock&, const SidesOfBlock&) = default;
};

/// What each side of each Block of `layout` faces, one SidesOfBlock for each Block, in the order of
/// Layout::mBlocks.
///
/// "At" land means within kStreetReachGu of it, as for the front of a Lot. "Straight across" a
/// street means at right angles to the side, away from the Block, over the land of the streets and
/// nothing else, no farther than the width of the side's street, so a park behind another Block or
/// round a corner doesn't count. A park is a Block with the Amenity AmenityKind::Park; the Blocks
/// of one park (Block::mPartOf) don't make each other face a park, and the sides of a park are
/// found as those of any other Block. Exact where it asks on which side of an edge a point lies;
/// lengths along a side are compared as `double`s worked out with `+ - * /` and `sqrt` alone, the
/// same on every system (ADR 0001).
///
/// The work grows with the number of sides and with what lies near each, not with the number of
/// sides times that of the streets: the land of the streets, the river and the railway is cut into
/// small pieces once.
///
/// Returns std::nullopt when Clipper2 fails, which on the grid is our bug (Geometry/Clipper.hpp).
/// Preconditions: those of StreetLandOf, the rings of the Layout are canonical, and every point
/// with the streets' widths lies within the grid limit.
[[nodiscard]] std::optional<std::vector<SidesOfBlock>>
FindBlockSides(const Layout& layout) noexcept;

} // namespace CityGrammar::Detail
