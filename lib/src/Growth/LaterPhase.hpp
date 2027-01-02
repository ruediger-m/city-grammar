#pragma once

#include "Growth/PhaseOutline.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// The Growth step of a Phase after the first, and of a first Phase that grows as one: its Main
// Streets (Growth/MainStreets.hpp), how far it grows on each side (Growth/PhaseOutline.hpp), the
// streets that fill its land (Growth/FillLand.hpp), its Districts of several District Kinds, and
// how much land it takes to hit the number of Main Buildings it asks for, and its park
// (Growth/PhasePark.hpp). Nothing of the Layout changes (ADR 0005), and every random value comes
// from the steps it calls (ADR 0001).

namespace CityGrammar::Detail {

/// How many tries GrowLaterPhase lays out at most, to hit the number of Main Buildings.
inline constexpr std::size_t kLaterPhaseTries = 5;

/// How far the estimate of a try may miss the Main Buildings asked for, as a share of them, for
/// GrowLaterPhase to stop trying.
inline constexpr double kLaterPhaseMiss = 0.02;

/// How many of the first tries correct the land asked for by the whole miss, the later ones by
/// its square root.
inline constexpr std::size_t kWholeCorrections = 3;

/// The least and the largest factor by which a try corrects the land asked for.
inline constexpr double kLeastCorrection = 0.6;
inline constexpr double kLargestCorrection = 1.6;

/// The Main Streets are planned for this share of the radius of a circle as large as the old
/// place and the land asked for together.
inline constexpr double kPlannedReach = 0.95;

/// The values of the outline of a first Phase that grows as a later one: those of kBlockOutline,
/// but a full ring from 60 m of least depth, as in a Borough.
inline constexpr OutlineValues kCentreOutline = {.mBorderWidthM = kBlockOutline.mBorderWidthM,
                                                 .mLeastDepthM = kBoroughLeastDepthM,
                                                 .mLargestDepthM = kBlockOutline.mLargestDepthM};

/// Estimates the Main Buildings of Phase `phase` of `layout`, into which Growth has just written
/// the Phase: it may add Blocks, Amenities and Lots to `layout`, a copy, and cut the corners of its
/// Blocks. GrowLaterPhase calls it for each try. It runs any batch of its own on `executor`, and
/// logs to `logSink`. EstimatePhaseMainBuildings in Placement/PhaseEstimate.hpp is the one the
/// steps use; Growth can't call the later steps itself (ADR 0002).
using PhaseEstimate = double (*)(Layout& layout, std::uint32_t phase,
                                 std::span<const RuleFile> files,
                                 const SettlementSettings& settings, Executor* executor,
                                 LogSink* logSink);

/// What GrowLaterPhase chose.
struct LaterPhaseChoice {
    /// How many tries it laid out.
    std::size_t mTries = 0;
    /// The Main Buildings that the try it kept gives, as estimated.
    double mEstimate = 0.0;
    /// The land that the try it kept asked for, in square metres.
    double mLandSquareM = 0.0;
    /// The sides that the try it kept builds, as PhaseOutline::mSides.
    std::vector<std::size_t> mSides = {};
    /// Whether the try it kept is a full ring.
    bool mIsFullRing = false;
    /// The values of the outline it grew with.
    OutlineValues mOutlineValues = kBlockOutline;
};

/// Grows `phase`, a Phase after the first, into `layout`, with the Rule File of its Era among
/// `files` and every random value from `settings.mSeed`.
///
/// The District Kinds: each with a share above 0 (ResolvedPhase::mShares). Each has its street
/// technique, `grids_between_main_streets` (GridValues), `cut_in_two` (CutValues) or `plain_rows`
/// (PlainRowsValues), and its `main_buildings_per_100_m` or `main_buildings_per_hectare`, worked
/// out from its `streets` with the facts for everywhere of the Phase (EverywhereFacts). Its
/// density, Main Buildings for each square metre of District, with Block length L, depth D
/// (kPlainBlockDepthM for `plain_rows`) and street width s (`side_street`, or `street` for
/// `cut_in_two` and `plain_rows`), is c / 100 * F / ((L + s)(D + s)) for c Main Buildings per
/// 100 m, with the street front F = 2 (L + D), or 2 L where the short sides of its Blocks get no
/// Lots (ShortSidesGetNoLots), and h / 10000 * L D / ((L + s)(D + s)) for h per hectare. The land
/// asked for is the sum over the kinds of the Main Buildings times its share divided by its
/// density, and each kind's share of the land is its share divided by its density, scaled so that
/// they add up to 1.
///
/// The steps:
/// 1. The Main Streets (PlanMainStreets), once, as wide as the widest `main_street` of the kinds,
///    for a reach of kPlannedReach of the radius of a circle as large as the old place (OldEdgeOf)
///    and the land asked for together.
/// 2. Up to kLaterPhaseTries tries, each: the outline (OutlinePhase, with kPlainRowsOutline when
///    every kind lays out `plain_rows`, else kBlockOutline, and a Borough from `settings`) for the
///    land asked for; each side filled (FillLand), in order round the Centre, counter-clockwise
///    from the first side of PhaseOutline::mSides, the pieces numbered on across the sides, with
///    kPlainPieceLimits when every kind lays out `plain_rows`. Going round, the kinds in file order
///    each take one connected stretch of the land, and a side gets the kinds whose stretch covers
///    part of it, with their shares of that side. The land of all sides is shared out first
///    (SharedLand), so that the park, when a kind of `cut_in_two` has one (ParkWidthOf), is chosen
///    among the pieces of all of them (ChoosePark, in a first Phase with the square at the Centre
///    as no older District); its piece takes the streets of ParkAndAxis, and every other piece is
///    filled as FillLand fills it.
/// 3. Each try is written into a copy of `layout`, as below, and `estimate` gives its Main
///    Buildings. The miss is the estimate divided by the Main Buildings asked for, less 1.
/// 4. The try with the smallest miss is kept, the first of those as small. It stops when one
///    misses by less than kLaterPhaseMiss, or when `stop` is set, after the first; else it
///    multiplies the land asked for by the Main Buildings asked for divided by the estimate,
///    within kLeastCorrection and kLargestCorrection: for the first kWholeCorrections tries as it
///    is, then by its square root.
/// 5. The try kept is written into `layout`.
///
/// What it writes:
/// - The Phase, with its Era, its Rank, the Main Buildings asked for and 0 made.
/// - The Districts: one for each connected area of the pieces of one kind, the kinds in file
///   order. Together they cover the outline of the Phase (PhaseOutline::mOutline), and meet at the
///   centre lines of streets: what no piece covers, such as the strip between the old edge and the
///   border street and the green, goes to the District it shares the longest edge with.
/// - The Main Streets that the Phase builds, each running on along its planned way as a road
///   through the fields, kFieldRoadM beyond the outline. One that goes on from an older Main
///   Street (MainStreetStart::GoesOn) starts at the last point of the older road through the
///   fields it takes over, which stays as it is, and is left out where the Phase doesn't reach
///   beyond that point.
/// - The border streets, the older streets led on to them, and the streets of each side.
/// - Every street holds each point where another new one ends on it. Where the land of a side runs
///   along an older road that a Main Street takes over, the edge of the land moves kShortOfOlderM
///   beside the road, its corners square to the road, its ends walked along their other edges, and
///   each run of such edges becomes a new street as wide as a Main Street less twice
///   kShortOfOlderM. In each run, the first corner between two such edges that lies on a point the
///   older road holds, with neighbours that move, stays on it, so the streets of the Phase meet the
///   older ones (ADR 0005). The ends of the border streets and the Main Streets move beside the
///   road the same way, but for the last point of the older road where a written Main Street
///   starts, and the older streets led on to the border streets end at the border streets.
/// - Where that leaves such a street without a connection to the older streets, a link: a street
///   from its end further out on to the next point that the older road holds there, twice
///   kShortOfOlderM narrower than the road and on its land.
/// - Two points next to each other on a new street no more than kRoundingGu apart on each axis,
///   which rounding to the grid leaves, are one point in every new street: the one an older street
///   holds, else the first. A street of a side that runs on beyond the outline and meets another
///   street there ends at the outline, where no other street holds its end.
/// - The green that FillLand leaves (FilledLand::mGreen), without the land of the streets, as
///   Blocks of the Amenity green of their Districts, each covered by open land of the kind green,
///   but for pieces too thin to use (kThinPieceShrinkM).
/// - The park, if the Phase has one, as a Block of the Amenity park of its District, covered by
///   open land of the kind green (ParkBlockOf), and its green axis, if it has one, as a street with
///   Street::mIsGreenAxis.
/// AddBlocks then makes Blocks of the rest of the new Districts.
///
/// Returns what it chose, or ErrorCode::OutOfRange, and changes nothing: when a kind has another
/// street technique, lacks a value of it or gives none above 0, lacks `main_street`, or has neither
/// `main_buildings_per_100_m` nor `main_buildings_per_hectare`; when no kind has a share; and when
/// OutlinePhase fails on the first try. When it fails on a later one, the best try so far is kept:
/// a Phase that can be used isn't thrown away because its size could not be corrected. When
/// Clipper2 fails, which on the grid is our bug, it also logs an error under
/// `LogSource::Settlement` to `logSink`, if there is one. The sides are filled one after the other,
/// because their pieces are numbered on; `executor` goes to `estimate`.
/// Preconditions: `layout` has the first Phase and its Districts and Blocks, `phase` was resolved
/// with `files` and is the next Phase, and `estimate` isn't null.
[[nodiscard]] Result<LaterPhaseChoice>
GrowLaterPhase(Layout& layout, const ResolvedPhase& phase, std::span<const RuleFile> files,
               const SettlementSettings& settings, PhaseEstimate estimate,
               Executor* executor = nullptr, LogSink* logSink = nullptr,
               const std::atomic<bool>* stop = nullptr) noexcept;

/// Grows `phase`, a first Phase whose District Kind grows as a later one (StartsAsLaterPhase), into
/// `layout`, which holds nothing but the Centre (Layout::mCentre), with the Rule File of its Era
/// among `files` and every random value from `settings.mSeed`.
///
/// - The District Kinds, the land asked for and the width of the Main Streets are those of
///   GrowLaterPhase.
/// - The Centre (SketchCentreSquare): a square of kCentreSquareSideM round it, lined up with the
///   first of its four or five Main Streets, the first District of the Layout, of the Phase's first
///   District Kind with a share. It is one Block of the Amenity square, with open land of the kind
///   OpenLandKind::Square, and, when a District Kind of the Rule File has an Amenity line
///   `church`, a Lot of the Amenity church with all of the Block, as AddPhaseAmenities places a
///   church on a square: the first square and the first church of the Settlement. In a Borough
///   (`settings.mBorough`) the Centre is an ordinary junction: the District has no Block, and the
///   Main Streets of the Centre cross it to meet at the Centre, so that AddBlocks cuts it into
///   Blocks of that District Kind.
/// - The rest: steps 1 to 5 of GrowLaterPhase, with the square as the old edge, the directions of
///   the Centre as the Main Streets it plans (MainStreetsRequest::mCentreStreets), each starting
///   where it meets the border street round the square, and kCentreOutline, so that a full ring
///   starts at 60 m of least depth. It writes the Phase as GrowLaterPhase does.
/// - So four or five Main Streets leave the Centre of a full ring, and a large Phase gets more
///   further out, where the gaps between them are too wide. A Phase too small for a full ring
///   keeps only those beside the sides it takes, often two.
///
/// - When every District Kind with a share lays out `plain_rows`, it has no square, no green, no
///   border street and no crossing of Main Streets at the Centre: one runs through it
///   (SketchMainStreet in Growth/MainStreetThroughCentre.hpp), held as two that meet there
///   (ArmsOfMainStreet), as wide as GrowLaterPhase says, with the land on both sides of it
///   (OutlineAlongMainStreet) in place of OutlinePhase, and kPlainRowsOutline. Steps 2 to 5 of
///   GrowLaterPhase are the same, in a Borough too, and each arm runs on kFieldRoadM beyond the
///   outline as a road through the fields.
///
/// Returns what it chose, or the mistakes of GrowLaterPhase, and then changes nothing.
/// Preconditions: `layout` has no Phase, District, street or Block yet, `phase` was resolved with
/// `files`, and `estimate` isn't null.
[[nodiscard]] Result<LaterPhaseChoice>
GrowFirstPhaseAsLater(Layout& layout, const ResolvedPhase& phase, std::span<const RuleFile> files,
                      const SettlementSettings& settings, PhaseEstimate estimate,
                      Executor* executor = nullptr, LogSink* logSink = nullptr,
                      const std::atomic<bool>* stop = nullptr) noexcept;

} // namespace CityGrammar::Detail
