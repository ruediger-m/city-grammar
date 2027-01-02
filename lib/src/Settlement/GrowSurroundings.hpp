#pragma once

#include "Layout/Layout.hpp"
#include "Layout/Surroundings.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <atomic>
#include <cstdint>
#include <optional>
#include <span>

// Grows the Surroundings of a Borough (Layout/Surroundings.hpp): one more Phase of the Gründerzeit
// beyond its edge, grown into a copy of its Layout and only drawn. This part of the spec for river,
// railway and Borough (#94) is pulled forward: MakeSurroundings (Surroundings.hpp) calls it.

namespace CityGrammar::Detail {

/// How deep the ring of the Surroundings is meant to be, in metres.
inline constexpr double kSurroundingsDepthM = 230.0;

/// How many Main Buildings the Surroundings ask for on each hectare of that ring.
inline constexpr double kSurroundingsMainBuildingsPerHectare = 15.0;

/// The share of the Main Buildings of the Surroundings that the District Kind `tenements` of the
/// Gründerzeit builds; `rows` builds the rest.
inline constexpr double kSurroundingsTenementsShare = 0.75;

/// The Main Buildings that the Surroundings of Districts with the area `districtsSquareM`, in
/// square metres, ask for: as many as a ring kSurroundingsDepthM deep round a circle of that area
/// holds, with kSurroundingsMainBuildingsPerHectare. With r = sqrt(A / pi), that is
/// pi ((r + 230)² − r²) / 10,000 × 15, rounded, and at least kFewestMainBuildings. The most a
/// Settlement may ask for doesn't count here.
[[nodiscard]] std::int64_t SurroundingsMainBuildings(double districtsSquareM) noexcept;

/// What the Phase of `grown` whose Districts are `districts` added to `borough`, which it grew
/// from, as GrowSurroundings returns it, without the land of the river and the railway of `grown`.
///
/// A church is its nave with the choir, its tower and its arms, each one of the buildings. Each
/// part has the storeys that bring its box (BoxHighM) closest to its eaves, and no fewer than its
/// own, so that the tower stands above the nave. When one part reaches into the land of the river
/// or the railway, the whole church goes.
///
/// std::nullopt when Clipper2 fails, which is our bug. Precondition: `grown` begins with everything
/// that `borough` holds, in the same order.
[[nodiscard]] std::optional<Surroundings> WhatWasAdded(const Layout& borough, const Layout& grown,
                                                       std::span<const std::uint32_t> districts);

/// Grows the Surroundings of `borough`, the Layout of a finished Borough made with `settings`: the
/// streets, Blocks and plain buildings of one more Phase beyond its edge, grown into a copy of
/// `borough` with the steps of a later Phase, from Growth to Placement. `borough` never changes.
///
/// The Phase takes no Rule Files: it always uses the built-in Rule Files, and builds the
/// Gründerzeit, kSurroundingsTenementsShare of it `tenements` and the rest `rows`, whatever
/// `belongs` says, with the Rank big city and the Region of `settings`. It asks for
/// SurroundingsMainBuildings of the area of all Districts of `borough` together, and the facts
/// about the Main Buildings of the Settlement count these too. Every random value comes from
/// `settings.mSeed` with the number of the Phase after the last one of `borough`.
///
/// What it returns is only what the Phase adds, in the order of the copied Layout:
/// - the land: the outlines of its Districts, joined;
/// - each new street, those that lead older streets on and the roads beyond the outline included;
/// - each new Block, open land when its Amenity is one, such as a park or a square;
/// - each new Main Building with its outline and storeys, public buildings included, and the tower
///   and the arms of a church, each as a building of its own (WhatWasAdded). Other side wings,
///   rear buildings, bays, sheds and garages are left out.
///
/// Later Phases don't know a river or a railway yet: when `borough` has one, its land is taken out
/// of the Blocks, a Block may fall into several, one with nothing left goes away, and so does every
/// building that reaches into that land.
///
/// Returns the mistake of the step that fails, such as ErrorCode::OutOfRange from GrowLaterPhase,
/// and ErrorCode::Stopped when the host sets `stop`, which the steps look at in their long loops.
/// When Clipper2 fails, which on the grid is our bug, it logs an error and returns
/// ErrorCode::OutOfRange.
/// Logs one line under LogSource::Settlement with the number of Blocks and buildings and the time.
/// Runs its batches on `executor`, and gives the same Surroundings with any executor.
/// Precondition: `borough` is a Layout that MakeSettlement made with `settings`, a Borough.
[[nodiscard]] Result<Surroundings>
GrowSurroundings(const Layout& borough, const SettlementSettings& settings,
                 Executor* executor = nullptr, LogSink* logSink = nullptr,
                 const std::atomic<bool>* stop = nullptr) noexcept;

} // namespace CityGrammar::Detail
