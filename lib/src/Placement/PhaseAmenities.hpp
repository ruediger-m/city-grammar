#pragma once

#include "Layout/Layout.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// The Amenities of a Phase after the first, and of a first Phase that grows as one: which Blocks of
// the Phase they take, the pieces they cut from them, and the Lots and open land they get. It runs
// after the Blocks of the Phase exist and before the rest is cut into Lots. Every random value
// comes from Hash(seed, StreamId::PhaseAmenities, Phase, Block, AmenityKind, number, AmenityRoll)
// (ADR 0001), with the Block's number among those of its Phase.

namespace CityGrammar::Detail {

/// How long a side of a Block has to be to count, in metres: on a Main Street or at the outer edge.
inline constexpr double kLeastSideM = 15.0;

/// How near the outline of all Districts the middle of an edge of a Block lies at the outer edge,
/// in metres: more than the half width of the widest street.
inline constexpr double kOuterEdgeWithinM = 15.0;

/// A Block is cut for a line with `width` only when it is at least as long as `width` and this, in
/// metres.
inline constexpr double kCutLongerByM = 45.0;

/// The least length of the sides that a cut leaves the rest of a Block beside it, in metres. A cut
/// that passes a corner of the Block nearer than that leaves a stub of a side at the street there,
/// which the Lots step makes a sliver of a Lot of that doesn't reach the street.
inline constexpr double kLeastSideBesideCutM = 3.0;

/// A Block too short to be cut is taken whole only when it is smaller than `width` times this, in
/// metres.
inline constexpr double kWholeShortBlockDepthM = 160.0;

/// The smallest square that a church with `where = "square"` stands on, in square metres.
inline constexpr double kChurchSquareLeastSquareM = 3200.0;

/// The Blocks that a church takes of its own when it finds no square, in square metres.
inline constexpr double kChurchBlockLeastSquareM = 2600.0;
inline constexpr double kChurchBlockLargestSquareM = 9000.0;

/// The size meant for a square, and the least and the largest Block it takes, in square metres.
inline constexpr double kSquareMeantSquareM = 5500.0;
inline constexpr double kSquareLeastSquareM = 2600.0;
inline constexpr double kSquareLargestSquareM = 14000.0;

/// The size meant for a park, and the least Block it takes, in square metres.
inline constexpr double kParkMeantSquareM = 15000.0;
inline constexpr double kParkLeastSquareM = 7000.0;

/// The least Block that any other Amenity takes whole, and the least that it cuts, in square
/// metres.
inline constexpr double kWholeLeastSquareM = 5000.0;
inline constexpr double kCutLeastSquareM = 6000.0;

/// How many square metres of difference to the size meant give one point.
inline constexpr double kSquareMPerPoint = 55.0;

/// How far a new square lies at least from every other square, centroid to centroid, in metres.
inline constexpr double kSquaresApartM = 230.0;

/// The points for `where`, as the ticket's table gives them.
inline constexpr double kMainStreetWithoutPoints = 90.0;
inline constexpr double kMainStreetOuterEdgePoints = 60.0;
inline constexpr double kSideStreetOnMainPoints = 200.0;
inline constexpr double kSquareWithoutMainPoints = 60.0;
inline constexpr double kMostToSquareM = 900.0;
inline constexpr double kParkOnMainPoints = 200.0;
inline constexpr double kOuterEdgeOnMainPoints = 150.0;

/// How many points less a school gets for each metre to the nearest other school.
inline constexpr double kSchoolPointsPerM = 0.4;

/// How many points less a park gets in a District Kind counted by `main_buildings_per_hectare`.
inline constexpr double kParkPerHectarePoints = 400.0;

/// The most points by chance.
inline constexpr double kMostChancePoints = 80.0;

/// The largest share of the land of the Districts of one District Kind in the Phase that its
/// Amenities take.
inline constexpr double kAmenityLandShare = 0.25;

/// How much of `width` times `length` the Lot of a line with `length` may lack and still fit, in
/// square metres: what rounding its corners to the grid takes, never a strip of land it lacks.
inline constexpr double kLotRoundingSquareM = 1.0;

/// How far from the first Block that a line with `area` takes the others may lie at most, from
/// centroid to centroid, in metres.
inline constexpr double kAreaNextToM = 190.0;

/// The most Blocks that a line with `area` takes.
inline constexpr std::uint32_t kMostAreaBlocks = 3;

/// The question a roll of StreamId::PhaseAmenities answers, the last word of its hash.
enum class AmenityRoll : std::uint8_t {
    /// The points by chance (ChancePoints).
    Points = 0,
    /// Whether a piece is cut at the far end of the Block first.
    End = 1,
};

/// A Block by its place in its Phase, which stays the same whatever older Phases cut from theirs,
/// unlike its index in Layout::mBlocks.
struct PhaseBlock {
    /// The index of its Phase in Layout::mPhases.
    std::uint32_t mPhase = 0;
    /// How many Blocks of that Phase stand before it in Layout::mBlocks.
    std::uint32_t mNumber = 0;
};

/// The District Kinds of the Districts of one Phase, and their land, for its Amenities.
struct PhaseDistrictKinds {
    /// The Rule File of the Phase's Districts, the first of their Era; nullptr when no Rule File
    /// has the Era and District Kind of any. The Rule File outlives it.
    const RuleFile* mFile = nullptr;
    /// For each District of the Layout, its District Kind in mFile, when it is one of the Phase.
    std::vector<std::optional<std::size_t>> mKindOfDistrict = {};
    /// For each District Kind of mFile, the land of its Districts in the Phase, in square metres.
    std::vector<double> mLandSquareM = {};

    /// The District Kind of Block `block` of `layout`, if the Block is one of the Phase.
    /// Precondition: `block` indexes a Block of `layout`.
    [[nodiscard]] std::optional<std::size_t> KindOfBlock(const Layout& layout,
                                                         std::uint32_t block) const;

    /// The first District of the Phase of District Kind `kind`, if there is one.
    [[nodiscard]] std::optional<std::uint32_t> DistrictOf(std::size_t kind) const;
};

/// The District Kinds of the Districts of Phase `phase` of `layout`, each in the first Rule File
/// of `files` of its Era, and the land of each in the Phase.
[[nodiscard]] PhaseDistrictKinds DistrictKindsOfPhase(const Layout& layout, std::uint32_t phase,
                                                      std::span<const RuleFile> files);

/// The land that tells where the edges of a Block or a Lot lie, for the Amenities.
struct AmenityReaches {
    /// The land of the streets grown by kStreetReachGu (StreetReach).
    Rings mAll = {};
    /// The land of the Main Streets grown by kStreetReachGu.
    Rings mMain = {};
    /// All Districts together, shrunk by kOuterEdgeWithinM.
    Rings mInner = {};
};

/// The land that tells where the edges of the Blocks and Lots of `layout` lie; std::nullopt when
/// Clipper2 fails, which on the grid is our bug. Preconditions: the Layout's streets meet
/// StreetLand's preconditions.
[[nodiscard]] std::optional<AmenityReaches> ReachesOf(const Layout& layout);

/// Whether the edge from `from` to `to` lies at a Main Street: its middle lies on
/// AmenityReaches::mMain. Exact.
[[nodiscard]] bool AtMainStreet(const AmenityReaches& reaches, const GridPoint& from,
                                const GridPoint& to);

/// Whether the edge from `from` to `to` lies at the outer edge: at no Main Street (AtMainStreet),
/// and its middle not inside AmenityReaches::mInner. Exact.
[[nodiscard]] bool AtOuterEdge(const AmenityReaches& reaches, const GridPoint& from,
                               const GridPoint& to);

/// How long the edges of an area are at a Main Street and at the outer edge, in metres.
struct StreetSides {
    double mMainSideM = 0.0;
    double mOuterSideM = 0.0;
};

/// How long the edges of all rings of `area` are at a Main Street (AtMainStreet) and at the outer
/// edge (AtOuterEdge), in metres, each edge by its length.
[[nodiscard]] StreetSides SidesOf(std::span<const Ring> area, const AmenityReaches& reaches);

/// The points by chance that `block` gets for the Amenity `kind` with the number `number` among
/// those of its kind in the Phase, from 0 to kMostChancePoints: Hash(seed,
/// StreamId::PhaseAmenities, block.mPhase, block.mNumber, kind, number, AmenityRoll::Points).
[[nodiscard]] double ChancePoints(std::uint64_t seed, const PhaseBlock& block, AmenityKind kind,
                                  std::uint32_t number) noexcept;

/// Lays out the Amenities that Phase `phase` of `layout` is due (DueAmenities), with the Rule File
/// of its Era among `files`, on the Blocks of its Districts, which have no Lots yet.
///
/// The Amenities go in this order: square, church, school, town hall, court, park, cemetery, market
/// hall, kindergarten, each as many as are due. A line with `where` of `centre` or `field_side`,
/// one with `width` and `outer_edge`, which a strip before the streets takes, and a playground, a
/// rain basin or a kindergarten without `length`, which take Lots once they are cut
/// (AddLotAmenities in Placement/LotAmenities.hpp), are left out without a word.
///
/// Which Block: the one with the fewest points among the Blocks of the Phase without an Amenity
/// whose District Kind has a line of that name, the first of them when two have as many. Each Block
/// is counted by the line of its own District Kind. A side counts from kLeastSideM: on a Main
/// Street when the middle of an edge lies within kStreetReachGu of the land of the Main Streets,
/// at the outer edge when it lies within kOuterEdgeWithinM of the edge of all Districts and on no
/// Main Street. By `where`:
/// - `main_street`: kMainStreetWithoutPoints without a side on a Main Street, and
///   kMainStreetOuterEdgePoints with a side at the outer edge;
/// - `side_street`: kSideStreetOnMainPoints with a side on a Main Street;
/// - `corner`: only Blocks with a side on a Main Street;
/// - `square`: the distance in metres from centroid to centroid to the nearest square or market
///   square of the Phase, up to kMostToSquareM, and kSquareWithoutMainPoints without a side
///   on a Main Street;
/// - `park`: the distance in metres to the nearest park, if there is one, and kParkOnMainPoints
///   with a side on a Main Street;
/// - `outer_edge`: only Blocks with a side at the outer edge, and kOuterEdgeOnMainPoints with a
///   side on a Main Street.
/// Then by size, the difference to the size meant divided by kSquareMPerPoint: a square
/// kSquareMeantSquareM, on a Block from kSquareLeastSquareM to kSquareLargestSquareM, more than
/// kSquaresApartM from every other square; a park kParkMeantSquareM, on a Block of at least
/// kParkLeastSquareM; a cemetery what of its `area` is still missing. Any other needs
/// kWholeLeastSquareM for a whole Block, or kCutLeastSquareM for one that it cuts, and gets no
/// points for its size. A school gets kSchoolPointsPerM less for each metre to the nearest other
/// school, a park kParkPerHectarePoints less in a District Kind counted by
/// `main_buildings_per_hectare`, and every Block its ChancePoints.
///
/// What it takes:
/// - Without `width`, a whole Block. With `width`, a piece `width` wide at one end of the Block,
///   along its longest edge, right across it, the end picked by AmenityRoll::End and the other
///   tried when the first doesn't work, such as when it leaves the rest a side shorter than
///   kLeastSideBesideCutM beside the cut. When the Lot of a court, at a corner on a Main Street,
///   doesn't fit in the piece, it is cut once more at that end, as much wider as the corner there
///   takes off an edge from the cut that the Lot may stand at, where it is cut off or slanted: how
///   far short of `width` the Block reaches along that edge within `length` behind it, the least of
///   such edges. The rest keeps the Block's index, and the piece is a new Block at the end of
///   Layout::mBlocks. A Block shorter than `width` and kCutLongerByM is taken whole, and only when
///   it is smaller than `width` times kWholeShortBlockDepthM.
/// - A church with `where = "square"` stands on the first square of the Phase above
///   kChurchSquareLeastSquareM without one, as a Lot of the Amenity church with all of the Block,
///   which keeps the Amenity square. Without one, it takes the smallest Block from
///   kChurchBlockLeastSquareM to kChurchBlockLargestSquareM of its own, all of it one Lot.
/// - A line with `area` takes one to three whole Blocks, up to kMostAreaBlocks, until their area
///   reaches `area`: the best, then each time the Block nearest the first, centroid to centroid,
///   within kAreaNextToM. The others name the first as Block::mPartOf, so they count as one.
/// - The Amenities of one District Kind take at most kAmenityLandShare of the land of its
///   Districts in the Phase, the park that Growth laid out there included (Growth/PhasePark.hpp).
///   A Block that goes beyond that, or whose Lot doesn't fit, doesn't work, and the next best is
///   tried. When none works, the Amenity is left out; WarnOfMissingAmenities
///   says so.
///
/// What it gets: a square open land of the kind OpenLandKind::Square, unless a church takes it; a
/// park or a cemetery open land of the kind OpenLandKind::Green; a line with `length`, such as a
/// town hall, a court or a kindergarten, a Lot `width` wide and `length` deep at a street, all of
/// that area but kLotRoundingSquareM, and the rest of its Block green: the town hall at the edge
/// nearest the nearest square, a court at a corner on a Main Street, a kindergarten at a street
/// that is no Main Street; any other, such as a school or a market hall, one Lot with all of the
/// Block. Each Block it takes has the Amenity (Block::mAmenity).
///
/// It changes only Blocks of Phase `phase` and adds the rest at the end of their lists (ADR 0005).
/// When Clipper2 fails, which on the grid is our bug, it logs an error under
/// `LogSource::Settlement` to `logSink`, if there is one, and the Block doesn't work.
/// Preconditions: `phase` indexes a Phase after the first, or the first when it grows as a later
/// one (FirstPhaseGrowsAsLater), and the Layout's streets meet
/// StreetLand's preconditions.
void AddPhaseAmenities(Layout& layout, std::uint32_t phase, std::span<const RuleFile> files,
                       const SettlementSettings& settings, LogSink* logSink = nullptr);

} // namespace CityGrammar::Detail
