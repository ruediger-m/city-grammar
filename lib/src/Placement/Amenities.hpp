#pragma once

#include "Layout/Layout.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/SettlementSettings.hpp>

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

/// How far beyond the street edge of the market square the rectangle of the town hall reaches
/// before it is cut to the square, in metres, so that the cut, not rounding, gives that edge.
inline constexpr double kTownHallBeyondEdgeM = 1.0;

/// The Amenities of one kind that a Phase is due by one line of `amenities`.
struct DueAmenity {
    /// The line of `amenities` of the District Kind. It refers to the Rule File, which outlives it.
    const AmenityDefinition* mDefinition = nullptr;
    /// The index of the Phase in Layout::mPhases.
    std::uint32_t mPhase = 0;
    /// How many of them are due, above 0.
    std::int64_t mCount = 0;
};

/// The Amenities that each Phase of `layout` is due, by the `amenities` lines of the District Kind
/// of its first District, in the Rule File of its Era among `files`: each line whose `when` holds,
/// or that has none, with the facts for everywhere (EverywhereFacts) of the Phase's Rank,
/// `settings.mRegion` and the Main Buildings it and those before it asked for, and its Choices
/// rolled with `settings.mSeed`. Without `one_per` and `at_most`, a Phase gets one. With `one_per`,
/// the whole Settlement gets one for each `one_per` Main Buildings that it and the Phases before
/// it asked for, rounded down, less what older Phases have. `at_most` limits the whole Settlement.
/// Phases in order, then lines in their order; a line that comes to none is left out. A Phase
/// without a District, or whose Era or District Kind no Rule File has, gets nothing.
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
///   kTownHallBeyondEdgeM beyond the edge and cut to the square, the largest piece of it. The first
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
/// its AmenityKind in a District of its Phase, a Lot and its Block counting once. Its building, for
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
