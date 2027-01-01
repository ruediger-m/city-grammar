#include "Growth/GrownLanes.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Predicates.hpp"
#include "Growth/CentreForms.hpp"
#include "Growth/Directions.hpp"
#include "Growth/StreetNet.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The numbers of the prototype. Junctions: where the first lies, as shares of `junctions`, how far
// each next one lies, how far a junction is shifted, and how far from a street's end the last one
// stays, in metres.
constexpr double kFirstJunctionLeast = 0.45;
constexpr double kFirstJunctionSpread = 0.5;
constexpr double kNextJunctionLeast = 0.75;
constexpr double kNextJunctionSpread = 0.6;
constexpr double kJunctionShift = 0.5;
constexpr double kJunctionFromEndM = 12.0;
// How a junction's priority grows: with a chance up to so many metres, and with each lane of
// depth.
constexpr double kPriorityChanceM = 40.0;
constexpr double kPriorityPerDepthM = 15.0;
// How far apart streets keep, as a share of `junctions`: the prototype's 66 m for 55 m.
constexpr double kGapPerJunction = 1.2;
// Shares of that gap: how near the start or the end of a lane a junction may lie, how near beside
// another street a lane may run, how long a lane is at least, and how near a link may pass another
// street.
constexpr double kNodeGapShare = 0.45;
constexpr double kCloseGapShare = 0.62;
constexpr double kShortestShare = 0.8;
constexpr double kLinkGapShare = 0.55;
// How far a lane snaps to a street ahead of it, as a share of `junctions`.
constexpr double kSnapPerJunction = 0.5;
// The tries for each junction, the steps of a lane, and how long each step is.
constexpr std::size_t kAttempts = 5;
constexpr std::size_t kSteps = 14;
constexpr double kStepLeastM = 13.0;
constexpr double kStepSpreadM = 7.0;
// How a lane turns where it leaves its street, more with each attempt, and at each step.
constexpr double kLeaveTurn = 0.5;
constexpr double kLeaveTurnPerAttempt = 0.35;
constexpr double kBendKept = 0.5;
constexpr double kBend = 0.42;
// How far a crossing ahead may lie beyond the step, as a share of it.
constexpr double kCrossingAhead = 1.02;
// A lane joins a street only at an angle whose cosine is below this, and at least so far from its
// last point, in metres.
constexpr double kJoinCosine = 0.8;
constexpr double kJoinFromLastM = 5.0;
// A street runs beside a lane when the cosine of their angle is above this.
constexpr double kBesideCosine = 0.6;
// The room beside a lane: where along it it is looked for, and the cosine above which a street
// lies beside it.
constexpr std::array<double, 3> kRoomAt = {0.35, 0.5, 0.65};
constexpr double kRoomCosine = 0.55;
// The steps from its own street in which a lane may still run close beside it.
constexpr std::size_t kOwnStreetSteps = 3;
// How long a lane that joins its own street is at least, as a share of `junctions`.
constexpr double kOwnStreetShare = 2.0;
// Where along a step a lane is checked against the land it keeps out of. The end of a step that
// joins a street is left out: the street may border that land, as those round a market square do.
constexpr std::array<double, 4> kKeepOutAt = {0.25, 0.5, 0.75, 1.0};
constexpr std::array<double, 3> kKeepOutAtBeforeJoin = {0.25, 0.5, 0.75};
// How much farther than asked from the box round that land a point lies that is surely far from it.
constexpr double kSurelyFarM = 1.0;
// The width of a lane: how its walk keeps the last change and adds a new one.
constexpr double kWidthKept = 0.5;
constexpr double kWidthWalk = 0.35;
// Links: how near a goal may lie, in metres, how much nearer an open end counts, how far back
// and how far along a street a link may turn, how far it bows outwards, how long each piece is,
// where along it it keeps room, and how far it keeps out of the land lanes keep out of.
constexpr double kLinkNearestM = 32.0;
constexpr double kOpenEndBonusM = 25.0;
constexpr double kLinkBackCosine = -0.35;
constexpr double kLinkAlongCosine = 0.75;
constexpr double kLinkBowLeast = 0.1;
constexpr double kLinkBowSpread = 0.12;
constexpr double kLinkStepM = 17.0;
constexpr std::array<double, 3> kLinkRoomAt = {0.3, 0.5, 0.7};
constexpr double kLinkRoomShare = 0.27;
constexpr double kLinkKeepOutM = 7.0;
// Where a link goal lies along a street segment.
constexpr std::array<double, 2> kLinkGoalsAlong = {0.25, 0.75};
// The most lanes, so that the work stays bounded.
constexpr std::size_t kMostLanes = 600;
// The size of a cell of the index of segments, in metres.
constexpr double kCellM = 32.0;

double CrossOf(const PointM& a, const PointM& b) {
    return (a.mEastM * b.mNorthM) - (a.mNorthM * b.mEastM);
}

PointM Minus(const PointM& a, const PointM& b) {
    return {.mEastM = a.mEastM - b.mEastM, .mNorthM = a.mNorthM - b.mNorthM};
}

PointM Mix(const PointM& a, const PointM& b, double share) {
    return {.mEastM = a.mEastM + ((b.mEastM - a.mEastM) * share),
            .mNorthM = a.mNorthM + ((b.mNorthM - a.mNorthM) * share)};
}

double LengthM(std::span<const PointM> points) {
    double lengthM = 0.0;
    for (std::size_t i = 1; i < points.size(); ++i) {
        lengthM += DistanceBetweenM(points[i - 1], points[i]);
    }
    return lengthM;
}

// A point `alongM` along a line, its direction there, and the segment it lies on.
struct PointAlong {
    PointM mPoint = {};
    Direction mDirection = {};
    std::size_t mSegment = 0;
};

PointAlong Along(std::span<const PointM> line, double alongM) {
    double soFarM = 0.0;
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        const double lengthM = DistanceBetweenM(line[i], line[i + 1]);
        if (alongM <= soFarM + lengthM || i + 2 == line.size()) {
            const double share =
                lengthM > 0.0 ? std::clamp((alongM - soFarM) / lengthM, 0.0, 1.0) : 0.0;
            return {.mPoint = Mix(line[i], line[i + 1], share),
                    .mDirection = DirectionFrom(line[i], line[i + 1]),
                    .mSegment = i};
        }
        soFarM += lengthM;
    }
    return {.mPoint = line.front()};
}

// Whether `point` lies inside the ring `ring`, by the crossings of a ray to the east.
bool InsideRing(std::span<const PointM> ring, const PointM& point) {
    bool inside = false;
    for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
        const PointM& a = ring[i];
        const PointM& b = ring[j];
        if ((a.mNorthM > point.mNorthM) != (b.mNorthM > point.mNorthM)) {
            const double east = a.mEastM + ((point.mNorthM - a.mNorthM) * (b.mEastM - a.mEastM) /
                                            (b.mNorthM - a.mNorthM));
            if (point.mEastM < east) {
                inside = !inside;
            }
        }
    }
    return inside;
}

// Whether `point` lies inside `ring` or nearer its edge than `distanceM`.
bool NearRing(std::span<const PointM> ring, const PointM& point, double distanceM) {
    if (InsideRing(ring, point)) {
        return true;
    }
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const PointM& a = ring[i];
        const PointM& b = ring[(i + 1) % ring.size()];
        if (DistanceBetweenM(NearestOnSegment(point, a, b), point) < distanceM) {
            return true;
        }
    }
    return false;
}

// A ring that lanes keep out of, and the box round it, in metres.
struct KeepOutRing {
    explicit KeepOutRing(std::span<const PointM> ring) : mRing(ring) {
        for (const PointM& point : ring) {
            mWestM = std::min(mWestM, point.mEastM);
            mSouthM = std::min(mSouthM, point.mNorthM);
            mEastM = std::max(mEastM, point.mEastM);
            mNorthM = std::max(mNorthM, point.mNorthM);
        }
    }

    // Whether `point` lies so far outside the box that it is surely not nearer the ring than
    // `distanceM`, whatever the rounding of the distance.
    [[nodiscard]] bool FarFrom(const PointM& point, double distanceM) const noexcept {
        const double farM = distanceM + kSurelyFarM;
        return point.mEastM < mWestM - farM || point.mEastM > mEastM + farM ||
               point.mNorthM < mSouthM - farM || point.mNorthM > mNorthM + farM;
    }

    std::span<const PointM> mRing;
    double mWestM = std::numeric_limits<double>::max();
    double mSouthM = std::numeric_limits<double>::max();
    double mEastM = std::numeric_limits<double>::lowest();
    double mNorthM = std::numeric_limits<double>::lowest();
};

// A segment of a Way, in metres.
struct SegmentM {
    PointM mFrom = {};
    PointM mTo = {};
    Direction mDirection = {};
    std::size_t mWay = 0;
    std::size_t mIndex = 0;
    bool mInFields = false;
};

// The segments of a net, with an index of square cells to find those near a place quickly.
class Segments {
public:
    explicit Segments(const StreetNet& net) {
        const std::vector<Way>& ways = net.Ways();
        for (std::size_t way = 0; way < ways.size(); ++way) {
            const Path& line = ways[way].mLine;
            for (std::size_t i = 0; i + 1 < line.size(); ++i) {
                const PointM from = ToMetres(line[i]);
                const PointM to = ToMetres(line[i + 1]);
                mSegments.push_back({.mFrom = from,
                                     .mTo = to,
                                     .mDirection = DirectionFrom(from, to),
                                     .mWay = way,
                                     .mIndex = i,
                                     .mInFields = i >= ways[way].mBuiltSegments});
            }
        }
        for (const SegmentM& segment : mSegments) {
            mWestM = std::min({mWestM, segment.mFrom.mEastM, segment.mTo.mEastM});
            mSouthM = std::min({mSouthM, segment.mFrom.mNorthM, segment.mTo.mNorthM});
            mEastM = std::max({mEastM, segment.mFrom.mEastM, segment.mTo.mEastM});
            mNorthM = std::max({mNorthM, segment.mFrom.mNorthM, segment.mTo.mNorthM});
        }
        mColumns = CellOf(mEastM, mWestM) + 1;
        mRows = CellOf(mNorthM, mSouthM) + 1;
        mCells.resize(mColumns * mRows);
        for (std::size_t index = 0; index < mSegments.size(); ++index) {
            const SegmentM& segment = mSegments[index];
            ForCells(segment.mFrom, segment.mTo, 0.0,
                     [&](std::size_t cell) { mCells[cell].push_back(index); });
        }
    }

    [[nodiscard]] const std::vector<SegmentM>& All() const noexcept { return mSegments; }

    // The indices of the segments that may lie within `distanceM` of the segment from `a` to `b`,
    // in ascending order.
    [[nodiscard]] std::vector<std::size_t> Near(const PointM& a, const PointM& b,
                                                double distanceM) const {
        std::vector<std::size_t> found;
        ForCells(a, b, distanceM, [&](std::size_t cell) {
            found.insert(found.end(), mCells[cell].begin(), mCells[cell].end());
        });
        std::ranges::sort(found);
        const auto [repeated, end] = std::ranges::unique(found);
        found.erase(repeated, end);
        return found;
    }

private:
    [[nodiscard]] std::size_t CellOf(double valueM, double lowestM) const {
        return static_cast<std::size_t>(std::floor((valueM - lowestM) / kCellM));
    }

    template <class Visit>
    void ForCells(const PointM& a, const PointM& b, double distanceM, const Visit& visit) const {
        if (mSegments.empty()) {
            return;
        }
        const double west = std::max(std::min(a.mEastM, b.mEastM) - distanceM, mWestM);
        const double east = std::min(std::max(a.mEastM, b.mEastM) + distanceM, mEastM);
        const double south = std::max(std::min(a.mNorthM, b.mNorthM) - distanceM, mSouthM);
        const double north = std::min(std::max(a.mNorthM, b.mNorthM) + distanceM, mNorthM);
        if (west > east || south > north) {
            return;
        }
        for (std::size_t row = CellOf(south, mSouthM); row <= CellOf(north, mSouthM); ++row) {
            for (std::size_t column = CellOf(west, mWestM); column <= CellOf(east, mWestM);
                 ++column) {
                visit((row * mColumns) + column);
            }
        }
    }

    std::vector<SegmentM> mSegments;
    double mWestM = std::numeric_limits<double>::max();
    double mSouthM = std::numeric_limits<double>::max();
    double mEastM = std::numeric_limits<double>::lowest();
    double mNorthM = std::numeric_limits<double>::lowest();
    std::size_t mColumns = 0;
    std::size_t mRows = 0;
    std::vector<std::vector<std::size_t>> mCells;
};

// A junction where a lane may leave a street.
struct Junction {
    std::size_t mWay = 0;
    std::size_t mIndex = 0;
    std::size_t mSide = 0;
    double mAlongM = 0.0;
    double mPriority = 0.0;
    std::uint32_t mDepth = 0;
};

// Where a lane ends against the net.
struct LaneEnd {
    PointM mPoint = {};
    std::size_t mWay = 0;
    std::size_t mSegment = 0;
};

class LaneGrower {
public:
    LaneGrower(StreetNet& net, const LaneSettings& settings, const LaneArea& area,
               std::uint64_t seed, std::size_t phase)
        : mNet(net), mSettings(settings), mArea(area), mSeed(seed), mPhase(phase),
          mGapM(settings.mJunctionsM * kGapPerJunction), mSegments(net), mFrontM(net.FrontM()),
          mKeepOut(area.mKeepOut.begin(), area.mKeepOut.end()) {}

    std::size_t Grow() {
        for (std::size_t way = 0; way < mNet.Ways().size(); ++way) {
            const Way& street = mNet.Ways()[way];
            if (street.mGrowsLanes) {
                mNodes.push_back(ToMetres(street.mLine.front()));
                AddJunctions(way);
            }
        }
        while (!mJunctions.empty() && !mFull && mFrontM < mSettings.mTargetFrontM &&
               mMade < kMostLanes) {
            const auto next =
                std::ranges::min_element(mJunctions, [](const Junction& a, const Junction& b) {
                    if (a.mPriority != b.mPriority) {
                        return a.mPriority < b.mPriority;
                    }
                    if (a.mWay != b.mWay) {
                        return a.mWay < b.mWay;
                    }
                    if (a.mIndex != b.mIndex) {
                        return a.mIndex < b.mIndex;
                    }
                    return a.mSide < b.mSide;
                });
            const Junction junction = *next;
            mJunctions.erase(next);
            if (junction.mDepth > kDeepestLane) {
                continue;
            }
            const std::vector<PointM> line = BuiltLine(junction.mWay);
            const double lengthM = LengthM(line);
            const PointAlong at =
                Along(line, std::clamp(junction.mAlongM, kJoinFromLastM, lengthM - kJoinFromLastM));
            if (!mArea.mInside(at.mPoint) || std::ranges::any_of(mNodes, [&](const PointM& node) {
                    return DistanceBetweenM(node, at.mPoint) < mGapM * kNodeGapShare;
                })) {
                continue;
            }
            for (std::size_t attempt = 0; attempt < kAttempts && !mFull; ++attempt) {
                if (TryLane(junction, at, attempt)) {
                    break;
                }
            }
        }
        return mMade;
    }

private:
    [[nodiscard]] double Roll(GrowthRoll roll, const LaneKey& key) const {
        return LaneRollOf(mSeed, mPhase, roll, key);
    }

    // The built part of Way `way`, in metres.
    [[nodiscard]] std::vector<PointM> BuiltLine(std::size_t way) const {
        const Way& street = mNet.Ways()[way];
        std::vector<PointM> line;
        for (std::size_t i = 0; i <= street.mBuiltSegments; ++i) {
            line.push_back(ToMetres(street.mLine[i]));
        }
        return line;
    }

    void AddJunctions(std::size_t way) {
        const std::vector<PointM> line = BuiltLine(way);
        const double lengthM = LengthM(line);
        const double junctionsM = mSettings.mJunctionsM;
        const std::uint32_t depth = mNet.Ways()[way].mDepth;
        double alongM =
            junctionsM * (kFirstJunctionLeast +
                          (kFirstJunctionSpread * Roll(GrowthRoll::FirstJunction, {way, 0, 0, 0})));
        for (std::size_t index = 0; alongM < lengthM - kJunctionFromEndM; ++index) {
            const PointM point = Along(line, alongM).mPoint;
            for (std::size_t side = 0; side < 2; ++side) {
                const double shiftM =
                    (Roll(GrowthRoll::JunctionShift, {way, index, side, 0}) - 0.5) * junctionsM *
                    kJunctionShift;
                const double priority =
                    DistanceBetweenM(point, mArea.mCentre) +
                    (kPriorityChanceM * Roll(GrowthRoll::JunctionPriority, {way, index, side, 0})) +
                    (kPriorityPerDepthM * static_cast<double>(depth));
                mJunctions.push_back({.mWay = way,
                                      .mIndex = index,
                                      .mSide = side,
                                      .mAlongM = alongM + shiftM,
                                      .mPriority = priority,
                                      .mDepth = depth + 1});
            }
            alongM += junctionsM *
                      (kNextJunctionLeast +
                       (kNextJunctionSpread * Roll(GrowthRoll::NextJunction, {way, index, 0, 0})));
        }
    }

    // Whether the step from `from` to `to` comes nearer than `distanceM` to the land that lanes
    // keep out of, at one of the shares `at` of it.
    [[nodiscard]] bool Blocked(const PointM& from, const PointM& to, double distanceM,
                               std::span<const double> at) const {
        for (const double share : at) {
            const PointM point = Mix(from, to, share);
            for (const KeepOutRing& ring : mKeepOut) {
                if (!ring.FarFrom(point, distanceM) && NearRing(ring.mRing, point, distanceM)) {
                    return true;
                }
            }
        }
        return false;
    }

    // Whether a street runs beside the lane at `point`, heading `direction`, nearer than
    // `distanceM`; segments of Way `own` don't count when `skipOwn` is set.
    [[nodiscard]] bool StreetBeside(const PointM& point, const Direction& direction,
                                    double distanceM, double cosine, std::size_t own,
                                    bool skipOwn) const {
        for (const std::size_t index : mSegments.Near(point, point, distanceM)) {
            const SegmentM& segment = mSegments.All()[index];
            if (segment.mInFields || (skipOwn && segment.mWay == own)) {
                continue;
            }
            if (DistanceBetweenM(NearestOnSegment(point, segment.mFrom, segment.mTo), point) <
                    distanceM &&
                std::abs(Dot(segment.mDirection, direction)) > cosine) {
                return true;
            }
        }
        return false;
    }

    // The street the step from `from` to `to` crosses first, decided exactly on the grid, or comes
    // nearest ahead within the snap; none when there is none. The first step ignores the street it
    // leaves.
    [[nodiscard]] std::optional<std::pair<PointM, std::size_t>>
    StreetAhead(const PointM& from, const PointM& to, const Direction& heading,
                std::optional<std::size_t> ignore) const {
        const double snapM = mSettings.mJunctionsM * kSnapPerJunction;
        const std::vector<std::size_t> near = mSegments.Near(from, to, snapM);
        std::optional<std::pair<PointM, std::size_t>> join;
        double nearestShare = 0.0;
        const PointM step = Minus(to, from);
        const GridPoint start = ToGrid(from);
        const GridPoint ahead = ToGrid(Mix(from, to, kCrossingAhead));
        for (const std::size_t index : near) {
            const SegmentM& segment = mSegments.All()[index];
            if (ignore.has_value() && segment.mWay == *ignore) {
                continue;
            }
            const SegmentIntersection meet =
                IntersectSegments(start, ahead, ToGrid(segment.mFrom), ToGrid(segment.mTo));
            if (meet.mContact == SegmentContact::None || meet.mPoint == start) {
                continue;
            }
            // How far along the step and the segment they cross, only to place the point. Parallel:
            // a crossing ahead needs an angle, and the snap below finds a street beside.
            const PointM along = Minus(segment.mTo, segment.mFrom);
            const double denominator = CrossOf(step, along);
            if (denominator == 0.0) {
                continue;
            }
            const PointM offset = Minus(segment.mFrom, from);
            const double share = CrossOf(offset, along) / denominator;
            const double onSegment = std::clamp(CrossOf(offset, step) / denominator, 0.0, 1.0);
            if (!join.has_value() || share < nearestShare) {
                join = std::pair{Mix(segment.mFrom, segment.mTo, onSegment), index};
                nearestShare = share;
            }
        }
        if (join.has_value()) {
            return join;
        }
        double nearestM = snapM;
        for (const std::size_t index : near) {
            const SegmentM& segment = mSegments.All()[index];
            if (ignore.has_value() && segment.mWay == *ignore) {
                continue;
            }
            const PointM nearest = NearestOnSegment(to, segment.mFrom, segment.mTo);
            const double distanceM = DistanceBetweenM(nearest, to);
            const PointM towards = Minus(nearest, from);
            if (distanceM < nearestM &&
                (towards.mEastM * heading.mEast) + (towards.mNorthM * heading.mNorth) > 0.0) {
                nearestM = distanceM;
                join = std::pair{nearest, index};
            }
        }
        return join;
    }

    // The direction of a step pulled towards the direction round the Centre, or away from it,
    // that lies nearest it, by `follow_centre`.
    [[nodiscard]] Direction FollowCentre(const PointM& from, const Direction& heading) const {
        if (!(mSettings.mFollowCentre > 0.0)) {
            return heading;
        }
        const Direction out = DirectionFrom(mArea.mCentre, from);
        const std::array<Direction, 4> guides = {out, LeftOf(out), Opposite(out),
                                                 Opposite(LeftOf(out))};
        Direction guide = guides[0];
        for (const Direction& candidate : guides) {
            if (Dot(candidate, heading) > Dot(guide, heading)) {
                guide = candidate;
            }
        }
        return Normalised(heading.mEast + (guide.mEast * mSettings.mFollowCentre),
                          heading.mNorth + (guide.mNorth * mSettings.mFollowCentre));
    }

    // The half width of each segment of a lane of `segments` segments that will be Way `way`.
    [[nodiscard]] std::vector<std::int64_t> HalfWidths(std::size_t way,
                                                       std::size_t segments) const {
        std::vector<std::int64_t> halfWidthsGu;
        double walk = 0.0;
        std::int64_t halfWidthGu = 0;
        for (std::size_t segment = 0; segment < segments; ++segment) {
            if (segment % kSegmentsPerWidth == 0) {
                const std::size_t piece = segment / kSegmentsPerWidth;
                walk = (walk * kWidthKept) +
                       ((Roll(GrowthRoll::LaneWidth, {way, piece, 0, 0}) - 0.5) * kWidthWalk);
                const double factor =
                    std::clamp(1.0 + walk, 1.0 - kLaneWidthChange, 1.0 + kLaneWidthChange);
                halfWidthGu = MetresToGu(mSettings.mWidthM * factor / 2.0);
            }
            halfWidthsGu.push_back(halfWidthGu);
        }
        return halfWidthsGu;
    }

    // Whether a lane of `lengthM` is worth adding: it is, unless the street front is full; then
    // only when it brings the front closer to the target, after which the lanes stop.
    [[nodiscard]] bool Fits(double lengthM) {
        const double addedM = 2.0 * lengthM;
        if (mFrontM + addedM <= mSettings.mTargetFrontM) {
            return true;
        }
        mFull = true;
        return mFrontM + addedM - mSettings.mTargetFrontM < mSettings.mTargetFrontM - mFrontM;
    }

    // Adds the lane of `points` from `start` on Way `from` to `end`, if any, as Way of depth
    // `depth`. False when the net refuses it.
    bool Add(std::span<const PointM> points, const LaneEnd& start, std::optional<LaneEnd> end,
             std::uint32_t depth, bool openEnd) {
        Path line;
        for (const PointM& point : points) {
            const GridPoint onGrid = ToGrid(point);
            if (line.empty() || line.back() != onGrid) {
                line.push_back(onGrid);
            }
        }
        if (line.size() < 2) {
            return false;
        }
        const std::size_t index = mNet.Ways().size();
        const std::size_t segments = line.size() - 1;
        std::vector<Joint> joints = {
            {.mWay = start.mWay, .mSegment = start.mSegment, .mPoint = line.front()}};
        if (end.has_value()) {
            joints.push_back({.mWay = end->mWay, .mSegment = end->mSegment, .mPoint = line.back()});
        }
        Way way{.mLine = std::move(line),
                .mHalfWidthGuOfEachSegment = HalfWidths(index, segments),
                .mBuiltSegments = segments,
                .mFrontSides = 2,
                .mIsMainStreet = false,
                .mGrowsLanes = true,
                .mDepth = depth,
                .mOpenEnd = openEnd};
        if (!mNet.TryAdd(std::move(way), joints)) {
            return false;
        }
        const Way& added = mNet.Ways().back();
        mFrontM = mNet.FrontM();
        ++mMade;
        mSegments = Segments(mNet);
        mNodes.push_back(ToMetres(added.mLine.front()));
        mNodes.push_back(ToMetres(added.mLine.back()));
        AddJunctions(index);
        return true;
    }

    // Links the lane of `points`, which ends in the fields heading `heading`, to the nearest open
    // end or point on a street it can reach, and adds it. False when none works.
    bool Link(std::span<const PointM> points, const Direction& heading, const LaneEnd& start,
              std::uint32_t depth) {
        struct Goal {
            PointM mPoint = {};
            double mRankM = 0.0;
            double mDistanceM = 0.0;
            std::optional<Direction> mAlong = std::nullopt;
            LaneEnd mEnd = {};
            bool mOpenEnd = false;
        };
        const PointM& from = points.back();
        std::vector<Goal> goals;
        const auto offer = [&](Goal goal) {
            goal.mDistanceM = DistanceBetweenM(from, goal.mPoint);
            if (goal.mDistanceM > kLinkNearestM && goal.mDistanceM < kLinkReachM) {
                goals.push_back(goal);
            }
        };
        const std::vector<Way>& ways = mNet.Ways();
        for (std::size_t way = 0; way < ways.size(); ++way) {
            if (ways[way].mOpenEnd) {
                const PointM end = ToMetres(ways[way].mLine.back());
                offer({.mPoint = end,
                       .mRankM = DistanceBetweenM(from, end) - kOpenEndBonusM,
                       .mEnd = {.mPoint = end, .mWay = way, .mSegment = ways[way].mLine.size() - 2},
                       .mOpenEnd = true});
            }
        }
        for (const SegmentM& segment : mSegments.All()) {
            if (segment.mInFields) {
                continue;
            }
            for (const double share : kLinkGoalsAlong) {
                const PointM point = Mix(segment.mFrom, segment.mTo, share);
                offer(
                    {.mPoint = point,
                     .mRankM = DistanceBetweenM(from, point),
                     .mAlong = segment.mDirection,
                     .mEnd = {.mPoint = point, .mWay = segment.mWay, .mSegment = segment.mIndex}});
            }
        }
        std::ranges::stable_sort(goals,
                                 [](const Goal& a, const Goal& b) { return a.mRankM < b.mRankM; });
        const double bowShare =
            kLinkBowLeast +
            (kLinkBowSpread * Roll(GrowthRoll::LinkBow, {mNet.Ways().size(), 0, 0, 0}));
        for (const Goal& goal : goals) {
            const Direction toGoal = DirectionFrom(from, goal.mPoint);
            if (Dot(toGoal, heading) < kLinkBackCosine ||
                (goal.mAlong.has_value() &&
                 std::abs(Dot(toGoal, *goal.mAlong)) > kLinkAlongCosine)) {
                continue;
            }
            const Direction away = DirectionFrom(mArea.mCentre, Mix(from, goal.mPoint, 0.5));
            const double bowM = goal.mDistanceM * bowShare;
            const auto pointAt = [&](double share) {
                return Moved(Mix(from, goal.mPoint, share), away,
                             4.0 * share * (1.0 - share) * bowM);
            };
            const double roomM = std::min(mGapM * kLinkGapShare, goal.mDistanceM * kLinkRoomShare);
            const bool room = std::ranges::all_of(kLinkRoomAt, [&](double share) {
                const PointM point = pointAt(share);
                for (const std::size_t index : mSegments.Near(point, point, roomM)) {
                    const SegmentM& segment = mSegments.All()[index];
                    if (DistanceBetweenM(NearestOnSegment(point, segment.mFrom, segment.mTo),
                                         point) < roomM) {
                        return false;
                    }
                }
                return true;
            });
            if (!room) {
                continue;
            }
            const auto steps = std::max<std::size_t>(
                2, static_cast<std::size_t>(std::round(goal.mDistanceM / kLinkStepM)));
            std::vector<PointM> lane(points.begin(), points.end());
            bool keptOut = true;
            for (std::size_t step = 1; step <= steps; ++step) {
                const PointM point =
                    step == steps ? goal.mPoint
                                  : pointAt(static_cast<double>(step) / static_cast<double>(steps));
                if (Blocked(lane.back(), point, kLinkKeepOutM, kKeepOutAt)) {
                    keptOut = false;
                    break;
                }
                lane.push_back(point);
            }
            if (!keptOut) {
                continue;
            }
            if (!Fits(LengthM(lane))) {
                return false;
            }
            if (Add(lane, start, goal.mEnd, depth, false)) {
                if (goal.mOpenEnd) {
                    mNet.CloseEnd(goal.mEnd.mWay);
                }
                return true;
            }
            if (mFull) {
                return false;
            }
        }
        return false;
    }

    bool TryLane(const Junction& junction, const PointAlong& at, std::size_t attempt) {
        const std::size_t sideKey = (junction.mIndex * 2) + junction.mSide;
        const LaneKey key = {junction.mWay, sideKey, attempt, 0};
        Direction heading =
            junction.mSide == 0 ? LeftOf(at.mDirection) : Opposite(LeftOf(at.mDirection));
        heading =
            Turn(heading, (Roll(GrowthRoll::LaneDirection, key) - 0.5) *
                              (kLeaveTurn + (kLeaveTurnPerAttempt * static_cast<double>(attempt))));
        std::vector<PointM> points = {at.mPoint};
        std::optional<LaneEnd> end;
        bool ok = false;
        bool inFields = false;
        double bend = 0.0;
        const double closeM = mGapM * kCloseGapShare;
        for (std::size_t step = 0; step < kSteps; ++step) {
            const LaneKey stepKey = {junction.mWay, sideKey, attempt, step};
            const double lengthM =
                kStepLeastM + (kStepSpreadM * Roll(GrowthRoll::LaneStep, stepKey));
            const PointM from = points.back();
            bend = (bend * kBendKept) + ((Roll(GrowthRoll::LaneBend, stepKey) - 0.5) * kBend);
            const Direction direction = FollowCentre(from, Turn(heading, bend));
            const PointM to = Moved(from, direction, lengthM);
            const std::optional<std::pair<PointM, std::size_t>> join =
                StreetAhead(from, to, direction,
                            step == 0 ? std::optional<std::size_t>(junction.mWay) : std::nullopt);
            // The step to a join keeps out of that land too (#303), except for its end.
            if (join.has_value() ? Blocked(from, join->first, mArea.mKeepOutM, kKeepOutAtBeforeJoin)
                                 : Blocked(from, to, mArea.mKeepOutM, kKeepOutAt)) {
                break;
            }
            if (join.has_value()) {
                const SegmentM& segment = mSegments.All()[join->second];
                if (!segment.mInFields &&
                    std::abs(Dot(DirectionFrom(from, join->first), segment.mDirection)) <
                        kJoinCosine &&
                    DistanceBetweenM(from, join->first) > kJoinFromLastM) {
                    points.push_back(join->first);
                    end = LaneEnd{
                        .mPoint = join->first, .mWay = segment.mWay, .mSegment = segment.mIndex};
                    ok = !(segment.mWay == junction.mWay &&
                           LengthM(points) < mSettings.mJunctionsM * kOwnStreetShare);
                }
                break;
            }
            if (step > 0 && StreetBeside(to, direction, closeM, kBesideCosine, junction.mWay,
                                         step < kOwnStreetSteps)) {
                break;
            }
            if (!mArea.mInside(to)) {
                ok = points.size() > 2;
                inFields = true;
                break;
            }
            points.push_back(to);
            heading = direction;
        }
        if (!ok || LengthM(points) < mGapM * kShortestShare) {
            return false;
        }
        // Both sides need room for Lots.
        const double lengthM = LengthM(points);
        for (const double share : kRoomAt) {
            const PointAlong middle = Along(points, lengthM * share);
            if (StreetBeside(middle.mPoint, middle.mDirection, closeM, kRoomCosine, 0, false)) {
                return false;
            }
        }
        const LaneEnd start{.mPoint = at.mPoint, .mWay = junction.mWay, .mSegment = at.mSegment};
        if (inFields) {
            if (Roll(GrowthRoll::LaneDeadEnd, key) < mSettings.mDeadEnds) {
                return Fits(lengthM) && Add(points, start, std::nullopt, junction.mDepth, true);
            }
            return Link(points, heading, start, junction.mDepth);
        }
        return Fits(lengthM) && Add(points, start, end, junction.mDepth, false);
    }

    StreetNet& mNet;
    const LaneSettings& mSettings;
    const LaneArea& mArea;
    std::uint64_t mSeed;
    std::size_t mPhase;
    double mGapM;
    Segments mSegments;
    double mFrontM;
    std::vector<KeepOutRing> mKeepOut;
    std::vector<Junction> mJunctions;
    std::vector<PointM> mNodes;
    std::size_t mMade = 0;
    bool mFull = false;
};

} // namespace

std::size_t GrowLanes(StreetNet& net, const LaneSettings& settings, const LaneArea& area,
                      std::uint64_t seed, std::size_t phase) {
    CITY_GRAMMAR_ASSERT(static_cast<bool>(area.mInside), "The area of the lanes says where it is");
    return LaneGrower(net, settings, area, seed, phase).Grow();
}

} // namespace CityGrammar::Detail
