#pragma once

#include "Basics/Hash.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/LotsFacts.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

// The Lots step, the fourth of the six (ADR 0004): it cuts the Blocks of a District into Lots, by
// the technique that the `lots` of its District Kind names: `nearest_front`, `strips` or
// `whole_block`.

namespace CityGrammar::Detail {

/// How far from the start of a Lot's street front its facts are taken, in metres, so that a Lot at
/// a corner asks about its own street rather than the one round the corner. The facts are taken
/// before the Lot is cut, so this is measured along the street front from where the Lot starts. An
/// estimate.
inline constexpr double kLotFactsAlongM = 4.0;

/// How long a street front may run while it turns at a corner, in metres: the edges between the
/// two whose directions are compared are together at most this long.
inline constexpr double kCornerWithinM = 9.0;

/// How many times the `depth` of its side a Lot cut by a draw reaches at most (AddLots): into the
/// land behind it that no Lot of another side is nearer to.
inline constexpr double kDrawDepthFactor = 2.0;

/// How many Lots one Block may get. A Rule File whose `width` makes more has a mistake.
inline constexpr std::size_t kMostLotsInBlock = 10'000;

/// The question a roll of StreamId::LotRun answers, the last word of its hash.
enum class StripRoll : std::uint8_t {
    /// How many Lots a run has.
    Length = 0,
    /// The factor of the widths of its Lots.
    Factor = 1,
    /// Whether a draw of the village edge gives a pair of semi-detached houses (RollDraws).
    IsPair = 2,
    /// The factor of the width of a draw that gives a single house.
    DrawWidth = 3,
};

/// A run of Lots of equal width along one side, for the technique `strips`.
struct StripRun {
    /// How many Lots it has.
    std::size_t mLots = 0;
    /// The factor of their widths, before the side's widths are scaled to fill it.
    double mFactor = 1.0;

    friend bool operator==(const StripRun&, const StripRun&) = default;
};

/// The runs of `count` Lots along one side, for the technique `strips`, in side order. Each run
/// rolls its length from 1 to `run`, each equally likely, of which the last run keeps only as many
/// as are left, and its factor from 1 - `vary` to 1 + `vary` percent. Run r rolls with
/// `side.Hash(r, StripRoll)`, where `side` is HashPrefix(seed, StreamId::LotRun, Phase, Block,
/// side's number). Preconditions: `run` is at least 1, and `vary` from 0 to below 100.
[[nodiscard]] std::vector<StripRun> RollRuns(const HashPrefix& side, std::size_t count,
                                             std::size_t run, double vary);

/// One draw along a side: what it gives, and how much of the side it takes, both Lots of a pair
/// together.
struct SideDraw {
    DrawKind mKind = DrawKind::SingleHouse;
    double mWidthM = 0.0;

    friend bool operator==(const SideDraw&, const SideDraw&) = default;
};

/// The values of `strips` with `semi_detached` for one side, all in metres but `vary` and
/// `semi_detached_share`, which are percentages.
struct DrawValues {
    double mWidthM = 0.0;
    double mVary = 0.0;
    double mSemiDetachedM = 0.0;
    double mSemiDetachedShare = 0.0;
    /// None where the side has no small apartment building.
    std::optional<double> mSmallApartmentBuildingM = std::nullopt;

    /// The narrowest that `vary` lets a single house be.
    [[nodiscard]] double NarrowestM() const noexcept { return mWidthM * (1.0 - (mVary / 100.0)); }
};

/// Step 1 of dividing a side of `lengthM`: draws until they reach `lengthM` less 7 m. Draw d gives
/// a pair of semi-detached houses, of twice `semi_detached`, when ToUnitDouble of
/// `side.Hash(d, StripRoll::IsPair)` is below `semi_detached_share` / 100, and otherwise a single
/// house of `width` times 1 + v, v from -`vary` to +`vary` percent by
/// `side.Hash(d, StripRoll::DrawWidth)`. With mSmallApartmentBuildingM, draw 0 gives a small
/// apartment building of that width instead. `side` is HashPrefix(seed, StreamId::LotRun, Phase,
/// Block, side's number). Preconditions: the widths are above 0, `vary` from 0 to below 100.
[[nodiscard]] std::vector<SideDraw> RollDraws(const HashPrefix& side, double lengthM,
                                              const DrawValues& values);

/// Step 2: while the draws are too long for `lengthM`, `lengthM` divided by their sum below 0.9,
/// and there is more than one, the last becomes a single house of `width` if it is none, else it
/// is taken away.
void ShortenDraws(std::vector<SideDraw>& draws, double lengthM, const DrawValues& values);

/// Step 3: scales all draws so that they fill `lengthM` exactly. Precondition: their sum is above
/// 0.
void ScaleDraws(std::vector<SideDraw>& draws, double lengthM);

/// Step 4: while a single house is narrower than DrawValues::NarrowestM and there is more than one
/// draw, takes away the narrowest, the first of them, and scales again (ScaleDraws).
void DropNarrowSingleHouses(std::vector<SideDraw>& draws, double lengthM, const DrawValues& values);

/// Steps 6, 1, 2, 3 and 4 of dividing a side of `lengthM`, as AddLots says: none when it is
/// shorter than DrawValues::NarrowestM, else RollDraws, ShortenDraws, ScaleDraws and
/// DropNarrowSingleHouses.
[[nodiscard]] std::vector<SideDraw> DivideSide(const HashPrefix& side, double lengthM,
                                               const DrawValues& values);

/// How far a piece of the leftover is grown to find the Lots it shares an edge with, for
/// `leftover = "join"`, in grid units: four times kRoundingGu, across the gap of kRoundingGu that
/// the leftover keeps from the Lots and three times as far into them, so that the rounding of a
/// slanted edge leaves a band.
inline constexpr std::int64_t kJoinReachGu = 4 * kRoundingGu;

/// How long an edge a piece of the leftover must share with a Lot to join it, in metres. Less, as
/// where they only touch at a point, is no edge.
inline constexpr double kLeastSharedEdgeM = 0.5;

/// Joins each piece of `leftover`, in order, to the Lot of `lots` with which it shares the longest
/// edge, the first of them if two are as long, for `leftover = "join"`. All lie on `block`. The
/// edge a piece shares with a Lot is measured as half the outline of the band that the piece, grown
/// by kJoinReachGu, has in common with the Lot, and counts from kLeastSharedEdgeM. The Lot then
/// takes the piece so grown, cut to `block`, without what the other Lots hold, so that no two
/// overlap, and without the slivers that rounding to the grid leaves (IsRounding). When that would
/// leave the Lot more than one connected area, a ring that meets itself, or land of another Lot
/// that it closes round, the Lot with the next longest edge is tried. A piece that no Lot takes
/// stays in `leftover`, and the order of those that stay is kept. Each Lot is in the canonical form
/// of Geometry/Rings.hpp. With `takes`, a Lot takes a piece only when `takes` holds for its index
/// and the area it would get, and else the Lot with the next longest edge is tried. Returns false
/// when Clipper2 fails, which on the grid is our bug; then `lots` and `leftover` may be changed in
/// part.
[[nodiscard]] bool
JoinLeftover(std::vector<Rings>& lots, std::vector<Rings>& leftover, const Rings& block,
             const std::function<bool(std::size_t, const Rings&)>& takes = nullptr);

/// Whether a side whose direction, from its start to its end, is `side` is a short side of a Block
/// whose longest side has the direction `longest`, for the technique `strips`: it turns away from
/// it by more than about 53°, 25 dot² < 9 |a|² |b|². That is the same as 4 |dot| < 3 |cross|,
/// which is worked out exactly, in Int128 (ADR 0001). A direction that is zero is never short, nor
/// makes one. Precondition: each coordinate is within ±2 * kGridLimitGu.
[[nodiscard]] bool IsShortSide(const GridPoint& longest, const GridPoint& side) noexcept;

/// Whether the `lots` of `kind` cut its sides by draws, as the village edge does: `strips` with
/// `semi_detached` (AddLots).
[[nodiscard]] bool CutByDraws(const DistrictKind& kind) noexcept;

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
///   of two of its edges, with at most that much of the front between them, turn to the left by
///   more than 45 degrees, worked out exactly (TurnsSharply). The points between such edges belong
///   to one corner, and so do overlapping runs of them, so that a cut-off or rounded corner is one;
///   the corner lies halfway along its run. An inward turn is none, and neither is the end of a
///   front that doesn't run all round, nor any point of one all round that turns everywhere. A side
///   is the stretch of a front between two corners, or between a corner and the front's end; a
///   front without a corner is one side, cut as without `corner_width`. A front all round its ring
///   with corners starts at the first point of its first corner instead.
/// - A corner Lot takes `corner_width` of each of its two sides, but at most half of the side.
///   `corner_width` is worked out for each side, with the facts of Section::Lots at the point
///   kLotFactsAlongM from the corner along that side, or at the side's other end. It is worked out
///   before the Lots are numbered, so it may name no Choice per building, Lot or Pair, and roll no
///   chance. The corner Lot's `depth` and Choices are rolled once, as for any Lot, with the facts
///   of its side on a Main Street (`street.main`) if one is, else of the side before the corner.
/// - The rest of each side, from the end of the corner Lot before it to the start of the one after
///   it, is cut as below. When no Lot fits there, because the rest is shorter than its first Lot
///   can be, the corner Lot at the start of the side takes the rest, else the one at its end.
///   Otherwise `vary` stays strict, and the stretch that no width fills gets no Lot.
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
///   whose land falls apart, also where it hangs together by a single point
///   (PartsWhereItMeetsItself), keeps its largest piece at a street, the first of them if two are
///   as large, and only when no piece is at a street the largest of all. A piece is at a street
///   when its edges whose middles lie on the land of the streets grown by kStreetReachGu are
///   together at least kMinStreetFrontM long (StreetFrontM), about what CheckLayout asks of a Lot,
///   which measures the piece cut down to that land instead. So where the land of
///   a Lot round the corner cuts across the middle of a Lot, it keeps its front, not its back.
///   One with nothing left is left out. The pieces it doesn't keep go to `leftover`.
/// - A Lot that then doesn't reach a street, as CheckLayout asks (ReachesStreet), is taken out, and
///   the others share the Block again without it, until each of them does. So a side shorter than
///   kMinStreetFrontM, as where an older road sticks out beside the end of a wider street, gets no
///   Lot of its own, but a neighbour its land.
/// - `leftover` says what happens to the land that no Lot takes. `green` leaves it as open land of
///   the kind OpenLandKind::Green that belongs to the Block and no Lot: the Block without its Lots
///   grown by kRoundingGu, so that the hairs between them don't count, one piece for each
///   connected part, without the slivers that rounding to the grid leaves (IsRounding). `join`
///   joins each such piece to the Lot of the Block with which it shares the longest edge
///   (JoinLeftover), and leaves green only those that touch none.
/// - Every Lot is a Pair by itself. A Block with an Amenity (Block::mAmenity) isn't cut and gets
///   nothing.
///
/// The technique `strips`, with `width`, `depth` and `leftover`, and `corner_width`, `vary`, `run`,
/// `short_side_depth`, `semi_detached`, `semi_detached_share`, `small_apartment_building` and
/// `least_depth`, which may be missing, cuts Lots at right angles to the street, in short runs of
/// equal width or, with `semi_detached`, by draws. Street fronts, corners, sides, corner Lots and
/// the land each Lot takes are those of `nearest_front`, but a front always has its sides, and
/// corner Lots only with `corner_width`. What differs:
/// - All values are worked out once for each side, with the facts of Section::Lots at its middle,
///   so they may name no Choice per building, Lot or Pair, and roll no chance. A Lot keeps no
///   Choices.
/// - The rest of a side gets `rest ÷ width` Lots, rounded to the nearest whole number, halves up.
///   When that is none, two corner Lots at its ends take half of the side each; a side with a
///   corner Lot at one end only, or none, gets one Lot.
/// - They come in runs (RollRuns) of 1 to `run` Lots, 1 without it, each run of one width, which
///   varies by `vary` percent, 0 without it. Then all are scaled so that they fill the rest. The
///   rolls are StreamId::LotRun, for the side's number among the sides of the Block in front order.
/// - A Lot reaches at most `depth`, and on a short side (IsShortSide) `short_side_depth`, if there
///   is one. Where that is 0, the side gets no Lots, but keeps its corner Lots. A side is short
///   against the longest side of the Block, the first of them, by their directions from start to
///   end. A Block with fewer than four sides has none. A corner Lot ends where the sides at its two
///   ends cross, as neither reaches across the line of the other, so a small jog at the corner
///   gives it no tongue between its neighbours, and at the deeper depth of its two sides at the
///   latest.
/// - Along each side, the first and second Lot of its rest are partners (Lot::mPartner), the third
///   and fourth, and so on. An odd last one and the corner Lots are Pairs by themselves, and so is
///   a Lot whose partner is left out because it has no land or doesn't reach a street. Cut by a
///   draw, it is then cut for a single house.
///
/// With `semi_detached`, which needs `semi_detached_share` and can't go with `run` and
/// `corner_width`, `strips` cuts each side of the village edge by draws instead, with no corner
/// Lots (DivideSide): steps 6, 1 to 4, then 5. The rolls are StreamId::LotRun, as for runs.
/// - 5: a pair of semi-detached houses becomes one Lot for a single house unless the Block is
///   42 m deep, or 21 m where the side opposite gets no Lots, 0.3 m from both of its ends: along
///   the normal of the front there, to where it first leaves the Block more than 1 m on, and the
///   side opposite is one with Lots within 1 m of that point, if any.
/// - The two Lots of a pair are partners, and every other Lot is a Pair by itself.
/// - Each Lot keeps what its draw gave it (Lot::mDraw): what it was cut for, after step 5, and the
///   direction of the edge of the street front at its middle, so that Placement takes the street
///   of its side for its front, also at the end of a row where its edge at a side street is longer
///   (#233). A Lot cut otherwise keeps none.
/// - A Lot reaches at most twice the `depth` of its side (kDrawDepthFactor), so that it takes the
///   land behind it that no Lot of another side is nearer to, as far as a field beside a row, which
///   would else go whole to one Lot as leftover. Where Lots of two sides meet, the nearer front
///   parts them as above.
/// - The first and last Lot of a side reach to the edge of the Block, at right angles to the front
///   and then beyond, down to their depth, where the side beside them on the front gets no Lots or
///   the front ends.
/// - With `least_depth`, once the Lots of a Block are cut, and before its leftover is joined
///   or left green, a Lot too shallow for a house is taken out: one less than the `least_depth` of
///   its side deep at the middle of where its rules cut it (RulesAcrossM), where Placement puts its
///   house, along `back` of the frame that Placement finds for it (FrontOfLot) (#299). The land of
///   each, in Lot order, is joined to a Lot of the Block that stays (JoinLeftover), but only to one
///   that isn't too shallow then, and is left over where none takes it. The leftover then joins
///   only Lots that aren't too shallow afterwards either. A Lot whose partner is taken out is cut
///   for a single house and is a Pair by itself.
/// - When that takes a Lot out, as in a Block too thin for Lots on two sides, the Block is cut
///   twice more: once without Lots on the sides that run against its longest side that gets them,
///   the first of them, and once without Lots on the others, by the sign of the dot product of
///   their directions from start to end, exactly. The cut with the most Lots counts, the first of
///   them; each draws, numbers its Lots and rolls as the first did.
/// - With `small_apartment_building`, the first draw of two sides of the District gives a small
///   apartment building: of the sides with Lots at least twice that long, the two whose middles lie
///   nearest to the outlines of the Districts of older Phases, or to the Centre if there are none,
///   the first in Block and side order if two are as near. Then every Block is worked out first,
///   in one task each, and cut in a second round of tasks.
///
/// The technique `whole_block` makes each Block without an Amenity one Lot with the same rings, and
/// reads no other value.
///
/// For `nearest_front` and `strips`, the work is one task per Block of the District, in Block
/// order, through RunTasks on `executor`, once or, with `small_apartment_building`, twice. The
/// results are appended in Block order, so the number of threads never shows.
///
/// When Clipper2 fails, which on the grid is our bug, it logs an error under
/// `LogSource::Settlement` to `logSink`, if there is one: when it fails for the land of the
/// streets, the District gets nothing, and otherwise the Block it worked on gets nothing.
///
/// When the host sets the flag `stop`, the tasks that start after it skip their work, and it
/// returns ErrorCode::Stopped and changes nothing.
///
/// Returns ErrorCode::OutOfRange, and changes nothing, when the District's Era isn't that of
/// `file`, `file` lacks its District Kind, the District Kind has no `lots`, or its `lots` names
/// no technique or one that isn't built. For `nearest_front` and `strips`, the same when it lacks
/// `width`, `depth` or `leftover`, has a `leftover` of `cut`, which isn't built, a value that is
/// worked out before a Lot is cut and names a Choice per building, Lot or Pair or has a chance, or,
/// for some Lot or side, a `width`, `depth`, `corner_width`, `semi_detached`,
/// `small_apartment_building` or `least_depth` that gives no length above 0 that fits the grid, a
/// `short_side_depth` that gives none from 0, a `vary` that gives no number from 0 to below 100, a
/// `semi_detached_share` none from 0 to 100, or a `run` that gives no whole number from 1 to
/// kMostLotsInBlock; for `strips`, when it has one of `semi_detached` and `semi_detached_share`
/// without the other, `small_apartment_building` or `least_depth` without them, or them with `run`
/// or `corner_width`. The same when a Block would get more than kMostLotsInBlock Lots. Then it
/// returns the mistake of the first such Block, in Block order. Preconditions: `district` indexes a
/// District of `layout`, the words of `phase` are words of their facts, and the Layout's streets
/// meet StreetLand's preconditions. It must not be called from inside a task of `executor`.
[[nodiscard]] Result<void> AddLots(Layout& layout, std::uint32_t district, const RuleFile& file,
                                   std::uint64_t seed, const PhaseFacts& phase, Executor* executor,
                                   LogSink* logSink = nullptr,
                                   const std::atomic<bool>* stop = nullptr) noexcept;

} // namespace CityGrammar::Detail
