#include "Growth/WaysAtLines.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Growth/Directions.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numeric>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// A tolerance (ADR 0009): a way starts on the land of a Line, other than the one it just crossed,
// when the point this far ahead, in metres, lies on it, as the prototype asks.
constexpr double kStartsOnLandM = 1.0;

// A point of a line beside another moves at most twice as far as the line lies beside it: it
// divides by the dot product of the directions, but by no less than this.
constexpr double kLeastMitreDot = 0.5;

// ---- Points and directions in metres

// The cross product of the vector from `from` to `to` with `direction`, scaled by nothing.
double CrossTo(const Direction& direction, const PointM& from, const PointM& to) noexcept {
    return (direction.mEast * (to.mNorthM - from.mNorthM)) -
           (direction.mNorth * (to.mEastM - from.mEastM));
}

// How far `to` lies from `from` in `direction`.
double DotTo(const Direction& direction, const PointM& from, const PointM& to) noexcept {
    return (direction.mEast * (to.mEastM - from.mEastM)) +
           (direction.mNorth * (to.mNorthM - from.mNorthM));
}

// `direction` turned towards `towards` by adding `share` of it, and scaled back to length 1.
Direction TurnedTowards(const Direction& direction, const Direction& towards,
                        double share) noexcept {
    return Normalised(direction.mEast + (share * towards.mEast),
                      direction.mNorth + (share * towards.mNorth));
}

// The place on a line nearest a point.
struct LinePlace {
    // The segment: from its point mSegment to the next.
    std::size_t mSegment = 0;
    PointM mPoint = {};
    double mDistanceM = 0.0;
    // The direction of the segment.
    Direction mAlong = {};
};

// The place on `line` nearest `point`, on the first segment of those that are as near. Segments
// without length are left out. Precondition: `line` has a segment with a length.
LinePlace NearestOnLine(const PointM& point, std::span<const PointM> line) {
    std::optional<LinePlace> best;
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        if (DistanceBetweenM(line[i], line[i + 1]) == 0.0) {
            continue;
        }
        const PointM nearest = NearestOnSegment(point, line[i], line[i + 1]);
        const double distanceM = DistanceBetweenM(point, nearest);
        if (!best.has_value() || distanceM < best->mDistanceM) {
            best = LinePlace{.mSegment = i,
                             .mPoint = nearest,
                             .mDistanceM = distanceM,
                             .mAlong = DirectionFrom(line[i], line[i + 1])};
        }
    }
    CITY_GRAMMAR_ASSERT(best.has_value(), "a line has a segment with a length");
    return best.value_or(LinePlace{});
}

// The distance along the ray from `from` in `direction` at which it first meets the segment from
// `a` to `b`, above 0 and at most `reachM`.
std::optional<double> RayMeetsM(const PointM& from, const Direction& direction, const PointM& a,
                                const PointM& b, double reachM) noexcept {
    const double edgeEast = b.mEastM - a.mEastM;
    const double edgeNorth = b.mNorthM - a.mNorthM;
    const double across = (direction.mEast * edgeNorth) - (direction.mNorth * edgeEast);
    if (across == 0.0) {
        return std::nullopt;
    }
    const double toEast = a.mEastM - from.mEastM;
    const double toNorth = a.mNorthM - from.mNorthM;
    const double alongM = ((toEast * edgeNorth) - (toNorth * edgeEast)) / across;
    const double onEdge = ((toEast * direction.mNorth) - (toNorth * direction.mEast)) / across;
    if (onEdge < 0.0 || onEdge > 1.0 || alongM <= 0.0 || alongM > reachM) {
        return std::nullopt;
    }
    return alongM;
}

// The distance along the ray from `from` in `direction` at which it first meets an edge of
// `rings`, above 0 and at most `reachM`.
std::optional<double> RayMeetsRingsM(const PointM& from, const Direction& direction,
                                     const std::vector<std::vector<PointM>>& rings, double reachM) {
    std::optional<double> firstM;
    for (const std::vector<PointM>& ring : rings) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const std::optional<double> alongM =
                RayMeetsM(from, direction, ring[i], ring[(i + 1) % ring.size()], reachM);
            if (alongM.has_value() && (!firstM.has_value() || *alongM < *firstM)) {
                firstM = alongM;
            }
        }
    }
    return firstM;
}

// The least distance between the segment from `a` to `b` and `line`, in metres: 0 where they
// cross.
double DistanceToLineM(const PointM& a, const PointM& b, std::span<const PointM> line) {
    const double lengthM = DistanceBetweenM(a, b);
    double leastM = DistanceBetweenM(a, NearestOnLine(a, line).mPoint);
    leastM = std::min(leastM, DistanceBetweenM(b, NearestOnLine(b, line).mPoint));
    for (std::size_t i = 0; i < line.size(); ++i) {
        leastM = std::min(leastM, DistanceBetweenM(line[i], NearestOnSegment(line[i], a, b)));
        if (i + 1 < line.size() && lengthM > 0.0 &&
            RayMeetsM(a, DirectionFrom(a, b), line[i], line[i + 1], lengthM).has_value()) {
            return 0.0;
        }
    }
    return leastM;
}

// Whether `point` lies inside `rings`, by the even-odd rule, exactly on the grid.
bool Inside(const Rings& rings, const PointM& point) {
    const GridPoint onGrid = ToGrid(point);
    std::size_t around = 0;
    for (const Ring& ring : rings) {
        around += Locate(ring, onGrid) == RingSide::Inside ? 1U : 0U;
    }
    return around % 2U == 1U;
}

// The line `awayM` to the left of `line`, or to its right when that is negative, one point for
// each point of `line`, as the prototype's `beside` makes it: each point moves along the middle of
// the directions to the left of its two segments, by at most twice `awayM`.
std::vector<PointM> Beside(std::span<const PointM> line, double awayM) {
    std::vector<PointM> beside;
    beside.reserve(line.size());
    for (std::size_t i = 0; i < line.size(); ++i) {
        const Direction before =
            i > 0 ? DirectionFrom(line[i - 1], line[i]) : DirectionFrom(line[i], line[i + 1]);
        const Direction after = i + 1 < line.size() ? DirectionFrom(line[i], line[i + 1]) : before;
        const Direction leftBefore = LeftOf(before);
        const Direction leftAfter = LeftOf(after);
        const Direction middle =
            Normalised(leftBefore.mEast + leftAfter.mEast, leftBefore.mNorth + leftAfter.mNorth);
        beside.push_back(
            Moved(line[i], middle, awayM / std::max(kLeastMitreDot, Dot(middle, leftBefore))));
    }
    return beside;
}

// ---- The Lines

// One Line, in metres.
struct LineSketch {
    LineKind mKind = LineKind::River;
    std::vector<PointM> mLandLine = {};
    Rings mLand = {};
    std::vector<std::vector<PointM>> mLandM = {};
    double mHalfLandM = 0.0;
    // How much of the land a street beside it may cover: the street of the Bank, or none.
    double mBankStreetM = 0.0;
    double mLeastBetweenM = 0.0;
    // The centre line of a street that follows it, to its right and to its left.
    std::vector<PointM> mRight = {};
    std::vector<PointM> mLeft = {};
};

LineSketch SketchOf(const Line& line, double mainStreetWidthM) {
    LineSketch sketch{.mKind = line.mKind,
                      .mLandLine = InMetres(line.mLandLine),
                      .mLand = line.mLand,
                      .mHalfLandM = line.mValues.mHalfLandM,
                      .mBankStreetM = line.mValues.mBankStreetM,
                      .mLeastBetweenM = line.mValues.mLeastBetweenCrossingsM};
    for (const Ring& ring : line.mLand) {
        sketch.mLandM.push_back(InMetres(ring));
    }
    // At the river, the street covers the street of the Bank and reaches no nearer the water; at
    // the railway, it lies outside the land.
    const double awayM =
        line.mValues.mHalfLandM - line.mValues.mBankStreetM + (mainStreetWidthM / 2.0);
    sketch.mLeft = Beside(sketch.mLandLine, awayM);
    sketch.mRight = Beside(sketch.mLandLine, -awayM);
    return sketch;
}

// Whether `point` lies on the left of the land line at `place`, the place on it nearest `point`.
bool OnLeftOf(const LinePlace& place, const PointM& point) noexcept {
    return CrossTo(place.mAlong, place.mPoint, point) >= 0.0;
}

// The place on the land line of `sketch` nearest `at`, and the direction across it from the side
// of `at` to the other.
struct AcrossLine {
    LinePlace mPlace = {};
    Direction mAcross = {};
};

AcrossLine AcrossFrom(const LineSketch& sketch, const PointM& at) {
    const LinePlace place = NearestOnLine(at, sketch.mLandLine);
    const Direction left = LeftOf(place.mAlong);
    return {.mPlace = place, .mAcross = OnLeftOf(place, at) ? Opposite(left) : left};
}

// ---- Laying out one way

// A Passage of the way being laid out, and the index of its point beyond the land.
struct NewPassage {
    WayPassage mPassage = {};
    std::size_t mBeyond = 0;
};

// The new part of the way being laid out.
struct WaySketch {
    // Its last point it had already, then the points of its way.
    std::vector<PointM> mPoints = {};
    std::vector<NewPassage> mPassages = {};
    // Where it first follows a Line, by the index in mPoints.
    std::optional<Following> mFollows = std::nullopt;
    std::optional<JoinedWay> mJoins = std::nullopt;
};

// A way laid out so far.
struct LaidSoFar {
    // Its points, in metres, those it had already included.
    std::vector<PointM> mPoints = {};
    // How many of them it had already.
    std::size_t mGiven = 0;
    // Where it follows a Line, whose index moves when another way joins it.
    std::optional<Following> mFollows = std::nullopt;
    std::vector<WayPassage> mPassages = {};
    std::optional<JoinedWay> mJoins = std::nullopt;
};

// What LayWaysAtLines keeps while it lays out the ways.
struct Context {
    const WaysRequest& mRequest;
    std::vector<LineSketch> mLines = {};
    // The Passages of the fixed ways and of those laid out.
    std::vector<WayPassage> mPassages = {};
    // Each way laid out so far, by its index in WaysRequest::mWays.
    std::vector<std::optional<LaidSoFar>> mLaid = {};
    std::vector<std::vector<PointM>> mFixed = {};
    std::vector<PointM> mOldEdge = {};
};

double LeftM(const WaySketch& way) {
    return kWayReachM - LengthM(way.mPoints);
}

// Adds `point` to `way`, or as much of the way towards it as is left; returns whether all of it.
bool Add(WaySketch& way, const PointM& point) {
    const double leftM = LeftM(way);
    const double toM = DistanceBetweenM(way.mPoints.back(), point);
    if (toM == 0.0) {
        return leftM > 0.0;
    }
    if (toM <= leftM) {
        way.mPoints.push_back(point);
        return true;
    }
    if (leftM > 0.0) {
        way.mPoints.push_back(
            Moved(way.mPoints.back(), DirectionFrom(way.mPoints.back(), point), leftM));
    }
    return false;
}

// Whether the segment from `from` to `to` crosses the old edge beyond `clearM` from `from`, or
// lies inside it there.
bool CrossesOldEdge(const Context& context, const PointM& from, const PointM& to, double clearM) {
    const std::vector<PointM>& edge = context.mOldEdge;
    const double lengthM = DistanceBetweenM(from, to);
    if (edge.size() < 3 || lengthM <= clearM) {
        return false;
    }
    const Direction direction = DirectionFrom(from, to);
    for (std::size_t i = 0; i < edge.size(); ++i) {
        const std::optional<double> alongM =
            RayMeetsM(from, direction, edge[i], edge[(i + 1) % edge.size()], lengthM);
        if (alongM.has_value() && *alongM > clearM) {
            return true;
        }
    }
    return Locate(context.mRequest.mOldEdge, ToGrid(Moved(from, direction, clearM))) ==
           RingSide::Inside;
}

// Calls `visit` with each Passage of the fixed ways, of the ways laid out and `own`, those of the
// way being laid out.
template <typename Visit>
void ForEachPassage(const Context& context, std::span<const NewPassage> own, const Visit& visit) {
    std::ranges::for_each(context.mPassages, visit);
    for (const NewPassage& passage : own) {
        visit(passage.mPassage);
    }
}

// A crossing of a Line that the rules allow.
struct Crossing {
    Direction mAcross = {};
    PointM mBeyond = {};
    WayPassage mPassage = {};
};

// The crossing of `line` from `at`, on the edge of its land, that the rules allow, if there is one:
// for a way in `direction` only within kAcrossDot of straight across, for one that follows the
// other Line at any angle. `own` are the Passages of the way so far.
std::optional<Crossing> CrossingAt(const Context& context, std::size_t line, const PointM& at,
                                   const std::optional<Direction>& direction,
                                   std::span<const NewPassage> own) {
    const LineSketch& sketch = context.mLines[line];
    const auto [place, across] = AcrossFrom(sketch, at);
    if (direction.has_value() && Dot(*direction, across) <= kAcrossDot) {
        return std::nullopt;
    }
    const PointM middle = Moved(at, across, sketch.mHalfLandM);
    if (NearestOnLine(middle, sketch.mLandLine).mSegment != place.mSegment) {
        return std::nullopt;
    }
    const GridPoint middleOnGrid = ToGrid(middle);
    bool tooNear = false;
    ForEachPassage(context, own, [&](const WayPassage& passage) {
        tooNear = tooNear || (passage.mLine == sketch.mKind &&
                              DistanceM(passage.mMiddle, middleOnGrid) <= sketch.mLeastBetweenM);
    });
    if (tooNear) {
        return std::nullopt;
    }
    const std::optional<KeepFree>& keepFree = context.mRequest.mKeepFree;
    if (sketch.mKind == LineKind::Railway && keepFree.has_value() &&
        DistanceM(keepFree->mPlace, middleOnGrid) < keepFree->mWithinM) {
        return std::nullopt;
    }
    const double overM = (2.0 * sketch.mHalfLandM) + kBeyondPassageM;
    const PointM beyond = Moved(at, across, overM);
    for (std::size_t other = 0; other < context.mLines.size(); ++other) {
        const LineSketch& otherSketch = context.mLines[other];
        if (other != line && DistanceToLineM(at, beyond, otherSketch.mLandLine) <
                                 otherSketch.mHalfLandM - otherSketch.mBankStreetM) {
            return std::nullopt;
        }
    }
    return Crossing{
        .mAcross = across,
        .mBeyond = beyond,
        .mPassage = {.mLine = sketch.mKind, .mMiddle = middleOnGrid, .mAcross = across}};
}

// Adds the crossing to `way`, which ends at its start, if all of it fits within kWayReachM; returns
// whether it did. One that doesn't fit isn't begun, so that the way ends on the edge of the land,
// not on the land without a Passage.
bool AddCrossing(WaySketch& way, const Crossing& crossing) {
    if (DistanceBetweenM(way.mPoints.back(), crossing.mBeyond) > LeftM(way) ||
        !Add(way, crossing.mBeyond)) {
        return false;
    }
    way.mPassages.push_back({.mPassage = crossing.mPassage, .mBeyond = way.mPoints.size() - 1});
    return true;
}

// The Line whose land the ray from `from` in `direction` meets first within `reachM`, and how far,
// or the Line whose land lies kStartsOnLandM ahead, other than `past`, at 0.
struct Meeting {
    std::size_t mLine = 0;
    double mAlongM = 0.0;
};

std::optional<Meeting> FirstMeeting(const Context& context, const PointM& from,
                                    const Direction& direction, double reachM,
                                    std::optional<std::size_t> past) {
    std::optional<Meeting> first;
    for (std::size_t line = 0; line < context.mLines.size(); ++line) {
        const std::optional<double> alongM =
            RayMeetsRingsM(from, direction, context.mLines[line].mLandM, reachM);
        if (alongM.has_value() && (!first.has_value() || *alongM < first->mAlongM)) {
            first = Meeting{.mLine = line, .mAlongM = *alongM};
        }
    }
    for (std::size_t line = 0; line < context.mLines.size(); ++line) {
        if (past != line &&
            Inside(context.mLines[line].mLand, Moved(from, direction, kStartsOnLandM))) {
            first = Meeting{.mLine = line, .mAlongM = 0.0};
        }
    }
    return first;
}

// 1 along the land line, -1 against it.
int StepOf(AlongLine way) noexcept {
    return way == AlongLine::Along ? 1 : -1;
}

// Follows `line` on its left side or its right, the way `along` it, from `from`, adding the points
// to `way`.
void Follow(const Context& context, WaySketch& way, std::size_t line, bool leftSide,
            AlongLine along, const PointM& from) {
    const LineSketch& sketch = context.mLines[line];
    const std::vector<PointM>& beside = leftSide ? sketch.mLeft : sketch.mRight;
    const LinePlace place = NearestOnLine(from, beside);
    const int turn = StepOf(along);
    const double sign = static_cast<double>(turn);
    const PointM corner = Moved(place.mPoint, place.mAlong, sign * kFollowCornerM);
    if (!way.mFollows.has_value()) {
        way.mFollows =
            Following{.mLine = sketch.mKind, .mFromPoint = way.mPoints.size(), .mWay = along};
    }
    if (!Add(way, corner)) {
        return;
    }
    std::ptrdiff_t next = static_cast<std::ptrdiff_t>(place.mSegment) + (turn > 0 ? 1 : 0);
    for (; next >= 0 && next < static_cast<std::ptrdiff_t>(beside.size()); next += turn) {
        const PointM& point = beside[static_cast<std::size_t>(next)];
        if (DotTo(place.mAlong, corner, point) * sign < kFollowSkipM) {
            continue;
        }
        if (!Add(way, point)) {
            return;
        }
    }
}

// Where the points of `way` from index `from` on first meet the land of a Line other than
// `followed`: the segment that ends at the index, the Line and where.
struct MeetsOther {
    std::size_t mEnd = 0;
    std::size_t mLine = 0;
    PointM mPoint = {};
    Direction mAlong = {};
};

std::optional<MeetsOther> MeetsOtherLine(const Context& context, const WaySketch& way,
                                         std::size_t from, std::size_t followed) {
    for (std::size_t i = std::max<std::size_t>(from, 1); i < way.mPoints.size(); ++i) {
        const PointM& start = way.mPoints[i - 1];
        const double lengthM = DistanceBetweenM(start, way.mPoints[i]);
        if (lengthM == 0.0) {
            continue;
        }
        const Direction along = DirectionFrom(start, way.mPoints[i]);
        std::optional<MeetsOther> first;
        double firstM = 0.0;
        for (std::size_t line = 0; line < context.mLines.size(); ++line) {
            if (line == followed) {
                continue;
            }
            const std::optional<double> alongM =
                RayMeetsRingsM(start, along, context.mLines[line].mLandM, lengthM);
            if (alongM.has_value() && (!first.has_value() || *alongM < firstM)) {
                first = MeetsOther{.mEnd = i,
                                   .mLine = line,
                                   .mPoint = Moved(start, along, *alongM),
                                   .mAlong = along};
                firstM = *alongM;
            }
        }
        if (first.has_value()) {
            return first;
        }
    }
    return std::nullopt;
}

// Which way a way that meets `line` at `at` in `direction` follows it: away from the nearest
// Passage of the Line if that is nearer than kAwayFromPassageM, else the way `direction` points.
AlongLine TurnAt(const Context& context, std::span<const NewPassage> own, std::size_t line,
                 const PointM& at, const Direction& direction, const Direction& along) {
    const LineKind kind = context.mLines[line].mKind;
    std::optional<PointM> nearest;
    double nearestM = kAwayFromPassageM;
    const auto consider = [&](const WayPassage& passage) {
        const PointM middle = ToMetres(passage.mMiddle);
        const double distanceM = DistanceBetweenM(middle, at);
        if (passage.mLine == kind && distanceM < nearestM) {
            nearest = middle;
            nearestM = distanceM;
        }
    };
    ForEachPassage(context, own, consider);
    if (nearest.has_value()) {
        return DotTo(along, *nearest, at) >= 0.0 ? AlongLine::Along : AlongLine::Against;
    }
    return Dot(direction, along) >= 0.0 ? AlongLine::Along : AlongLine::Against;
}

// Where a way that meets `line` at `at`, from `from`, turns to its land at once, if it does.
std::optional<PointM> TurnToBank(const Context& context, std::size_t line, const PointM& from,
                                 const PointM& at, AlongLine turn) {
    const LineSketch& sketch = context.mLines[line];
    const auto [atPlace, across] = AcrossFrom(sketch, at);
    const double offM = std::abs(DotTo(across, at, from));
    const double alongM = std::abs(DotTo(atPlace.mAlong, from, at));
    if (offM <= 0.0 || offM >= kTurnToBankWithinM || alongM <= kTurnToBankAlong * offM) {
        return std::nullopt;
    }
    const LinePlace fromPlace = NearestOnLine(from, sketch.mLandLine);
    for (const double share : kTurnToBankShares) {
        const PointM target = Moved(Moved(fromPlace.mPoint, fromPlace.mAlong,
                                          static_cast<double>(StepOf(turn)) * offM * share),
                                    across, -sketch.mHalfLandM);
        if (!CrossesOldEdge(context, from, target, kLeavesEdgeM)) {
            return target;
        }
    }
    return std::nullopt;
}

// The first segment of `way` from its point `from` on that meets another way laid out or fixed:
// the segment that ends at the index, how far along it, and the way and its segment.
struct MeetsWay {
    std::size_t mEnd = 0;
    double mShare = 0.0;
    JoinedWay mWay = {};
    std::size_t mSegment = 0;
};

// Where the segment from `p` to `q` meets the segment from `a` to `b`, as a share of the first,
// within (`least`, 1]; an end `q` within kJoinAtPointM of the other segment meets it at 1.
std::optional<double> SegmentMeets(const PointM& p, const PointM& q, const PointM& a,
                                   const PointM& b, double least) {
    const double lengthM = DistanceBetweenM(p, q);
    const std::optional<double> alongM = RayMeetsM(p, DirectionFrom(p, q), a, b, lengthM);
    std::optional<double> share;
    if (alongM.has_value() && *alongM / lengthM > least) {
        share = *alongM / lengthM;
    }
    if (!share.has_value() && least < 1.0 &&
        DistanceBetweenM(q, NearestOnSegment(q, a, b)) < kJoinAtPointM) {
        share = 1.0;
    }
    return share;
}

std::optional<MeetsWay> FirstMeetsWay(const Context& context, const WaySketch& way,
                                      std::size_t self) {
    for (std::size_t i = 1; i < way.mPoints.size(); ++i) {
        const PointM& p = way.mPoints[i - 1];
        const PointM& q = way.mPoints[i];
        const double lengthM = DistanceBetweenM(p, q);
        if (lengthM == 0.0) {
            continue;
        }
        const double least = i == 1 ? kJoinsBeyondStartM / lengthM : 0.0;
        std::optional<MeetsWay> first;
        const auto consider = [&](std::span<const PointM> other, JoinedWay joined) {
            for (std::size_t k = 0; k + 1 < other.size(); ++k) {
                const std::optional<double> share =
                    SegmentMeets(p, q, other[k], other[k + 1], least);
                if (share.has_value() && (!first.has_value() || *share < first->mShare)) {
                    first = MeetsWay{.mEnd = i, .mShare = *share, .mWay = joined, .mSegment = k};
                }
            }
        };
        for (std::size_t f = 0; f < context.mFixed.size(); ++f) {
            consider(context.mFixed[f], {.mFixed = true, .mIndex = f});
        }
        for (std::size_t w = 0; w < context.mLaid.size(); ++w) {
            const std::optional<LaidSoFar>& laid = context.mLaid[w];
            if (w != self && laid.has_value()) {
                consider(laid->mPoints, {.mFixed = false, .mIndex = w});
            }
        }
        if (first.has_value()) {
            return first;
        }
    }
    return std::nullopt;
}

// A point that a way laid out takes where another joins it: after its point mSegment.
struct JointOn {
    std::size_t mWay = 0;
    std::size_t mSegment = 0;
    PointM mPoint = {};
};

// Whether the segment from `from` to `to` keeps off the land of every Line, but for the street of
// the Bank, up to what rounding to the grid leaves (ADR 0009).
bool KeepsOffLand(const Context& context, const PointM& from, const PointM& to) {
    return std::ranges::all_of(context.mLines, [&](const LineSketch& line) {
        return MetresToGu(DistanceToLineM(from, to, line.mLandLine)) + kRoundingGu >=
               MetresToGu(line.mHalfLandM - line.mBankStreetM);
    });
}

// Whether the segment from `from` to `to` meets `path`, exactly on the grid. Touching it at `to`
// doesn't count, nor, where `nearStartM` is above 0, touching it within that of `from`.
bool MeetsPath(const PointM& from, const PointM& to, std::span<const PointM> path,
               double nearStartM) {
    const GridPoint start = ToGrid(from);
    const GridPoint end = ToGrid(to);
    if (start == end) {
        return false;
    }
    for (std::size_t i = 0; i + 1 < path.size(); ++i) {
        const GridPoint a = ToGrid(path[i]);
        const GridPoint b = ToGrid(path[i + 1]);
        if (a == b) {
            continue;
        }
        const SegmentIntersection meet = IntersectSegments(start, end, a, b);
        const bool atAnEnd =
            meet.mPoint == end || (nearStartM > 0.0 && DistanceM(meet.mPoint, start) <= nearStartM);
        if (meet.mContact != SegmentContact::None &&
            (meet.mContact != SegmentContact::Touching || !atAnEnd)) {
            return true;
        }
    }
    return false;
}

// Whether `way`, the way `self`, may end with a segment from its point `last` to `end`, a point of
// another way, instead of where it meets that way: the segment keeps off the land of the Lines,
// meets no way on its way there, the one it joins and its own included, and doesn't cross the old
// edge before the way follows a Line.
bool MayEndAt(const Context& context, const WaySketch& way, std::size_t self, std::size_t last,
              const PointM& end) {
    const PointM& from = way.mPoints[last];
    const double nearStartM = last == 0 ? kJoinsBeyondStartM : 0.0;
    if (!KeepsOffLand(context, from, end)) {
        return false;
    }
    const bool follows = way.mFollows.has_value() && way.mFollows->mFromPoint <= last;
    if (!follows && CrossesOldEdge(context, from, end, last == 0 ? kLeavesEdgeM : 0.0)) {
        return false;
    }
    const auto meets = [&](const std::vector<PointM>& other) {
        return MeetsPath(from, end, other, nearStartM);
    };
    if (std::ranges::any_of(context.mFixed, meets)) {
        return false;
    }
    for (std::size_t w = 0; w < context.mLaid.size(); ++w) {
        const std::optional<LaidSoFar>& laid = context.mLaid[w];
        if (w != self && laid.has_value() && meets(laid->mPoints)) {
            return false;
        }
    }
    // Its own segments before the one that ends at `last`, which it shares only that point with.
    return !MeetsPath(from, end, std::span(way.mPoints).first(last), 0.0);
}

// How a way ends where it first meets another.
struct Joining {
    // Whether it can't end on a point that both hold, so that it finds no way.
    bool mFindsNoWay = false;
    // The point the other way has to take, if it hasn't got it.
    std::optional<JointOn> mTakes = std::nullopt;
};

// Ends `way` where it first meets another way, on a point that both hold: see LayWaysAtLines. The
// point the other way has to take for that is returned, so that it takes it only once `way` is laid
// out.
Joining Join(const Context& context, WaySketch& way, std::size_t self) {
    const std::optional<MeetsWay> meets = FirstMeetsWay(context, way, self);
    if (!meets.has_value()) {
        return {};
    }
    const std::size_t last = meets->mEnd - 1;
    PointM joint = Mix(way.mPoints[last], way.mPoints[meets->mEnd], meets->mShare);
    const LaidSoFar* laid = nullptr;
    if (!meets->mWay.mFixed) {
        const std::optional<LaidSoFar>& laidOther = context.mLaid[meets->mWay.mIndex];
        if (!laidOther.has_value()) {
            return {};
        }
        laid = &*laidOther;
    }
    // A Passage counts up to where the way meets the other, if it is over the middle of the Line by
    // then: the other way lies behind the Line. Its crossing stays at right angles, so the end of
    // such a way never moves.
    const auto made = [&](const NewPassage& passage) {
        return passage.mBeyond < meets->mEnd ||
               (passage.mBeyond == meets->mEnd &&
                DotTo(passage.mPassage.mAcross, ToMetres(passage.mPassage.mMiddle), joint) > 0.0);
    };
    std::erase_if(way.mPassages, [&](const NewPassage& passage) { return !made(passage); });
    const bool crossing = !way.mPassages.empty() && way.mPassages.back().mBeyond == meets->mEnd;

    const std::vector<PointM>& other =
        laid == nullptr ? context.mFixed[meets->mWay.mIndex] : laid->mPoints;
    PointM nearer = other[meets->mSegment];
    PointM further = other[meets->mSegment + 1];
    if (DistanceBetweenM(joint, further) < DistanceBetweenM(joint, nearer)) {
        std::swap(nearer, further);
    }
    Joining joining;
    // The points that a way had already stay as they are, as a fixed way does.
    const bool keeps = laid == nullptr || meets->mSegment + 1 < laid->mGiven;
    if (crossing && ToGrid(joint) == ToGrid(nearer)) {
        joint = nearer;
    } else if (keeps) {
        if (!crossing && MayEndAt(context, way, self, last, nearer)) {
            joint = nearer;
        } else if (!crossing && MayEndAt(context, way, self, last, further)) {
            joint = further;
        } else {
            return {.mFindsNoWay = true};
        }
    } else if (!crossing && DistanceBetweenM(joint, nearer) < kJoinAtPointM) {
        joint = nearer;
    } else {
        joining.mTakes =
            JointOn{.mWay = meets->mWay.mIndex, .mSegment = meets->mSegment, .mPoint = joint};
    }
    way.mPoints.resize(meets->mEnd);
    way.mPoints.push_back(joint);
    if (way.mFollows.has_value() && way.mFollows->mFromPoint >= meets->mEnd) {
        way.mFollows = std::nullopt;
    }
    way.mJoins = meets->mWay;
    return joining;
}

// Gives the way laid out that `joint` is on its point.
void Take(Context& context, const JointOn& joint) {
    std::optional<LaidSoFar>& laid = context.mLaid[joint.mWay];
    CITY_GRAMMAR_ASSERT(laid.has_value(), "a way that is joined is laid out");
    if (!laid.has_value()) {
        return;
    }
    laid->mPoints.insert(laid->mPoints.begin() + static_cast<std::ptrdiff_t>(joint.mSegment + 1),
                         joint.mPoint);
    if (laid->mFollows.has_value() && laid->mFollows->mFromPoint > joint.mSegment) {
        ++laid->mFollows->mFromPoint;
    }
}

// Whether the way crosses the old edge again before it follows a Line.
bool ReentersOldEdge(const Context& context, const WaySketch& way) {
    const std::size_t last =
        way.mFollows.has_value() ? way.mFollows->mFromPoint : way.mPoints.size() - 1;
    for (std::size_t i = 1; i <= last && i < way.mPoints.size(); ++i) {
        if (CrossesOldEdge(context, way.mPoints[i - 1], way.mPoints[i],
                           i == 1 ? kLeavesEdgeM : 0.0)) {
            return true;
        }
    }
    return false;
}

// The index of the Line of `kind` in the context, if it is there.
std::optional<std::size_t> LineOf(const Context& context, LineKind kind) {
    for (std::size_t line = 0; line < context.mLines.size(); ++line) {
        if (context.mLines[line].mKind == kind) {
            return line;
        }
    }
    return std::nullopt;
}

// After following `followed` from the point `from` of `way`, where it meets the other Line: it
// goes across it, if the rules allow, and returns where it goes on and in which direction; else it
// ends there.
struct GoesOn {
    PointM mFrom = {};
    Direction mDirection = {};
    // The Line it just crossed, if it crossed one.
    std::optional<std::size_t> mPast = std::nullopt;
};

std::optional<GoesOn> AcrossTheOther(const Context& context, WaySketch& way, std::size_t from,
                                     std::size_t followed) {
    const std::optional<MeetsOther> meets = MeetsOtherLine(context, way, from, followed);
    if (!meets.has_value()) {
        return std::nullopt;
    }
    way.mPoints.resize(meets->mEnd);
    if (way.mFollows.has_value() && way.mFollows->mFromPoint >= way.mPoints.size()) {
        way.mFollows = std::nullopt;
    }
    if (!Add(way, meets->mPoint)) {
        return std::nullopt;
    }
    const std::optional<Crossing> crossing =
        CrossingAt(context, meets->mLine, meets->mPoint, std::nullopt, way.mPassages);
    if (!crossing.has_value() || !AddCrossing(way, *crossing)) {
        return std::nullopt;
    }
    return GoesOn{.mFrom = crossing->mBeyond,
                  .mDirection = TurnedTowards(meets->mAlong, crossing->mAcross, kTurnAfterPassage),
                  .mPast = meets->mLine};
}

// Follows `line` on its left side or its right, the way `along` it, from `from`, and goes across
// the other Line where it meets it: returns where the way goes on, or std::nullopt where it ends.
std::optional<GoesOn> FollowAndCross(const Context& context, WaySketch& way, std::size_t line,
                                     bool leftSide, AlongLine along, const PointM& from) {
    const std::size_t start = way.mPoints.size();
    Follow(context, way, line, leftSide, along, from);
    return AcrossTheOther(context, way, start, line);
}

// The way of `toLay` before it joins another: see LayWaysAtLines.
// Returns std::nullopt when it starts to follow a Line that isn't there.
std::optional<WaySketch> Sketch(const Context& context, const WayToLay& toLay) {
    WaySketch way;
    way.mPoints.push_back(ToMetres(toLay.mPoints.back()));
    GoesOn on{.mFrom = way.mPoints.back(), .mDirection = toLay.mDirection};
    if (toLay.mFollow.has_value()) {
        const std::optional<std::size_t> line = LineOf(context, toLay.mFollow->mLine);
        if (!line.has_value()) {
            return std::nullopt;
        }
        const LinePlace place = NearestOnLine(on.mFrom, context.mLines[*line].mLandLine);
        const std::optional<GoesOn> goesOn = FollowAndCross(
            context, way, *line, OnLeftOf(place, on.mFrom), toLay.mFollow->mWay, on.mFrom);
        if (!goesOn.has_value()) {
            return way;
        }
        on = *goesOn;
    }
    for (int meeting = 0; meeting < kMostMeetings && LeftM(way) > 0.0; ++meeting) {
        const std::optional<Meeting> met =
            FirstMeeting(context, on.mFrom, on.mDirection, LeftM(way), on.mPast);
        if (!met.has_value()) {
            static_cast<void>(Add(way, Moved(on.mFrom, on.mDirection, LeftM(way))));
            return way;
        }
        const PointM at = Moved(on.mFrom, on.mDirection, met->mAlongM);
        const std::optional<Crossing> crossing =
            CrossingAt(context, met->mLine, at, on.mDirection, way.mPassages);
        if (crossing.has_value()) {
            if (!Add(way, at) || !AddCrossing(way, *crossing)) {
                return way;
            }
            on = {.mFrom = crossing->mBeyond,
                  .mDirection = TurnedTowards(on.mDirection, crossing->mAcross, kTurnAfterPassage),
                  .mPast = met->mLine};
            continue;
        }
        const LinePlace place = NearestOnLine(at, context.mLines[met->mLine].mLandLine);
        const AlongLine turn =
            TurnAt(context, way.mPassages, met->mLine, at, on.mDirection, place.mAlong);
        PointM followFrom = at;
        if (meeting == 0 && !toLay.mFollow.has_value()) {
            followFrom = TurnToBank(context, met->mLine, on.mFrom, at, turn).value_or(at);
        }
        const std::optional<GoesOn> goesOn =
            FollowAndCross(context, way, met->mLine, OnLeftOf(place, at), turn, followFrom);
        if (!goesOn.has_value()) {
            return way;
        }
        on = *goesOn;
    }
    return way;
}

// How well the way of `toLay` meets its first Line: the cross product of its direction and the
// land line's without its sign, 2 when it meets none, and -1 for one that starts to follow a Line
// at once.
double Aim(const Context& context, const WayToLay& toLay) {
    if (toLay.mFollow.has_value()) {
        return -1.0;
    }
    const PointM from = ToMetres(toLay.mPoints.back());
    const std::optional<Meeting> met =
        FirstMeeting(context, from, toLay.mDirection, kWayReachM, std::nullopt);
    if (!met.has_value()) {
        return 2.0;
    }
    const PointM at = Moved(from, toLay.mDirection, met->mAlongM);
    return std::abs(
        Cross(toLay.mDirection, NearestOnLine(at, context.mLines[met->mLine].mLandLine).mAlong));
}

// Appends `point` to `path` unless it is the last point there already.
void Append(Path& path, const GridPoint& point) {
    if (path.empty() || path.back() != point) {
        path.push_back(point);
    }
}

} // namespace

std::vector<std::optional<LaidWay>> LayWaysAtLines(const RiverAndRailway& lines,
                                                   const WaysRequest& request) {
    CITY_GRAMMAR_ASSERT(request.mMainStreetWidthM > 0.0, "a Main Street has a width");
    Context context{.mRequest = request};
    for (const std::optional<Line>* line : {&lines.mRiver, &lines.mRailway}) {
        if (line->has_value()) {
            context.mLines.push_back(SketchOf(**line, request.mMainStreetWidthM));
        }
    }
    for (const FixedWay& fixed : request.mFixed) {
        CITY_GRAMMAR_ASSERT(fixed.mWay.size() >= 2, "a fixed way has two points");
        context.mFixed.push_back(InMetres(fixed.mWay));
        context.mPassages.insert(context.mPassages.end(), fixed.mPassages.begin(),
                                 fixed.mPassages.end());
    }
    context.mOldEdge = InMetres(request.mOldEdge);
    context.mLaid.resize(request.mWays.size());

    std::vector<double> aims;
    aims.reserve(request.mWays.size());
    for (const WayToLay& toLay : request.mWays) {
        CITY_GRAMMAR_ASSERT(!toLay.mPoints.empty(), "a way to lay out has a point");
        aims.push_back(Aim(context, toLay));
    }
    std::vector<std::size_t> order(request.mWays.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::sort(order, [&](std::size_t a, std::size_t b) {
        return aims[a] > aims[b] || (aims[a] == aims[b] && a < b);
    });

    for (const std::size_t index : order) {
        const WayToLay& toLay = request.mWays[index];
        std::optional<WaySketch> sketched = Sketch(context, toLay);
        if (!sketched.has_value()) {
            continue;
        }
        WaySketch& way = *sketched;
        const Joining joining = Join(context, way, index);
        if (joining.mFindsNoWay || ReentersOldEdge(context, way)) {
            continue;
        }
        if (joining.mTakes.has_value()) {
            Take(context, *joining.mTakes);
        }
        LaidSoFar laid{.mPoints = InMetres(toLay.mPoints), .mJoins = way.mJoins};
        laid.mGiven = laid.mPoints.size();
        laid.mPoints.insert(laid.mPoints.end(), way.mPoints.begin() + 1, way.mPoints.end());
        if (way.mFollows.has_value()) {
            // The index counted from the last point it had already.
            way.mFollows->mFromPoint += laid.mGiven - 1;
            laid.mFollows = way.mFollows;
        }
        for (const NewPassage& passage : way.mPassages) {
            laid.mPassages.push_back(passage.mPassage);
            context.mPassages.push_back(passage.mPassage);
        }
        context.mLaid[index] = std::move(laid);
    }

    std::vector<std::optional<LaidWay>> result(request.mWays.size());
    for (std::size_t index = 0; index < request.mWays.size(); ++index) {
        std::optional<LaidSoFar>& laidSoFar = context.mLaid[index];
        if (!laidSoFar.has_value()) {
            continue;
        }
        const std::vector<PointM>& points = laidSoFar->mPoints;
        const std::optional<Following>& follows = laidSoFar->mFollows;
        LaidWay laid{.mPassages = std::move(laidSoFar->mPassages), .mJoins = laidSoFar->mJoins};
        for (std::size_t i = 0; i < points.size(); ++i) {
            // The points it had already come back exactly, since they are on the grid.
            Append(laid.mWay, ToGrid(points[i]));
            if (follows.has_value() && follows->mFromPoint == i) {
                laid.mFollows = Following{.mLine = follows->mLine,
                                          .mFromPoint = laid.mWay.size() - 1,
                                          .mWay = follows->mWay};
            }
        }
        result[index] = std::move(laid);
    }
    return result;
}

} // namespace CityGrammar::Detail
