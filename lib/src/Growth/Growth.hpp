#pragma once

#include "Growth/CentreForms.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>

#include <atomic>
#include <cstdint>

// The Growth step, the first of the six (ADR 0004): the Centre, the Main Streets and the District
// of a Phase. Only the first Phase of a village without lanes is built, up to
// kMostMainBuildingsWithoutLanes Main Buildings.

namespace CityGrammar::Detail {

/// The most Main Buildings of a first Phase that Growth builds: a village without lanes.
inline constexpr std::int64_t kMostMainBuildingsWithoutLanes = 45;

/// How far the District's outline reaches beyond the edge of a built Main Street, in metres: the
/// depth of a farm's Lot.
inline constexpr double kOutlineDepthM = 62.0;

/// How far the outline is grown and shrunk back again, in metres, so that it closes the bays
/// between Main Streets.
inline constexpr double kOutlineClosingM = 25.0;

/// How far the outline reaches beyond the churchyard, in metres.
inline constexpr double kOutlineBeyondChurchyardM = 4.0;

/// The size factors that Growth tries: from kSmallestSize to kLargestSize in steps of kSizeStep.
inline constexpr double kSmallestSize = 0.7;
inline constexpr double kLargestSize = 1.5;
inline constexpr double kSizeStep = 0.08;

/// How far the churchyard stays inside the green, and the pond inside the green and away from the
/// churchyard, in metres.
inline constexpr double kChurchyardInGreenM = 2.0;
inline constexpr double kPondInGreenM = 3.0;

/// The steps, in metres, in which the place of a churchyard beside the streets is looked for
/// outwards from the Centre, and how many are tried.
inline constexpr double kChurchyardStepM = 3.0;
inline constexpr std::size_t kChurchyardSteps = 40;

/// What GrowFirstPhase chose.
struct GrowthChoice {
    /// The form of the Centre.
    CentreForm mForm = CentreForm::Road;
    /// The size factor taken.
    double mFactor = 1.0;
    /// The street front laid out, in metres (StreetFrontM).
    double mStreetFrontM = 0.0;
    /// The street front that the Main Buildings asked for take, in metres.
    double mAskedFrontM = 0.0;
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
///   kSmallestSize to kLargestSize, and the one whose street front (StreetFrontM) comes closest is
///   taken, the first of them when two are as close. A size whose Main Streets meet other than at
///   shared points is left out. When `stop` is set, no more sizes are tried after the first.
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
///
/// Returns what it chose, or ErrorCode::OutOfRange, and changes nothing, when `layout` already has
/// a Phase; when the Phase asks for more than kMostMainBuildingsWithoutLanes Main Buildings; when
/// the District Kind lacks `main_buildings_per_100_m`, or its `streets` lack `centre` or
/// `main_street`; when `centre` gives no form, or one other than `green`, `road` and `crossing`;
/// when `main_street` gives no width above 0, or the `area` of the `church` no area above 0; and
/// when no size has Main Streets that meet only at shared points. When Clipper2 fails, which on the
/// grid is our bug, it logs an error under `LogSource::Settlement` to `logSink`, if there is one,
/// and returns ErrorCode::OutOfRange. Preconditions: `phase` was resolved with `file` as its Rule
/// File.
[[nodiscard]] Result<GrowthChoice> GrowFirstPhase(Layout& layout, const ResolvedPhase& phase,
                                                  const RuleFile& file, std::uint64_t seed,
                                                  LogSink* logSink = nullptr,
                                                  const std::atomic<bool>* stop = nullptr) noexcept;

} // namespace CityGrammar::Detail
