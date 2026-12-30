#pragma once

#include "Growth/Directions.hpp"
#include "Growth/PieceStreets.hpp"

#include <cstddef>

// The street technique `grids_between_main_streets` of the three District Kinds of the
// Gründerzeit: rows of Blocks along the long side of a convex piece, divided by cross streets.
// Every random value comes from Hash(seed, StreamId::PieceStreets, Phase, piece, PieceRoll, ...)
// (ADR 0001).

namespace CityGrammar::Detail {

/// The share of the even distance between two streets of a grid by which each lies off its place
/// at most, to either side.
inline constexpr double kGridOffShare = 0.11;

/// The share of the streets of a grid that are `wide_street` wide.
inline constexpr double kWideStreetShare = 0.25;

/// The share of the cross streets of a row that are left out by chance, where the piece has at
/// least kLeastCrossStreetsToLeaveOut.
inline constexpr double kLeftOutShare = 0.13;
inline constexpr std::size_t kLeastCrossStreetsToLeaveOut = 3;

/// The share of the rows whose cross streets are shifted, and how far each is shifted at most to
/// either side, as a share of `block_length`.
inline constexpr double kShiftedRowsShare = 0.25;
inline constexpr double kShiftShare = 0.25;

/// What `grids_between_main_streets` is laid out from, read from the `streets` of its District
/// Kind and worked out, in metres.
struct GridValues {
    /// `block_length`: how long a Block is along the long side, without the streets.
    double mBlockLengthM = 140.0;
    /// `block_depth`: how deep a Block is across the long side, without the streets.
    double mBlockDepthM = 84.0;
    /// `side_street`: the width of most streets, with their pavements.
    double mSideStreetM = 15.0;
    /// `wide_street`: the width of one street in kWideStreetShare.
    double mWideStreetM = 20.0;
};

/// Fills `piece` with the streets of a grid whose rows run along `longSide`, with every random
/// value from `key`:
/// - The rows: row streets along `longSide` divide the land of the piece, without the streets of
///   its edges, into rows, as many as BlocksAlong gives for its extent across `longSide`, with
///   GridValues::mBlockDepthM and GridValues::mSideStreetM, evenly spread. Cross streets divide
///   each row the same way, by GridValues::mBlockLengthM, along `longSide`. Each street lies up to
///   kGridOffShare of the even distance off its place, and kWideStreetShare of them are
///   GridValues::mWideStreetM wide, the others GridValues::mSideStreetM.
/// - kLeftOutShare of the cross streets are left out in a row, never two next to each other, and
///   only where the piece has at least kLeastCrossStreetsToLeaveOut. In kShiftedRowsShare of the
///   rows, the cross streets are shifted, each by up to kShiftShare of GridValues::mBlockLengthM to
///   either side. Neither happens in a row where it would leave a Block above kMaxBlockSquareM.
/// - A street is left out where a Block beside it would not be large enough (IsBlockLargeEnough).
/// - Older streets go on: a new street nearer than kGridGoesOnShare of the Block to where an older
///   one arrives, which runs at it with a dot product below kGoesOnDot with its normal, moves onto
///   that point, the nearest of several. It is then as wide as the wider of the two, up to
///   GridValues::mWideStreetM, and is neither left out nor shifted. Of two new streets nearer each
///   other than 0.4 of the Block, the second is dropped, unless only it goes on from an older one.
/// The rows are given in PieceStreets::mRows. A piece too small or too narrow for a street gets
/// none. Preconditions: as for PieceSketch, `longSide` has length 1, and every value is above 0.
[[nodiscard]] PieceStreets GridStreets(const StreetPiece& piece, const Direction& longSide,
                                       const GridValues& values, const PieceKey& key);

} // namespace CityGrammar::Detail
