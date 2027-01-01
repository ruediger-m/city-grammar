#pragma once

#include "Geometry/Grid.hpp"
#include "Growth/Directions.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Layout/Layout.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

// The way a Main Street takes where it meets the river or the railway: straight across, along the
// Line, or into another Main Street. It is sketched in metres, with directions as vectors of
// doubles, and rounded to the grid at the end (ADR 0009). There is no random value in it.

namespace CityGrammar::Detail {

/// A way goes across a Line when its direction lies within about 57 degrees of straight across:
/// when the dot product of the two is above this.
inline constexpr double kAcrossDot = 0.55;

/// How far a way runs on at right angles beyond the land of a Line it crosses, in metres.
inline constexpr double kBeyondPassageM = 14.0;

/// After a Passage, a way goes on in its old direction turned towards straight across, by adding
/// this share of that direction.
inline constexpr double kTurnAfterPassage = 0.8;

/// How far a way goes on from where it starts, in metres.
inline constexpr double kWayReachM = 3600.0;

/// A way that follows a Line turns away from the nearest Passage of that Line when it is nearer
/// than this, in metres.
inline constexpr double kAwayFromPassageM = 700.0;

/// A way that starts less than this from the land of a Line, in metres, and would run more than
/// kTurnToBankAlong times that distance along it before it gets there, turns to it at once.
inline constexpr double kTurnToBankWithinM = 120.0;
inline constexpr double kTurnToBankAlong = 1.3;

/// How far along the Line a way that turns to it at once heads, as shares of how far it starts
/// from the land, the steepest first.
inline constexpr std::array<double, 3> kTurnToBankShares = {0.8, 1.2, 1.7};

/// A way that turns to follow a Line cuts the corner: it reaches the line it follows this far along
/// from the place nearest where it met the land, in metres.
inline constexpr double kFollowCornerM = 22.0;

/// A tolerance (ADR 0009): the points of the line it follows that lie less than this ahead of that
/// corner are left out, in metres.
inline constexpr double kFollowSkipM = 5.0;

/// How often a way meets the land of a Line at most.
inline constexpr int kMostMeetings = 6;

/// A tolerance (ADR 0009): a way doesn't join another one within this of where it starts, in
/// metres, so that ways that start at the same point don't join there.
inline constexpr double kJoinsBeyondStartM = 6.0;

/// A tolerance (ADR 0009): where a way meets another one this near a point of either, in metres,
/// it meets it at that point, so that rounding leaves no sliver.
inline constexpr double kJoinAtPointM = 0.5;

/// A tolerance (ADR 0009): where a way would turn to the Bank at once, or runs on before it follows
/// a Line, it may cross the old edge this near where it starts, in metres, and no nearer.
inline constexpr double kLeavesEdgeM = 0.5;

/// Which way a way follows a Line: the way its land line (Line::mLandLine) runs, or against it.
enum class AlongLine : std::uint8_t {
    Along,
    Against,
};

/// A Passage of a way: where it crosses the land of a Line.
struct WayPassage {
    /// The Line it crosses.
    LineKind mLine = LineKind::River;
    /// The middle of the crossing over the land of the Line.
    GridPoint mMiddle = {};
    /// The direction across, in which the way crosses: at right angles to the land line.
    Direction mAcross = {};

    friend bool operator==(const WayPassage& a, const WayPassage& b) noexcept {
        return a.mLine == b.mLine && a.mMiddle == b.mMiddle && a.mAcross.mEast == b.mAcross.mEast &&
               a.mAcross.mNorth == b.mAcross.mNorth;
    }
};

/// A way that is fixed already, with its Passages. It never changes (ADR 0005).
struct FixedWay {
    /// Its points, at least two, none twice in a row.
    Path mWay = {};
    std::vector<WayPassage> mPassages = {};
};

/// For a Main Street that starts to follow a Line at once, such as the one to the station: the Line
/// it follows after its last point, and which way along it.
struct FollowAtOnce {
    LineKind mLine = LineKind::Railway;
    AlongLine mWay = AlongLine::Along;
};

/// A Main Street to lay out.
struct WayToLay {
    /// The points it has already, at least one, none twice in a row.
    Path mPoints = {};
    /// The direction in which it goes on from its last point.
    Direction mDirection = {};
    /// When it starts to follow a Line at once: which, and which way.
    std::optional<FollowAtOnce> mFollow = std::nullopt;
};

/// A place on the railway within which no new Passage of it may lie.
struct KeepFree {
    GridPoint mPlace = {};
    /// How far from the place no new Passage may lie, in metres.
    double mWithinM = 0.0;
};

/// What LayWaysAtLines works from.
struct WaysRequest {
    /// The width of a Main Street with its pavements, in metres.
    double mMainStreetWidthM = 0.0;
    /// The outline of everything older (OldEdgeOf); empty when there is none.
    Ring mOldEdge = {};
    /// The Main Streets to lay out.
    std::vector<WayToLay> mWays = {};
    /// The ways that are fixed already, which new ways go by.
    std::vector<FixedWay> mFixed = {};
    /// A place on the railway to keep free of new Passages, if there is one.
    std::optional<KeepFree> mKeepFree = std::nullopt;
};

/// Where a way follows a Line.
struct Following {
    LineKind mLine = LineKind::River;
    /// The index of the point of the way from which it follows the Line.
    std::size_t mFromPoint = 0;
    AlongLine mWay = AlongLine::Along;

    friend bool operator==(const Following&, const Following&) = default;
};

/// Which way another one joins: one of WaysRequest::mFixed, or one of WaysRequest::mWays.
struct JoinedWay {
    bool mFixed = false;
    std::size_t mIndex = 0;

    friend bool operator==(const JoinedWay&, const JoinedWay&) = default;
};

/// The way of one Main Street.
struct LaidWay {
    /// Its points: those it had already, then those of its way, none twice in a row.
    Path mWay = {};
    /// Its Passages, in their order along it.
    std::vector<WayPassage> mPassages = {};
    /// The first Line it follows, if it follows one.
    std::optional<Following> mFollows = std::nullopt;
    /// The way it joins, if it joins one: it ends on a point of that way.
    std::optional<JoinedWay> mJoins = std::nullopt;

    friend bool operator==(const LaidWay&, const LaidWay&) = default;
};

/// The ways of the Main Streets of `request` where they meet the river and the railway of `lines`,
/// each if it is there, as the prototype lays them out (`route`, `way` and `follow`). From its last
/// point, each runs on in its direction until it meets the land of a Line (Line::mLand). There:
/// - It goes across if its direction lies within about 57 degrees of straight across, by
///   kAcrossDot, and every other Passage of this Line, fixed or new, lies further than
///   LineValues::mLeastBetweenCrossingsM from where its middle would be, and, on the railway, it
///   would lie at least KeepFree::mWithinM from the place to keep free. It then runs at right
///   angles to the land line over the land and kBeyondPassageM beyond it, and goes on in its old
///   direction turned towards straight across by kTurnAfterPassage. A crossing near a corner of the
///   land line, whose middle lies nearer another segment of it, or one that would come nearer the
///   land line of the other Line than a street beside that Line may, isn't made.
/// - Otherwise it follows the Line, on the side it came from: away from the nearest Passage of the
///   Line if that is nearer than kAwayFromPassageM, else the way its direction points along it. It
///   cuts the corner to the line it follows by kFollowCornerM. The street lies on the edge of the
///   land: at the river, its edge on the water's side lies on the inner edge of the street of the
///   Bank (LineValues::mBankStreetM); at the railway, outside the land.
/// - At the first Line it meets, a way that starts less than kTurnToBankWithinM from the land and
///   would run more than kTurnToBankAlong times that distance along it turns to it at once: it
///   heads for the edge of the land kTurnToBankShares of that distance along, the steepest of them
///   whose way doesn't cross the old edge, and follows the Line from there.
/// - A way that follows one Line and meets the land of the other goes across it at right angles,
///   where the rules for a Passage above allow one, else it ends there. After that Passage it goes
///   on as after any other.
/// - Where it meets another way that has its way already, fixed or laid out before it, it joins
///   that one and ends there, on a point that both hold: on a point of the other within
///   kJoinAtPointM, else on the point where they meet, which a new way then holds too. Not within
///   kJoinsBeyondStartM of where it starts. Its Passages and the Line it follows after that point
///   don't count; a Passage whose Line it is over by then does.
/// - A fixed way takes no new point (ADR 0005), nor does a new one between the points it had
///   already. There, the joining way ends on an end of the segment it meets: on the nearer one, or
///   on the further one where its last segment would otherwise run over the land of a Line, but for
///   the street of the Bank, meet a way before its end, or cross the old edge before it follows a
///   Line. Where neither end will do, it finds no way; nor does it where that segment crosses a
///   Line, unless an end lies right where it meets the way, because it crosses at right angles.
/// - It goes on for kWayReachM from its last point, unless it joins another before or the Line it
///   follows ends, and meets Lines at most kMostMeetings times. A crossing that would reach
///   beyond kWayReachM isn't begun: the way ends on the edge of the land.
/// - A Main Street whose way crosses the old edge again before it follows a Line, beyond
///   kLeavesEdgeM from where it starts, finds no way; so does one that starts to follow a Line
///   that isn't there. It leaves the way it would have joined as it was.
///
/// The Main Streets that meet their first Line most nearly at right angles get their way first,
/// those that meet none before all; equal ones, and those that start to follow a Line at once,
/// which come last, in the order given. Without a river and a railway, every way runs straight on.
///
/// Returns for each Main Street of `request`, in the order given, its way, or std::nullopt when it
/// found none. Preconditions: mMainStreetWidthM is above 0, every way to lay has a point, every
/// fixed way two, and every point lies within kWayReachM plus the reach of the lines (about 13 km)
/// of the grid limit.
[[nodiscard]] std::vector<std::optional<LaidWay>> LayWaysAtLines(const RiverAndRailway& lines,
                                                                 const WaysRequest& request);

} // namespace CityGrammar::Detail
