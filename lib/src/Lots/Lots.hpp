#pragma once

#include "Layout/Layout.hpp"
#include "Layout/LotsFacts.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>

#include <cstddef>
#include <cstdint>

// The Lots step, the fourth of the six (ADR 0004): it cuts the Blocks of a District into Lots, by
// the technique that the `lots` of its District Kind names. Only `nearest_front` is built.

namespace CityGrammar::Detail {

/// How far from the start of a Lot's street front its facts are taken, in metres, so that a Lot at
/// a corner asks about its own street rather than the one round the corner. The facts are taken
/// before the Lot is cut, so this is measured along the street front from where the Lot starts. An
/// estimate.
inline constexpr double kLotFactsAlongM = 4.0;

/// How many Lots one Block may get. A Rule File whose `width` makes more has a mistake.
inline constexpr std::size_t kMostLotsInBlock = 10'000;

/// Cuts the Blocks of District `district` into Lots by the `lots` of its District Kind in `file`,
/// adds the Lots to the end of `layout.mLots` and the land left over to the end of
/// `layout.mOpenLand`, and changes nothing that is already in the Layout (ADR 0005).
///
/// The technique `nearest_front`, with the values `width`, `depth`, `vary` and `leftover`:
/// - A street front is a run of edges of a ring of the Block whose middles lie on the land of the
///   streets grown by kStreetReachGu (StreetReach). A ring that runs along streets all round is
///   one street front from its first point. The street fronts come in the order of the rings and
///   then of their first edges. A front leaves out the points that make an edge shorter than
///   0.25 m, such as the jogs of a grid unit that rounding leaves in a Block's rings.
/// - Each street front is cut into Lots, one after the other from its start. Before a Lot is cut,
///   `width`, `depth` and `vary` are worked out with the facts of Section::Lots (LotsFacts) at the
///   point of the front kLotFactsAlongM after the Lot's start, or at the front's end, with
///   `centre.distance` from Layout::mCentre. The Choices per Lot and per Pair
///   that they roll are kept in Lot::mKeptChoices, in the order of the District Kind's Choices, so
///   that Placement gets the same results (#102). They are rolled for the Lot's number among the
///   Lots cut from the fronts of its Block, which follows from the geometry alone. A Lot that is
///   left out later, because it has no land left, leaves its number unused.
/// - A Lot's width along the front is `width` times 1 + v, where v is rolled per Lot
///   (StreamId::LotWidth) from -`vary` to +`vary` percent. Lots are rolled until they reach the
///   front's end. Then either all of them, shrunk, or all but the last, stretched, fill the front
///   exactly, whichever changes the widths less, each within `vary` of its `width`. When neither
///   can, all but the last are as wide as `vary` lets them be, and the rest of the front gets no
///   Lot. A front shorter than its first Lot can be gets none. `vary` is strict, so `leftover`
///   takes the land along such a rest, although it lies at a street.
/// - Every piece of the Block goes to the Lot whose street front is nearest, measured from the
///   line of each edge of the front, down to the Lot's `depth`. Between two Lots on one edge, the
///   side runs at right angles to the edge. Where a front turns, it halves the angle. At the end of
///   a front that doesn't run all round, it runs at right angles to the last edge. Each Lot takes,
///   from each edge it touches, the land between its sides down to its depth, or to where they
///   meet, starting 0.5 m outside the Block so that it covers the Block's edge. Where Lots of
///   different edges reach the same land, it goes to the one whose edge's line is nearer, unless
///   they lie side by side on the front, where their common side parts them.
///   What the other Lots take of a Lot's land is joined first, grown and shrunk back by
///   kRoundingGu, so that no hair that rounding leaves between two of them stays with the Lot.
/// - A Lot is grown and shrunk back by kRoundingGu, which joins what rounding parted, cut to the
///   Block, and loses what an earlier Lot of the Block already holds, so that no two overlap. It
///   loses the loops that rounding leaves where its ring meets itself (CutRoundingLoops). A Lot
///   whose land falls apart keeps its largest piece, and one with nothing left is left out.
/// - `leftover` says what happens to the land that no Lot takes. `green` leaves it as open land of
///   the kind OpenLandKind::Green that belongs to the Block and no Lot: the Block without its Lots
///   grown by kRoundingGu, so that the hairs between them don't count, one piece for each
///   connected part, without the slivers that rounding to the grid leaves (IsRounding).
/// - Every Lot is a Pair by itself. A Block with an Amenity (Block::mAmenity) isn't cut and gets
///   nothing.
///
/// The work is one task per Block of the District, in Block order, through RunTasks on
/// `executor`. The results are appended in Block order, so the number of threads never shows.
///
/// When Clipper2 fails, which on the grid is our bug, it logs an error under
/// `LogSource::Settlement` to `logSink`, if there is one: when it fails for the land of the
/// streets, the District gets nothing, and otherwise the Block it worked on gets nothing.
///
/// Returns ErrorCode::OutOfRange, and changes nothing, when the District's Era isn't that of
/// `file`, `file` lacks its District Kind, the District Kind has no `lots`, or its `lots` names
/// no technique or another one than `nearest_front`, lacks `width`, `depth` or `leftover`, has a
/// `leftover` of `join` or `cut`, which aren't built, or, for some Lot, a `width` or `depth` that
/// gives no length above 0 that fits the grid, or a `vary` that gives no number from 0 to below
/// 100. The same when a Block would get more than kMostLotsInBlock Lots. Then it returns the
/// mistake of the first such Block, in Block order. Preconditions: `district` indexes a District
/// of `layout`, the words of `phase` are words of their facts, and the Layout's streets meet
/// StreetLand's preconditions. It must not be called from inside a task of `executor`.
[[nodiscard]] Result<void> AddLots(Layout& layout, std::uint32_t district, const RuleFile& file,
                                   std::uint64_t seed, const PhaseFacts& phase, Executor* executor,
                                   LogSink* logSink = nullptr) noexcept;

} // namespace CityGrammar::Detail
