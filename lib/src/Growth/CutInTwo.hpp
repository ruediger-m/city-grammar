#pragma once

#include "Growth/Directions.hpp"
#include "Growth/PieceStreets.hpp"

#include <cstddef>
#include <optional>

// The street technique `cut_in_two` of `apartments` and `inner_city` of the Contemporary Era: a
// convex piece is cut in two, and each part again, until each part is one Block. Every random
// value comes from Hash(seed, StreamId::PieceStreets, Phase, piece, PieceRoll, part) (ADR 0001).

namespace CityGrammar::Detail {

/// The smallest part a cut may leave, its land without the streets, in square metres.
inline constexpr double kLeastCutPartSquareM = 1500.0;

/// How far a cut lies off its place at most, to either side, as a share of a Block.
inline constexpr double kCutOffShare = 0.1;

/// How far a cut leans at most, to either side, in metres for each metre: without a lean of the
/// green axis, and with one.
inline constexpr double kCutLean = 0.08;
inline constexpr double kCutLeanBesideAxis = 0.06;

/// How far from the middle a part that becomes two Blocks is cut from the third round on, as a
/// share of a Block: the least and how much more by chance.
inline constexpr double kTeeOffShare = 0.16;
inline constexpr double kTeeOffSpreadShare = 0.12;

/// How much the lean of the green axis varies by chance, as a share of `axis_lean`, to either
/// side: a fifth.
inline constexpr double kAxisLeanSpreadShare = 0.2;

/// What `cut_in_two` is laid out from, read from the `streets` of its District Kind and worked
/// out.
struct CutValues {
    /// `block_length`: how long a Block is along the long side, without the streets, in metres.
    double mBlockLengthM = 100.0;
    /// `block_depth`: how deep a Block is across the long side, without the streets, in metres.
    double mBlockDepthM = 76.0;
    /// `street`: the width of the streets of the later rounds, in metres.
    double mStreetM = 15.0;
    /// `first_streets`: the width of the streets of the first rounds, in metres.
    double mFirstStreetsM = 21.0;
    /// `first_rounds`: how many rounds make streets CutValues::mFirstStreetsM wide.
    std::size_t mFirstRounds = 2;
    /// `green_axis`: the width of the green axis, in metres.
    double mGreenAxisM = 40.0;
    /// `axis_lean`: how much the green axis leans, in percent: 100 would be 45 degrees.
    double mAxisLeanPercent = 0.0;
};

/// Fills `piece` with streets by cutting it in two, and each part again, along the frame of
/// `longSide`, with every random value from `key`:
/// - How many Blocks lie along and across a part is what BlocksAlong gives for the extent of its
///   land along `longSide`, with CutValues::mBlockLengthM, and across it, with
///   CutValues::mBlockDepthM, both with CutValues::mStreetM. A part of one Block is not cut. Else
///   the cut goes across the direction in which there are more Block lengths or depths, near the
///   middle; with an odd number of Blocks, chance decides which side gets one more.
/// - The first CutValues::mFirstRounds rounds make streets CutValues::mFirstStreetsM wide, the
///   later ones CutValues::mStreetM.
/// - A cut lies up to kCutOffShare of a Block off its place, and leans by up to kCutLean for each
///   metre to either side, or kCutLeanBesideAxis if CutValues::mAxisLeanPercent is above 0.
/// - From the third round on, a part that becomes exactly two Blocks is cut kTeeOffShare to
///   kTeeOffShare + kTeeOffSpreadShare of a Block off the middle: the first part of two neighbours
///   towards the larger distances, the second towards the smaller, so that their streets don't
///   meet across the street between them.
/// - The green axis, when `greenAxis` is set and the piece is at least two Blocks long: the first
///   cut goes across the long side, is CutValues::mGreenAxisM wide, and leans by
///   CutValues::mAxisLeanPercent, kAxisLeanSpreadShare more or less, to a side picked by chance.
///   Its index is PieceStreets::mGreenAxis.
/// - Older streets go on: a cut nearer than kCutGoesOnShare of a Block to where an older one
///   arrives, on the edge of its part, which runs at it with a dot product below kGoesOnDot with
///   the cut's normal before it leans, moves onto that point.
/// - A cut that would leave a part under kLeastCutPartSquareM is made without the older street,
///   and if that doesn't help, not at all.
/// - With `axisEdge`, the green axis ends on that edge of the piece: its line runs through the
///   point of the edge where it is placed, and goes on from an older street only if it still
///   crosses that edge. Where the place lies less than CutValues::mGreenAxisM from an end of the
///   edge, the line moves to that distance, or to the middle of an edge too short for it. Where
///   its lean would then leave a part under kLeastCutPartSquareM, the axis runs from that point
///   through the centroid of the land instead. Like every new street, a leaning axis turns square
///   to the edge at its end (PieceSketch::AddStreet), so its end may lie off that point.
/// A piece too small for a street gets none. Preconditions: as for PieceSketch, `longSide` has
/// length 1, every value is above 0 but CutValues::mAxisLeanPercent, which is at least 0, and
/// `axisEdge`, if given, indexes an edge of the piece that runs across the long side.
[[nodiscard]] PieceStreets CutInTwo(const StreetPiece& piece, const Direction& longSide,
                                    const CutValues& values, bool greenAxis, const PieceKey& key,
                                    std::optional<std::size_t> axisEdge = std::nullopt);

} // namespace CityGrammar::Detail
