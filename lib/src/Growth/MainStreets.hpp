#pragma once

#include "Geometry/Grid.hpp"
#include "Growth/Directions.hpp"
#include "Layout/Layout.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

// The Main Streets of a later Phase: those that run on beyond the old edge, and those added where
// the gaps between them are too wide. The sketch is in metres, with doubles, and every point is on
// the grid as soon as it is decided (ADR 0009). Directions are sorted with TurnCounterClockwise,
// never by angles (ADR 0001). Nothing of the Layout changes (ADR 0005). Every random value comes
// from Hash(seed, StreamId::LaterPhase, Phase, LaterRoll, ...).

namespace CityGrammar::Detail {

/// The questions that a later Phase asks Hash, each after the Phase. New ones go at the end.
enum class LaterRoll : std::uint32_t {
    /// How far a Main Street that runs on bends to its left or right, by the older street.
    Bend = 0,
    /// Which neighbour a fork leaves, by the names of the two neighbours of the gap it fills.
    ForkSide = 1,
    /// How far outside the old edge a fork leaves, by the names of the two neighbours of its gap.
    ForkAt = 2,
    /// The direction that the first side of a Phase of some sides is looked for in.
    FirstSide = 3,
    /// How far a point of the edge between two Main Streets moves in or out, by the side and the
    /// point.
    EdgePoint = 4,
    /// How far the tip on a Main Street moves in or out, by the Main Street.
    Tip = 5,
    /// Not a random value, but the name of a fork or a new road, by the names of the two neighbours
    /// of the gap it fills.
    AddedName = 6,
};

/// The widest gap between two neighbouring Main Streets at the reach of the Phase, as the direction
/// that far counter-clockwise of east: about 115 degrees. Its cosine and sine are constants.
inline constexpr Direction kWidestGap = {.mEast = -0.42261826174069944,
                                         .mNorth = 0.9063077870366499};

/// The widest gap that a fork fills, as kWidestGap: about 125 degrees.
inline constexpr Direction kWidestForkGap = {.mEast = -0.5735764363510462,
                                             .mNorth = 0.8191520442889918};

/// The widest gap between the points of two neighbouring Main Streets at the reach, in metres,
/// measured straight.
inline constexpr double kWidestGapM = 760.0;

/// The most Main Streets that a Phase adds.
inline constexpr std::size_t kMostAddedMainStreets = 8;

/// How far outside the old edge a fork leaves its Main Street, in metres along it: from
/// kForkFromM to kForkFromM + kForkSpreadM.
inline constexpr double kForkFromM = 45.0;
inline constexpr double kForkSpreadM = 60.0;

/// How far from the old edge the point where a fork leaves its Main Street lies at least, in
/// metres, where that Main Street runs along the old edge.
inline constexpr double kForkClearM = 25.0;

/// How far apart two forks of the same Main Street with a gap between them leave it, at least, in
/// metres, unless they leave it at the same point.
inline constexpr double kForksApartM = 25.0;

/// How much nearer the Centre than the reach the point where a fork leaves its Main Street lies
/// at least, in metres, so that the fork has turned off it where it crosses the reach.
inline constexpr double kForkWithinReachM = 25.0;

/// How much further from the Centre than the reach a fork heads for the middle of its gap, at
/// least, in metres beyond where it leaves.
inline constexpr double kForkHeadsBeyondM = 180.0;

/// How much of the direction away from the Centre is added to that of a Main Street that runs on,
/// and how much of its left-hand direction, at most, to either side.
inline constexpr double kBendOutwards = 0.5;
inline constexpr double kBendAside = 0.25;

/// How near the old edge an older street has to end, in metres, to end there.
inline constexpr double kEndsAtEdgeM = 12.0;

/// How far from where it starts a Main Street may still cross the old edge, in metres, without
/// entering it again.
inline constexpr double kLeavesOldEdgeM = kEndsAtEdgeM + 1.0;

/// How far from the old edge a fork keeps beyond its first kForkClearM, at least, in metres.
inline constexpr double kForkKeepsOffM = kForkClearM / 2.0;

/// The dot product of the middles of two gaps above which they are one gap, so that one that
/// nothing could fill isn't tried again.
inline constexpr double kSameGapDot = 0.9999;

/// How long the sum of two directions may be at most, east and north added up, for them to count
/// as opposite in MiddleOf.
inline constexpr double kOppositeSum = 1e-12;

/// A whole turn, as TurnCounterClockwise counts it.
inline constexpr double kWholeTurn = 4.0;

/// How near the line of another older Main Street one has to leave the old edge, in metres, for
/// both to count as one road; and how near each other two Main Streets that share a point have to
/// lie at the reach.
inline constexpr double kSameExitM = 2.0;

/// How a Main Street of a later Phase starts.
enum class MainStreetStart : std::uint8_t {
    /// It runs on from an older Main Street where that leaves the old edge.
    GoesOn,
    /// It runs on from an older street that isn't a Main Street and ends at the old edge.
    Lane,
    /// It forks off a neighbour outside the old edge.
    Fork,
    /// It is a new road from the old edge outwards.
    NewRoad,
};

/// A Main Street of a later Phase.
struct LaterMainStreet {
    /// How it starts.
    MainStreetStart mStart = MainStreetStart::NewRoad;
    /// For MainStreetStart::GoesOn and MainStreetStart::Lane, the index in Layout::mStreets of the
    /// older street it goes on from.
    std::optional<std::size_t> mOlder = std::nullopt;
    /// For MainStreetStart::Fork, the index in LaterMainStreets::mStreets of the Main Street it
    /// forks off, which holds its first point.
    std::optional<std::size_t> mForkOf = std::nullopt;
    /// Its way on the grid, at least two points, none twice in a row: from the point where it
    /// starts, on the old edge, at the end of the older street, or where it forks, outwards to
    /// further than any Phase needs.
    Path mWay = {};
    /// How many of the points of mWay after the first are the points of a road through the fields
    /// of the older Main Street mOlder, which it takes over. After them it runs on straight.
    std::size_t mTakenPoints = 0;
    /// Whether it runs straight away from the Centre after mTakenPoints, because its way bent
    /// outwards would have crossed another one.
    bool mStraightOut = false;
    /// The direction from the Centre of the point of mWay at the reach, or of its first point when
    /// that lies further out.
    Direction mAtReach = {};
    /// Whether it is a Main Street of the Centre of a first Phase that grows as a later one
    /// (MainStreetsRequest::mCentreStreets), a MainStreetStart::NewRoad.
    bool mOfCentre = false;
};

/// The Main Streets of a later Phase, and what they were planned from.
struct LaterMainStreets {
    /// The old edge: the outline of all older Districts together, without holes, one ring,
    /// counter-clockwise.
    Ring mOldEdge = {};
    /// The Centre of the Settlement.
    GridPoint mCentre = {};
    /// The width of a Main Street, with its pavements, in metres.
    double mWidthM = 0.0;
    /// About how far from the Centre the Phase will reach, in metres.
    double mReachM = 0.0;
    /// The Main Streets in their order round the Centre: by the directions of their points at the
    /// reach, counter-clockwise from east.
    std::vector<LaterMainStreet> mStreets = {};
    /// How many of them were added for the gaps.
    std::size_t mAdded = 0;
};

/// What PlanMainStreets plans from besides the Layout.
struct MainStreetsRequest {
    /// The seed of the Settlement, which every random value of the Phase starts from.
    std::uint64_t mSeed = 0;
    /// The index of the Phase.
    std::size_t mPhase = 0;
    /// The width of a Main Street, with its pavements, in metres, above 0.
    double mWidthM = 16.0;
    /// About how far from the Centre the Phase will reach, in metres, above 0.
    double mReachM = 300.0;
    /// For a first Phase that grows as a later one, the directions of the Main Streets of its
    /// Centre (Growth/CentreSquare.hpp); empty for a Phase after the first.
    std::vector<Direction> mCentreStreets = {};
};

/// An older street that ends at the old edge without meeting another street there.
struct OlderEnd {
    /// The index of the street in Layout::mStreets.
    std::size_t mStreet = 0;
    /// Where it ends.
    GridPoint mPoint = {};
    /// The direction in which it arrives there.
    Direction mArriving = {};
    /// Its width with the pavements, in metres.
    double mWidthM = 0.0;
};

/// A random value in [0, 1) of a later Phase: Hash(seed, StreamId::LaterPhase, Phase, `roll`, `a`,
/// `b`), `a` and `b` naming the element it is asked for.
[[nodiscard]] double LaterRandom(std::uint64_t seed, std::size_t phase, LaterRoll roll,
                                 std::uint64_t a, std::uint64_t b = 0) noexcept;

/// Where a line crosses an edge of a ring.
struct RingCrossing {
    /// How far along the line, in steps of the vector it was given from its first point.
    double mAlong = 0.0;
    /// The edge of the ring: from its point mEdge to the next.
    std::size_t mEdge = 0;
    /// How far along that edge, from 0 at its first point to 1 at the next.
    double mOnEdge = 0.0;
};

/// Where the line from `from` along the vector (`towardsEastM`, `towardsNorthM`) crosses the edges
/// of `ring`, before and after `from`, by edge. Edges parallel to it don't count.
[[nodiscard]] std::vector<RingCrossing> CrossingsWithRing(const PointM& from, double towardsEastM,
                                                          double towardsNorthM, const Ring& ring);

/// The place on a ring nearest a point.
struct RingPlace {
    /// The edge of the ring: from its point mEdge to the next.
    std::size_t mEdge = 0;
    /// How far along that edge, from 0 at its first point to 1 at the next.
    double mOnEdge = 0.0;
    /// The place.
    PointM mPoint = {};
    /// How far it lies from the point, in metres.
    double mDistanceM = 0.0;
};

/// The place on `ring` nearest `point`, on the first edge of those that are as near. Precondition:
/// `ring` has a point.
[[nodiscard]] RingPlace NearestOnRing(const PointM& point, const Ring& ring);

/// How far along the segment from `from` to `to`, from 0 to 1, it lies `distanceM` from `centre`,
/// where `from` lies nearer and `to` at least that far: the larger root, or 1 when the segment has
/// no length.
[[nodiscard]] double WhereItReaches(const PointM& from, const PointM& to, const PointM& centre,
                                    double distanceM) noexcept;

/// The outer ring of the largest of `areas`, by the area its outer ring encloses, the first of
/// those that are as large. Precondition: `areas` isn't empty.
[[nodiscard]] Ring OuterRingOfLargest(const std::vector<Rings>& areas);

/// The outline of all Districts of `layout` together, without holes: the outer ring of the
/// largest of their areas, counter-clockwise and canonical. Empty when there is no District or
/// Clipper2 fails, which on the grid is our bug.
[[nodiscard]] Ring OldEdgeOf(const Layout& layout);

/// The streets of `layout` that aren't Main Streets and end within kEndsAtEdgeM of `oldEdge`,
/// arriving away from the Centre, at a point that no other street holds: by the street, its first
/// point before its last.
[[nodiscard]] std::vector<OlderEnd> OlderEndsAt(const Layout& layout, const Ring& oldEdge);

/// The direction in the middle of the turn counter-clockwise from `from` to `to`, which may be
/// more than a half turn; the opposite of `from` when they are the same.
[[nodiscard]] Direction MiddleOf(const Direction& from, const Direction& to) noexcept;

/// The farthest distance from `from`, in metres, at which the ray in `direction` crosses `ring`,
/// or 0 when it doesn't.
[[nodiscard]] double RayOutM(const PointM& from, const Direction& direction, const Ring& ring);

/// The Main Streets of a later Phase of `layout`, as the prototype plans them (`prepareOpen`):
/// - Each direction of MainStreetsRequest::mCentreStreets, of a first Phase that grows as a later
///   one, is a new road from the old edge outwards, straight away from the Centre (mOfCentre).
/// - Each older Main Street that leaves the old edge (OldEdgeOf) runs on from the last point where
///   it does, taking the points of its road through the fields beyond. After them it runs on
///   straight, bent outwards: kBendOutwards of the direction away from the Centre is added to its
///   own, and up to kBendAside of its left-hand direction to either side. Two where one leaves
///   within kSameExitM of the other's centre line, but not within kSameExitM of where that one
///   starts, as a fork does on the road it parts from, are one road, as a Main Street of a later
///   Phase and the road through the fields it took over are: the one that runs further on, from
///   the place further along it where one of them leaves. So are two where one starts at the last
///   point of the other, as a Main Street of a later Phase starts at the end of the older one it
///   went on from.
/// - Gaps: where two neighbours are more than kWidestGap or kWidestGapM apart at the reach, the
///   widest gap gets one more, until none is that wide, at most kMostAddedMainStreets: an older
///   street that ends at the old edge (OlderEndsAt) within a quarter of the gap of its middle, the
///   nearest, which runs on as a Main Street bent outwards; else, in a gap under kWidestForkGap, a
///   fork off one of the two neighbours that isn't a fork, picked by chance, kForkFromM to
///   kForkFromM + kForkSpreadM outside the old edge along it; where that lies on the road through
///   the fields that the neighbour takes over, it moves to the nearer of the two ends of its
///   segment that the older street holds, so that the older street holds the point too. It parts
///   at least kForkClearM from the old edge and at least kForkWithinReachM nearer the Centre than
///   the reach, since nearer the reach the fork still lies on its neighbour there. It heads for
///   the middle of the gap at the reach, or kForkHeadsBeyondM beyond where it leaves; else a new
///   road from the old edge outwards, in the middle of the gap. A fork that would part less than
///   kForksApartM from another fork of the same neighbour on the other side of the gap parts where
///   that one does. A Main Street added is kept only when, once the crossings are fixed, it lies
///   in the gap, crosses no other, makes no two others cross and doesn't cross the old edge again;
///   else the next way is tried, and a gap that none fills stays as it is.
/// - Where the way of one, after the points it takes over, would cross another, it runs straight
///   away from the Centre instead, unless it would then lie within kSameExitM at the reach of
///   another one that holds one of its points, as a fork and its neighbour do where they part.
/// Each way reaches at least 4 times the reach plus 600 m from the Centre. A fork and the Main
/// Street it forks off both hold the point where they part. Preconditions: `layout` has a District
/// and every street at least two points, and the values of `request` are above 0.
[[nodiscard]] LaterMainStreets PlanMainStreets(const Layout& layout,
                                               const MainStreetsRequest& request);

} // namespace CityGrammar::Detail
