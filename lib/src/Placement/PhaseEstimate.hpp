#pragma once

#include "Layout/Layout.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <cstdint>
#include <span>

// How many Main Buildings a Phase after the first will hold, worked out from its Blocks and
// Amenities, and from its Lots where they are cut by draws, so that Growth can hit the number it
// asks for (Growth/LaterPhase.hpp).

namespace CityGrammar::Detail {

/// The least area of a Block without an Amenity that counts in the estimate, in square metres.
inline constexpr double kLeastEstimatedBlockSquareM = 900.0;

/// The Main Buildings that Phase `phase` of `layout` will hold, about, after it adds the Blocks of
/// the Phase's Districts (AddBlocks), in their order, and its Amenities (AddPhaseAmenities) to
/// `layout`, and then, for each of those Districts whose District Kind cuts its Lots by draws
/// (CutByDraws), as the village edge does, cuts the corners of its Blocks (CutBlockCorners) and its
/// Lots (AddLots, with the facts of the Phase that ResolvePhases gives and `executor`). The sum of:
/// - one for each Amenity of the Phase that has a Main Building: church, school, town hall, court,
///   market hall and kindergarten, each Block of them that isn't part of another
///   (Block::mPartOf);
/// - one for each Lot of a District whose Lots are cut by draws: nearly every Lot there gets a
///   house, and a pair of semi-detached houses is two Lots;
/// - for each other Block of the Phase without an Amenity of at least kLeastEstimatedBlockSquareM,
///   by the District Kind of its District: the length of the edges of its outer ring whose middles
///   lie on the land of the streets (StreetReach) times `main_buildings_per_100_m` / 100, or its
///   area times `main_buildings_per_hectare` / 10000. Where the short sides of its Blocks get no
///   Lots (ShortSidesGetNoLots), only the edges that can get them count: those that aren't a short
///   side (IsShortSide) against the longest edge of its outer ring (LongestEdge). A ring of fewer
///   than four edges has no short side;
/// - less, for each Amenity that takes Lots (DueLotAmenities), the houses of the Lots it takes: one
///   for a rain basin or a playground, and two for a kindergarten, which takes three Lots for its
///   one building.
/// It is never below 0. A District Kind that the Rule Files lack, or that doesn't say how many Main
/// Buildings fit, counts nothing. A District whose Lots can't be cut, as when `settings` can't be
/// resolved, counts its Blocks as the others instead. Only AddLots uses `executor`: the other
/// steps run on the calling thread. When Clipper2 fails, which on the grid is our bug, they log an
/// error under `LogSource::Settlement` to `logSink`, if there is one, and the Blocks count no
/// street front. Matches PhaseEstimate (Growth/LaterPhase.hpp). Preconditions: as for
/// AddPhaseAmenities.
[[nodiscard]] double EstimatePhaseMainBuildings(Layout& layout, std::uint32_t phase,
                                                std::span<const RuleFile> files,
                                                const SettlementSettings& settings,
                                                Executor* executor, LogSink* logSink);

} // namespace CityGrammar::Detail
