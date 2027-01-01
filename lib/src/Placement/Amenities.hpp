#pragma once

#include "Layout/Layout.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

// The Amenities of the Centre: the Lots of the church and the town hall, the open land of the
// green and the market square, which Amenities a Phase is due, and check 4, that each of them has
// its place and its building, or the log says why not.

namespace CityGrammar::Detail {

/// How deep and how wide a town hall's Lot is when the `town_hall` line gives no `length` or
/// `width`, in metres.
inline constexpr double kTownHallSideM = 12.0;

/// How much of the area that `width` times `length` asks for a town hall's Lot needs, after it is
/// cut to its square: 95 %.
inline constexpr double kTownHallLeastShare = 0.95;

/// The line of `amenities` of one District Kind of a Phase that gives it an Amenity.
struct AmenityLine {
    /// The index of the District Kind in RuleFile::mDistrictKinds of the Rule File of its Era.
    std::size_t mKind = 0;
    /// The line. It refers to the Rule File, which outlives it.
    const AmenityDefinition* mDefinition = nullptr;
};

/// The Amenities of one kind that a Phase is due by one line of `amenities`.
struct DueAmenity {
    /// The line of `amenities` of the District Kind, the first of DueAmenity::mLines. It refers to
    /// the Rule File, which outlives it.
    const AmenityDefinition* mDefinition = nullptr;
    /// For a Phase after the first, the line of the same name of each District Kind of the Phase
    /// whose `when` holds, in the order in which the Districts of the Phase name the kinds. For the
    /// first Phase, only mDefinition.
    std::vector<AmenityLine> mLines = {};
    /// The index of the Phase in Layout::mPhases.
    std::uint32_t mPhase = 0;
    /// How many of them are due, above 0.
    std::int64_t mCount = 0;
};

/// Whether the first Phase of `layout` grows as a later one: the District Kind of its first
/// District, in the Rule File of its Era among `files`, does (StartsAsLaterPhase). False without
/// such a District or District Kind.
[[nodiscard]] bool FirstPhaseGrowsAsLater(const Layout& layout, std::span<const RuleFile> files);

/// The Amenities that each Phase of `layout` is due, in the Rule File of its Era among `files`. A
/// line counts when its `when` holds, or it has none, with the facts for everywhere
/// (EverywhereFacts) of the Phase's Rank, `settings.mRegion` and the Main Buildings it and those
/// before it asked for, and its Choices rolled with `settings.mSeed`. What a Phase has of an
/// Amenity is what MissingAmenities counts as its place.
///
/// A first Phase that doesn't grow as a later one (FirstPhaseGrowsAsLater) counts by the lines of
/// the District Kind of its first District. Without
/// `one_per` and `at_most`, it gets one. With `one_per`, one for each `one_per` Main Buildings that
/// it asked for, rounded down. `at_most` limits it.
///
/// A Phase after the first counts by the lines of every District Kind it has Districts of, those
/// of one name together, and so does a first Phase whose first District's District Kind grows as a
/// later one (StartsAsLaterPhase), with what its Centre has, the Block of the first Phase with an
/// Amenity that holds the Centre and its Lots, as already there:
/// - With `one_per`, each District Kind adds its part: the Main Buildings the Phase asked for,
///   times the kind's share (BelongsShares) scaled to the kinds of the Phase, divided by `one_per`.
///   A Phase of one kind gives it all, and kinds without a share share alike. The parts of every
///   Phase so far, this one included, are added up and rounded, halves up, less what those Phases
///   have: so what found no room is due again.
/// - The first Phase adds no part and its Amenities count for nothing when its District Kind's
///   streets are `grown_lanes` or `parallel_streets` (FirstPhaseTechnique).
/// - Without `one_per`, the Phase gets one.
/// - `at_most`, of the first line that has one, limits the whole Settlement, the first Phase always
///   included.
/// - A Borough (`settings.mBorough`) gets no town hall.
/// - A line with `width` and `where = "outer_edge"`, the park of a Contemporary Phase, which
///   Growth lays out before there are Blocks (Growth/PhasePark.hpp), counts as one due, as any
///   line without `one_per`.
///
/// Phases in order, then lines in their order, the lines of the first District Kind first; a line
/// that comes to none is left out. A Phase without a District, or whose Era or District Kind no
/// Rule File has, gets nothing.
[[nodiscard]] std::vector<DueAmenity> DueAmenities(const Layout& layout,
                                                   std::span<const RuleFile> files,
                                                   const SettlementSettings& settings);

/// Lays out the Amenities on the Blocks with an Amenity (Block::mAmenity) of District `district`,
/// which Growth made at its Centre and the Lots step leaves alone, with the District Kind's lines
/// of `amenities` in `file`, the Rule File of its Era:
/// - A churchyard, a Block of the Amenity church, becomes one Lot of the Amenity church, with its
///   rings. Placement makes the church on it with the Shape `Church`, and the rest is green.
/// - A market square gets a town hall, when the District Kind is due one (DueAmenities) at
///   `square`: a Lot of the Amenity town hall, `length` deep and `width` wide, each the first case
///   that applies, or kTownHallSideM. It stands on the middle of an edge of the square at a street,
///   the longest first, the first of them when two are as long, its rectangle reaching
///   kLotBeyondEdgeM beyond the edge and cut to the square, the largest piece of it. The first
///   whose area is at least kTownHallLeastShare of `width` times `length` is taken. The rest of the
///   square is open land of the kind OpenLandKind::Square of the Block, one for each piece. When
///   no edge takes a town hall, the whole square is.
/// - A green is open land of the kind OpenLandKind::Green of the Block, without the water on it,
///   one for each piece.
/// It adds the Lots at the end of Layout::mLots, and the open land at the end of
/// Layout::mOpenLand, in Block order, and changes nothing that is already there (ADR 0005). When
/// Clipper2 fails, which on the grid is our bug, it logs an error under `LogSource::Settlement` to
/// `logSink`, if there is one, and the Block gets nothing. Preconditions: `district` indexes a
/// District of `layout`, and `file` has its District Kind.
void AddAmenityLots(Layout& layout, std::uint32_t district, const RuleFile& file,
                    const SettlementSettings& settings, LogSink* logSink = nullptr);

/// How many places of the Amenity `kind` the Districts of Phase `phase` of `layout` have, as
/// MissingAmenities counts them: Lots with it, and Blocks with it that hold no such Lot and aren't
/// part of another (Block::mPartOf).
[[nodiscard]] std::int64_t PlacesInPhase(const Layout& layout, AmenityKind kind,
                                         std::uint32_t phase);

/// One Amenity that is due (DueAmenities) and has no place, or no building where it needs one.
struct MissingAmenity {
    /// The name of its line of `amenities`, such as "town_hall".
    std::string mName = {};
    /// The index of the Phase in Layout::mPhases.
    std::uint32_t mPhase = 0;
    /// Whether it has its place but not its building.
    bool mWithoutBuilding = false;
};

/// The Amenities that `layout` is due (DueAmenities) and lacks. Its place is a Lot or a Block with
/// its AmenityKind in a District of its Phase, a Lot and its Block counting once, and the Blocks
/// that one Amenity takes together (Block::mPartOf) counting once. Its building, for
/// a church and a town hall, is a Main Building on such a Lot. One entry for each that lacks its
/// place, then for each that has it but lacks its building, in the order of DueAmenities.
[[nodiscard]] std::vector<MissingAmenity> MissingAmenities(const Layout& layout,
                                                           std::span<const RuleFile> files,
                                                           const SettlementSettings& settings);

/// The warning that says that `missing` was left out, such as "The Amenity town_hall of Phase 1
/// found no room, so it is left out.", or "… found no room for its building, so it has none.".
/// It counts Phases from 1, as the other messages about Phases do.
[[nodiscard]] std::string LeftOutMessage(const MissingAmenity& missing);

/// Logs a warning under `LogSource::Settlement` to `logSink`, if there is one, for each Amenity
/// that `layout` lacks (MissingAmenities), with LeftOutMessage.
void WarnOfMissingAmenities(const Layout& layout, std::span<const RuleFile> files,
                            const SettlementSettings& settings, LogSink* logSink);

/// Check 4: every Amenity that `layout` is due (DueAmenities) has its place, and its building if it
/// needs one, or `records`, the log of making it, says why not. One sentence for each that lacks
/// them and for which no warning under `LogSource::Settlement` among `records` starts as
/// LeftOutMessage does, up to the words "found no room"; empty when there is none.
[[nodiscard]] std::vector<std::string> CheckAmenities(const Layout& layout,
                                                      std::span<const RuleFile> files,
                                                      const SettlementSettings& settings,
                                                      std::span<const LogRecord> records);

} // namespace CityGrammar::Detail
