#pragma once

#include "Geometry/Grid.hpp"

#include <cstdint>
#include <string>
#include <vector>

// The Layout as data: the Districts, streets, Blocks, Lots and Footprints of a Settlement, before
// anything is 3D. Every generation step reads and writes it, so it holds only what the glossary
// names. It stays private until the spec decides what a host sees of a Layout.
//
// The rules every step keeps:
// - Elements name each other by their index in their list. New ones go at the end of their list,
//   so an index stays right when a later Phase adds more (ADR 0005).
// - Era and District Kind are text, not an enum: a new Era should mostly be a new Rule File.
// - Positions, widths and eaves heights are in grid units, and rings are in the canonical form of
//   Geometry/Rings.hpp (ADR 0001). An area of one outer ring and any holes holds the outer ring,
//   counter-clockwise, first, then its holes, clockwise, sorted by their first points: each ring
//   canonical by itself, as BooleanAreas in Geometry/Clipper.hpp gives them.
// - Streets meet where their centre lines share a point. A street that crosses another one, or
//   ends at its side, holds that point in its centre line, and so does the other street. So whether
//   two streets meet is always an exact question.
// - Where a District borders on a street, its outline runs along that street's centre line.

namespace CityGrammar::Detail {

/// A part of a Settlement built in one Era and one District Kind.
struct District {
    /// Its outline: one outer ring, then any holes, because a District can lie around another one.
    Rings mOutline = {};
    /// The name of its Era, as its Rule File spells it.
    std::string mEra = {};
    /// The name of its District Kind, as its Era's Rule File spells it.
    std::string mDistrictKind = {};

    friend bool operator==(const District&, const District&) = default;
};

/// A street: its centre line and how wide it is.
struct Street {
    /// Its centre line, at least two points. It holds every point where it meets another street.
    Path mCentreLine = {};
    /// Half its width with the pavements, in grid units, above 0.
    std::int64_t mHalfWidthGu = 0;
    /// Whether it is a Main Street.
    bool mIsMainStreet = false;

    friend bool operator==(const Street&, const Street&) = default;
};

/// The land between streets, always inside one District.
struct Block {
    /// The index of its District in Layout::mDistricts.
    std::uint32_t mDistrict = 0;
    /// Its area: one outer ring, then any holes.
    Rings mArea = {};

    friend bool operator==(const Block&, const Block&) = default;
};

/// A piece of a Block that is built on as one property.
struct Lot {
    /// The index of its Block in Layout::mBlocks.
    std::uint32_t mBlock = 0;
    /// Its area: one outer ring, then any holes, because a Block can stay whole as one Lot.
    Rings mArea = {};

    friend bool operator==(const Lot&, const Lot&) = default;
};

/// How a Footprint is roofed.
enum class RoofType : std::uint8_t {
    Flat,
    Gabled,
    Hipped,
};

/// The outline of a building on the ground, with its storeys, eaves height, roof type and shared
/// walls.
struct Footprint {
    /// The index of its Lot in Layout::mLots.
    std::uint32_t mLot = 0;
    /// Its outline: one canonical ring, counter-clockwise, without holes.
    Ring mOutline = {};
    /// For each edge of the outline, whether it is a wall shared with a neighbour. Edge i runs from
    /// point i to point i + 1 of the ring, the last one back to point 0, so there is one entry for
    /// each point.
    std::vector<bool> mSharedWalls = {};
    /// Its storeys above the ground, 1 or more.
    std::int32_t mStoreys = 1;
    /// The height of its eaves above the ground, in grid units.
    std::int64_t mEavesHeightGu = 0;
    /// How it is roofed.
    RoofType mRoofType = RoofType::Flat;
    /// Whether it is a Main Building, rather than a shed, annex, side wing or rear building.
    bool mIsMainBuilding = false;

    friend bool operator==(const Footprint&, const Footprint&) = default;
};

/// The Districts, streets, Blocks, Lots and Footprints of a Settlement.
struct Layout {
    std::vector<District> mDistricts = {};
    std::vector<Street> mStreets = {};
    std::vector<Block> mBlocks = {};
    std::vector<Lot> mLots = {};
    std::vector<Footprint> mFootprints = {};

    friend bool operator==(const Layout&, const Layout&) = default;
};

} // namespace CityGrammar::Detail
