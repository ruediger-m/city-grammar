#pragma once

#include "Layout/Layout.hpp"
#include "Placement/Amenities.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <cstdint>
#include <span>
#include <vector>

// The Amenities of the village edge that take Lots: the rain basin, the kindergarten and the
// playgrounds. They take Lots cut for a single house after the Lots of a Phase are cut and before
// its Placement, and nothing in them is left to chance.

namespace CityGrammar::Detail {

/// The water of a rain basin is its Lot shrunk by this from every edge, in metres.
inline constexpr double kRainBasinInsetM = 4.0;

/// A rain basin with less water than this is green all over, in square metres.
inline constexpr double kLeastRainBasinWaterSquareM = 60.0;

/// How many Lots side by side a kindergarten takes.
inline constexpr std::size_t kKindergartenLots = 3;

/// How much of the `width` of its line the Lots of a kindergarten are wide together, at least.
inline constexpr double kKindergartenWidthShare = 0.85;

/// How wide the building of a kindergarten is, in metres, as the rule `Kindergarten` of the village
/// edge asks for. It stands in the middle of where the rules cut its Lot along its front
/// (RulesAcrossM).
inline constexpr double kKindergartenBuildingWidthM = 30.0;

/// How deep the Lot of a kindergarten is at least all along its building, in metres: the 4 m of
/// green and 18 m of building that the rule `Kindergarten` of the village edge asks for. Placement
/// shrinks the whole building where the Lot is shallower, its width too.
inline constexpr double kKindergartenLeastDepthM = 22.0;

/// How far a second kindergarten keeps from the others, where it can, centroid to centroid, in
/// metres.
inline constexpr double kKindergartensApartM = 190.0;

/// The trees of a playground stand about this far apart along its edges, in metres.
inline constexpr double kPlaygroundTreeStepM = 7.0;

/// The trees of a playground stand this far inside its edges, in metres.
inline constexpr double kPlaygroundTreeInsetM = 3.0;

/// Whether the line `line` of `amenities` takes Lots once they are cut: `rain_basin`,
/// `playground`, and `kindergarten` without `length`, the lines of the village edge.
[[nodiscard]] bool TakesLots(const AmenityDefinition& line);

/// One Amenity that takes Lots, as a Phase is due it by the lines of `amenities` that take Lots:
/// `rain_basin`, `playground`, and `kindergarten` without `length`.
struct DueLotAmenity {
    /// The Amenity: AmenityKind::RainBasin, AmenityKind::Kindergarten or AmenityKind::Playground.
    AmenityKind mKind = AmenityKind::Playground;
    /// The lines that take Lots, of the District Kinds of the Phase, the first first. They refer to
    /// the Rule File, which outlives them.
    std::vector<AmenityLine> mLines = {};
    /// How many of them the Phase still needs, above 0.
    std::int64_t mCount = 0;
};

/// The Amenities that take Lots that Phase `phase` of `layout` still needs, in the order in which
/// they take their Lots: the rain basin, the kindergarten, the playground. Each is what
/// DueAmenities gives for the Phase, of the lines that take Lots, less the places of its
/// AmenityKind that the Districts of the Phase already have, such as a kindergarten that
/// AddPhaseAmenities laid out on a Block of `apartments`. One that comes to none is left out.
[[nodiscard]] std::vector<DueLotAmenity> DueLotAmenities(const Layout& layout, std::uint32_t phase,
                                                         std::span<const RuleFile> files,
                                                         const SettlementSettings& settings);

/// Lays out the Amenities that take Lots (DueLotAmenities) on the Lots of Phase `phase` of
/// `layout`, once they are cut and before Placement.
///
/// A Lot counts when it was cut for a single house (LotDraw::mCutFor is DrawKind::SingleHouse), has
/// no Amenity, and lies in a District of the Phase whose District Kind has a line that takes Lots
/// for the Amenity. What the outer edge and a Main Street are is as in AddPhaseAmenities: an edge
/// is at a Main Street when its middle lies within kStreetReachGu of the land of the Main Streets,
/// and at the outer edge when it lies on none and within kOuterEdgeWithinM of the edge of all
/// Districts. A Block is at the outer edge when such edges of it are kLeastSideM long together, and
/// a Lot when it has such an edge. A row is the Lots of a Block cut by Draws whose fronts face the
/// same way (LotDraw::mFacing), in their order along it; its first and last are at its ends.
/// Distances are from centroid to centroid, and of two Lots that are as good, the first in
/// Layout::mLots counts.
/// - A rain basin takes, of the Lots at the end of a row whose Block lies at the outer edge, the
///   one furthest from the Centre; without one, of the Lots at the outer edge, and then of all
///   Lots. It gets the Amenity AmenityKind::RainBasin, water where the Lot is shrunk by
///   kRainBasinInsetM, when that leaves kLeastRainBasinWaterSquareM, and open land of the kind
///   OpenLandKind::Green on the rest.
/// - A kindergarten takes three Lots that follow each other in a row, none at its ends, at a Main
///   Street or at a corner (FrontOfLot), whose points reach kKindergartenWidthShare of the line's
///   `width` along the row together, and which, joined, have a front without a corner and are
///   kKindergartenLeastDepthM deep all along the building, kKindergartenBuildingWidthM wide: the
///   three whose middle one lies nearest the Centre. One after the first keeps more than
///   kKindergartensApartM from every kindergarten of the Settlement, where any three can. The three
///   become one Lot of the Amenity AmenityKind::Kindergarten, their land joined (JoinLand) in the
///   place of the first of them in Layout::mLots, with the Draw, and so the front, of the middle
///   one. Placement gives it its building.
/// - A playground takes a Lot at no Main Street, or any Lot when there is none: the first of the
///   Phase the one nearest the middle of the Districts of the Phase whose District Kind has the
///   line, each further one the one furthest from the nearest playground of the Settlement. It
///   gets the Amenity AmenityKind::Playground and open land of the kind OpenLandKind::Playground on
///   all of it, with trees kPlaygroundTreeInsetM inside its edges, about kPlaygroundTreeStepM
///   apart, but none along an edge towards a street.
/// - The Amenities of one District Kind take at most kAmenityLandShare of the land of its
///   Districts in the Phase, those on its Blocks (AddPhaseAmenities) included. One that finds no
///   Lot is left out; WarnOfMissingAmenities says so.
///
/// It changes only Lots of Phase `phase`, and adds the rest at the end of their lists (ADR 0005).
/// The two Lots that a kindergarten takes out go, so the Lots after them move forward, and every
/// element that names a Lot is corrected (RemoveLot). The trees draw from Hash(seed,
/// StreamId::Trees, TreeSite::Playground, Lot, tree, TreeRoll). When Clipper2 fails, which on the
/// grid is our bug, it logs an error under `LogSource::Settlement` to `logSink`, if there is one,
/// and lays out nothing, or leaves out that kindergarten. Preconditions: `phase` indexes a Phase
/// of `layout`, and the Layout's streets meet StreetLand's preconditions.
void AddLotAmenities(Layout& layout, std::uint32_t phase, std::span<const RuleFile> files,
                     const SettlementSettings& settings, LogSink* logSink = nullptr);

/// Takes Lot `lot` out of `layout`: the Lots after it move forward, and every Lot::mPartner,
/// Footprint::mLot, OpenLand::mLot and WallLine::mLot that names a Lot after it names it at its
/// new index. A partner of `lot` is left without one. Preconditions: `lot` indexes a Lot of
/// `layout`, and no Footprint, open land or wall names it.
void RemoveLot(Layout& layout, std::uint32_t lot);

} // namespace CityGrammar::Detail
