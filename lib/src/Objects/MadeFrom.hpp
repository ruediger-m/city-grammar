#pragma once

#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>

#include <atomic>
#include <cstdint>
#include <optional>
#include <vector>

// What the 3D buildings of each District are made from, as a hash, so that MakeBuildings makes
// only those of the Districts that an edit changed and takes the others over (#385). It is the row
// `buildings` of section 1 of the spec for live editing and speed (#97), pulled forward.

namespace CityGrammar::Detail {

/// For each District of `layout`, in their order, a hash of everything that MakeBuildingObjects
/// makes its buildings from with `settings`, and that MakePartsOfBuildings joins them by; none for
/// a District whose Era no file of `settings.mFiles` has or whose District Kind its file lacks,
/// which MakeBuildingObjects refuses. settings.mDistricts doesn't count. Two Districts with the
/// same hash get the same Parts of buildings, byte for byte, in any Layout and with any Rule Files.
///
/// Into the hash goes, for a District:
///
/// - the level of detail, the seed, the Centre, which the squares of the parts are counted from,
///   and the District's number;
/// - AddBuildingRules of its District Kind, with what it takes over with `based_on`;
/// - its objects, as MakeBuildingObjects groups them, with the index of each Footprint and all that
///   MakeBuildingObjects reads of it, of its Lot and of the Lot of its Main Building: the Amenity,
///   the kept Choices, the Place (PlaceOfLot), with the indices that key the rolls, and the number
///   of the Footprint among those of that Lot;
/// - the facts of the Lot of each Main Building as they are worked out (FactsOfLot), not the
///   streets, Lots and Phases they come from, so that a new street far away changes nothing.
///
/// Left out are what the Plan alone shows, such as the outline of the District and which rule
/// placed a building, and, of a Lot, its area, which only its facts and its Footprints show, and
/// its Draw, which only Placement reads.
///
/// One task for each object, through RunTasks on `executor`, so the number of threads changes
/// nothing. When the host sets the flag `stop`, from any thread, the tasks that haven't begun skip
/// their work, and it returns ErrorCode::Stopped. Returns ErrorCode::NotEnoughMemory when there
/// isn't enough memory, and when StreetReach gives nothing, as MakeBuildingObjects does.
/// Preconditions: every index of the Layout names an element that exists, and it must not be called
/// from inside a task of `executor`.
[[nodiscard]] Result<std::vector<std::optional<std::uint64_t>>>
MadeFromHashes(const Layout& layout, const BuildingObjectsSettings& settings, Executor* executor,
               const std::atomic<bool>* stop = nullptr) noexcept;

} // namespace CityGrammar::Detail
