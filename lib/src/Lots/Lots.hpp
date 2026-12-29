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

/// How long a street front may run while it turns at a corner, in metres: the edges between the
/// two whose directions are compared are together at most this long.
inline constexpr double kCornerWithinM = 9.0;

/// How many Lots one Block may get. A Rule File whose `width` makes more has a mistake.
inline constexpr std::size_t kMostLotsInBlock = 10'000;

/// Cuts the Blocks of District `district` into Lots by the `lots` of its District Kind in `file`,
/// adds the Lots to the end of `layout.mLots` and the land left over to the end of
/// `layout.mOpenLand`, and changes nothing that is already in the Layout (ADR 0005).
///
/// The technique `nearest_front`, with the values `width`, `depth`, `vary`, `corner_width` and
/// `leftover`:
/// - A street front is a run of edges of a ring of the Block whose middles lie on the land of the
///   streets grown by kStreetReachGu (StreetReach). A ring that runs along streets all round is
///   one street front from its first point. The street fronts come in the order of the rings and
///   then of their first edges. A front leaves out the points that make an edge shorter than
///   0.25 m, such as the jogs of a grid unit that rounding leaves in a Block's rings.
/// - Without `corner_width`, each street front is cut into Lots, one after the other from its
///   start, as the rest of a side is below.
/// - With `corner_width`, the corners of a Block get corner Lots. A corner is where a street front
///   turns by more than 45 degrees towards the Block within kCornerWithinM: the directions a and b
///   of two of its edges, with at most that much of the front between them, have cross(a, b) > 0
///   and cross(a, b) > dot(a, b), worked out exactly. The points between such edges belong to one
///   corner, and so do overlapping runs of them, so that a cut-off or rounded corner is one; the
///   corner lies halfway along its run. An inward turn is none, and neither is the end of a front
///   that doesn't run all round, nor any point of one all round that turns everywhere. A side is
///   the stretch of a front between two corners, or between a corner and the front's end; a front
///   without a corner is one side, cut as without `corner_width`. A front all round its ring with
///   corners starts at the first point of its first corner instead.
/// - A corner Lot takes `corner_width` of each of its two sides, but at most half of the side.
///   `corner_width` is worked out for each side, with the facts of Section::Lots at the point
///   kLotFactsAlongM from the corner along that side, or at the side's other end. It is worked out
///   before the Lots are numbered, so it may name no Choice per building, Lot or Pair, and roll no
///   chance. The corner Lot's `depth` and Choices are rolled once, as for any Lot, with the facts
///   of its side on a Main Street (`street.main`) if one is, else of the side before the corner.
/// - The rest of each side, from the end of the corner Lot before it to the start of the one after
///   it, is cut as below. When no Lot fits there, because the rest is shorter than its first Lot
///   can be, the corner Lot at the start of the side takes the rest, else the one at its end.
///   Otherwise `vary` stays strict, and the stretch that no width fills is leftover, with the land
///   behind it down to the depth of the Lot before it, as if it were a Lot that `leftover` takes.
/// - The Lots of a front are numbered in front order, a corner Lot where it starts, and the one
///   round the start of a front all round first.
/// - Before a Lot of a rest is cut, `width`, `depth` and `vary` are worked out with the facts of
///   Section::Lots (LotsFacts) at the point of the front kLotFactsAlongM after the Lot's start, or
///   at the rest's end, with `centre.distance` from Layout::mCentre. The Choices per Lot and per
///   Pair that they roll are kept in Lot::mKeptChoices, in the order of the District Kind's
///   Choices, so that Placement gets the same results (#102). They are rolled for the Lot's number
///   among the Lots cut from the fronts of its Block, which follows from the geometry alone. A Lot
///   that is left out later, because it has no land left, leaves its number unused.
/// - A Lot's width along the front is `width` times 1 + v, where v is rolled per Lot
///   (StreamId::LotWidth) from -`vary` to +`vary` percent. Lots are rolled until they reach the
///   rest's end. Then either all of them, shrunk, or all but the last, stretched, fill the rest
///   exactly, whichever changes the widths less, each within `vary` of its `width`. When neither
///   can, all but the last are as wide as `vary` lets them be, and the rest of the front gets no
///   Lot. A rest shorter than its first Lot can be gets none. `vary` is strict, so `leftover`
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
///   A corner Lot has fronts on two sides, and takes land from both.
/// - A Lot is grown and shrunk back by kRoundingGu, which joins what rounding parted, cut to the
///   Block, and loses what an earlier Lot of the Block already holds, so that no two overlap. It
///   loses the loops that rounding leaves where its ring meets itself (CutRoundingLoops). A Lot
///   whose land falls apart keeps its largest piece, and one with nothing left is left out. With
///   `corner_width`, a Lot's rings also lose the corners where they turn towards its land and that
///   span a triangle with their neighbours that is rounding (IsRounding), unless the ring would
///   then meet itself, since Placement measures a Lot from its corners.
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
/// `leftover` of `join` or `cut`, which aren't built, a `corner_width` that names a Choice per
/// building, Lot or Pair or has a chance, or, for some Lot, a `width` or `depth` that gives no
/// length above 0 that fits the grid, or a `vary` that gives no number from 0 to below 100, or,
/// for some corner, a `corner_width` that gives no such length. The same when a Block would get
/// more than kMostLotsInBlock Lots. Then it returns the mistake of the first such Block, in Block
/// order. Preconditions: `district` indexes a District of `layout`, the words of `phase` are words
/// of their facts, and the Layout's streets meet StreetLand's preconditions. It must not be called
/// from inside a task of `executor`.
[[nodiscard]] Result<void> AddLots(Layout& layout, std::uint32_t district, const RuleFile& file,
                                   std::uint64_t seed, const PhaseFacts& phase, Executor* executor,
                                   LogSink* logSink = nullptr) noexcept;

} // namespace CityGrammar::Detail
