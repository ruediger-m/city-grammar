#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

// The first Phase of a District Kind whose streets are `parallel_streets`: a planned town, laid out
// at one go. Parallel, slightly curved rows, cross streets between them, and the market square and
// the churchyard side by side between two rows. It lays them out, with the District's outline,
// before Growth adds them to the Layout. Every random value comes from Hash(seed, StreamId::Growth,
// Phase, GrowthRoll, ...) (ADR 0001).

namespace CityGrammar::Detail {

/// How long the rows are at the size factor 1, in metres, as in the prototype. Growth tries the
/// size factors from kSmallestSize to kRowsLargestSize.
inline constexpr double kRowLengthM = 165.0;

/// The largest size factor that Growth tries for parallel streets: a planned town of 200 asks for
/// rows about 1.8 times kRowLengthM long.
inline constexpr double kRowsLargestSize = 2.2;

/// About how far apart the points of a row lie, in metres, besides those where cross streets meet
/// it.
inline constexpr double kRowStepM = 14.0;

/// How far the District's outline of a planned town reaches beyond the edge of a built street, in
/// metres, and how far beyond the end of a row, as in the prototype.
inline constexpr double kPlannedOutlineDepthM = 27.0;

/// How near the lane at the end of the market square and the churchyard may come to a cross street
/// between the same two rows, in metres: a cross street nearer than that is left out there. It
/// also keeps that lane so far from the ends of the rows.
inline constexpr double kCrossStreetsApartM = 24.0;

/// What a Phase with parallel streets is laid out from, read from its Rule File.
struct ParallelValues {
    /// How many rows there are, `rows`: at least 2.
    std::size_t mRows = 3;
    /// How far apart the rows are, between their centre lines, `row_distance`, in metres.
    double mRowDistanceM = 37.0;
    /// About how far apart the cross streets are, `cross_streets`, in metres.
    double mCrossStreetsM = 84.0;
    /// The width of the Main Street, `main_street`, with its pavements, in metres.
    double mMainStreetWidthM = 8.0;
    /// The width of the other rows and of the cross streets, `lane`, in metres.
    double mLaneWidthM = 6.2;
    /// The street front that the Main Buildings asked for take, in metres.
    double mTargetFrontM = 0.0;
    /// The area of the market square, in square metres.
    double mMarketSquareM = 1435.0;
    /// The area of the churchyard in square metres, none when there is no church at the Centre.
    std::optional<double> mChurchyardSquareM = std::nullopt;
};

/// What GrowParallelStreets laid out.
struct ParallelLand {
    /// The Centre: the middle of the market square.
    GridPoint mCentre = {};
    /// The streets: the Main Street first, then the roads through the fields it runs on as, then
    /// the other rows, the cross streets and the lane at the end of the market square and the
    /// churchyard.
    std::vector<Street> mStreets = {};
    /// The District's outline.
    Rings mOutline = {};
    /// The market square.
    Rings mMarketSquare = {};
    /// The churchyard; empty when there is none.
    Rings mChurchyard = {};
    /// The size factor taken.
    double mFactor = 1.0;
    /// The street front laid out, in metres: twice the length of the built streets.
    double mStreetFrontM = 0.0;
};

/// Lays out the first Phase of `values`, Phase `phase`, with every random value from `seed`:
/// - The rows: ParallelValues::mRows of them, kRowLengthM times the size factor long and
///   ParallelValues::mRowDistanceM apart, along a direction picked by chance. All bow alike to one
///   side, by up to 7 % of their length, and each lies up to 0.75 m off its place. The middle one,
///   the one after the middle of an even number, is the Main Street, which runs on beyond both its
///   ends as a road through the fields, kFieldRoadM long. The others are lanes.
/// - The cross streets run straight across all rows, at both ends and between, as many as make
///   them about ParallelValues::mCrossStreetsM apart, each between the ends up to 5 m off its place
///   by chance. The rows hold every point where they meet.
/// - The market square lies between the Main Street and a row beside it, picked by chance, from a
///   cross street onwards, the one nearest the middle first, towards one end picked by chance, or
///   else the other. The churchyard follows it, between the same two rows, and a lane across them
///   closes it. Where the churchyard doesn't fit before kCrossStreetsApartM from the rows' ends,
///   the next way or cross street is tried. Cross streets between the two rows are left out where
///   they would cross the market square or the churchyard, or come nearer the lane than
///   kCrossStreetsApartM. Each is the land between the centre lines without that of the streets,
///   and is as large as its area, up to 0.2 % after a few tries.
/// - The District's outline lies kPlannedOutlineDepthM beyond the edges of the built streets and
///   the ends of the rows, closed by kOutlineClosingM.
/// - The size: the size factors from kSmallestSize to kRowsLargestSize are tried, and the one whose
///   street front comes closest to ParallelValues::mTargetFrontM is taken, the first of them when
///   two are as close. A size is left out when the market square and the churchyard don't fit, when
///   its streets meet other than at shared points, or when it would leave a Block larger than
///   kMaxBlockSquareM. When `stop` is set, no more sizes are tried after the first that fits.
/// Returns what it laid out, or ErrorCode::OutOfRange when no size fits. When Clipper2 fails,
/// which on the grid is our bug, it logs an error under `LogSource::Settlement` to `logSink`, if
/// there is one, and returns ErrorCode::OutOfRange. Preconditions: ParallelValues::mRows is at
/// least 2, and the rows are further apart than half the widths of the Main Street and a lane.
[[nodiscard]] Result<ParallelLand> GrowParallelStreets(const ParallelValues& values,
                                                       std::uint64_t seed, std::size_t phase,
                                                       LogSink* logSink,
                                                       const std::atomic<bool>* stop);

} // namespace CityGrammar::Detail
