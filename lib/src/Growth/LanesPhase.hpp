#pragma once

#include "Geometry/Grid.hpp"
#include "Growth/CentreForms.hpp"
#include "Growth/GrownLanes.hpp"
#include "Layout/Layout.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

// The first Phase of a District Kind whose streets are `grown_lanes`, with lanes: a village of
// the form `crossing` above 45 Main Buildings, or a grown town of the form `market`. It lays out
// the Main Streets, the lanes, the Centre's Amenities and the District's outline, before Growth
// adds them to the Layout.

namespace CityGrammar::Detail {

/// The size factors that Growth tries for a Phase with lanes, from kLanesSmallestSize up in steps
/// of kLanesSizeStep, up to kLanesLargestSize: enough for a village of 350.
inline constexpr double kLanesSmallestSize = 0.4;
inline constexpr double kLanesLargestSize = 3.2;
inline constexpr double kLanesSizeStep = 0.08;

/// How often the Main Streets of the form `crossing` are drawn at most: about one seed in 16 needs
/// a second time.
inline constexpr std::size_t kCrossingDrawings = 8;

/// How far the District's outline of a village with lanes reaches beyond the edge of a built
/// street, in metres, as in the prototype.
inline constexpr double kLanesOutlineDepthM = 55.0;

/// The width of the narrow lanes round a town and round its churchyard, in metres.
inline constexpr double kNarrowLaneM = 4.0;

/// How far the lane round a town lies from its middle at the size factor 1, in metres, about; and
/// how much longer the town is than wide, as in the prototype.
inline constexpr double kTownLaneM = 80.0;
inline constexpr double kTownLongForWide = 1.25;

/// How far the lane round a town keeps from the streets round the market square and the
/// churchyard, in metres: room for a row of Lots.
inline constexpr double kTownLaneClearM = 30.0;

/// What a Phase with lanes is laid out from, read from its Rule File.
struct LanesValues {
    /// The form of the Centre: `crossing` or `market`.
    CentreForm mForm = CentreForm::Crossing;
    /// The width of a Main Street, with its pavements, in metres.
    double mStreetWidthM = 15.0;
    /// What the lanes are like. Their target is the street front the Main Buildings asked for take.
    LaneSettings mLanes = {};
    /// The area of the churchyard in square metres, none when there is no church at the Centre.
    std::optional<double> mChurchyardSquareM = std::nullopt;
    /// For the form `market`: the size of the market square.
    MarketSquareSize mSquare = {};
};

/// What GrowWithLanes laid out.
struct LanesLand {
    /// The Centre.
    GridPoint mCentre = {};
    /// The streets: the Main Streets first, then the lanes.
    std::vector<Street> mStreets = {};
    /// The District's outline.
    Rings mOutline = {};
    /// The market square, for the form `market`; else empty.
    Rings mMarketSquare = {};
    /// The churchyard; empty when there is none.
    Rings mChurchyard = {};
    /// The size factor taken.
    double mFactor = 1.0;
    /// The street front laid out, in metres (StreetNet::FrontM).
    double mStreetFrontM = 0.0;
    /// How many lanes grew (GrowLanes).
    std::size_t mLanes = 0;
};

/// Lays out the first Phase of `values`, Phase `phase`, with every random value from `seed`:
/// - The size: the size factors from kLanesSmallestSize up are tried, and the first whose street
///   front reaches the target of the lanes, less 2 %, is taken, or else the one that comes
///   closest. A size is left out when its Main Streets meet other than at shared points, or, in a
///   town, when its lane round the town doesn't fit. When `stop` is set, no more sizes are tried
///   after the first that fits.
/// - `crossing`: kLanesCrossingStreets Main Streets as SketchCentre lays them out, reaching
///   kLanesCrossingReachM times the factor; the churchyard beside them (ChurchyardBeside); and
///   lanes (GrowLanes) up to about as far from the Centre as the Main Streets reach. The outline
///   lies kLanesOutlineDepthM beyond the edges of the built streets and the churchyard, closed by
///   kOutlineClosingM. When no size fits, as where the Main Streets cross each other at every
///   size, or none that fits reaches the target of the lanes, less 2 %, they are drawn again
///   (SketchSize::mCrossingDrawing), up to kCrossingDrawings times, and the size that comes closest
///   of all drawings is taken.
/// - `market`: the market square and its Main Streets as SketchCentre lays them out. The
///   churchyard, with a kChurchyardLongInTown oval, lies across the square from it, as near as it
///   finds room, inside a narrow lane round it, kNarrowLaneM wide, which a lane as wide as the
///   lanes links to the nearest street. A narrow lane runs round the town about kTownLaneM times
///   the factor from its middle, kTownLongForWide times as long as wide, at least kTownLaneClearM
///   from the streets round the square and the churchyard, and crosses each Main Street that
///   leaves the square once, where its built part ends. It is the District's outline. The lanes
///   grow inside it.
/// Returns what it laid out, or ErrorCode::OutOfRange when no size fits. When Clipper2 fails,
/// which on the grid is our bug, it logs an error under `LogSource::Settlement` to `logSink`, if
/// there is one, and returns ErrorCode::OutOfRange.
[[nodiscard]] Result<LanesLand> GrowWithLanes(const LanesValues& values, std::uint64_t seed,
                                              std::size_t phase, LogSink* logSink,
                                              const std::atomic<bool>* stop);

} // namespace CityGrammar::Detail
