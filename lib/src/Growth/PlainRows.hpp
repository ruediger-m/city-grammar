#pragma once

#include "Growth/Directions.hpp"
#include "Growth/PieceStreets.hpp"

// The street technique `plain_rows` of the village edge: straight rows of long Blocks, two Lots
// deep, along the longest edge of a convex piece. Every random value comes from
// Hash(seed, StreamId::PieceStreets, Phase, piece, PieceRoll, ...) (ADR 0001).

namespace CityGrammar::Detail {

/// How deep a Block of `plain_rows` is, in metres: with houses on both sides, and with houses on
/// one side only, beside the field. Fixed, so that an edit to a Lot rule never moves a street.
inline constexpr double kPlainBlockDepthM = 56.0;
inline constexpr double kPlainFieldBlockDepthM = 28.0;

/// How deep a row of `plain_rows` may be on average, in metres: with houses on both sides, and
/// beside the field.
inline constexpr double kLeastRowDepthM = 46.0;
inline constexpr double kMostRowDepthM = 80.0;
inline constexpr double kLeastFieldRowDepthM = 25.0;
inline constexpr double kMostFieldRowDepthM = 40.0;

/// How deep the land of a piece has to be between its streets, in metres, for more than one row:
/// without a field side, and with one.
inline constexpr double kLeastTwoRowsDepthM = 100.0;
inline constexpr double kLeastTwoRowsBesideFieldM = 80.0;

/// The share of the even distance between two cross streets by which each lies off its place at
/// most, to either side.
inline constexpr double kPlainOffShare = 0.15;

/// The shortest a Block beside a new street of `plain_rows` may be, in metres.
inline constexpr double kLeastPlainBlockLengthM = 40.0;

/// How far along the rows an edge without a street has to reach, as a share of the land's extent
/// along them, to be a field side.
inline constexpr double kFieldSideShare = 0.5;

/// The least dot product of the opposite of an edge's direction with that of the longest edge for
/// the rows to turn towards it: an angle of up to about 45 degrees.
inline constexpr double kLeastOppositeDot = 0.7;

/// How near two streets of neighbouring rows have to end on the street between them, in metres,
/// to end at one point.
inline constexpr double kJoinEndsM = 1.0;

/// What `plain_rows` is laid out from, read from the `streets` of its District Kind and worked
/// out, in metres.
struct PlainRowsValues {
    /// `block_length`: how long a Block is along the rows, without the streets.
    double mBlockLengthM = 125.0;
    /// `street`: the width of every new street, with its pavements.
    double mStreetM = 8.0;
};

/// Fills `piece` with straight rows of long Blocks along `longSide`, the direction of its longest
/// edge, with every random value from `key`. How deep land is on average across a direction is its
/// area divided by its length along that direction halfway across it.
/// - The frame: the rows start at the edges along `longSide`. Where an edge on the other side runs
///   against it at a dot product of at least kLeastOppositeDot, the longest such edge is the edge
///   opposite, and the direction of each row street lies between the two, by how far across the
///   land it is, so that the rows share the wedge between them.
/// - Field sides: an edge without a street that runs at less than about 25 degrees to the rows
///   beside it (kGoesOnDot), and reaches kFieldSideShare of the land along them, makes the row
///   beside it a field row: kPlainFieldBlockDepthM deep, from kLeastFieldRowDepthM to
///   kMostFieldRowDepthM, with houses towards its street only.
/// - Rows: row streets divide the land, along the line across the rows through its centroid, into
///   rows evenly spread, with PlainRowsValues::mStreetM between two. Of the numbers of rows whose
///   rows all keep to their depths, kLeastRowDepthM to kMostRowDepthM on average, and whose first
///   and last Block are as deep as their row may be, the one whose rows come nearest to
///   kPlainBlockDepthM; where no number keeps the Blocks at the ends, the nearest of those that
///   keep the rows. Where no number keeps the rows, as in most triangles, rows that don't turn,
///   measured from one end of the land across them to the other, are tried too. Where those don't
///   keep to their depths either, the rows that are the least too deep count, and none is less deep
///   than it may be. Land less than kLeastTwoRowsDepthM deep between its streets, or
///   kLeastTwoRowsBesideFieldM with a field side, stays one row.
/// - Cross streets divide each row the same way by PlainRowsValues::mBlockLengthM, square to the
///   row's middle direction, each up to kPlainOffShare of the even distance off its place.
/// - Older streets go on: a new street nearer than kGridGoesOnShare of the Block to where an older
///   one arrives, which runs at it with a dot product below kGoesOnDot with its normal, moves onto
///   that point, the nearest of several. A row street does so only if the rows on both sides then
///   keep to their depths, and a cross street only if the Blocks beside it are large enough; else
///   it stays at its place.
/// - A street is left out where a Block beside it would be less than kLeastPlainBlockLengthM long
///   along the rows, or less deep on average than its row may be, and so is one that reaches no
///   edge with a street, no older street and no new street that does: the piece is laid out again
///   without it.
/// - Two cross streets of neighbouring rows that end on the street between them less than
///   kJoinEndsM apart end at one point.
/// Every street is PlainRowsValues::mStreetM wide. The rows are given in PieceStreets::mPlainRows.
/// A piece too small for a street gets none. Preconditions: as for PieceSketch, `longSide` has
/// length 1, and every value is above 0.
[[nodiscard]] PieceStreets PlainRows(const StreetPiece& piece, const Direction& longSide,
                                     const PlainRowsValues& values, const PieceKey& key);

} // namespace CityGrammar::Detail
