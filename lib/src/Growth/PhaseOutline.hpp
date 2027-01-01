#pragma once

#include "Geometry/Grid.hpp"
#include "Growth/ConvexPieces.hpp"
#include "Growth/Directions.hpp"
#include "Growth/MainStreets.hpp"
#include "Layout/Layout.hpp"

#include <CityGrammar/Result.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

// How far a later Phase grows on each side: the land between each two neighbouring Main Streets
// (Growth/MainStreets.hpp), a side, out to an outline that gives the land asked for, and the border
// street along the old edge. The sketch is in metres, with doubles, and every point is on the grid
// as soon as it is decided (ADR 0009). Directions along the edge are taken in equal steps between
// two directions, never by angles (ADR 0001). Nothing of the Layout changes (ADR 0005). Every
// random value comes from Hash(seed, StreamId::LaterPhase, Phase, LaterRoll, ...).

namespace CityGrammar::Detail {

/// The values of the outline that differ by the District Kinds of the Phase.
struct OutlineValues {
    /// The width of the border street, with its pavements, in metres.
    double mBorderWidthM = 16.0;
    /// The least average depth of a full ring, in metres; kBoroughLeastDepthM in a Borough.
    double mLeastDepthM = 120.0;
    /// The largest average depth of a Phase of some of the sides, in metres.
    double mLargestDepthM = 350.0;
};

/// The values of the Gründerzeit, and of the Contemporary Era but for the village edge.
inline constexpr OutlineValues kBlockOutline = {
    .mBorderWidthM = 16.0, .mLeastDepthM = 120.0, .mLargestDepthM = 350.0};

/// The values of the village edge, `plain_rows`.
inline constexpr OutlineValues kPlainRowsOutline = {
    .mBorderWidthM = 9.0, .mLeastDepthM = 165.0, .mLargestDepthM = 300.0};

/// The least average depth of a full ring in a Borough, in metres.
inline constexpr double kBoroughLeastDepthM = 60.0;

/// How much further out than the reach the tips on the Main Streets lie, and how much less far the
/// middle between two of them, as a share of the reach.
inline constexpr double kTipsFurther = 0.07;

/// About how far apart the points of the edge between two Main Streets are, in metres at the reach
/// that the Main Streets were planned for.
inline constexpr double kEdgePointsApartM = 330.0;

/// How far each point of the edge, and each tip, moves in or out at random, at most, as a share of
/// its distance from the Centre.
inline constexpr double kEdgeMoves = 0.07;

/// Over what share of the turn from a Main Street to the first point of the edge beside it a
/// point of the edge near a tip fades into the straight line between its neighbours, the nearer
/// the tip the more.
inline constexpr double kTipFade = 0.5;

/// How far out a Phase reaches where it stops at a Main Street, as a share of how far it reaches
/// beyond the old edge otherwise.
inline constexpr double kStopShare = 0.6;

/// How much nearer the stop the tapering of the edge beside a Main Street where the Phase stops
/// ends: over 1 / kStopTaper of the side.
inline constexpr double kStopTaper = 1.8;

/// How deep a part of a side is, as a multiple of the least depth.
inline constexpr double kPartDepth = 1.5;

/// How much more land a whole side has to give at the depth of a part than the land asked for to
/// take a part of it.
inline constexpr double kPartOver = 1.15;

/// How deep a whole side is at least that is taken because no part of it gives the land asked for,
/// as a multiple of the least depth.
inline constexpr double kWholeSideDepth = 0.5;

/// How much the direction that the seed picks counts for the first side, at most, as a share of
/// how much its distance from the Centre counts.
inline constexpr double kFirstSideDirection = 0.5;

/// How wide a bend of the border street may be, about, in metres, for it to be smoothed.
inline constexpr double kBorderSmoothingM = 10.0;

/// How far outside the border street the edge and the tips stay at least, in metres.
inline constexpr double kOutsideBorderM = 10.0;

/// How far an older street that ends at the old edge is led on to the border street, at most, in
/// metres.
inline constexpr double kLedOnM = 40.0;

/// How far the land that comes out may differ from the land asked for, as a share of it, before
/// no size gives it.
inline constexpr double kLandWithin = 0.02;

/// What OutlinePhase works out from besides the Main Streets.
struct OutlineRequest {
    /// How much land the Phase asks for, in square metres, above 0.
    double mLandSquareM = 0.0;
    /// The seed of the Settlement, which every random value of the Phase starts from.
    std::uint64_t mSeed = 0;
    /// The index of the Phase.
    std::size_t mPhase = 0;
    /// Whether the Settlement is a Borough.
    bool mIsBorough = false;
    /// The values of the District Kinds of the Phase: kBlockOutline or kPlainRowsOutline.
    OutlineValues mValues = kBlockOutline;
};

/// The land of a side that is built.
struct SideLand {
    /// The side: the land between Main Street mSide and the next one round the Centre.
    std::size_t mSide = 0;
    /// Its land: its ring, counter-clockwise, its edges along the centre lines of its Main Streets
    /// and of the border street, and along the new outline, and the older streets that end at the
    /// old edge there, each led on across to the border street.
    NewLand mLand = {};
    /// Its area, in square metres.
    double mSquareM = 0.0;
};

/// How far a later Phase grows on each side.
struct PhaseOutline {
    /// The sides that are built, in the order they were taken. Side k lies between Main Street k
    /// and the next one round the Centre.
    std::vector<std::size_t> mSides = {};
    /// Whether all sides are built.
    bool mIsFullRing = false;
    /// For a Phase of part of one side, how much of it, from 0 to 1, from its first Main Street on.
    std::optional<double> mPart = std::nullopt;
    /// The land of each side that is built, by side.
    std::vector<SideLand> mLands = {};
    /// For every side, the directions from the Centre of the points of its edge between its tips,
    /// which don't depend on the size.
    std::vector<std::vector<Direction>> mEdgeDirections = {};
    /// The outline of the Phase's land, from the old edge outwards: its pieces, each an area of one
    /// outer ring and its holes. One, unless the sketch failed: a piece that the old place cuts
    /// off from the largest one is left out when it holds no land of a side.
    std::vector<Rings> mOutline = {};
    /// The streets of the Phase: first each Main Street that it builds, as far out as it builds it,
    /// then the border streets, by side.
    std::vector<Street> mStreets = {};
    /// The older streets that end at the old edge, led on to the border street, by side: each from
    /// where the older street ends, which it holds, to the point of the border street that holds
    /// it, as wide as the older street.
    std::vector<Street> mLedOn = {};
    /// For each Main Street of LaterMainStreets::mStreets, its index in mStreets; none where it
    /// isn't built.
    std::vector<std::optional<std::size_t>> mStreetOf = {};
    /// How far the sides reach from the Centre on average, in metres.
    double mReachM = 0.0;
    /// How deep the sides that are built are on average, beyond the old edge, in metres: the old
    /// edge measured as the average over the directions of their edge's anchors.
    double mDepthM = 0.0;
    /// The land that came out, in square metres: the area of the rings of mLands.
    double mLandSquareM = 0.0;
};

/// How far a later Phase of `layout` grows on each side between `mainStreets`, as the prototype
/// works it out (`wedge`, `region` and `laterPhase`), for the land `request` asks for:
/// - How far: all sides that are built reach equally far from the Centre on average, so that
///   their rings give the land asked for. The tips on the Main Streets lie kTipsFurther further
///   out, the middle between two of them kTipsFurther less far. Between two Main Streets there is
///   a point about every kEdgePointsApartM along the edge at the reach of the Main Streets, in
///   equal steps between their directions there, at least one, and two beyond about 57 degrees.
///   Each point and each tip moves by up to kEdgeMoves in or out at random, by the Phase, the side
///   and the point; along a part of a side, its end moves as the points beside it do. An edge point
///   less than kTipFade of the turn to its first point away from a tip lies the more on the line
///   between its neighbours the nearer it is to the tip, so that the edge doesn't jump when a tip
///   turns past it. The edge and the tips stay kOutsideBorderM outside the border street: where a
///   point of the border street lies inside the wedge of two edge points, both move out, equally,
///   just far enough. Where
///   the edge would cross the border street or a Main Street of its side, as in the land of a fork
///   that turns off steeply, its points and tips move further out. A Main Street, and the land
///   beside it, holds the tips of both its sides.
/// - Too small for a full ring: when a full ring would be less deep on average than
///   `mLeastDepthM`, or kBoroughLeastDepthM in a Borough, the Phase takes as few sides as it can,
///   all next to each other, without going over `mLargestDepthM`. The first is the side whose old
///   edge lies nearest the Centre in its middle, as a share of the radius of the old place, with
///   a direction that the seed picks counting up to kFirstSideDirection; the land between a Main
///   Street and its fork can't be first. The next is the better of the two beside those taken.
///   When one side at kPartDepth times the least depth gives kPartOver more than asked, it takes a
///   part of it, from its first Main Street on, at that depth, unless even the least part gives
///   more than kLandWithin over the land asked for: then the whole side, less deep, but at least
///   kWholeSideDepth times the least depth. Where neither gives the land, it takes the least part
///   at the depth that gives it, between kWholeSideDepth times the least depth and kPartDepth
///   times it. A part never ends behind its first Main Street. Several whole sides are never less
///   deep than kWholeSideDepth times the least depth either: where the sides grown from the first
///   side would be, the next side in that order is tried first, and where none gives land deep
///   enough, no size gives the land. Where no street of the sides, or of the part, would start at
///   an older one, as in a part beside a new road, the next first side in that order whose streets
///   do is taken, if there is one, so that the Phase joins the older streets. Where the Phase stops
///   at a Main Street, it reaches only kStopShare as far beyond the old edge there, tapered over
///   1 / kStopTaper of the side.
/// - The border street runs along the old edge, half its width outside it, with bends narrower
///   than about kBorderSmoothingM closed, never nearer the old edge than that. It runs round the
///   older street that a Main Street goes on from, too, where that leaves the old edge before the
///   Main Street starts, as a road that runs out of the old place and back in. Each older street
///   that ends at the old edge (OlderEndsAt) and isn't a Main Street now is led on to it, within
///   kLedOnM, unless that would meet another older street on the way. One that ends beyond it, as
///   a street of a later Phase that runs on out of its land does, and a Main Street that goes on
///   from such a street, start where the border street bends out through their end instead, and
///   the border street leaves out its points on their last segment. Where a corner of the border
///   street lies behind such an end, less than half the older street's width from it, the border
///   street runs straight through the end instead of through the corner: on from the corner before
///   it to a point on the edge after it, or the other way round, whichever point lies nearer the
///   end of those from which the border street meets no older street on the way. So no corner of
///   the land of the streets there, as between the border street and a street that goes on from
///   the end, reaches over the old edge.
/// - A Main Street that crosses the border street more than once, as one that runs along the old
///   edge, is the border street between its crossings: the side counter-clockwise of it leaves
///   the border street at the crossing furthest counter-clockwise along it, the other side at
///   the one furthest clockwise.
/// - A fork that is built without its Main Street starts where it parts: its Main Street is built
///   up to there, so that no two streets run along the same road. Where the fork's line ends
///   before it parts, its Main Street takes that line, and the fork isn't built.
/// Returns the outline, or ErrorCode::OutOfRange when no size gives the land asked for to within
/// kLandWithin, or there are fewer than two Main Streets. Preconditions: `mainStreets` was planned
/// for `layout`, and the land asked for is above 0.
[[nodiscard]] Result<PhaseOutline> OutlinePhase(const Layout& layout,
                                                const LaterMainStreets& mainStreets,
                                                const OutlineRequest& request) noexcept;

} // namespace CityGrammar::Detail
