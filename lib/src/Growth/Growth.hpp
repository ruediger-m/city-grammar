#pragma once

#include "Growth/CentreForms.hpp"
#include "Growth/Directions.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

// The Growth step, the first of the six (ADR 0004): the Centre, the Main Streets and the District
// of a Phase. Only the first Phase is built: a village without lanes, up to
// kMostMainBuildingsWithoutLanes Main Buildings; one with lanes, `grown_lanes`, a village of the
// form `crossing` above that or a grown town of the form `market` (Growth/LanesPhase.hpp); or a
// planned town, `parallel_streets` (Growth/ParallelStreets.hpp).

namespace CityGrammar::Detail {

/// The most Main Buildings of a first Phase that Growth builds without lanes: a village.
inline constexpr std::int64_t kMostMainBuildingsWithoutLanes = 45;

/// The most Main Buildings of a first Phase that Growth builds with lanes: a village of 350.
inline constexpr std::int64_t kMostMainBuildingsWithLanes = 350;

/// How far the District's outline reaches beyond the edge of a built Main Street, in metres: the
/// depth of a farm's Lot.
inline constexpr double kOutlineDepthM = 62.0;

/// How far the outline is grown and shrunk back again, in metres, so that it closes the gaps
/// between Main Streets.
inline constexpr double kOutlineClosingM = 25.0;

/// How far the outline reaches beyond the churchyard, in metres.
inline constexpr double kOutlineBeyondChurchyardM = 4.0;

/// The size factors that Growth tries: from kSmallestSize to kLargestSize in steps of kSizeStep,
/// for the forms `road` and `crossing` on up to kRoadsLargestSize.
inline constexpr double kSmallestSize = 0.7;
inline constexpr double kLargestSize = 1.5;
inline constexpr double kRoadsLargestSize = 3.1;
inline constexpr double kSizeStep = 0.08;

/// The share of the street front asked for that the green takes, for the form `green`: about
/// 190 m of green at 20 Main Buildings of `green_village`, the smallest size. The roads that leave
/// the green take the rest.
inline constexpr double kGreenFrontShare = 0.6;

/// How far the churchyard stays inside the green, and the pond inside the green and away from the
/// churchyard, in metres.
inline constexpr double kChurchyardInGreenM = 2.0;
inline constexpr double kPondInGreenM = 3.0;

/// How many times at most Growth lays out a first Phase beside the river, each time asking for as
/// much more street front as the river took the time before.
inline constexpr std::size_t kRiverRounds = 4;

/// Growth beside the river stops after a round whose street front left lies within this share of
/// the one asked for: a tolerance that picks between Layouts that are all right (ADR 0009).
inline constexpr double kRiverFrontWithin = 0.02;

/// How far the river's land keeps from the land of the Amenities at the Centre, in metres: room for
/// the streets round them.
inline constexpr double kRiverClearOfAmenitiesM = 20.0;

/// The river of a first Phase, and whether the Settlement is a Borough.
struct FirstPhaseLines {
    /// The river, if there is one.
    std::optional<RiverSettings> mRiver = std::nullopt;
    /// Whether the Settlement is a Borough.
    bool mBorough = false;
};

/// What GrowFirstPhase chose.
struct GrowthChoice {
    /// The form of the Centre; none for a Phase with `parallel_streets`, whose streets have no
    /// `centre`.
    std::optional<CentreForm> mForm = std::nullopt;
    /// The size factor taken.
    double mFactor = 1.0;
    /// The street front laid out, in metres (StreetFrontM).
    double mStreetFrontM = 0.0;
    /// The street front that the Main Buildings asked for take, in metres.
    double mAskedFrontM = 0.0;
    /// The street front left on the Centre's side of the river, in metres: mStreetFrontM less the
    /// share of the street front of the District's land that the river took (DistrictFrontM).
    /// Without a river, or one that takes nothing, it is mStreetFrontM.
    double mKeptFrontM = 0.0;
    /// How many lanes grew, 0 for a Phase without lanes.
    std::size_t mLanes = 0;
    /// How many rows there are, `rows`, for a Phase with `parallel_streets`; else 0.
    std::size_t mRows = 0;
    /// The middle of the green, from one end to the other, in metres, for the form `green`, as it
    /// was sketched; else empty. The trees of the green stand along it (Placement/PlantTrees.hpp).
    std::vector<PointM> mGreenMiddle = {};
};

/// Grows the first Phase, `phase`, whose Era's Rule File is `file`, into `layout`, which is empty,
/// with every random value from `seed`.
///
/// It adds the Phase to Layout::mPhases, with the Main Buildings it asks for and 0 made; the Centre
/// to Layout::mCentre; the Main Streets; one District with the Phase's Era and District Kind; and,
/// as Blocks of that District with Block::mAmenity, the land of the Centre's Amenities. AddBlocks
/// then makes Blocks of the rest of the District's land.
///
/// - The form of the Centre (CentreForm) is what `centre` of the District Kind's `streets` gives:
///   a word, or the Choice per District it names. Each Main Street is as wide as `main_street` of
///   `streets` says. The values are worked out with the facts for everywhere (EverywhereFacts).
/// - The size: the street front that the Main Buildings asked for take is their number divided by
///   `main_buildings_per_100_m`, times 100 m. SketchCentre tries the size factors from
///   kSmallestSize to kLargestSize, for the forms `road` and `crossing` on to kRoadsLargestSize,
///   and the one whose street front (StreetFrontM) comes closest is taken, the first of them when
///   two are as close. A size whose Main Streets meet other than at shared points is left out, and
///   one above kLargestSize that would leave a Block larger than kMaxBlockSquareM (BlocksFit). The
///   road is tried there with side roads too, each built an eighth of kRoadLengthM times the
///   factor. When `stop` is set, no more sizes are tried after the first.
/// - The green, for the form `green`, takes kGreenFrontShare of the street front asked for: its
///   size is the one whose street front comes closest to that. The street front still missing goes
///   along the two roads that leave its ends: each is built a quarter of it, or as much shorter, in
///   steps of kStreetStepM, as keeps every Block at most kMaxBlockSquareM. What that leaves
///   missing goes along two side roads from the middle of the sides of the green, each built a
///   quarter of it, or shorter in the same way. Without such a length, there are no side roads.
///   When `stop` is set, the roads stay unbuilt.
/// - The Main Streets run on beyond the District's outline as roads through the fields, so their
///   last points and last segments say where later Phases can follow them.
/// - The green, for the form `green`, is the land between its two Main Streets, a Block of the
///   Amenity `green`, with the churchyard cut out of it and the pond in it as water: an oval about
///   30 by 16 m, kPondInGreenM inside the green and away from the churchyard.
/// - The churchyard, when the District Kind has a `church` at the Centre, is a Block of the Amenity
///   `church`, as large as its `area`, up to 1 %: on the green at the Centre and
///   kChurchyardInGreenM inside it, or else beside the Main Streets, as near the Centre as it can
///   be, in steps of kChurchyardStepM, against their land.
/// - The District's outline follows the built Main Streets, kOutlineDepthM beyond their edges, and
///   the churchyard, closed by kOutlineClosingM, never Lots (ADR 0005).
/// - With lanes: a Phase of the form `market`, or one that asks for more than
///   kMostMainBuildingsWithoutLanes Main Buildings, is laid out by GrowWithLanes instead, with the
///   `lane`, `junctions`, `follow_centre` and `dead_ends` of `streets`, the last two in percent and
///   0 when the file lacks them. For the form `market`, the market square is a Block of the Amenity
///   `market_square`, as large as the `area` of the `market_square` at the Centre, and shaped by
///   its `length` and `width`, or kMarketSquareLengthM and kMarketSquareWidthM when it lacks them.
/// - With parallel streets: a Phase whose `technique` of `streets` is `parallel_streets` is laid
///   out by GrowParallelStreets instead, with the `rows`, `row_distance`, `cross_streets`,
///   `main_street` and `lane` of `streets`, without a `centre`. The market square is a Block of the
///   Amenity `market_square`, as large as the `area` of the `market_square` at the Centre, and the
///   churchyard one of the Amenity `church`, as large as its `area`, each up to 0.2 %.
/// - With a river (`lines`): the river is laid out by LayRiverAndRailway, from the seed, the river
///   of `lines`, the Borough, the District's outline, the directions of the Main Streets, and the
///   land of the green, the market square and the churchyard grown by kRiverClearOfAmenitiesM as
///   the land to keep out of. CutAtRiver takes from the District and the streets what the river
///   takes and what lies behind it. The size is then found in up to kRiverRounds rounds: each
///   lays out the Phase as above for a street front, the first for the one asked for, each later
///   one for that of the round before times the street front asked for over the one left
///   (GrowthChoice::mKeptFrontM), and the round whose street front left comes closest is taken,
///   the first when two are as close. The rounds end early when the river takes nothing, when the
///   street front left lies within kRiverFrontWithin of the one asked for, when a round gives the
///   same size factor and street front as the one before, or would ask for the same street front
///   again, when a later round finds no size, and when `stop` is set. The river goes into the
///   Layout with TakeOverLines. When it had to move outwards, an Info line under
///   `LogSource::Settlement` says how far, and how far from the Centre it now lies.
/// Returns what it chose, or ErrorCode::OutOfRange, and changes nothing: when the District Kind
/// lacks `main_buildings_per_100_m`, or its `streets` lack `centre` or `main_street`; when `centre`
/// gives no form, or one other than `green`, `road`, `crossing` and `market`; when `main_street`
/// gives no width above 0, or the `area` of the `church` no area above 0; when no size has Main
/// Streets that meet only at shared points. With lanes also: when the Phase asks for more than
/// kMostMainBuildingsWithLanes; when the `technique` of `streets` isn't `grown_lanes`, or the form
/// is `green` or `road`; when `streets` lack `lane` or `junctions`, or `lane`, `junctions`,
/// `follow_centre` or `dead_ends` give no number in range, the first two above 0 and the last two
/// from 0 to 100; when the form `market` has no `market_square` at the Centre with an `area` above
/// 0; and when GrowWithLanes finds no size. With parallel streets also: when `streets` lack
/// `rows`, `row_distance`, `cross_streets` or `lane`, or `rows` gives no whole number from 2 to
/// 12, the other three no number above 0 up to 2048 m, or `row_distance` one of at most half of
/// `main_street` and `lane` together; when there is no `market_square` at the Centre with an
/// `area` above 0; and when GrowParallelStreets finds no size. With a river also: the mistakes
/// of LayRiverAndRailway, and when the river leaves no land or no street on the Centre's side.
/// When Clipper2 fails, which on the grid is our bug, it logs an error under
/// `LogSource::Settlement` to `logSink`, if there is one, and returns ErrorCode::OutOfRange.
/// Preconditions: `layout` has no Phase yet, and `phase` was resolved with `file` as its Rule File.
[[nodiscard]] Result<GrowthChoice> GrowFirstPhase(Layout& layout, const ResolvedPhase& phase,
                                                  const RuleFile& file, std::uint64_t seed,
                                                  LogSink* logSink = nullptr,
                                                  const std::atomic<bool>* stop = nullptr,
                                                  const FirstPhaseLines& lines = {}) noexcept;

} // namespace CityGrammar::Detail
