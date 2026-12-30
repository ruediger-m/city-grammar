#include "Growth/PhaseOutline.hpp"

#include "Basics/Hash.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/ConvexPieces.hpp"
#include "Growth/Directions.hpp"
#include "Growth/MainStreets.hpp"
#include "Growth/PieceStreets.hpp"
#include "Layout/Layout.hpp"

#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

constexpr double kPi = 3.141592653589793;

// About 57 degrees, one radian, beyond which a side gets two points on its edge at least. Its
// cosine and sine are constants.
constexpr Direction kTwoPointsBeyond = {.mEast = 0.5403023058681398, .mNorth = 0.8414709848078965};

// How often the size and the part are halved while they are looked for.
constexpr int kSearchSteps = 48;

// How often the points of an edge that crosses the border street move out, and how far each
// time, in metres.
constexpr std::size_t kPushRounds = 8;
constexpr double kPushM = 15.0;

// How far the reach may go at most, as a share of how far the Main Streets run.
constexpr double kFarthestShare = 1.0 / 1.25;

Unexpected Mistake(std::string message) {
    return Unexpected(Error{.mCode = ErrorCode::OutOfRange, .mMessage = std::move(message)});
}

double CrossOf(double aEast, double aNorth, double bEast, double bNorth) noexcept {
    return (aEast * bNorth) - (aNorth * bEast);
}

// A place on the border ring: on edge mEdge, mAlong of the way from its first point to the next.
struct BorderAt {
    std::size_t mEdge = 0;
    double mAlong = 0.0;
    GridPoint mPoint = {};
};

// Where a ray from `from` in `direction` crosses `ring`: the farthest crossing, or the nearest
// one ahead, within `withinM`.
std::optional<std::pair<double, BorderAt>> RayHit(const PointM& from, const Direction& direction,
                                                  const Ring& ring, bool farthest, double withinM) {
    std::optional<std::pair<double, BorderAt>> hit;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const PointM a = ToMetres(ring[i]);
        const PointM b = ToMetres(ring[(i + 1) % ring.size()]);
        const double ex = b.mEastM - a.mEastM;
        const double ey = b.mNorthM - a.mNorthM;
        const double den = CrossOf(direction.mEast, direction.mNorth, ex, ey);
        if (den == 0.0) {
            continue;
        }
        const double offEast = a.mEastM - from.mEastM;
        const double offNorth = a.mNorthM - from.mNorthM;
        const double t = CrossOf(offEast, offNorth, ex, ey) / den;
        const double s = CrossOf(offEast, offNorth, direction.mEast, direction.mNorth) / den;
        if (s < 0.0 || s > 1.0 || t <= 0.0 || t > withinM) {
            continue;
        }
        if (!hit.has_value() || (farthest ? t > hit->first : t < hit->first)) {
            hit = std::pair{t, BorderAt{.mEdge = i,
                                        .mAlong = std::min(s, 1.0),
                                        .mPoint = ToGrid(Moved(from, direction, t))}};
        }
    }
    return hit;
}

// The nearest place on `ring` to `point`.
BorderAt NearestOnRing(const PointM& point, const Ring& ring) {
    BorderAt best;
    double bestM = -1.0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const PointM a = ToMetres(ring[i]);
        const PointM b = ToMetres(ring[(i + 1) % ring.size()]);
        const PointM nearest = NearestOnSegment(point, a, b);
        const double distanceM = DistanceBetweenM(point, nearest);
        if (bestM < 0.0 || distanceM < bestM) {
            const double lengthM = DistanceBetweenM(a, b);
            bestM = distanceM;
            best = {.mEdge = i,
                    .mAlong = lengthM > 0.0 ? DistanceBetweenM(a, nearest) / lengthM : 0.0,
                    .mPoint = ToGrid(nearest)};
        }
    }
    return best;
}

// Where `line` is cut at `distanceM` from `centre`: its points up to the first that lies that far,
// and the point between where it gets there. At least its first point.
Path CutAt(const Path& line, const PointM& centre, double distanceM) {
    Path cut = {line.front()};
    for (std::size_t i = 1; i < line.size(); ++i) {
        const PointM previous = ToMetres(line[i - 1]);
        const PointM next = ToMetres(line[i]);
        if (DistanceBetweenM(next, centre) < distanceM) {
            cut.push_back(line[i]);
            continue;
        }
        const double dx = next.mEastM - previous.mEastM;
        const double dy = next.mNorthM - previous.mNorthM;
        const double px = previous.mEastM - centre.mEastM;
        const double py = previous.mNorthM - centre.mNorthM;
        const double a = (dx * dx) + (dy * dy);
        const double b = 2.0 * ((px * dx) + (py * dy));
        const double c = (px * px) + (py * py) - (distanceM * distanceM);
        const double root = std::sqrt(std::max(0.0, (b * b) - (4.0 * a * c)));
        const double t = a > 0.0 ? std::clamp((-b + root) / (2.0 * a), 0.0, 1.0) : 1.0;
        const GridPoint tip = ToGrid(Between(previous, next, t));
        if (tip != cut.back()) {
            cut.push_back(tip);
        }
        return cut;
    }
    return cut;
}

// A Main Street as the sides see it: from the border street outwards.
struct StreetLine {
    // From where it starts to where it crosses the border street, that point last.
    Path mInner = {};
    // From where it crosses the border street outwards. A fork has the way of its Main Street
    // there up to where it parts.
    Path mOuter = {};
    // The index in mOuter of the first point of its own way.
    std::size_t mOwnFrom = 0;
    // Where it crosses the border street.
    BorderAt mCrossing = {};
};

// A side, as far as it doesn't depend on the size.
struct SideFrame {
    std::size_t mFirst = 0;
    std::size_t mSecond = 0;
    // Whether it is the land between a Main Street and its fork.
    bool mForkLand = false;
    // The directions at the reach of its two Main Streets, and three between them in equal turns.
    std::array<Direction, 5> mAnchors = {};
    // The share of the side, from its first Main Street, of each point of its edge.
    std::vector<double> mShares = {};
    std::vector<Direction> mDirections = {};
    // How far its old edge lies from the Centre in its middle, in metres.
    double mOldM = 0.0;
};

// A side at one size.
struct SideShape {
    Ring mRing = {};
    std::vector<LandEdge> mEdges = {};
    // The land of the side and of the old edge in front of it, from the Centre.
    Ring mWedge = {};
    // The border street, from the first Main Street to the second or the end of the part.
    Path mBorder = {};
    std::vector<OlderStreetEnd> mOlder = {};
    // How far each of its Main Streets is built, as its part of the ring from the border street.
    Path mFirstLine = {};
    Path mSecondLine = {};
    double mSquareM = 0.0;
};

// The land of an older street led on to the border street.
struct LedOn {
    OlderStreetEnd mEnd = {};
    BorderAt mAt = {};
};

class OutlineSketch {
public:
    OutlineSketch(const Layout& layout, const LaterMainStreets& mainStreets,
                  const OutlineRequest& request)
        : mMain(&mainStreets), mRequest(request), mCentre(ToMetres(mainStreets.mCentre)) {
        mValid = mainStreets.mStreets.size() >= 2 && mainStreets.mOldEdge.size() >= 3 &&
                 MakeBorder() && MakeLines() && MakeFrames(layout);
    }

    [[nodiscard]] bool IsValid() const noexcept { return mValid; }
    [[nodiscard]] std::size_t SideCount() const noexcept { return mFrames.size(); }
    [[nodiscard]] const SideFrame& Frame(std::size_t side) const noexcept { return mFrames[side]; }

    // How far the sides can reach at most, in metres.
    [[nodiscard]] double FarthestM() const noexcept {
        double nearestM = -1.0;
        for (const LaterMainStreet& street : mMain->mStreets) {
            const double farM = DistanceBetweenM(ToMetres(street.mWay.back()), mCentre);
            if (nearestM < 0.0 || farM < nearestM) {
                nearestM = farM;
            }
        }
        return nearestM * kFarthestShare;
    }

    // The radius of a circle as large as the old place, in metres.
    [[nodiscard]] double OldRadiusM() const noexcept {
        return std::sqrt(TwiceAreaToSquareMetres(TwiceSignedArea(mMain->mOldEdge)) / kPi);
    }

    // The side `side` at the reach `reachM`, with the sides `built` built, or a part of it.
    [[nodiscard]] SideShape Shape(std::size_t side, double reachM, const std::vector<bool>& built,
                                  std::optional<double> part) const {
        const SideFrame& frame = mFrames[side];
        const std::size_t count = mFrames.size();
        const bool stopsFirst = !part.has_value() && !built[(side + count - 1) % count];
        const bool stopsSecond = !part.has_value() && !built[(side + 1) % count];
        const StreetLine& first = mLines[frame.mFirst];
        const StreetLine& second = mLines[frame.mSecond];
        Path firstOuter = first.mOuter;
        Path secondOuter = second.mOuter;
        if (frame.mForkLand) {
            // Both run along the same way up to the fork: the land starts where they part.
            std::size_t common = 0;
            while (common < firstOuter.size() && common < secondOuter.size() &&
                   firstOuter[common] == secondOuter[common]) {
                ++common;
            }
            const auto from = static_cast<std::ptrdiff_t>(common == 0 ? 0 : common - 1);
            firstOuter.erase(firstOuter.begin(), firstOuter.begin() + from);
            secondOuter.erase(secondOuter.begin(), secondOuter.begin() + from);
        }
        SideShape shape;
        const double firstTipM = TipM(frame.mFirst, reachM, stopsFirst, firstOuter);
        const double secondTipM = TipM(frame.mSecond, reachM, stopsSecond, secondOuter);
        // The points of the edge between the tips, those that lie between them.
        const Path firstAtStart = CutAt(firstOuter, mCentre, firstTipM);
        const Direction firstTip = DirectionFrom(mCentre, ToMetres(firstAtStart.back()));
        const double turnToSecond =
            part.has_value()
                ? 4.0
                : TurnCounterClockwise(
                      firstTip,
                      DirectionFrom(mCentre,
                                    ToMetres(CutAt(secondOuter, mCentre, secondTipM).back())));
        std::vector<std::size_t> kept;
        for (std::size_t i = 0; i < frame.mShares.size(); ++i) {
            if (part.has_value() && frame.mShares[i] >= *part) {
                break;
            }
            // A point that doesn't lie between the tips would make the ring cross itself.
            const double turn = TurnCounterClockwise(firstTip, frame.mDirections[i]);
            if (turn > 0.0 && turn < turnToSecond) {
                kept.push_back(i);
            }
        }
        const Direction endDirection = part.has_value() ? DirectionAt(frame, *part) : Direction{};
        // Where the edge would cross the border street, its points move out until it doesn't.
        std::vector<double> extraM(kept.size() + 2, 0.0);
        Path edge;
        for (std::size_t round = 0; round < kPushRounds; ++round) {
            shape.mFirstLine = CutAt(firstOuter, mCentre, firstTipM + extraM.front());
            edge = {shape.mFirstLine.back()};
            for (std::size_t k = 0; k < kept.size(); ++k) {
                const std::size_t i = kept[k];
                const double share = frame.mShares[i];
                const double moves =
                    1.0 + ((Roll(LaterRoll::EdgePoint, side, i) - 0.5) * 2.0 * kEdgeMoves);
                edge.push_back(EdgePoint(frame.mDirections[i], reachM * ShapeOf(share) * moves,
                                         share, stopsFirst, stopsSecond, extraM[k + 1]));
            }
            if (part.has_value()) {
                edge.push_back(EdgePoint(endDirection, reachM * ShapeOf(*part), *part, false, false,
                                         extraM.back()));
            } else {
                shape.mSecondLine = CutAt(secondOuter, mCentre, secondTipM + extraM.back());
                edge.push_back(shape.mSecondLine.back());
            }
            bool crosses = false;
            for (std::size_t k = 0; k + 1 < edge.size(); ++k) {
                if (CrossesBorder(edge[k], edge[k + 1])) {
                    crosses = true;
                    extraM[k] += kPushM;
                    extraM[k + 1] += kPushM;
                }
            }
            if (!crosses) {
                break;
            }
        }
        // The ring: out along the first Main Street, along the edge, back along the second, and
        // along the border street back to the start.
        const auto add = [&](const GridPoint& point, const LandEdge& edgeBefore) {
            if (!shape.mRing.empty() && shape.mRing.back() == point) {
                return;
            }
            if (!shape.mRing.empty()) {
                shape.mEdges.push_back(edgeBefore);
            }
            shape.mRing.push_back(point);
        };
        const LandEdge mainEdge{.mHalfWidthGu = MetresToGu(mMain->mWidthM / 2.0),
                                .mIsMainStreet = true};
        const LandEdge borderEdge{.mHalfWidthGu = MetresToGu(mRequest.mValues.mBorderWidthM / 2.0),
                                  .mIsBorder = true};
        const LandEdge noStreet{};
        std::size_t chainEnd = 0;
        for (const GridPoint& point : shape.mFirstLine) {
            add(point, mainEdge);
        }
        for (std::size_t k = 1; k + 1 < edge.size(); ++k) {
            add(edge[k], noStreet);
        }
        if (part.has_value()) {
            const GridPoint& end = edge.back();
            add(end, noStreet);
            const std::optional<std::pair<double, BorderAt>> back =
                RayHit(mCentre, endDirection, mBorder, true, 1e9);
            const BorderAt at =
                back.has_value() ? back->second : NearestOnRing(ToMetres(end), mBorder);
            add(at.mPoint, noStreet);
            chainEnd = shape.mRing.size();
            AddBorder(shape, at, first.mCrossing, borderEdge);
        } else {
            for (std::size_t i = shape.mSecondLine.size(); i-- > 0;) {
                add(shape.mSecondLine[i], i + 1 == shape.mSecondLine.size() ? noStreet : mainEdge);
            }
            if (frame.mForkLand && shape.mRing.size() > 1 &&
                shape.mRing.back() == shape.mRing.front()) {
                // The last point is where they part, the first one again.
                shape.mRing.pop_back();
                shape.mEdges.pop_back();
            }
            chainEnd = shape.mRing.size();
            if (!frame.mForkLand) {
                AddBorder(shape, second.mCrossing, first.mCrossing, borderEdge);
            }
        }
        // The edge back to the first point.
        shape.mEdges.push_back(frame.mForkLand && !part.has_value() ? mainEdge : borderEdge);
        if (frame.mForkLand && !part.has_value()) {
            shape.mWedge = shape.mRing;
        } else {
            // From the Centre, along the first Main Street to the border street, along the ring
            // without the border street, and back along the second one.
            shape.mWedge = {mMain->mCentre};
            shape.mWedge.insert(shape.mWedge.end(), first.mInner.begin(), first.mInner.end() - 1);
            for (std::size_t i = 0; i < chainEnd; ++i) {
                if (shape.mWedge.back() != shape.mRing[i]) {
                    shape.mWedge.push_back(shape.mRing[i]);
                }
            }
            if (!part.has_value()) {
                for (std::size_t i = second.mInner.size() - 1; i-- > 0;) {
                    shape.mWedge.push_back(second.mInner[i]);
                }
            }
        }
        shape.mSquareM = TwiceAreaToSquareMetres(TwiceSignedArea(shape.mRing));
        return shape;
    }

    // The land of the sides `sides` at the reach `reachM`, or of a part of one, in square metres.
    [[nodiscard]] double SquareMAt(const std::vector<std::size_t>& sides, double reachM,
                                   std::optional<double> part) const {
        const std::vector<bool> built = BuiltOf(sides);
        double squareM = 0.0;
        for (const std::size_t side : sides) {
            squareM += Shape(side, reachM, built, part).mSquareM;
        }
        return squareM;
    }

    [[nodiscard]] std::vector<bool> BuiltOf(const std::vector<std::size_t>& sides) const {
        std::vector<bool> built(mFrames.size(), false);
        for (const std::size_t side : sides) {
            built[side] = true;
        }
        return built;
    }

    [[nodiscard]] const StreetLine& Line(std::size_t street) const noexcept {
        return mLines[street];
    }

    [[nodiscard]] double Roll(LaterRoll roll, std::uint64_t a, std::uint64_t b = 0) const noexcept {
        return ToUnitDouble(Hash(mRequest.mSeed, StreamId::LaterPhase, mRequest.mPhase,
                                 static_cast<std::uint32_t>(roll), a, b));
    }

    [[nodiscard]] const PointM& Centre() const noexcept { return mCentre; }

private:
    // The border street: the old edge grown by half its width, its narrow bends closed, never
    // nearer the old edge than that.
    bool MakeBorder() {
        const std::array<Ring, 1> old = {mMain->mOldEdge};
        const std::int64_t halfGu = MetresToGu(mRequest.mValues.mBorderWidthM / 2.0);
        const std::int64_t closeGu = MetresToGu(kBorderSmoothingM);
        const std::optional<Rings> grown = OffsetRings(old, halfGu, OffsetJoin::Mitre);
        const std::optional<Rings> wider = OffsetRings(old, halfGu + closeGu, OffsetJoin::Mitre);
        if (!grown.has_value() || !wider.has_value()) {
            return false;
        }
        const std::optional<Rings> closed = OffsetRings(*wider, -closeGu, OffsetJoin::Mitre);
        if (!closed.has_value()) {
            return false;
        }
        const std::optional<std::vector<Rings>> areas =
            BooleanAreas(BooleanOperation::Union, *grown, *closed);
        if (!areas.has_value() || areas->empty()) {
            return false;
        }
        const Rings* largest = &areas->front();
        for (const Rings& area : *areas) {
            if (TwiceSignedArea(area.front()) > TwiceSignedArea(largest->front())) {
                largest = &area;
            }
        }
        mBorder = largest->front();
        DropStraightPoints(mBorder);
        return mBorder.size() >= 3;
    }

    // Where each Main Street crosses the border street.
    bool MakeLines() {
        const std::vector<LaterMainStreet>& streets = mMain->mStreets;
        mLines.resize(streets.size());
        for (std::size_t i = 0; i < streets.size(); ++i) {
            if (streets[i].mStart != MainStreetStart::Fork) {
                mLines[i] = LineOf(streets[i].mWay);
            }
        }
        for (std::size_t i = 0; i < streets.size(); ++i) {
            const std::optional<std::size_t> forkOf = streets[i].mForkOf;
            if (streets[i].mStart != MainStreetStart::Fork || !forkOf.has_value()) {
                continue;
            }
            const StreetLine& parent = mLines[*forkOf];
            const GridPoint& fork = streets[i].mWay.front();
            const auto at = std::ranges::find(parent.mOuter, fork);
            if (at == parent.mOuter.end()) {
                return false;
            }
            StreetLine line{.mInner = parent.mInner, .mCrossing = parent.mCrossing};
            line.mOuter.assign(parent.mOuter.begin(), at + 1);
            line.mOwnFrom = line.mOuter.size() - 1;
            line.mOuter.insert(line.mOuter.end(), streets[i].mWay.begin() + 1,
                               streets[i].mWay.end());
            mLines[i] = std::move(line);
        }
        return true;
    }

    [[nodiscard]] StreetLine LineOf(const Path& way) const {
        StreetLine line;
        const PointM start = ToMetres(way.front());
        if (Locate(mBorder, way.front()) == RingSide::Outside) {
            // It starts outside the border street: it holds the nearest point of it.
            line.mCrossing = NearestOnRing(start, mBorder);
            line.mInner = {way.front()};
            line.mOuter = way;
            return line;
        }
        // Where it leaves the border street for the last time.
        std::size_t lastIn = 0;
        for (std::size_t i = 0; i < way.size(); ++i) {
            if (Locate(mBorder, way[i]) != RingSide::Outside) {
                lastIn = i;
            }
        }
        for (std::size_t i = lastIn; i + 1 < way.size(); ++i) {
            const PointM from = ToMetres(way[i]);
            const PointM to = ToMetres(way[i + 1]);
            const double lengthM = DistanceBetweenM(from, to);
            const std::optional<std::pair<double, BorderAt>> hit =
                RayHit(from, DirectionFrom(from, to), mBorder, true, lengthM);
            line.mCrossing = hit.has_value() ? hit->second : NearestOnRing(to, mBorder);
            line.mInner.assign(way.begin(), way.begin() + static_cast<std::ptrdiff_t>(i) + 1);
            if (way[i] != line.mCrossing.mPoint) {
                line.mInner.push_back(line.mCrossing.mPoint);
            }
            line.mOuter = {line.mCrossing.mPoint};
            for (std::size_t j = i + 1; j < way.size(); ++j) {
                if (way[j] != line.mOuter.back()) {
                    line.mOuter.push_back(way[j]);
                }
            }
            return line;
        }
        line.mCrossing = NearestOnRing(ToMetres(way.back()), mBorder);
        line.mInner = way;
        line.mOuter = {way.back()};
        return line;
    }

    bool MakeFrames(const Layout& layout) {
        const std::vector<LaterMainStreet>& streets = mMain->mStreets;
        const std::size_t count = streets.size();
        const Direction east{};
        for (std::size_t side = 0; side < count; ++side) {
            SideFrame frame{.mFirst = side, .mSecond = (side + 1) % count};
            const LaterMainStreet& first = streets[frame.mFirst];
            const LaterMainStreet& second = streets[frame.mSecond];
            // Two that run along the same way at first, as a fork and its Main Street do: the
            // land starts where they part.
            frame.mForkLand =
                mLines[frame.mFirst].mOuter.front() == mLines[frame.mSecond].mOuter.front();
            const Direction& a = first.mAtReach;
            const Direction& b = second.mAtReach;
            const Direction middle = MiddleOf(a, b);
            frame.mAnchors = {a, MiddleOf(a, middle), middle, MiddleOf(middle, b), b};
            double lengthM = 0.0;
            for (std::size_t i = 0; i + 1 < frame.mAnchors.size(); ++i) {
                lengthM += DistanceBetweenM(Moved(mCentre, frame.mAnchors[i], mMain->mReachM),
                                            Moved(mCentre, frame.mAnchors[i + 1], mMain->mReachM));
            }
            const std::size_t least =
                TurnCounterClockwise(a, b) > TurnCounterClockwise(east, kTwoPointsBeyond) ? 2 : 1;
            const double apart = std::round(lengthM / kEdgePointsApartM) - 1.0;
            const std::size_t points =
                std::max(least, apart > 0.0 ? static_cast<std::size_t>(apart) : std::size_t{0});
            for (std::size_t i = 1; i <= points; ++i) {
                const double share = static_cast<double>(i) / static_cast<double>(points + 1);
                frame.mShares.push_back(share);
                frame.mDirections.push_back(DirectionAt(frame, share));
            }
            frame.mOldM = RayOutM(mCentre, middle, mMain->mOldEdge);
            mFrames.push_back(std::move(frame));
        }
        // The older streets that end at the old edge and aren't Main Streets now.
        for (const OlderEnd& end : OlderEndsAt(layout, mMain->mOldEdge)) {
            const bool taken = std::ranges::any_of(streets, [&](const LaterMainStreet& street) {
                return street.mStart == MainStreetStart::Lane && street.mWay.front() == end.mPoint;
            });
            if (taken) {
                continue;
            }
            const std::optional<std::pair<double, BorderAt>> hit =
                RayHit(ToMetres(end.mPoint), end.mArriving, mBorder, false, kLedOnM);
            if (hit.has_value()) {
                mLedOn.push_back({.mEnd = {.mPoint = hit->second.mPoint,
                                           .mArriving = end.mArriving,
                                           .mWidthM = end.mWidthM},
                                  .mAt = hit->second});
            }
        }
        return true;
    }

    static Direction DirectionAt(const SideFrame& frame, double share) noexcept {
        const double scaled = std::clamp(share, 0.0, 1.0) * 4.0;
        const std::size_t piece = std::min<std::size_t>(3, static_cast<std::size_t>(scaled));
        const double within = scaled - static_cast<double>(piece);
        const Direction& from = frame.mAnchors[piece];
        const Direction& to = frame.mAnchors[piece + 1];
        return Normalised(from.mEast + ((to.mEast - from.mEast) * within),
                          from.mNorth + ((to.mNorth - from.mNorth) * within));
    }

    // How far out the edge lies at `share` of a side, as a share of the reach.
    static double ShapeOf(double share) noexcept {
        const double fromMiddle = (2.0 * share) - 1.0;
        return 1.0 - kTipsFurther + (2.0 * kTipsFurther * fromMiddle * fromMiddle);
    }

    // The point of the edge in `direction`, `distanceM` from the Centre, tapered towards a Main
    // Street where the Phase stops, and outside the border street.
    [[nodiscard]] GridPoint EdgePoint(const Direction& direction, double distanceM, double share,
                                      bool stopsFirst, bool stopsSecond, double extraM) const {
        const double borderM = RayOutM(mCentre, direction, mBorder);
        const double taper = std::min(
            stopsFirst ? kStopShare + ((1.0 - kStopShare) * std::min(1.0, share * kStopTaper))
                       : 1.0,
            stopsSecond
                ? kStopShare + ((1.0 - kStopShare) * std::min(1.0, (1.0 - share) * kStopTaper))
                : 1.0);
        double reachM = distanceM > borderM ? borderM + ((distanceM - borderM) * taper) : distanceM;
        reachM = std::max(reachM, borderM + kOutsideBorderM) + extraM;
        return ToGrid(Moved(mCentre, direction, reachM));
    }

    // Whether the segment from `from` to `to` meets the border street.
    [[nodiscard]] bool CrossesBorder(const GridPoint& from, const GridPoint& to) const noexcept {
        if (from == to) {
            return false;
        }
        for (std::size_t i = 0; i < mBorder.size(); ++i) {
            if (IntersectSegments(from, to, mBorder[i], mBorder[(i + 1) % mBorder.size()])
                    .mContact != SegmentContact::None) {
                return true;
            }
        }
        return false;
    }

    // How far from the Centre the tip on Main Street `street` lies, at the reach `reachM`, along
    // `line`.
    [[nodiscard]] double TipM(std::size_t street, double reachM, bool stops,
                              const Path& line) const {
        const double moves = 1.0 + ((Roll(LaterRoll::Tip, street) - 0.5) * 2.0 * kEdgeMoves);
        double tipM = reachM * (1.0 + kTipsFurther) * moves;
        const double startM = DistanceBetweenM(ToMetres(line.front()), mCentre);
        if (stops && tipM > startM) {
            tipM = startM + ((tipM - startM) * kStopShare);
        }
        return std::max(tipM, startM + kOutsideBorderM);
    }

    // Adds the border street from `from` back to `to` against the ring, `from` lying
    // counter-clockwise of `to` along it, with the older streets led on to it there.
    void AddBorder(SideShape& shape, const BorderAt& from, const BorderAt& to,
                   const LandEdge& edge) const {
        const auto count = static_cast<double>(mBorder.size());
        const double start = static_cast<double>(to.mEdge) + to.mAlong;
        const auto past = [&](double place) {
            double delta = place - start;
            while (delta < 0.0) {
                delta += count;
            }
            while (delta >= count) {
                delta -= count;
            }
            return delta;
        };
        double end = past(static_cast<double>(from.mEdge) + from.mAlong);
        if (end <= 0.0) {
            end = count;
        }
        // The points between, counter-clockwise from `to`.
        std::vector<std::pair<double, GridPoint>> between;
        for (std::size_t i = 0; i < mBorder.size(); ++i) {
            const double place = past(static_cast<double>(i));
            if (place > 0.0 && place < end) {
                between.emplace_back(place, mBorder[i]);
            }
        }
        std::vector<const LedOn*> older;
        for (const LedOn& led : mLedOn) {
            const double place = past(static_cast<double>(led.mAt.mEdge) + led.mAt.mAlong);
            if (place > 0.0 && place < end) {
                between.emplace_back(place, led.mAt.mPoint);
                older.push_back(&led);
            }
        }
        std::ranges::sort(between, [](const auto& a, const auto& b) {
            return a.first < b.first ||
                   (a.first == b.first &&
                    (a.second.mNorth < b.second.mNorth ||
                     (a.second.mNorth == b.second.mNorth && a.second.mEast < b.second.mEast)));
        });
        shape.mBorder = {to.mPoint};
        for (const auto& [place, point] : between) {
            if (shape.mBorder.back() != point) {
                shape.mBorder.push_back(point);
            }
        }
        if (shape.mBorder.back() != from.mPoint) {
            shape.mBorder.push_back(from.mPoint);
        }
        // Against the ring: from `from` back to `to`, which the ring starts with.
        for (std::size_t i = shape.mBorder.size() - 1; i-- > 1;) {
            const GridPoint& point = shape.mBorder[i];
            if (shape.mRing.back() != point && shape.mRing.front() != point) {
                shape.mEdges.push_back(edge);
                shape.mRing.push_back(point);
            }
        }
        for (const LedOn* led : older) {
            shape.mOlder.push_back(led->mEnd);
        }
    }

    const LaterMainStreets* mMain;
    OutlineRequest mRequest;
    PointM mCentre;
    Ring mBorder;
    std::vector<StreetLine> mLines;
    std::vector<SideFrame> mFrames;
    std::vector<LedOn> mLedOn;
    bool mValid = false;
};

// The reach at which `sides` give `squareM`, or none when no reach up to the farthest does.
std::optional<double> SolveReach(const OutlineSketch& sketch, const std::vector<std::size_t>& sides,
                                 double squareM) {
    double low = 0.0;
    double high = sketch.FarthestM();
    if (sketch.SquareMAt(sides, high, std::nullopt) < squareM) {
        return std::nullopt;
    }
    for (int step = 0; step < kSearchSteps; ++step) {
        const double middle = (low + high) / 2.0;
        (sketch.SquareMAt(sides, middle, std::nullopt) < squareM ? low : high) = middle;
    }
    return high;
}

double DepthOf(const OutlineSketch& sketch, const std::vector<std::size_t>& sides, double reachM) {
    double depthM = 0.0;
    for (const std::size_t side : sides) {
        depthM += reachM - sketch.Frame(side).mOldM;
    }
    return depthM / static_cast<double>(sides.size());
}

} // namespace

Result<PhaseOutline> OutlinePhase(const Layout& layout, const LaterMainStreets& mainStreets,
                                  const OutlineRequest& request) noexcept {
    const OutlineSketch sketch(layout, mainStreets, request);
    if (!sketch.IsValid()) {
        return Mistake("A later Phase needs two Main Streets and an older District to grow from.");
    }
    const std::size_t count = sketch.SideCount();
    const double askedM = request.mLandSquareM;
    std::vector<std::size_t> all(count);
    for (std::size_t side = 0; side < count; ++side) {
        all[side] = side;
    }
    const double leastDepthM =
        request.mIsBorough ? kBoroughLeastDepthM : request.mValues.mLeastDepthM;
    PhaseOutline outline;
    for (std::size_t side = 0; side < count; ++side) {
        outline.mEdgeDirections.push_back(sketch.Frame(side).mDirections);
    }
    std::optional<double> reach = SolveReach(sketch, all, askedM);
    if (!reach.has_value()) {
        return Mistake("No size of the later Phase gives the land it asks for.");
    }
    std::vector<std::size_t> sides = all;
    std::optional<double> part;
    if (DepthOf(sketch, all, *reach) < leastDepthM) {
        // Too thin all round: as few sides as can be, all next to each other.
        const double oldRadiusM = sketch.OldRadiusM();
        const Direction wanted =
            PickDirection(sketch.Roll(LaterRoll::FirstSide, 0), kDirectionsRoundCircle);
        const auto offOf = [&](std::size_t side) {
            const SideFrame& frame = sketch.Frame(side);
            const Direction middle = frame.mAnchors[2];
            const double turn = std::min(TurnCounterClockwise(wanted, middle),
                                         TurnCounterClockwise(middle, wanted)) /
                                2.0;
            return (kFirstSideDirection * turn) + (frame.mOldM / oldRadiusM);
        };
        std::optional<std::size_t> first;
        for (std::size_t side = 0; side < count; ++side) {
            if (sketch.Frame(side).mForkLand) {
                continue;
            }
            if (!first.has_value() || offOf(side) < offOf(*first)) {
                first = side;
            }
        }
        sides = {first.value_or(0)};
        std::vector<std::size_t> taken = sides;
        std::optional<double> sidesReach = SolveReach(sketch, sides, askedM);
        while (sides.size() < count &&
               (!sidesReach.has_value() ||
                DepthOf(sketch, sides, *sidesReach) > request.mValues.mLargestDepthM)) {
            const std::size_t before = (sides.front() + count - 1) % count;
            const std::size_t after = (sides.back() + 1) % count;
            const bool hasBefore = std::ranges::find(sides, before) != sides.end();
            const bool hasAfter = std::ranges::find(sides, after) != sides.end();
            if (hasBefore && hasAfter) {
                break;
            }
            if (hasAfter || (!hasBefore && offOf(before) < offOf(after))) {
                sides.insert(sides.begin(), before);
                taken.push_back(before);
            } else {
                sides.push_back(after);
                taken.push_back(after);
            }
            sidesReach = SolveReach(sketch, sides, askedM);
        }
        if (!sidesReach.has_value()) {
            return Mistake("No size of the later Phase gives the land it asks for.");
        }
        reach = sidesReach;
        sides = taken;
        if (sides.size() == 1) {
            const double partReachM =
                sketch.Frame(sides.front()).mOldM + (kPartDepth * leastDepthM);
            if (sketch.SquareMAt(sides, partReachM, std::nullopt) > askedM * kPartOver) {
                double low = 0.0;
                double high = 1.0;
                for (int step = 0; step < kSearchSteps; ++step) {
                    const double middle = (low + high) / 2.0;
                    (sketch.SquareMAt(sides, partReachM, middle) < askedM ? low : high) = middle;
                }
                part = high;
                reach = partReachM;
            }
        }
    }
    outline.mSides = sides;
    outline.mIsFullRing = sides.size() == count;
    outline.mPart = part;
    outline.mReachM = *reach;
    outline.mDepthM = DepthOf(sketch, sides, *reach);

    // The land of each side, by side.
    std::vector<std::size_t> bySide = sides;
    std::ranges::sort(bySide);
    const std::vector<bool> built = sketch.BuiltOf(sides);
    std::vector<SideShape> shapes;
    std::vector<Ring> wedges;
    for (const std::size_t side : bySide) {
        SideShape shape = sketch.Shape(side, *reach, built, part);
        outline.mLandSquareM += shape.mSquareM;
        outline.mLands.push_back(
            {.mSide = side,
             .mLand = {.mRing = shape.mRing, .mEdges = shape.mEdges, .mOlderStreets = shape.mOlder},
             .mSquareM = shape.mSquareM});
        wedges.push_back(shape.mWedge);
        shapes.push_back(std::move(shape));
    }
    const std::optional<Rings> joined = Boolean(BooleanOperation::Union, wedges, {});
    const std::array<Ring, 1> old = {mainStreets.mOldEdge};
    if (joined.has_value()) {
        const std::optional<std::vector<Rings>> pieces =
            BooleanAreas(BooleanOperation::Difference, *joined, old);
        if (pieces.has_value()) {
            outline.mOutline = *pieces;
        }
    }

    // The Main Streets as far out as the Phase builds them: the longest line of the sides beside
    // each.
    const std::size_t streetCount = mainStreets.mStreets.size();
    std::vector<Path> builtLines(streetCount);
    for (std::size_t i = 0; i < shapes.size(); ++i) {
        const SideFrame& frame = sketch.Frame(bySide[i]);
        const auto keep = [&](std::size_t street, const Path& line) {
            if (!line.empty() &&
                (builtLines[street].empty() ||
                 DistanceBetweenM(ToMetres(line.back()), sketch.Centre()) >
                     DistanceBetweenM(ToMetres(builtLines[street].back()), sketch.Centre()))) {
                builtLines[street] = line;
            }
        };
        if (frame.mForkLand) {
            // The lines start where the fork parts: as far out as the whole line.
            for (const auto& [street, line] : {std::pair{frame.mFirst, &shapes[i].mFirstLine},
                                               std::pair{frame.mSecond, &shapes[i].mSecondLine}}) {
                if (line->empty()) {
                    continue;
                }
                const Path& outer = sketch.Line(street).mOuter;
                const auto at = std::ranges::find(outer, line->front());
                Path whole(outer.begin(), at);
                whole.insert(whole.end(), line->begin(), line->end());
                keep(street, whole);
            }
        } else {
            keep(frame.mFirst, shapes[i].mFirstLine);
            keep(frame.mSecond, shapes[i].mSecondLine);
        }
    }
    outline.mStreetOf.assign(streetCount, std::nullopt);
    const std::int64_t mainHalfGu = MetresToGu(mainStreets.mWidthM / 2.0);
    for (std::size_t street = 0; street < streetCount; ++street) {
        if (builtLines[street].empty()) {
            continue;
        }
        const LaterMainStreet& later = mainStreets.mStreets[street];
        const StreetLine& line = sketch.Line(street);
        Path centreLine;
        const bool parentBuilt = later.mForkOf.has_value() && !builtLines[*later.mForkOf].empty();
        if (parentBuilt) {
            centreLine.assign(builtLines[street].begin() +
                                  static_cast<std::ptrdiff_t>(
                                      std::min(line.mOwnFrom, builtLines[street].size() - 1)),
                              builtLines[street].end());
        } else {
            centreLine = line.mInner;
            for (const GridPoint& point : builtLines[street]) {
                if (centreLine.back() != point) {
                    centreLine.push_back(point);
                }
            }
        }
        if (centreLine.size() < 2) {
            continue;
        }
        outline.mStreetOf[street] = outline.mStreets.size();
        outline.mStreets.push_back({.mCentreLine = std::move(centreLine),
                                    .mHalfWidthGu = mainHalfGu,
                                    .mIsMainStreet = true});
    }
    // A Main Street that a built fork parts from holds the point where they part.
    for (std::size_t street = 0; street < streetCount; ++street) {
        const LaterMainStreet& later = mainStreets.mStreets[street];
        if (!later.mForkOf.has_value() || !outline.mStreetOf[street].has_value() ||
            !outline.mStreetOf[*later.mForkOf].has_value()) {
            continue;
        }
        Path& parent = outline.mStreets[*outline.mStreetOf[*later.mForkOf]].mCentreLine;
        const GridPoint& fork = later.mWay.front();
        if (std::ranges::find(parent, fork) == parent.end() && parent.size() >= 2) {
            // It ends before the fork: on along its way up to there, from the last point of the
            // way it holds.
            const Path& outer = sketch.Line(*later.mForkOf).mOuter;
            const auto at = std::ranges::find(outer, fork);
            auto last = std::ranges::find(outer, parent.back());
            if (last == outer.end()) {
                last = std::ranges::find(outer, parent[parent.size() - 2]);
            }
            if (at != outer.end() && last != outer.end() && last < at) {
                parent.insert(parent.end(), last + 1, at + 1);
            }
        }
    }
    const std::int64_t borderHalfGu = MetresToGu(request.mValues.mBorderWidthM / 2.0);
    for (const SideShape& shape : shapes) {
        if (shape.mBorder.size() >= 2) {
            outline.mStreets.push_back({.mCentreLine = shape.mBorder,
                                        .mHalfWidthGu = borderHalfGu,
                                        .mIsMainStreet = false});
        }
    }
    return outline;
}

} // namespace CityGrammar::Detail
