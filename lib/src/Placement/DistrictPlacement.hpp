#pragma once

#include "Layout/Layout.hpp"
#include "Placement/Placement.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>

#include <atomic>
#include <cstdint>
#include <span>

// The Placement step for a whole District: every Lot in parallel, then the shared walls, the
// neighbours' eaves and which way each wall faces, which depend on more than one Lot.

namespace CityGrammar::Detail {

/// Places every Lot of District `district` with the Rule File of its Era, the first of `files`
/// whose mEra is the District's mEra, and adds what they make to `layout`.
///
/// It works out StreetReach once and runs PlaceLot once per Lot of the District, the Lots whose
/// Block lies in it, one task per Lot through RunTasks on `executor`, so the number of tasks
/// follows from the Lots alone. It appends the results in Lot order (AddLotPlacement), turning
/// each Lot's indices into the Layout's, and changes nothing that is already there (ADR 0005). The
/// trees and footpaths of a shared courtyard, which PlaceLot lays out on a whole Block in the
/// Contemporary Era, come with their Lot, so each task still works on its Lot alone and the
/// number of threads changes nothing.
///
/// Then, for the new Footprints only, it grows them and the older ones near them by kRoundingGu,
/// one task each, and works out, one task per new Footprint, for each edge:
/// - mSharedWalls: whether its middle lies on another Footprint grown by kRoundingGu, the grown
///   one's edge included, so that a building kRoundingGu away still touches. The other one can
///   stand on the same Lot or another, in this District or an older one. Only a Bay on the same
///   Lot doesn't count, except for another Bay: the wall it stands on goes on beside it;
/// - mNeighbourEavesGu: for a shared edge, the eaves height of that Footprint, the first of them in
///   the Layout when there are several; std::nullopt for any other edge;
/// - mFaces: WallFace::Street when its middle lies on StreetReach, else WallFace::Neighbour when it
///   is shared or lies on the edge of its Lot, within kRoundingGu, else WallFace::Street again when
///   only open land of its Lot lies between it and a street (LooksAtStreet), such as a front
///   garden, else WallFace::Courtyard.
/// When Clipper2 fails, which on the grid is our bug, to grow a Footprint, the Footprint itself
/// counts, and when it fails to work out StreetReach, no edge is at a street and every Lot stays
/// green.
///
/// Returns ErrorCode::OutOfRange, and changes nothing, when no Rule File has the District's Era or
/// its Rule File lacks its District Kind. Returns the first mistake that PlaceLot finds, in Lot
/// order, and changes nothing then too. When the host sets the flag `stop`, the tasks that start
/// after it skip their work, and it returns ErrorCode::Stopped; the Layout may then hold some of
/// what it placed, and is of no more use. Preconditions: `district` indexes a District of
/// `layout`, every Block and Lot names one that exists, and the words of `settings` are words of
/// their facts. It must not be called from inside a task of `executor`.
[[nodiscard]] Result<void> PlaceDistrict(Layout& layout, std::uint32_t district,
                                         std::span<const RuleFile> files,
                                         const PlacementSettings& settings, Executor* executor,
                                         const std::atomic<bool>* stop = nullptr) noexcept;

} // namespace CityGrammar::Detail
