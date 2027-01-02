#pragma once

#include "Buildings/Gables.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <atomic>
#include <cstdint>
#include <span>
#include <vector>

// The buildings of a finished Layout in 3D: one object for each Main Building, with its side
// wings, rear buildings, sheds, garages and Bays, each made whole by the rules of `buildings` of
// its District Kind, as a church, or as the station. It is a part of the 3D buildings (#95),
// pulled forward so that whole Districts can be looked at early. A host gets them from MakeGlb, or
// from MakeBuildings joined into parts.

namespace CityGrammar::Detail {

/// How high the parapet of a flat roof is, in metres, and that of a garage.
inline constexpr double kParapetM = 0.45;
inline constexpr double kGarageParapetM = 0.15;
/// The deepest Main Building of a town hall that has a turret, in metres. Only those of old town
/// centres are so small: the size decides, never the Era.
inline constexpr double kDeepestTurretHallM = 15.0;

/// What MakeBuildingObjects makes the buildings from, beside the Layout.
struct BuildingObjectsSettings {
    /// The Rule Files of the Eras of the Layout's Districts.
    std::span<const RuleFile> mFiles = {};
    /// The Settlement's seed.
    std::uint64_t mSeed = 0;
    /// The Settlement's Region, the fact `region`.
    Region mRegion = Region::North;
    /// How much each building shows.
    LevelOfDetail mDetail = LevelOfDetail::Full;
    /// Whether it makes the buildings of each District of the Layout, in their order, so that
    /// MakeBuildings can take over the others (Objects/MadeFrom.hpp); those of all when null.
    const std::vector<bool>* mDistricts = nullptr;
};

/// One Main Building in 3D, with the buildings that belong to it.
struct BuildingObject {
    /// The indices in Layout::mFootprints of its Footprints: the Main Building first, then the
    /// others that belong to it (Footprint::mMainBuilding), in the order of the Layout.
    std::vector<std::uint32_t> mFootprints = {};
    /// Its zero point: the grid point on the ground in the middle of the rectangle around the Main
    /// Building's outline, east and north.
    GridPoint mZero = {};
    /// The way its front faces, on the ground, east and north, of any length but zero: at right
    /// angles to the Main Building's longest wall at a street, out of it, else to its longest wall
    /// that isn't shared, else to its longest wall, the first of them in its ring if two are as
    /// long. The front of a church is the side of its tower that faces away from the nave, and that
    /// of the station the edge Station::mFront of its outline.
    GridVector mFacing = {};
    /// Everything in it, measured from the zero point and turned so that its front looks along +z:
    /// x to the right, y up and z out of the front. One part for each colour, in the order of
    /// Colours().
    FacadeMesh mMesh = {};
};

/// The facts of Buildings for the whole building of Footprint `footprint`, all but `wall.faces`,
/// `storey.number` and `storey.top`, as MakeBuildingObjects gives them:
///
/// - `rank`, `phase.main_buildings` and `settlement.main_buildings` come from the Phase of its
///   District, the second from Phase::mMainBuildingsAsked of that Phase and the third from those of
///   it and all Phases before it. `region` is `region`.
/// - `centre.distance` and `street.main` are those that Placement had for its Lot, from the front
///   that both take (FrontOfLot).
/// - `building.storeys`, `building.eaves_height`, `building.roof`, `building.part` and the three
///   heights come from the Footprint, `building.amenity` from Lot::mAmenity, and `building.depth`
///   is the depth of RidgeOf, rounded to the grid.
/// - `building.corner` is yes when two of its walls that aren't shared face a street
///   (WallFace::Street) and their directions turn by more than 45° (TurnsSharply).
///
/// `reach` is StreetReach of the Layout. Precondition: `footprint` indexes a Footprint of `layout`
/// whose Lot, Block, District and Phase exist.
[[nodiscard]] FactValues FactsOfBuilding(const Layout& layout, std::uint32_t footprint,
                                         Region region, std::span<const Ring> reach);

/// The facts of Section::Lots that Placement had on Lot `lot` of `layout`, measured from its front
/// (FrontOfLot), or from its centroid when it has no area, with `region` the fact `region` and
/// `reach` StreetReach of the Layout. The Choices of the buildings on it are rolled with them.
/// Precondition: `lot` indexes a Lot of `layout` whose Block, District and Phase exist.
[[nodiscard]] FactValues FactsOfLot(const Layout& layout, std::uint32_t lot, Region region,
                                    std::span<const Ring> reach);

/// The rules that the buildings of a District are made by.
struct RulesOfDistrict {
    /// The Rule File of its Era, or null when no file has it.
    const RuleFile* mFile = nullptr;
    /// Its District Kind in `mFile`, or null when there is no file or the file lacks it.
    const DistrictKind* mKind = nullptr;
};

/// The rules of `files` that MakeBuildingObjects makes the buildings of `district` by, found by its
/// Era and the name of its District Kind. They point into `files`. MadeFromHashes hashes the same
/// ones, so that a District is never taken over after an edit to the rules it is made by.
[[nodiscard]] RulesOfDistrict RulesFor(std::span<const RuleFile> files,
                                       const District& district) noexcept;

/// The Footprints of each object that MakeBuildingObjects makes of `layout`, in its order: those of
/// each Main Building, or of a Footprint that belongs to none, as BuildingObject::mFootprints says.
[[nodiscard]] std::vector<std::vector<std::uint32_t>> ObjectFootprints(const Layout& layout);

/// The buildings of `layout` in 3D: one BuildingObject for each Main Building, in the order of the
/// Main Buildings in Layout::mFootprints. A Footprint that isn't a Main Building and belongs to
/// none, which Placement leaves on a Lot whose Main Building it left out, is an object by itself,
/// in its place in that order.
///
/// Each Footprint is made whole with MakeWholeBuilding by the rules of the District Kind of its
/// District, found by Era and name in `settings.mFiles`, at the Place that Placement had for it:
///
/// - Its Building has the Footprint's outline, eaves, roof and slope, a slope of 1 where it has
///   none, and a flat roof a parapet of kParapetM, or kGarageParapetM on a garage. An edge stands
///   at a shared wall where Footprint::mSharedWalls says so, else at the street where
///   Footprint::mFaces says WallFace::Street, else at no street. A shared wall goes all the way up
///   and is a bare fire wall, also above a lower neighbour (Footprint::mNeighbourEavesGu).
/// - Its facts are FactsOfBuilding's.
/// - Its Place is that of its Lot as Placement has it, with Footprint::mBuildingKey as the
///   building, and a piece of its own, KeyOfPart of the building's key and its number among the
///   Footprints of its Lot, so that two buildings of one Lot roll apart. Before anything is made,
///   the results that the Lots step kept (Lot::mKeptChoices) are kept, as Placement does, and every
///   Choice is rolled with the facts that Placement had on the Lot, which are all a Choice can ask.
///   So a Choice gives every building the result it gave it in Placement, per building, Lot, Pair,
///   Block or District.
/// - A Bay of Placement (BuildingPart::Bay) begins at the floor of its second storey,
///   `building.base_height` + `building.ground_floor_height`, when that lies below its eaves, and
///   has a face underneath in its wall colour. What its rules put wholly below that is left out.
/// - The Main Building of a Lot whose Amenity is a town hall has the turret when it is at most
///   kDeepestTurretHallM deep (IsDeeperThan).
///
/// A church is the Main Building of a Lot with the Amenity church that has side wings: the Main
/// Building is the nave, its first side wing the tower and the others the arms, made with
/// MakeChurch in the look of the nave, with the tower's eaves as its height. Its top is the first
/// case of `tower_top` of the `church` line of `amenities` that applies, rolled once per church at
/// the nave's Place; without one, `saddle_roof` below kTownChurchM, `pyramid` below
/// kGruenderzeitChurchM and `spire` from there on. A group whose tower or arms aren't rectangles of
/// 4 points, or that has one arm or more than two, is made as other buildings are. Any other
/// building that belongs to the nave is made whole as any other.
///
/// The station's building, the Main Building of the Lot of Layout::mStation, is made with
/// MakeStation in `settings.mDetail`, not by any rules: its outline is its Footprint's, its front
/// Station::mFront and its front faces out of that edge. It needs no Rule File, and doesn't count
/// as a building with a simpler roof. A Footprint that belonged to it would be left out, but a
/// station's Lot has none.
///
/// The meshes of an object's Footprints join, each part of a colour in the order of its
/// Footprints, and turn about the zero point as BuildingObject says.
///
/// With settings.mDistricts, which has one flag for each District, it makes only the objects of the
/// Districts whose flag is set, and finds mistakes only in them.
///
/// One task for each object, through RunTasks on `executor`, so the number of threads changes
/// nothing. Once all are made, it logs one line that says how many buildings got a simpler roof,
/// and none when none did. When the host sets the flag `stop`, from any thread, the tasks that
/// haven't begun skip their work, and it returns ErrorCode::Stopped and logs nothing.
///
/// Returns ErrorCode::OutOfRange, naming it, for the first District with a Footprint whose Era no
/// file has or whose District Kind its file lacks; and the first mistake that MakeWholeBuilding
/// finds, in the order of the objects, as it is. Returns ErrorCode::NotEnoughMemory when there
/// isn't enough memory, and when StreetReach gives nothing, which only a bug of ours causes, since
/// buildings that don't know where the streets are would be wrong without anyone hearing of it.
/// Preconditions: every index of the Layout names an element that exists, and it must not be called
/// from inside a task of `executor`.
[[nodiscard]] Result<std::vector<BuildingObject>>
MakeBuildingObjects(const Layout& layout, const BuildingObjectsSettings& settings,
                    Executor* executor, LogSink* logSink,
                    const std::atomic<bool>* stop = nullptr) noexcept;

} // namespace CityGrammar::Detail
