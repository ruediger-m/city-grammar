#pragma once

#include "Growth/Directions.hpp"
#include "Growth/StreetNet.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

// The street technique `grown_lanes`: lanes that grow from the Main Streets, from the Centre
// outwards, until there is enough street front. The method follows the prototype's `growth` and
// `linkEnds`. The lanes are sketched in metres, with directions as vectors of doubles, and only
// + - * / and square roots (ADR 0001); each is added to the StreetNet only when its centre line,
// rounded to the grid, meets the other streets exactly at points that both hold. Every random
// value comes from LaneRollOf with a GrowthRoll of its own.

namespace CityGrammar::Detail {

/// How far an open end looks for a street or another open end to be linked to, in metres.
inline constexpr double kLinkReachM = 150.0;

/// How far a lane's width changes along the way, at most, as a share of its width: a little less
/// than a third.
inline constexpr double kLaneWidthChange = 0.3;

/// How many segments of a lane keep one width.
inline constexpr std::size_t kSegmentsPerWidth = 3;

/// The deepest a lane can lie: a lane from a Main Street has depth 1, one from that lane 2.
inline constexpr std::uint32_t kDeepestLane = 4;

/// What the lanes of a District Kind are like, from its `streets` in the Rule File.
struct LaneSettings {
    /// `lane`: the width of a lane with its pavements, in metres, above 0.
    double mWidthM = 9.0;
    /// `junctions`: how far apart lanes leave a street, in metres, above 0.
    double mJunctionsM = 55.0;
    /// `follow_centre` as a share: how strongly each step of a lane is pulled towards the direction
    /// round the Centre or away from it, from 0 to 1.
    double mFollowCentre = 0.0;
    /// `dead_ends` as a share: how many of the lanes that reach the fields may end there, from 0
    /// to 1.
    double mDeadEnds = 0.0;
    /// The street front at which the lanes stop, in metres.
    double mTargetFrontM = 0.0;
};

/// Where the lanes may grow.
struct LaneArea {
    /// The Centre, in metres.
    PointM mCentre = {};
    /// Whether a point in metres lies where lanes may go: beyond it lie the fields.
    std::function<bool(const PointM&)> mInside = {};
    /// The rings, in metres, that lanes keep out of by mKeepOutM, such as a churchyard.
    std::vector<std::vector<PointM>> mKeepOut = {};
    /// How far lanes keep out of mKeepOut, in metres.
    double mKeepOutM = 0.0;
};

/// Grows lanes into `net`, from the built part of every Way that grows lanes, with every random
/// value from `seed` and Phase `phase`:
/// - Junctions lie along each street about `junctions` apart, on both sides, and are tried from
///   the Centre outwards, with a little chance mixed in. A junction near the start or the end of
///   another lane is left out, and so is one outside the area or kDeepestLane deep.
/// - A lane leaves its street at about a right angle, in steps of 13 to 20 m, each of which bends
///   a little and is pulled by `follow_centre` towards the direction round the Centre or away
///   from it, whichever lies nearest. It joins a street that it crosses or comes near ahead of it,
///   unless that is a road through the fields. It is dropped when a step, the one to the join
///   included, comes within mKeepOutM of mKeepOut, when it runs too close beside another street,
///   joins its own street too soon, stays short, or leaves too little room for Lots beside it. The
///   join itself may lie that near, because the street it joins may border mKeepOut. Five
///   directions are tried for each junction.
/// - A lane that reaches the fields ends there, by the chance `dead_ends`, as an open end. Every
///   other one is linked within kLinkReachM to the nearest open end or point on a street that it
///   can reach without crossing another street, or else dropped.
/// - Each lane's width changes by up to kLaneWidthChange every kSegmentsPerWidth segments.
/// - The lanes stop when the street front (StreetNet::FrontM) reaches `mTargetFrontM`: the last
///   lane is added only when it brings the front closer to it.
/// Returns how many lanes it added. Preconditions: `settings` has values in their ranges, and
/// `area` has mInside.
std::size_t GrowLanes(StreetNet& net, const LaneSettings& settings, const LaneArea& area,
                      std::uint64_t seed, std::size_t phase);

} // namespace CityGrammar::Detail
