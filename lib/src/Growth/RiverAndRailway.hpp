#pragma once

#include "Geometry/Grid.hpp"
#include "Growth/Directions.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// The course of the river and of the railway: where each lies as seen from the Centre, how it
// bends, the land it takes, and what lies behind it. The lines are sketched in metres, with
// doubles, and rounded to the grid once they are laid out (ADR 0009). Every random value comes
// from Hash(seed, StreamId::RiverAndRailway, line, LineRoll, ...) (ADR 0001), so that giving the
// width of the river changes no random value, and switching the railway on doesn't move the river.

namespace CityGrammar::Detail {

/// The points of a line are this far apart, in metres, along the river and along the railway.
inline constexpr double kRiverPointsApartM = 270.0;
inline constexpr double kRailwayPointsApartM = 700.0;

/// The points of a line reach at least this far from the Centre on both sides, in metres.
inline constexpr double kLineReachM = 4600.0;

/// How far each point is moved by chance towards the Centre or away from it, at most, in metres.
inline constexpr double kRiverBendM = 38.0;
inline constexpr double kRailwayBendM = 26.0;

/// How often the corners of a line are cut off, each time at a quarter of both sides.
inline constexpr int kLineSmoothings = 3;

/// The tolerances of thinning a line, in metres (ADR 0009): a point that lies no farther than this
/// from the straight line between the points kept around it is left out (Thinned). kCentreLineThinM
/// for the centre line, the others for the line the edge of the land follows, so that the Blocks
/// there get long straight sides.
inline constexpr double kCentreLineThinM = 0.4;
inline constexpr double kRiverLandThinM = 7.0;
inline constexpr double kRailwayLandThinM = 3.0;

/// The tangent of the most the river is turned by chance from its side, about 14 degrees.
inline constexpr double kRiverTurnTangent = 0.25;

/// The railway tries this many turns from its side, from a fixed table, evenly from about 45
/// degrees clockwise to about 45 counter-clockwise.
inline constexpr int kRailwayTurns = 13;

/// A turn of the railway counts its angle to the nearest Main Street by its sine, up to this, the
/// sine of 30 degrees, less kRailwayTurnStepCost for each step away from the middle.
inline constexpr double kRailwayClearSine = 0.5;
inline constexpr double kRailwayTurnStepCost = 0.02;

/// A line whose land would touch the land to keep out of moves outwards in steps of this, in
/// metres, and at most kMostMovedOutM.
inline constexpr double kMoveOutStepM = 5.0;
inline constexpr double kMostMovedOutM = 4600.0;

/// The distance from the Centre to the middle of a line, in metres, when none is given. A given one
/// is from kLeastLineDistanceM to kMostLineDistanceM, in SettlementSettings.hpp.
inline constexpr double kRiverDistanceWithoutPhaseM = 200.0;
inline constexpr double kRiverDistanceInBoroughM = 280.0;
inline constexpr double kRailwayDistanceM = 430.0;
inline constexpr double kRailwayDistanceInBoroughM = 330.0;

/// Outside a Borough, the river's land starts this share of the way from the Centre to the edge
/// of the first Phase, in its direction.
inline constexpr double kRiverLandStartShare = 0.8;

/// The width of the water, in metres, when none is given. A given one is from kLeastWaterWidthM to
/// kMostWaterWidthM, in SettlementSettings.hpp.
inline constexpr double kWaterWidthM = 45.0;
inline constexpr double kWaterWidthInBoroughM = 50.0;

/// Parts that a cut by the lines leaves smaller than this, in square metres, are left out.
inline constexpr double kLeastPartBehindSquareM = 1000.0;

/// How far beyond the ends of a line the land behind it reaches, in metres, away from the Centre.
inline constexpr double kBehindReachM = 6000.0;

/// The question a random value of a line answers: a coordinate of
/// Hash(seed, StreamId::RiverAndRailway, LineKind, LineRoll, ...).
enum class LineRoll : std::uint8_t {
    /// Its side, when none is given.
    Side,
    /// How far the river is turned from its side.
    Turn,
    /// How far one point is moved towards the Centre or away from it, keyed by the point's number.
    Bend,
    /// To which side the street to the station turns round the corner of its square, when no
    /// Passage of the railway decides (Growth/StationPlace.hpp).
    StationTurn,
};

/// A random value in [0, 1) of `line` for `roll` and `point`:
/// Hash(seed, StreamId::RiverAndRailway, line, roll, point) (ADR 0001).
[[nodiscard]] double RollOfLine(std::uint64_t seed, LineKind line, LineRoll roll,
                                std::int64_t point = 0) noexcept;

/// What the course of the river and the railway is worked out from.
struct LinesInput {
    std::uint64_t mSeed = 0;
    /// The Centre of the Settlement.
    GridPoint mCentre = {};
    /// Whether the Settlement is a Borough.
    bool mBorough = false;
    /// The river, if there is one.
    std::optional<RiverSettings> mRiver = std::nullopt;
    /// The railway, if there is one.
    std::optional<RailwaySettings> mRailway = std::nullopt;
    /// The outline of the first Phase; empty for a Settlement that doesn't start in the
    /// Pre-industrial Era.
    Rings mFirstPhase = {};
    /// The directions in which the Main Streets of the first Phase leave; empty for a Settlement
    /// that doesn't start in the Pre-industrial Era.
    std::vector<Direction> mMainStreets = {};
    /// Land that the lines have to keep out of, such as that of the Centre, in canonical form.
    Rings mKeepOut = {};
};

/// The values of a line that Growth needs later, in metres.
struct LineValues {
    /// The width of the water; 0 for the railway.
    double mWaterWidthM = 0.0;
    /// The Bank, from the water to the Blocks; 0 for the railway.
    double mBankM = 0.0;
    /// How much of the Bank is a street; 0 for the railway.
    double mBankStreetM = 0.0;
    /// From the middle of the line to the Blocks.
    double mHalfLandM = 0.0;
    /// How much further away the land behind the line counts: behind the river, or behind the
    /// railway.
    double mFurtherBehindM = 0.0;
    /// The least distance between two bridges, or between two crossings of the railway.
    double mLeastBetweenCrossingsM = 0.0;
};

/// The values of the river's land: in a Borough or not, for the width of the water, in metres.
/// Outside a Borough, how much further away the land behind it counts and the least distance
/// between bridges follow the width,
/// on straight lines between 12, 45 and 90 m, and stay as they are beyond them.
[[nodiscard]] LineValues RiverValues(bool borough, double waterWidthM) noexcept;

/// The values of the railway's land, in a Borough or not.
[[nodiscard]] LineValues RailwayValues(bool borough) noexcept;

/// The course of one line and the land it takes.
struct Line {
    LineKind mKind = LineKind::River;
    /// The direction from the Centre in which its middle lies.
    Direction mSide = {};
    /// From the Centre to its middle, in metres, after it moved outwards.
    double mDistanceM = 0.0;
    /// How far it moved outwards because its land touched the land to keep out of, in metres.
    double mMovedOutM = 0.0;
    /// Its centre line, at least two points, without two the same one after the other. It runs so
    /// that the Centre lies on its left.
    Path mCentreLine = {};
    /// The coarser line that the edge of its land follows, the same way round.
    Path mLandLine = {};
    /// Its width, in metres: that of the water for the river, that of its land for the railway.
    double mWidthM = 0.0;
    /// The water, for the river; empty for the railway. Its edges have sharp corners.
    Rings mWater = {};
    /// The land it takes, the water and the Bank or the railway's land, in canonical form.
    Rings mLand = {};
    /// Whether the Centre lies on the left of its centre line, by the segment nearest it.
    bool mCentreOnLeft = true;
    /// Its values for later.
    LineValues mValues = {};
};

/// The course of the river and the railway.
struct RiverAndRailway {
    std::optional<Line> mRiver = std::nullopt;
    std::optional<Line> mRailway = std::nullopt;
    /// Where the centre lines of the river and the railway cross or touch, in order along the
    /// river; empty when they don't, or when one is missing.
    std::vector<GridPoint> mCrossings = {};
    /// Whether they were laid out for a Borough: LinesInput::mBorough.
    bool mBorough = false;
};

/// `points` without those that lie no farther than `toleranceM`, in metres, from the straight line
/// between the points kept around them: kCentreLineThinM, kRiverLandThinM or kRailwayLandThinM.
/// The ends stay. Precondition: `points` has at least two points.
[[nodiscard]] std::vector<PointM> Thinned(std::span<const PointM> points, double toleranceM);

/// Whether `land` touches `keepOut`: they overlap, or an edge of one meets an edge of the other,
/// decided exactly. Returns std::nullopt when Clipper2 fails, which on the grid is our bug.
/// Precondition: both are in canonical form and lie within the grid limit.
[[nodiscard]] std::optional<bool> LandTouches(std::span<const Ring> land,
                                              std::span<const Ring> keepOut);

/// Checks the values that `river` and `railway` give, each if it is there: a distance from
/// kLeastLineDistanceM to kMostLineDistanceM, and a width of the water from kLeastWaterWidthM to
/// kMostWaterWidthM. Returns ErrorCode::OutOfRange for the first that isn't, the river's distance,
/// its width, then the railway's distance, with a sentence that names the value and its limits and
/// the key path `river.distance`, `river.width` or `railway.distance`. A value that isn't a finite
/// number is out of range.
[[nodiscard]] Result<void> CheckLineSettings(const std::optional<RiverSettings>& river,
                                             const std::optional<RailwaySettings>& railway);

/// Checks the river and the railway of `settings`, whose Phases resolved as `phases`, before a
/// Settlement is made: returns the mistake of CheckLineSettings, else, as long as Growth can't
/// build around them, ErrorCode::OutOfRange with the key path `river` for a river with more than
/// one Phase, or with a first Phase of another Era than the Pre-industrial, and with the key path
/// `railway` for a railway, in this order.
[[nodiscard]] Result<void> CheckLinesToMake(const SettlementSettings& settings,
                                            std::span<const ResolvedPhase> phases);

/// Works out the course of the river and the railway of `input`, each if it is there:
/// - The side: the river's middle lies in the direction of its side, or one picked by chance,
///   turned by chance by up to kRiverTurnTangent. The railway's side is the given one, else the
///   opposite of the river's direction, else one by chance. From there it takes the best of
///   kRailwayTurns turns: the one with the largest angle to the nearest Main Street, counted by its
///   sine up to kRailwayClearSine, less kRailwayTurnStepCost for each step from the middle, the
///   clockwise one first when two are as good. A turn whose centre line would cross the river's
///   more than once, as one nearly along the river can by its bends, gives way to the next best;
///   when every turn does, the best is taken.
/// - The distance from the Centre to its middle: the given one, or for the river in a Borough
///   kRiverDistanceInBoroughM, else where its land starts kRiverLandStartShare of the way to the
///   farthest point of the first Phase in its direction, or kRiverDistanceWithoutPhaseM without a
///   first Phase; for the railway kRailwayDistanceInBoroughM or kRailwayDistanceM. Where the first
///   Phase decides, it fixes the near edge of the land, so a wider river lies further out by half
///   of what it gains. Everywhere else a new width leaves the centre line alone, unless the land
///   then touches `mKeepOut`.
/// - The points: one every kRiverPointsApartM or kRailwayPointsApartM, at right angles to its
///   direction, out to at least kLineReachM on both sides, each but the middle one moved by chance
///   towards the Centre or away by up to kRiverBendM or kRailwayBendM. The corners are cut off
///   kLineSmoothings times, and the result thinned by kCentreLineThinM for the centre line and
///   by kRiverLandThinM or kRailwayLandThinM for the line of its land.
/// - The land: the line of the land widened by LineValues::mHalfLandM on each side, with mitred
///   corners and flat ends; the water, the centre line widened by half the width of the water.
/// - When its land would touch `mKeepOut`, by LandTouches, the line moves outwards in steps of
/// kMoveOutStepM.
///
/// Returns ErrorCode::OutOfRange for a value that CheckLineSettings refuses, when a line would
/// have to move outwards by more than kMostMovedOutM; and when Clipper2 fails, which on the grid
/// is our bug. Precondition: every point of the lines and the land behind them, which reaches
/// about 13 km from the Centre, lies within the grid limit.
[[nodiscard]] Result<RiverAndRailway> LayRiverAndRailway(const LinesInput& input) noexcept;

/// Takes `lines`, laid out by LayRiverAndRailway, over into `layout`: each line that is there, its
/// centre line and land, and for the river its water and the width of the water rounded to the
/// grid, and whether they lie in a Borough (RiverAndRailway::mBorough). Then it adds the Passages
/// that FindPassages finds and `layout` hasn't yet, in the order found, at the end of the list, so
/// that the Passages already there stay (ADR 0005). Returns false when Clipper2 fails, which on the
/// grid is our bug: the lines are taken over then, and no Passage is added. Preconditions: a line
/// that `layout` has already is the one of `lines`, and its streets meet FindPassages'
/// preconditions.
[[nodiscard]] bool TakeOverLines(Layout& layout, const RiverAndRailway& lines) noexcept;

/// The land behind `line`, as seen from the Centre, as CutByLines takes it: a ring from the line
/// that the edge of its land follows (Line::mLandLine) out kBehindReachM beyond its ends, in the
/// direction of its side. It runs either way round, and may cross itself where the line bends.
[[nodiscard]] Ring LandBehind(const Line& line);

/// A part of an area that the river and the railway cut it into.
struct PartBehind {
    /// The part: one outer ring, then any holes, in canonical form.
    Rings mArea = {};
    /// Whether it lies on the far side of the river, as seen from the Centre.
    bool mBehindRiver = false;
    /// Whether it lies on the far side of the railway, as seen from the Centre.
    bool mBehindRailway = false;
    /// How many metres further away it counts: the sum of LineValues::mFurtherBehindM of the lines
    /// it lies behind.
    double mFurtherM = 0.0;
};

/// The parts that the lines of `lines` cut `area` into, without their land. A part lies behind a
/// line when it is on the far side of it, as seen from the Centre, and within kBehindReachM of its
/// ends; so the cut holds for an area within about kLineReachM of the Centre. Parts smaller than
/// kLeastPartBehindSquareM are left out. The parts are in front of both lines first, then behind
/// the river, behind the railway and behind both, each sorted as BooleanAreas sorts them. Returns
/// std::nullopt when Clipper2 fails, which on the grid is our bug. Precondition: `area` is in
/// canonical form and lies within the grid limit.
[[nodiscard]] std::optional<std::vector<PartBehind>>
CutByLines(const RiverAndRailway& lines, std::span<const Ring> area) noexcept;

} // namespace CityGrammar::Detail
