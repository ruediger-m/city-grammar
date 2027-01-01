#include "Growth/MainStreets.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Hash.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/Directions.hpp"
#include "Growth/PieceStreets.hpp"
#include "Growth/StreetNet.hpp"
#include "Layout/Layout.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// How far beyond the reach every way runs: 4 times the reach and this much more, in metres.
constexpr double kWayBeyondM = 600.0;

double CrossOf(double aEast, double aNorth, double bEast, double bNorth) noexcept {
    return (aEast * bNorth) - (aNorth * bEast);
}

// The parameters along the segment from `from` to `to` at which it crosses the edges of `ring`.
std::vector<double> CrossingsOnSegment(const PointM& from, const PointM& to, const Ring& ring) {
    std::vector<double> crossings;
    for (const RingCrossing& crossing :
         CrossingsWithRing(from, to.mEastM - from.mEastM, to.mNorthM - from.mNorthM, ring)) {
        if (crossing.mAlong >= 0.0 && crossing.mAlong <= 1.0) {
            crossings.push_back(crossing.mAlong);
        }
    }
    return crossings;
}

double Roll(const MainStreetsRequest& request, LaterRoll roll, std::uint64_t a,
            std::uint64_t b = 0) noexcept {
    return LaterRandom(request.mSeed, request.mPhase, roll, a, b);
}

// A Main Street while it is planned: its fixed points, and the straight way it runs on from the
// last of them.
struct Draft {
    LaterMainStreet mStreet = {};
    /// The fixed points: where it starts, then those it takes over, then where a fork parts.
    Path mFixed = {};
    /// The direction it runs on in after them, bent outwards.
    Direction mBent = {};
    /// The number it was planned as.
    std::size_t mNumber = 0;
    /// What names it in the random values of the gaps beside it: the older street and its end that
    /// it goes on from, or the gap it was added to. It never depends on the order in which the gaps
    /// are filled.
    std::uint64_t mName = 0;
};

// The name of a Main Street that goes on from `end`, 0 for the first point or 1 for the last, of
// the older street `street`.
std::uint64_t NameOfOlder(std::size_t street, std::size_t end) noexcept {
    return (2 * static_cast<std::uint64_t>(street)) + end;
}

class Planner {
public:
    Planner(const Layout& layout, const MainStreetsRequest& request)
        : mLayout(&layout), mRequest(request), mCentre(ToMetres(layout.mCentre)),
          mFarM((4.0 * request.mReachM) + kWayBeyondM) {}

    LaterMainStreets Plan() {
        LaterMainStreets planned{.mOldEdge = OldEdgeOf(*mLayout),
                                 .mCentre = mLayout->mCentre,
                                 .mWidthM = mRequest.mWidthM,
                                 .mReachM = mRequest.mReachM};
        mOldEdge = &planned.mOldEdge;
        if (planned.mOldEdge.size() < 3) {
            return planned;
        }
        mEnds = OlderEndsAt(*mLayout, planned.mOldEdge);
        mUsedEnds.assign(mEnds.size(), false);
        AddThoseThatGoOn();
        for (std::size_t i = 0; i < mRequest.mCentreStreets.size(); ++i) {
            AddNewRoad(mRequest.mCentreStreets[i], NameOfAdded(i, i));
            mDrafts.back().mStreet.mOfCentre = true;
        }
        std::size_t added = 0;
        while (added < kMostAddedMainStreets && FillWidestGap()) {
            ++added;
        }
        FixCrossings();
        SortRound();
        planned.mAdded = added;
        // The forks name their Main Streets by their numbers so far: now by their places.
        std::vector<std::size_t> placeOf(mDrafts.size());
        for (std::size_t place = 0; place < mDrafts.size(); ++place) {
            placeOf[mDrafts[place].mNumber] = place;
        }
        for (Draft& draft : mDrafts) {
            LaterMainStreet street = draft.mStreet;
            if (street.mForkOf.has_value()) {
                street.mForkOf = placeOf[*street.mForkOf];
            }
            street.mWay = WayOf(draft);
            street.mAtReach = AtReach(street.mWay);
            planned.mStreets.push_back(std::move(street));
        }
        return planned;
    }

private:
    // The direction `own` bent outwards from `at`, by `aside` of its left-hand direction.
    [[nodiscard]] Direction BentOutwards(const Direction& own, const PointM& at,
                                         double aside) const noexcept {
        const Direction away = DirectionFrom(mCentre, at);
        const Direction left = LeftOf(own);
        return Normalised(own.mEast + (kBendOutwards * away.mEast) + (aside * left.mEast),
                          own.mNorth + (kBendOutwards * away.mNorth) + (aside * left.mNorth));
    }

    [[nodiscard]] double AsideOf(std::size_t street, std::size_t end) const noexcept {
        return ((2.0 * Roll(mRequest, LaterRoll::Bend, street, end)) - 1.0) * kBendAside;
    }

    // The way of `draft`: its fixed points, and then straight on until it lies mFarM from the
    // Centre.
    [[nodiscard]] Path WayOf(const Draft& draft) const {
        Path way = draft.mFixed;
        if (way.empty()) {
            return way;
        }
        const PointM last = ToMetres(way.back());
        const double lengthM = mFarM + DistanceBetweenM(last, mCentre);
        const GridPoint far = ToGrid(Moved(last, draft.mBent, lengthM));
        if (far != way.back()) {
            way.push_back(far);
        }
        return way;
    }

    // The point of `way` where it first lies the reach from the Centre, or its first point when
    // that lies further out.
    [[nodiscard]] PointM PointAtReach(const Path& way) const {
        const double reachM = mRequest.mReachM;
        PointM previous = ToMetres(way.front());
        if (DistanceBetweenM(previous, mCentre) >= reachM) {
            return previous;
        }
        for (std::size_t i = 1; i < way.size(); ++i) {
            const PointM next = ToMetres(way[i]);
            if (DistanceBetweenM(next, mCentre) >= reachM) {
                return Between(previous, next, WhereItReaches(previous, next, mCentre, reachM));
            }
            previous = next;
        }
        return previous;
    }

    [[nodiscard]] Direction AtReach(const Path& way) const {
        return DirectionFrom(mCentre, PointAtReach(way));
    }

    void AddThoseThatGoOn() {
        struct Exit {
            Draft mDraft;
            PointM mStart;
            double mRunsOnM = 0.0;
        };
        std::vector<Exit> exits;
        const Ring& edge = *mOldEdge;
        for (std::size_t index = 0; index < mLayout->mStreets.size(); ++index) {
            const Street& street = mLayout->mStreets[index];
            if (!street.mIsMainStreet || street.mCentreLine.size() < 2) {
                continue;
            }
            const Path& line = street.mCentreLine;
            // The last point that isn't outside the old edge.
            std::optional<std::size_t> lastIn;
            for (std::size_t i = line.size(); i-- > 0;) {
                if (Locate(edge, line[i]) != RingSide::Outside) {
                    lastIn = i;
                    break;
                }
            }
            if (!lastIn.has_value()) {
                continue;
            }
            const std::size_t last = line.size() - 1;
            Draft draft;
            draft.mStreet.mStart = MainStreetStart::GoesOn;
            draft.mStreet.mOlder = index;
            draft.mName = NameOfOlder(index, 1);
            if (*lastIn == last) {
                if (Locate(edge, line[last]) != RingSide::OnEdge) {
                    continue;
                }
                draft.mFixed = {line[last]};
            } else {
                const PointM from = ToMetres(line[*lastIn]);
                const PointM to = ToMetres(line[*lastIn + 1]);
                const std::vector<double> crossings = CrossingsOnSegment(from, to, edge);
                const double t = crossings.empty() ? 0.0 : *std::ranges::max_element(crossings);
                draft.mFixed = {ToGrid(Between(from, to, t))};
                for (std::size_t i = *lastIn + 1; i <= last; ++i) {
                    if (line[i] != draft.mFixed.back()) {
                        draft.mFixed.push_back(line[i]);
                    }
                }
                draft.mStreet.mTakenPoints = draft.mFixed.size() - 1;
            }
            const Direction own = DirectionFrom(ToMetres(line[last - 1]), ToMetres(line[last]));
            draft.mBent = BentOutwards(own, ToMetres(draft.mFixed.back()), AsideOf(index, 1));
            const PointM start = ToMetres(draft.mFixed.front());
            const double runsOnM = DistanceBetweenM(ToMetres(line[last]), mCentre);
            exits.push_back({.mDraft = std::move(draft), .mStart = start, .mRunsOnM = runsOnM});
        }
        // Two where one leaves the old edge on the other, as a Main Street of a later Phase
        // leaves it on the road through the fields it took over, or starts at the other's last
        // point, are one: the one that runs further on, from the place further along it where one
        // of them leaves.
        std::vector<bool> dropped(exits.size(), false);
        for (std::size_t i = 0; i < exits.size(); ++i) {
            for (std::size_t j = i + 1; j < exits.size(); ++j) {
                if (dropped[i] || dropped[j]) {
                    continue;
                }
                const Path& lineI = mLayout->mStreets[*exits[i].mDraft.mStreet.mOlder].mCentreLine;
                const Path& lineJ = mLayout->mStreets[*exits[j].mDraft.mStreet.mOlder].mCentreLine;
                // One that went on from the other, from its last point, leaves the old edge on it
                // too, though not as a fork leaves the road it parts from (#274).
                const bool goesOn = lineI.back() == lineJ.front() || lineJ.back() == lineI.front();
                if (!goesOn && !LeavesOn(lineJ, exits[i].mStart) &&
                    !LeavesOn(lineI, exits[j].mStart)) {
                    continue;
                }
                const bool keepJ = exits[j].mRunsOnM > exits[i].mRunsOnM;
                Exit& kept = exits[keepJ ? j : i];
                const Exit& other = exits[keepJ ? i : j];
                dropped[keepJ ? i : j] = true;
                const Path& line = keepJ ? lineJ : lineI;
                const Nearest keptAt = NearestOn(line, kept.mStart);
                const Nearest otherAt = NearestOn(line, other.mStart);
                if (otherAt.mAlongM <= keptAt.mAlongM) {
                    continue;
                }
                Draft& draft = kept.mDraft;
                draft.mFixed = {ToGrid(otherAt.mPoint)};
                for (std::size_t k = otherAt.mSegment + 1; k < line.size(); ++k) {
                    if (line[k] != draft.mFixed.back()) {
                        draft.mFixed.push_back(line[k]);
                    }
                }
                draft.mStreet.mTakenPoints = draft.mFixed.size() - 1;
                kept.mStart = ToMetres(draft.mFixed.front());
            }
        }
        for (std::size_t i = 0; i < exits.size(); ++i) {
            if (!dropped[i]) {
                Add(std::move(exits[i].mDraft));
            }
        }
    }

    // The point of a line nearest another one.
    struct Nearest {
        PointM mPoint = {};
        std::size_t mSegment = 0;
        double mDistanceM = 0.0;
        // How far along the line it lies, in metres.
        double mAlongM = 0.0;
    };

    static Nearest NearestOn(const Path& line, const PointM& point) {
        Nearest best{.mDistanceM = -1.0};
        double alongM = 0.0;
        for (std::size_t i = 0; i + 1 < line.size(); ++i) {
            const PointM a = ToMetres(line[i]);
            const PointM b = ToMetres(line[i + 1]);
            const PointM nearest = NearestOnSegment(point, a, b);
            const double distanceM = DistanceBetweenM(point, nearest);
            if (best.mDistanceM < 0.0 || distanceM < best.mDistanceM) {
                best = {.mPoint = nearest,
                        .mSegment = i,
                        .mDistanceM = distanceM,
                        .mAlongM = alongM + DistanceBetweenM(a, nearest)};
            }
            alongM += DistanceBetweenM(a, b);
        }
        return best;
    }

    // Whether a street that leaves the old edge at `exit` leaves it on `line`: within kSameExitM
    // of it, but not where it starts, as a fork starts on the road of its Main Street.
    static bool LeavesOn(const Path& line, const PointM& exit) {
        return NearestOn(line, exit).mDistanceM <= kSameExitM &&
               DistanceBetweenM(exit, ToMetres(line.front())) > kSameExitM;
    }

    void Add(Draft draft) {
        draft.mNumber = mDrafts.size();
        mDrafts.push_back(std::move(draft));
    }

    void SortRound() {
        const Direction east{};
        std::vector<std::pair<double, std::size_t>> keys;
        keys.reserve(mDrafts.size());
        for (std::size_t i = 0; i < mDrafts.size(); ++i) {
            keys.emplace_back(TurnCounterClockwise(east, AtReach(WayOf(mDrafts[i]))), i);
        }
        std::ranges::sort(keys);
        std::vector<Draft> sorted;
        sorted.reserve(mDrafts.size());
        for (const auto& [key, i] : keys) {
            sorted.push_back(std::move(mDrafts[i]));
        }
        mDrafts = std::move(sorted);
    }

    // Whether the ways of drafts `i` and `j` meet other than at points both hold as ends of
    // their segments, and if so whether the straight way of `i` after its fixed points is part of
    // it.
    struct Conflict {
        bool mAny = false;
        bool mFreeOfFirst = false;
        bool mFreeOfSecond = false;
    };

    static Conflict ConflictOf(const Path& a, std::size_t fixedA, const Path& b,
                               std::size_t fixedB) noexcept {
        Conflict conflict;
        for (std::size_t i = 0; i + 1 < a.size(); ++i) {
            for (std::size_t j = 0; j + 1 < b.size(); ++j) {
                if (!MeetWell(a[i], a[i + 1], b[j], b[j + 1])) {
                    conflict.mAny = true;
                    conflict.mFreeOfFirst = conflict.mFreeOfFirst || i + 1 >= fixedA;
                    conflict.mFreeOfSecond = conflict.mFreeOfSecond || j + 1 >= fixedB;
                }
            }
        }
        return conflict;
    }

    // `draft` run straight away from the Centre after its fixed points.
    [[nodiscard]] Draft Straightened(Draft draft) const {
        draft.mStreet.mStraightOut = true;
        draft.mBent = DirectionFrom(mCentre, ToMetres(draft.mFixed.back()));
        return draft;
    }

    // Whether draft `index` may run straight away from the Centre: it doesn't yet, and then
    // wouldn't be one road with another one that holds one of its points, as a fork and its Main
    // Street do where they part: at the reach they would lie no more than kSameExitM apart.
    [[nodiscard]] bool CanStraighten(std::size_t index) const {
        const Draft& draft = mDrafts[index];
        if (draft.mStreet.mStraightOut) {
            return false;
        }
        const PointM straight = PointAtReach(WayOf(Straightened(draft)));
        return std::ranges::none_of(mDrafts, [&](const Draft& other) {
            return &other != &draft &&
                   std::ranges::find_first_of(other.mFixed, draft.mFixed) != other.mFixed.end() &&
                   DistanceBetweenM(PointAtReach(WayOf(other)), straight) <= kSameExitM;
        });
    }

    // Where the way of one would cross another, it runs straight away from the Centre instead.
    void FixCrossings() {
        for (std::size_t pass = 0; pass < mDrafts.size() + 1; ++pass) {
            bool changed = false;
            for (std::size_t i = 0; i < mDrafts.size(); ++i) {
                for (std::size_t j = i + 1; j < mDrafts.size(); ++j) {
                    const Path a = WayOf(mDrafts[i]);
                    const Path b = WayOf(mDrafts[j]);
                    const Conflict conflict =
                        ConflictOf(a, mDrafts[i].mFixed.size(), b, mDrafts[j].mFixed.size());
                    if (!conflict.mAny) {
                        continue;
                    }
                    Draft* straighten = nullptr;
                    if (conflict.mFreeOfFirst && CanStraighten(i)) {
                        straighten = &mDrafts[i];
                    } else if (conflict.mFreeOfSecond && CanStraighten(j)) {
                        straighten = &mDrafts[j];
                    }
                    if (straighten != nullptr) {
                        *straighten = Straightened(*straighten);
                        changed = true;
                    }
                }
            }
            if (!changed) {
                return;
            }
        }
    }

    // The name of a Main Street added to the gap from the one named `first` to the one named
    // `second`.
    [[nodiscard]] std::uint64_t NameOfAdded(std::uint64_t first,
                                            std::uint64_t second) const noexcept {
        return Hash(mRequest.mSeed, StreamId::LaterPhase, mRequest.mPhase,
                    static_cast<std::uint32_t>(LaterRoll::AddedName), first, second);
    }

    // Fills the widest gap that is too wide; false when none is left that can be filled.
    bool FillWidestGap() {
        const Direction east{};
        for (;;) {
            FixCrossings();
            SortRound();
            const std::size_t count = mDrafts.size();
            if (count == 0) {
                AddNewRoad(east, NameOfAdded(0, 0));
                return true;
            }
            std::vector<PointM> atReach;
            std::vector<Direction> directions;
            for (const Draft& draft : mDrafts) {
                atReach.push_back(PointAtReach(WayOf(draft)));
                directions.push_back(DirectionFrom(mCentre, atReach.back()));
            }
            const double widestTurn = TurnCounterClockwise(east, kWidestGap);
            std::optional<std::size_t> widest;
            double widestSoFar = -1.0;
            for (std::size_t i = 0; i < count; ++i) {
                const std::size_t next = (i + 1) % count;
                const double turn =
                    count == 1 ? kWholeTurn : TurnCounterClockwise(directions[i], directions[next]);
                const bool wide = count == 1 || turn > widestTurn ||
                                  DistanceBetweenM(atReach[i], atReach[next]) > kWidestGapM;
                if (wide && turn > widestSoFar && !IsBlocked(MiddleOfGap(directions, i))) {
                    widest = i;
                    widestSoFar = turn;
                }
            }
            if (!widest.has_value()) {
                return false;
            }
            const std::size_t first = *widest;
            const std::size_t second = (first + 1) % count;
            const Direction& a = directions[first];
            const Direction& b = directions[second];
            const Direction middle = MiddleOfGap(directions, first);
            // Each way of filling it is tried in turn, and kept only when the new Main Street lies
            // in the gap and crosses none, and no two others cross because of it.
            const std::vector<Draft> before = mDrafts;
            const std::vector<bool> usedBefore = mUsedEnds;
            const auto keeps = [&](bool hasNew) {
                if (hasNew && Splits(a, count == 1 ? a : b, before)) {
                    return true;
                }
                mDrafts = before;
                mUsedEnds = usedBefore;
                return false;
            };
            if (keeps(TryLane(a, middle))) {
                return true;
            }
            if (count >= 2 && widestSoFar < TurnCounterClockwise(east, kWidestForkGap) &&
                keeps(TryFork(first, second, middle))) {
                return true;
            }
            AddNewRoad(middle, NameOfAdded(mDrafts[first].mName, mDrafts[second].mName));
            if (keeps(true)) {
                return true;
            }
            mBlocked.push_back(middle);
        }
    }

    [[nodiscard]] Direction MiddleOfGap(const std::vector<Direction>& directions,
                                        std::size_t first) const {
        const std::size_t count = directions.size();
        return count == 1 ? Opposite(directions[first])
                          : MiddleOf(directions[first], directions[(first + 1) % count]);
    }

    [[nodiscard]] bool IsBlocked(const Direction& middle) const noexcept {
        return std::ranges::any_of(
            mBlocked, [&](const Direction& blocked) { return Dot(blocked, middle) > kSameGapDot; });
    }

    // Whether the Main Street added last lies in the gap from `a` to `b`, after the crossings
    // are fixed, and crosses no other, and no two others cross that didn't in `before`, the drafts
    // without it.
    bool Splits(const Direction& a, const Direction& b, const std::vector<Draft>& before) {
        FixCrossings();
        const Draft& added = mDrafts.back();
        const Path way = WayOf(added);
        const Direction at = AtReach(way);
        const double turn = TurnCounterClockwise(a, at);
        const double gap =
            a.mEast == b.mEast && a.mNorth == b.mNorth ? kWholeTurn : TurnCounterClockwise(a, b);
        if (!(turn > 0.0 && turn < gap)) {
            return false;
        }
        const auto cross = [&](const Draft& one, const Draft& other) {
            return ConflictOf(WayOf(one), 0, WayOf(other), 0).mAny;
        };
        for (std::size_t i = 0; i + 1 < mDrafts.size(); ++i) {
            if (cross(mDrafts[i], added)) {
                return false;
            }
            // Fixing its crossings may have straightened another one onto a third.
            for (std::size_t j = i + 1; j + 1 < mDrafts.size(); ++j) {
                if (cross(mDrafts[i], mDrafts[j]) && !cross(before[i], before[j])) {
                    return false;
                }
            }
        }
        return !EntersOldEdge(way) &&
               (added.mStreet.mStart != MainStreetStart::Fork || KeepsOffOldEdge(way));
    }

    // Whether `way`, after its first kForkClearM, keeps kForkKeepsOffM from the old edge.
    [[nodiscard]] bool KeepsOffOldEdge(const Path& way) const {
        double leftM = kForkClearM;
        for (std::size_t i = 0; i + 1 < way.size(); ++i) {
            PointM from = ToMetres(way[i]);
            const PointM to = ToMetres(way[i + 1]);
            const double lengthM = DistanceBetweenM(from, to);
            if (lengthM <= leftM) {
                leftM -= lengthM;
                continue;
            }
            from = Between(from, to, leftM / lengthM);
            leftM = 0.0;
            const Ring& edge = *mOldEdge;
            for (std::size_t k = 0; k < edge.size(); ++k) {
                const PointM a = ToMetres(edge[k]);
                const PointM b = ToMetres(edge[(k + 1) % edge.size()]);
                const double nearestM =
                    std::min({DistanceBetweenM(a, NearestOnSegment(a, from, to)),
                              DistanceBetweenM(b, NearestOnSegment(b, from, to)),
                              DistanceBetweenM(from, NearestOnSegment(from, a, b)),
                              DistanceBetweenM(to, NearestOnSegment(to, a, b))});
                if (nearestM < kForkKeepsOffM ||
                    !CrossingsOnSegment(from, to, Ring{edge[k], edge[(k + 1) % edge.size()]})
                         .empty()) {
                    return false;
                }
            }
        }
        return true;
    }

    // Whether `point` lies within `distanceM` of the old edge.
    [[nodiscard]] bool NearOldEdge(const PointM& point, double distanceM) const {
        return NearestOnRing(point, *mOldEdge).mDistanceM < distanceM;
    }

    // Whether `way` crosses the old edge anywhere but near where it starts.
    [[nodiscard]] bool EntersOldEdge(const Path& way) const {
        const PointM start = ToMetres(way.front());
        for (std::size_t i = 0; i + 1 < way.size(); ++i) {
            const PointM from = ToMetres(way[i]);
            const PointM to = ToMetres(way[i + 1]);
            for (const double t : CrossingsOnSegment(from, to, *mOldEdge)) {
                if (DistanceBetweenM(Between(from, to, t), start) > kLeavesOldEdgeM) {
                    return true;
                }
            }
        }
        return false;
    }

    bool TryLane(const Direction& a, const Direction& middle) {
        const Direction quarter = MiddleOf(a, middle);
        const double within = Dot(quarter, middle);
        std::optional<std::size_t> best;
        double bestDot = within;
        for (std::size_t i = 0; i < mEnds.size(); ++i) {
            if (mUsedEnds[i]) {
                continue;
            }
            const double dot = Dot(DirectionFrom(mCentre, ToMetres(mEnds[i].mPoint)), middle);
            if (dot > bestDot) {
                best = i;
                bestDot = dot;
            }
        }
        if (!best.has_value()) {
            return false;
        }
        mUsedEnds[*best] = true;
        const OlderEnd& end = mEnds[*best];
        const Path& line = mLayout->mStreets[end.mStreet].mCentreLine;
        const std::size_t lineEnd = end.mPoint == line.back() ? 1 : 0;
        Draft draft;
        draft.mName = NameOfOlder(end.mStreet, lineEnd);
        draft.mStreet.mStart = MainStreetStart::Lane;
        draft.mStreet.mOlder = end.mStreet;
        draft.mFixed = {end.mPoint};
        draft.mBent =
            BentOutwards(end.mArriving, ToMetres(end.mPoint), AsideOf(end.mStreet, lineEnd));
        Add(std::move(draft));
        return true;
    }

    bool TryFork(std::size_t first, std::size_t second, const Direction& middle) {
        const std::uint64_t firstName = mDrafts[first].mName;
        const std::uint64_t secondName = mDrafts[second].mName;
        const bool takeFirst = Roll(mRequest, LaterRoll::ForkSide, firstName, secondName) < 0.5;
        std::size_t parent = takeFirst ? first : second;
        if (mDrafts[parent].mStreet.mStart == MainStreetStart::Fork) {
            parent = takeFirst ? second : first;
            if (mDrafts[parent].mStreet.mStart == MainStreetStart::Fork) {
                return false;
            }
        }
        Draft& from = mDrafts[parent];
        const double alongM =
            kForkFromM + (kForkSpreadM * Roll(mRequest, LaterRoll::ForkAt, firstName, secondName));
        // Walk the way of the parent that far from where it starts.
        const Path way = WayOf(from);
        double leftM = alongM;
        std::optional<GridPoint> fork;
        std::size_t segment = 0;
        for (std::size_t i = 0; i + 1 < way.size(); ++i) {
            const PointM a = ToMetres(way[i]);
            const PointM b = ToMetres(way[i + 1]);
            const double lengthM = DistanceBetweenM(a, b);
            if (lengthM >= leftM) {
                fork = ToGrid(Between(a, b, leftM / lengthM));
                segment = i;
                break;
            }
            leftM -= lengthM;
        }
        if (!fork.has_value()) {
            return false;
        }
        // On the road through the fields that the parent takes over, the fork leaves at a point of
        // that road, so that the older street holds it too.
        if (from.mStreet.mOlder.has_value() && segment < from.mStreet.mTakenPoints) {
            const Path& older = mLayout->mStreets[*from.mStreet.mOlder].mCentreLine;
            const PointM at = ToMetres(*fork);
            std::optional<GridPoint> snapped;
            for (const std::size_t end : {segment, segment + 1}) {
                const GridPoint& point = way[end];
                if (std::ranges::find(older, point) != older.end() &&
                    (!snapped.has_value() || DistanceBetweenM(at, ToMetres(point)) <
                                                 DistanceBetweenM(at, ToMetres(*snapped)))) {
                    snapped = point;
                }
            }
            if (snapped.has_value()) {
                fork = snapped;
            }
        }
        // A fork that parts near or beyond the reach lies on its Main Street there, so it doesn't
        // split the gap.
        if (NearOldEdge(ToMetres(*fork), kForkClearM) ||
            DistanceBetweenM(ToMetres(*fork), mCentre) + kForkWithinReachM > mRequest.mReachM) {
            return false;
        }
        // A fork into a gap beside another fork of the same Main Street parts at least
        // kForksApartM from it, or else where that one does: a little beside it, the two could run
        // along about the same road.
        const Draft& beside = mDrafts[parent == first ? second : first];
        if (beside.mStreet.mForkOf == from.mNumber &&
            DistanceBetweenM(ToMetres(beside.mFixed.front()), ToMetres(*fork)) < kForksApartM) {
            fork = beside.mFixed.front();
        }
        // The parent holds the point: as one it holds already, such as where another fork parts,
        // within its fixed points, or as their new last one.
        if (std::ranges::find(from.mFixed, *fork) != from.mFixed.end()) {
            // Nothing to add.
        } else if (segment + 1 < from.mFixed.size()) {
            if (*fork != from.mFixed[segment] && *fork != from.mFixed[segment + 1]) {
                from.mFixed.insert(from.mFixed.begin() + static_cast<std::ptrdiff_t>(segment) + 1,
                                   *fork);
                if (segment < from.mStreet.mTakenPoints) {
                    ++from.mStreet.mTakenPoints;
                }
            }
        } else if (*fork != from.mFixed.back()) {
            from.mFixed.push_back(*fork);
        }
        const PointM forkM = ToMetres(*fork);
        const double headsM =
            std::max(mRequest.mReachM, DistanceBetweenM(forkM, mCentre) + kForkHeadsBeyondM);
        Draft draft;
        draft.mName = NameOfAdded(firstName, secondName);
        draft.mStreet.mStart = MainStreetStart::Fork;
        draft.mStreet.mForkOf = from.mNumber;
        draft.mFixed = {*fork};
        draft.mBent = DirectionFrom(forkM, Moved(mCentre, middle, headsM));
        Add(std::move(draft));
        return true;
    }

    void AddNewRoad(const Direction& direction, std::uint64_t name) {
        const double outM = RayOutM(mCentre, direction, *mOldEdge);
        Draft draft;
        draft.mName = name;
        draft.mStreet.mStart = MainStreetStart::NewRoad;
        draft.mFixed = {ToGrid(Moved(mCentre, direction, outM))};
        draft.mBent = direction;
        Add(std::move(draft));
    }

    const Layout* mLayout;
    MainStreetsRequest mRequest;
    PointM mCentre;
    double mFarM;
    const Ring* mOldEdge = nullptr;
    std::vector<OlderEnd> mEnds;
    std::vector<bool> mUsedEnds;
    std::vector<Draft> mDrafts;
    // The middles of gaps that nothing could fill.
    std::vector<Direction> mBlocked;
};

} // namespace

Ring OldEdgeOf(const Layout& layout) {
    std::vector<Ring> rings;
    for (const District& district : layout.mDistricts) {
        rings.insert(rings.end(), district.mOutline.begin(), district.mOutline.end());
    }
    if (rings.empty()) {
        return {};
    }
    const std::optional<std::vector<Rings>> areas =
        BooleanAreas(BooleanOperation::Union, rings, {});
    if (!areas.has_value() || areas->empty()) {
        return {};
    }
    return OuterRingOfLargest(*areas);
}

std::vector<OlderEnd> OlderEndsAt(const Layout& layout, const Ring& oldEdge) {
    // How many streets hold each point.
    std::map<std::pair<std::int64_t, std::int64_t>, std::size_t> holders;
    for (const Street& street : layout.mStreets) {
        std::vector<std::pair<std::int64_t, std::int64_t>> points;
        for (const GridPoint& point : street.mCentreLine) {
            points.emplace_back(point.mEast, point.mNorth);
        }
        std::ranges::sort(points);
        const auto [first, last] = std::ranges::unique(points);
        points.erase(first, last);
        for (const auto& point : points) {
            ++holders[point];
        }
    }
    const PointM centre = ToMetres(layout.mCentre);
    std::vector<OlderEnd> ends;
    if (oldEdge.empty()) {
        return ends;
    }
    for (std::size_t index = 0; index < layout.mStreets.size(); ++index) {
        const Street& street = layout.mStreets[index];
        const Path& line = street.mCentreLine;
        if (street.mIsMainStreet || line.size() < 2) {
            continue;
        }
        for (const bool isLast : {false, true}) {
            const GridPoint& end = isLast ? line.back() : line.front();
            const GridPoint& before = isLast ? line[line.size() - 2] : line[1];
            if (holders[{end.mEast, end.mNorth}] > 1) {
                continue;
            }
            const PointM endM = ToMetres(end);
            const double nearestM = NearestOnRing(endM, oldEdge).mDistanceM;
            const Direction arriving = DirectionFrom(ToMetres(before), endM);
            if (nearestM > kEndsAtEdgeM || !(Dot(arriving, DirectionFrom(centre, endM)) > 0.0)) {
                continue;
            }
            ends.push_back({.mStreet = index,
                            .mPoint = end,
                            .mArriving = arriving,
                            .mWidthM = 2.0 * GuToMetres(street.mHalfWidthGu)});
        }
    }
    return ends;
}

Direction MiddleOf(const Direction& from, const Direction& to) noexcept {
    const double east = from.mEast + to.mEast;
    const double north = from.mNorth + to.mNorth;
    const double turn = TurnCounterClockwise(from, to);
    if (turn == 0.0) {
        return Opposite(from);
    }
    if (std::abs(east) + std::abs(north) < kOppositeSum) {
        return LeftOf(from);
    }
    const Direction sum = Normalised(east, north);
    return turn > 2.0 ? Opposite(sum) : sum;
}

double RayOutM(const PointM& from, const Direction& direction, const Ring& ring) {
    double farthestM = 0.0;
    for (const RingCrossing& crossing :
         CrossingsWithRing(from, direction.mEast, direction.mNorth, ring)) {
        farthestM = std::max(farthestM, crossing.mAlong);
    }
    return farthestM;
}

double LaterRandom(std::uint64_t seed, std::size_t phase, LaterRoll roll, std::uint64_t a,
                   std::uint64_t b) noexcept {
    return ToUnitDouble(
        Hash(seed, StreamId::LaterPhase, phase, static_cast<std::uint32_t>(roll), a, b));
}

std::vector<RingCrossing> CrossingsWithRing(const PointM& from, double towardsEastM,
                                            double towardsNorthM, const Ring& ring) {
    std::vector<RingCrossing> crossings;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const PointM a = ToMetres(ring[i]);
        const PointM b = ToMetres(ring[(i + 1) % ring.size()]);
        const double edgeEastM = b.mEastM - a.mEastM;
        const double edgeNorthM = b.mNorthM - a.mNorthM;
        const double across = CrossOf(towardsEastM, towardsNorthM, edgeEastM, edgeNorthM);
        if (across == 0.0) {
            continue;
        }
        const double offEastM = a.mEastM - from.mEastM;
        const double offNorthM = a.mNorthM - from.mNorthM;
        const double along = CrossOf(offEastM, offNorthM, edgeEastM, edgeNorthM) / across;
        const double onEdge = CrossOf(offEastM, offNorthM, towardsEastM, towardsNorthM) / across;
        if (onEdge >= 0.0 && onEdge <= 1.0) {
            crossings.push_back({.mAlong = along, .mEdge = i, .mOnEdge = onEdge});
        }
    }
    return crossings;
}

RingPlace NearestOnRing(const PointM& point, const Ring& ring) {
    CITY_GRAMMAR_ASSERT(!ring.empty(), "NearestOnRing needs a ring with a point");
    RingPlace best{.mDistanceM = -1.0};
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const PointM a = ToMetres(ring[i]);
        const PointM b = ToMetres(ring[(i + 1) % ring.size()]);
        const PointM nearest = NearestOnSegment(point, a, b);
        const double distanceM = DistanceBetweenM(point, nearest);
        if (best.mDistanceM < 0.0 || distanceM < best.mDistanceM) {
            const double lengthM = DistanceBetweenM(a, b);
            best = {.mEdge = i,
                    .mOnEdge = lengthM > 0.0 ? DistanceBetweenM(a, nearest) / lengthM : 0.0,
                    .mPoint = nearest,
                    .mDistanceM = distanceM};
        }
    }
    return best;
}

double WhereItReaches(const PointM& from, const PointM& to, const PointM& centre,
                      double distanceM) noexcept {
    // Where |from + t (to - from) - centre| = distanceM.
    const double alongEastM = to.mEastM - from.mEastM;
    const double alongNorthM = to.mNorthM - from.mNorthM;
    const double offEastM = from.mEastM - centre.mEastM;
    const double offNorthM = from.mNorthM - centre.mNorthM;
    const double a = (alongEastM * alongEastM) + (alongNorthM * alongNorthM);
    const double b = 2.0 * ((offEastM * alongEastM) + (offNorthM * alongNorthM));
    const double c = (offEastM * offEastM) + (offNorthM * offNorthM) - (distanceM * distanceM);
    const double root = std::sqrt(std::max(0.0, (b * b) - (4.0 * a * c)));
    return a > 0.0 ? std::clamp((-b + root) / (2.0 * a), 0.0, 1.0) : 1.0;
}

Ring OuterRingOfLargest(const std::vector<Rings>& areas) {
    CITY_GRAMMAR_ASSERT(!areas.empty(), "OuterRingOfLargest needs an area");
    const Rings* largest = &areas.front();
    for (const Rings& area : areas) {
        if (TwiceSignedArea(area.front()) > TwiceSignedArea(largest->front())) {
            largest = &area;
        }
    }
    return largest->front();
}

LaterMainStreets PlanMainStreets(const Layout& layout, const MainStreetsRequest& request) {
    CITY_GRAMMAR_ASSERT(!layout.mDistricts.empty(), "PlanMainStreets needs an older District");
    CITY_GRAMMAR_ASSERT(request.mWidthM > 0.0 && request.mReachM > 0.0,
                        "PlanMainStreets needs a width and a reach above 0");
    return Planner(layout, request).Plan();
}

} // namespace CityGrammar::Detail
