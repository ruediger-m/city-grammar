#include "Growth/PhaseOutline.hpp"

#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/ConvexPieces.hpp"
#include "Growth/Directions.hpp"
#include "Growth/MainStreets.hpp"
#include "Growth/PieceStreets.hpp"
#include "Growth/StreetNet.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"

#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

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

// How long each of the two segments of the border street at a sharp notch towards the old land has
// to be, in metres, for the notch to be left out: shorter ones are what rounding to the grid
// leaves.
constexpr double kLeastNotchSideM = 1.0;

Unexpected Mistake(std::string message) {
    return Unexpected(Error{.mCode = ErrorCode::OutOfRange, .mMessage = std::move(message)});
}

// For each of `streets`, whether it covers some of one of `buildings` of which the land of all of
// them together (StreetLand) covers more than kMaxBuildingOnLandSquareM, as two streets on the two
// sides of a road can where neither alone does. std::nullopt when Clipper2 fails, which on the
// grid is our bug.
std::optional<std::vector<bool>> CoverBuildings(std::span<const Street> streets,
                                                std::span<const Footprint> buildings) {
    std::vector<bool> covers(streets.size(), false);
    if (streets.empty()) {
        return covers;
    }
    const std::optional<Rings> together = StreetLand(streets);
    if (!together.has_value()) {
        return std::nullopt;
    }
    std::vector<Rings> lands;
    std::vector<Bounds> bounds;
    for (const Street& street : streets) {
        std::optional<Rings> land = StreetLand(std::span(&street, 1));
        if (!land.has_value()) {
            return std::nullopt;
        }
        bounds.push_back(BoundsOf(land->front()));
        lands.push_back(std::move(*land));
    }
    // Twice the area that `outline` and `land` have in common, or none when Clipper2 fails.
    const auto common = [](const Ring& outline,
                           std::span<const Ring> land) -> std::optional<Int128> {
        const std::optional<Rings> both =
            Boolean(BooleanOperation::Intersection, std::span(&outline, 1), land);
        if (!both.has_value()) {
            return std::nullopt;
        }
        return TwiceSignedArea(std::span<const Ring>(*both));
    };
    for (const Footprint& building : buildings) {
        const Bounds near = BoundsOf(building.mOutline);
        if (std::ranges::none_of(bounds, [&](const Bounds& each) { return Touch(each, near); })) {
            continue;
        }
        const std::optional<Int128> all = common(building.mOutline, *together);
        if (!all.has_value()) {
            return std::nullopt;
        }
        if (!(SquareMetresToTwiceArea(kMaxBuildingOnLandSquareM) < *all)) {
            continue;
        }
        for (std::size_t i = 0; i < streets.size(); ++i) {
            if (!Touch(bounds[i], near)) {
                continue;
            }
            const std::optional<Int128> own = common(building.mOutline, lands[i]);
            if (!own.has_value()) {
                return std::nullopt;
            }
            covers[i] = covers[i] || own->Sign() > 0;
        }
    }
    return covers;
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
    for (const RingCrossing& crossing :
         CrossingsWithRing(from, direction.mEast, direction.mNorth, ring)) {
        const double t = crossing.mAlong;
        if (t <= 0.0 || t > withinM) {
            continue;
        }
        if (!hit.has_value() || (farthest ? t > hit->first : t < hit->first)) {
            hit = std::pair{t, BorderAt{.mEdge = crossing.mEdge,
                                        .mAlong = crossing.mOnEdge,
                                        .mPoint = ToGrid(Moved(from, direction, t))}};
        }
    }
    return hit;
}

// The nearest place on `ring` to `point`.
BorderAt NearestOnBorder(const PointM& point, const Ring& ring) {
    const RingPlace place = NearestOnRing(point, ring);
    return {.mEdge = place.mEdge, .mAlong = place.mOnEdge, .mPoint = ToGrid(place.mPoint)};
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
        const GridPoint tip =
            ToGrid(Between(previous, next, WhereItReaches(previous, next, centre, distanceM)));
        if (tip != cut.back()) {
            cut.push_back(tip);
        }
        return cut;
    }
    return cut;
}

// Which of the two sides beside a Main Street sees it: the one counter-clockwise of it, whose
// first Main Street it is, or the one clockwise of it, whose second it is.
enum class SideOf : std::uint8_t { First = 0, Second = 1 };

// A Main Street as the sides see it: from the border street outwards.
struct StreetLine {
    // Its whole way from where it starts, with each point where it crosses the border street. A
    // fork has the way of its Main Street up to where it parts.
    Path mFull = {};
    // The index in mFull of the first point of its own way.
    std::size_t mOwnFrom = 0;
    // For each side, by SideOf: the index in mFull of the point where the side leaves the border
    // street for it, and that place on the border street. Where it crosses the border street more
    // than once, as where it runs along the old edge, the side counter-clockwise of it leaves at
    // the crossing furthest counter-clockwise along the border street, the other side at the one
    // furthest clockwise, and the Main Street is the border street between them.
    std::array<std::size_t, 2> mFrom = {};
    std::array<BorderAt, 2> mCrossing = {};

    // From where it starts to where side `of` leaves the border street, that point last.
    [[nodiscard]] Path Inner(SideOf of) const {
        return {mFull.begin(), mFull.begin() + static_cast<std::ptrdiff_t>(mFrom[Index(of)]) + 1};
    }
    // From where side `of` leaves the border street outwards.
    [[nodiscard]] Path Outer(SideOf of) const {
        return {mFull.begin() + static_cast<std::ptrdiff_t>(mFrom[Index(of)]), mFull.end()};
    }
    // The first point of Outer(`of`).
    [[nodiscard]] const GridPoint& From(SideOf of) const { return mFull[mFrom[Index(of)]]; }
    [[nodiscard]] const BorderAt& Crossing(SideOf of) const { return mCrossing[Index(of)]; }
    [[nodiscard]] static std::size_t Index(SideOf of) noexcept {
        return static_cast<std::size_t>(of);
    }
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
    // How far its old edge lies from the Centre on average in the directions of its anchors, in
    // metres, which its depth is measured from: so an older Phase in front of part of the side
    // counts, as its edge goes round it.
    double mOldAcrossM = 0.0;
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
    // The streets that lead them on, each from where the older street ends to the border street.
    std::vector<Street> mLedOn = {};
    // How far each of its Main Streets is built, as its part of the ring from the border street.
    Path mFirstLine = {};
    Path mSecondLine = {};
    double mSquareM = 0.0;
};

// The land of an older street led on to the border street.
struct LedOn {
    OlderStreetEnd mEnd = {};
    BorderAt mAt = {};
    // Where the older street ends, and half its width.
    GridPoint mFrom = {};
    std::int64_t mHalfWidthGu = 0;
};

// The last segment of an older street: from the point before its end to its end, and half the
// street's width, in grid units.
struct LastSegment {
    GridPoint mBefore = {};
    GridPoint mEnd = {};
    std::int64_t mHalfWidthGu = 0;
};

// A point of the border street of a side: its place along the border ring, counted from where
// the side's border street starts, and whether it is a corner of the ring.
struct BorderPoint {
    double mPlace = 0.0;
    GridPoint mPoint = {};
    bool mCorner = false;
};

// A corner of the border street, by its index in it, where the border street runs straight
// through the end of an older street instead: the point that takes its place, and that point's
// place along the border street, as a BorderAt's edge plus its share along it.
struct StraightCorner {
    std::size_t mCorner = 0;
    GridPoint mPoint = {};
    double mPlace = 0.0;
};

class OutlineSketch {
public:
    OutlineSketch(const Layout& layout, const LaterMainStreets& mainStreets,
                  const OutlineRequest& request)
        : mMain(&mainStreets), mOlderStreets(layout.mStreets), mRequest(request),
          mCentre(ToMetres(mainStreets.mCentre)) {
        mValid = mainStreets.mStreets.size() >= 2 && mainStreets.mOldEdge.size() >= 3 &&
                 MakeBorder(layout) && MakeLines(layout) && MakeFrames(layout);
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
        return std::sqrt(TwiceAreaToSquareMetres(TwiceSignedArea(mMain->mOldEdge)) /
                         std::numbers::pi);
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
        Path firstOuter = frame.mForkLand ? first.mFull : first.Outer(SideOf::First);
        Path secondOuter = frame.mForkLand ? second.mFull : second.Outer(SideOf::Second);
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
                ? kWholeTurn
                : TurnCounterClockwise(
                      firstTip,
                      DirectionFrom(mCentre,
                                    ToMetres(CutAt(secondOuter, mCentre, secondTipM).back())));
        std::vector<std::size_t> kept;
        // How much of its own place each point keeps: less near a tip, so that it fades into the
        // edge instead of jumping out of it when the tip turns past it at a larger reach.
        std::vector<double> keeps;
        const double fadeTurn =
            kTipFade * TurnCounterClockwise(frame.mAnchors[0], frame.mDirections.front());
        for (std::size_t i = 0; i < frame.mShares.size(); ++i) {
            if (part.has_value() && frame.mShares[i] >= *part) {
                break;
            }
            // A point that doesn't lie between the tips would make the ring cross itself.
            const double turn = TurnCounterClockwise(firstTip, frame.mDirections[i]);
            if (turn > 0.0 && turn < turnToSecond) {
                kept.push_back(i);
                keeps.push_back(
                    std::min({1.0, turn / fadeTurn,
                              part.has_value() ? 1.0 : (turnToSecond - turn) / fadeTurn}));
            }
        }
        Direction endDirection = part.has_value() ? DirectionAt(frame, *part) : Direction{};
        if (part.has_value()) {
            // The end of a part never lies behind its first Main Street, from where it leaves the
            // old edge to its tip, as beside a fork that turns across the side or a Main Street
            // that bends back: there it lies in the direction of the point furthest round.
            Direction furthest = firstTip;
            for (const GridPoint& point : first.Inner(SideOf::First)) {
                const Direction way = DirectionFrom(mCentre, ToMetres(point));
                const double turn = TurnCounterClockwise(furthest, way);
                if (turn > 0.0 && turn < 1.0) {
                    furthest = way;
                }
            }
            if (TurnCounterClockwise(endDirection, furthest) < 1.0) {
                endDirection = furthest;
            }
        }
        // Where the edge would cross the border street, its points move out until it doesn't:
        // first as far as each line between two of them needs, which grows with the reach without
        // a jump, then by kPushM a round where it still crosses.
        std::vector<double> extraM(kept.size() + 2, 0.0);
        Path edge;
        const auto makeEdge = [&] {
            shape.mFirstLine = CutAt(firstOuter, mCentre, firstTipM + extraM.front());
            edge = {shape.mFirstLine.back()};
            for (std::size_t k = 0; k < kept.size(); ++k) {
                const std::size_t i = kept[k];
                const double share = frame.mShares[i];
                edge.push_back(EdgePoint(frame.mDirections[i],
                                         reachM * ShapeOf(share) * MovesOf(side, i), share,
                                         stopsFirst, stopsSecond, extraM[k + 1]));
            }
            if (part.has_value()) {
                edge.push_back(EdgePoint(endDirection,
                                         reachM * ShapeOf(*part) * MovesAt(frame, side, *part),
                                         *part, false, false, extraM.back()));
            } else {
                shape.mSecondLine = CutAt(secondOuter, mCentre, secondTipM + extraM.back());
                edge.push_back(shape.mSecondLine.back());
            }
            Fade(edge, keeps);
        };
        makeEdge();
        if (ClearOfBorder(edge, extraM)) {
            makeEdge();
        }
        for (std::size_t round = 0; round < kPushRounds; ++round) {
            bool crosses = false;
            for (std::size_t k = 0; k + 1 < edge.size(); ++k) {
                if (CrossesBorder(edge[k], edge[k + 1]) ||
                    !MeetsOnlyAtEnds(edge[k], edge[k + 1], shape.mFirstLine) ||
                    !MeetsOnlyAtEnds(edge[k], edge[k + 1], shape.mSecondLine)) {
                    crosses = true;
                    extraM[k] += kPushM;
                    extraM[k + 1] += kPushM;
                }
            }
            if (!crosses) {
                break;
            }
            makeEdge();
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
            const std::optional<std::pair<double, BorderAt>> back = RayHit(
                mCentre, endDirection, mBorder, true, std::numeric_limits<double>::infinity());
            const BorderAt at =
                back.has_value() ? back->second : NearestOnBorder(ToMetres(end), mBorder);
            add(at.mPoint, noStreet);
            chainEnd = shape.mRing.size();
            AddBorder(shape, at, first.Crossing(SideOf::First), borderEdge);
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
                AddBorder(shape, second.Crossing(SideOf::Second), first.Crossing(SideOf::First),
                          borderEdge);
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
            const Path firstInner = first.Inner(SideOf::First);
            shape.mWedge.insert(shape.mWedge.end(), firstInner.begin(), firstInner.end() - 1);
            for (std::size_t i = 0; i < chainEnd; ++i) {
                if (shape.mWedge.back() != shape.mRing[i]) {
                    shape.mWedge.push_back(shape.mRing[i]);
                }
            }
            if (!part.has_value()) {
                const Path secondInner = second.Inner(SideOf::Second);
                for (std::size_t i = secondInner.size() - 1; i-- > 0;) {
                    shape.mWedge.push_back(secondInner[i]);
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
        return LaterRandom(mRequest.mSeed, mRequest.mPhase, roll, a, b);
    }

    [[nodiscard]] const PointM& Centre() const noexcept { return mCentre; }

private:
    // The border street: the old edge grown by half its width, its narrow bends closed, never
    // nearer the old edge than that. Where an older street that a Main Street goes on from leaves
    // the old edge before that Main Street starts, as a road that runs out of the old place and
    // back in, the border street runs round it too.
    bool MakeBorder(const Layout& layout) {
        std::vector<Ring> old = {mMain->mOldEdge};
        const std::vector<std::pair<Path, std::int64_t>> outside = OlderOutside(layout);
        if (!outside.empty()) {
            for (const auto& [segment, halfWidthGu] : outside) {
                const std::optional<Rings> widened = WidenPaths(std::span(&segment, 1), halfWidthGu,
                                                                OffsetJoin::Mitre, PathCap::Square);
                if (!widened.has_value()) {
                    return false;
                }
                old.insert(old.end(), widened->begin(), widened->end());
            }
            const std::optional<std::vector<Rings>> joined =
                BooleanAreas(BooleanOperation::Union, old, {});
            if (!joined.has_value() || joined->empty()) {
                return false;
            }
            old = {OuterRingOfLargest(*joined)};
        }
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
        mBorder = OuterRingOfLargest(*areas);
        DropStraightPoints(mBorder);
        return mBorder.size() >= 3;
    }

    // The segments of the older streets that the Main Streets go on from, up to where they start,
    // that leave the old edge, each with the half width of its street.
    [[nodiscard]] std::vector<std::pair<Path, std::int64_t>>
    OlderOutside(const Layout& layout) const {
        const Ring& edge = mMain->mOldEdge;
        std::vector<std::pair<Path, std::int64_t>> outside;
        for (const LaterMainStreet& street : mMain->mStreets) {
            if (!street.mOlder.has_value()) {
                continue;
            }
            const Street& older = layout.mStreets[*street.mOlder];
            // Up to the point before where it starts: the last segment ends there, at the old
            // edge, and so does a lane.
            Path part;
            for (const GridPoint& point : older.mCentreLine) {
                if (street.mTakenPoints > 0 && point == street.mWay[1]) {
                    break;
                }
                part.push_back(point);
            }
            if (part.empty()) {
                continue;
            }
            if (street.mStart == MainStreetStart::GoesOn && street.mTakenPoints == 0 &&
                part.back() != street.mWay.front()) {
                // It starts on its last segment, which runs on outside.
                part.pop_back();
            }
            if (part.size() >= 2 && street.mStart == MainStreetStart::Lane) {
                if (part.back() != street.mWay.front()) {
                    std::ranges::reverse(part);
                }
                part.pop_back();
            } else if (!part.empty() && part.back() == street.mWay.front()) {
                part.pop_back();
            }
            for (std::size_t i = 0; i + 1 < part.size(); ++i) {
                if (Leaves(edge, part[i], part[i + 1])) {
                    outside.emplace_back(Path{part[i], part[i + 1]}, older.mHalfWidthGu);
                }
            }
        }
        return outside;
    }

    // Whether the segment from `from` to `to` leaves `ring`: an end lies outside, or it crosses an
    // edge of it.
    [[nodiscard]] static bool Leaves(const Ring& ring, const GridPoint& from, const GridPoint& to) {
        if (Locate(ring, from) == RingSide::Outside || Locate(ring, to) == RingSide::Outside) {
            return true;
        }
        for (std::size_t k = 0; k < ring.size(); ++k) {
            if (IntersectSegments(from, to, ring[k], ring[(k + 1) % ring.size()]).mContact ==
                SegmentContact::Crossing) {
                return true;
            }
        }
        return false;
    }

    // Where each Main Street crosses the border street.
    bool MakeLines(const Layout& layout) {
        const std::vector<LaterMainStreet>& streets = mMain->mStreets;
        mLines.resize(streets.size());
        for (std::size_t i = 0; i < streets.size(); ++i) {
            if (streets[i].mStart == MainStreetStart::Fork) {
                continue;
            }
            const Path& way = streets[i].mWay;
            mLines[i] = LineOf(way);
            const std::optional<std::size_t> olderIndex = streets[i].mOlder;
            if (Locate(mBorder, way.front()) != RingSide::Outside || !olderIndex.has_value()) {
                continue;
            }
            // It goes on from an older street that ends beyond the border street.
            const Path& older = layout.mStreets[*olderIndex].mCentreLine;
            const std::int64_t halfWidthGu = layout.mStreets[*olderIndex].mHalfWidthGu;
            if (older.back() == way.front()) {
                mBentThrough.push_back({.mBefore = older[older.size() - 2],
                                        .mEnd = way.front(),
                                        .mHalfWidthGu = halfWidthGu});
            } else if (older.front() == way.front()) {
                mBentThrough.push_back(
                    {.mBefore = older[1], .mEnd = way.front(), .mHalfWidthGu = halfWidthGu});
            } else {
                continue;
            }
            Straighten(mLines[i].mCrossing[0], mBentThrough.back(), layout.mStreets,
                       layout.mStreets[*olderIndex]);
            mLines[i].mCrossing[1] = mLines[i].mCrossing[0];
        }
        for (std::size_t i = 0; i < streets.size(); ++i) {
            const std::optional<std::size_t> forkOf = streets[i].mForkOf;
            if (streets[i].mStart != MainStreetStart::Fork || !forkOf.has_value()) {
                continue;
            }
            const StreetLine& parent = mLines[*forkOf];
            const GridPoint& fork = streets[i].mWay.front();
            const auto at = std::ranges::find(parent.mFull, fork);
            if (at == parent.mFull.end()) {
                return false;
            }
            StreetLine line{.mCrossing = parent.mCrossing};
            line.mFull.assign(parent.mFull.begin(), at + 1);
            line.mOwnFrom = line.mFull.size() - 1;
            for (std::size_t of = 0; of < line.mFrom.size(); ++of) {
                line.mFrom[of] = std::min(parent.mFrom[of], line.mOwnFrom);
            }
            line.mFull.insert(line.mFull.end(), streets[i].mWay.begin() + 1, streets[i].mWay.end());
            mLines[i] = std::move(line);
        }
        return true;
    }

    [[nodiscard]] StreetLine LineOf(const Path& way) const {
        StreetLine line;
        if (Locate(mBorder, way.front()) == RingSide::Outside) {
            // It starts outside the border street, as one that goes on from an older street that
            // ends there: the border street bends out through its start, at the nearest place.
            line.mFull = way;
            BorderAt nearest = NearestOnBorder(ToMetres(way.front()), mBorder);
            nearest.mPoint = way.front();
            line.mCrossing.fill(nearest);
            return line;
        }
        // Each point where it crosses the border street, in order along it.
        std::vector<std::pair<std::size_t, BorderAt>> crossings;
        line.mFull = {way.front()};
        for (std::size_t i = 0; i + 1 < way.size(); ++i) {
            const PointM from = ToMetres(way[i]);
            const PointM to = ToMetres(way[i + 1]);
            const double lengthM = DistanceBetweenM(from, to);
            const Direction direction = DirectionFrom(from, to);
            std::vector<std::pair<double, BorderAt>> hits;
            for (const RingCrossing& crossing :
                 CrossingsWithRing(from, direction.mEast, direction.mNorth, mBorder)) {
                if (crossing.mAlong > 0.0 && crossing.mAlong <= lengthM) {
                    hits.emplace_back(
                        crossing.mAlong,
                        BorderAt{.mEdge = crossing.mEdge,
                                 .mAlong = crossing.mOnEdge,
                                 .mPoint = ToGrid(Moved(from, direction, crossing.mAlong))});
                }
            }
            std::ranges::sort(hits, [](const auto& a, const auto& b) {
                return a.first < b.first || (a.first == b.first && a.second.mEdge < b.second.mEdge);
            });
            for (const auto& [along, at] : hits) {
                if (at.mPoint != line.mFull.back()) {
                    line.mFull.push_back(at.mPoint);
                } else if (!crossings.empty() && crossings.back().first + 1 == line.mFull.size()) {
                    // The same point twice, as where it passes a corner of the border street.
                    continue;
                }
                crossings.emplace_back(line.mFull.size() - 1, at);
            }
            if (way[i + 1] != line.mFull.back()) {
                line.mFull.push_back(way[i + 1]);
            }
        }
        if (crossings.empty()) {
            // It ends inside the border street: it holds the nearest point of it.
            line.mFrom.fill(line.mFull.size() - 1);
            line.mCrossing.fill(NearestOnBorder(ToMetres(way.back()), mBorder));
            return line;
        }
        // Along the border street, counter-clockwise, from the last crossing.
        const auto count = static_cast<double>(mBorder.size());
        const BorderAt& last = crossings.back().second;
        const auto alongFromLast = [&](const BorderAt& at) {
            double delta = (static_cast<double>(at.mEdge) + at.mAlong) -
                           (static_cast<double>(last.mEdge) + last.mAlong);
            while (delta > count / 2.0) {
                delta -= count;
            }
            while (delta <= -count / 2.0) {
                delta += count;
            }
            return delta;
        };
        std::size_t mostCounterClockwise = crossings.size() - 1;
        std::size_t mostClockwise = crossings.size() - 1;
        for (std::size_t k = crossings.size() - 1; k-- > 0;) {
            const double along = alongFromLast(crossings[k].second);
            if (along > alongFromLast(crossings[mostCounterClockwise].second)) {
                mostCounterClockwise = k;
            }
            if (along < alongFromLast(crossings[mostClockwise].second)) {
                mostClockwise = k;
            }
        }
        line.mFrom = {crossings[mostCounterClockwise].first, crossings[mostClockwise].first};
        line.mCrossing = {crossings[mostCounterClockwise].second, crossings[mostClockwise].second};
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
            frame.mForkLand = mLines[frame.mFirst].From(SideOf::First) ==
                              mLines[frame.mSecond].From(SideOf::First);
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
            for (const Direction& anchor : frame.mAnchors) {
                frame.mOldAcrossM += RayOutM(mCentre, anchor, mMain->mOldEdge);
            }
            frame.mOldAcrossM /= static_cast<double>(frame.mAnchors.size());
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
            const Path& line = layout.mStreets[end.mStreet].mCentreLine;
            const GridPoint& before = line.back() == end.mPoint ? line[line.size() - 2] : line[1];
            // A street that runs on out of its land, as the streets of a later Phase do at its
            // outline, may end beyond the border street: the border street bends out through its
            // end, so that the two share that point.
            const std::optional<std::pair<double, BorderAt>> behind =
                RayHit(ToMetres(end.mPoint), Opposite(end.mArriving), mBorder, false,
                       DistanceBetweenM(ToMetres(before), ToMetres(end.mPoint)));
            if (behind.has_value()) {
                BorderAt at = behind->second;
                at.mPoint = end.mPoint;
                mLedOn.push_back({.mEnd = {.mPoint = end.mPoint,
                                           .mArriving = end.mArriving,
                                           .mWidthM = end.mWidthM},
                                  .mAt = at,
                                  .mFrom = end.mPoint,
                                  .mHalfWidthGu = layout.mStreets[end.mStreet].mHalfWidthGu});
                mBentThrough.push_back({.mBefore = before,
                                        .mEnd = end.mPoint,
                                        .mHalfWidthGu = layout.mStreets[end.mStreet].mHalfWidthGu});
                Straighten(mLedOn.back().mAt, mBentThrough.back(), layout.mStreets,
                           layout.mStreets[end.mStreet]);
                continue;
            }
            const std::optional<std::pair<double, BorderAt>> hit =
                RayHit(ToMetres(end.mPoint), end.mArriving, mBorder, false, kLedOnM);
            // One that would meet another older street on the way, as one beside an older road
            // that bends towards it, or a Main Street, as one that goes on from an older street
            // that ends next to it (#365), isn't led on: it ends where it did.
            if (hit.has_value() &&
                !SegmentMeetsStreets(end.mPoint, hit->second.mPoint, layout.mStreets,
                                     &layout.mStreets[end.mStreet]) &&
                MeetsMainStreetsWell(end.mPoint, hit->second.mPoint)) {
                mLedOn.push_back({.mEnd = {.mPoint = hit->second.mPoint,
                                           .mArriving = end.mArriving,
                                           .mWidthM = end.mWidthM},
                                  .mAt = hit->second,
                                  .mFrom = end.mPoint,
                                  .mHalfWidthGu = layout.mStreets[end.mStreet].mHalfWidthGu});
            }
        }
        return KeepLedOnOffBuildings(layout);
    }

    // Whether the segment from `from` to `to` meets the ways of the Main Streets only at points
    // that both hold as an end, or not at all (MeetWell).
    [[nodiscard]] bool MeetsMainStreetsWell(const GridPoint& from, const GridPoint& to) const {
        return std::ranges::all_of(mMain->mStreets, [&](const LaterMainStreet& street) {
            const Path& way = street.mWay;
            for (std::size_t i = 0; i + 1 < way.size(); ++i) {
                if (!MeetWell(from, to, way[i], way[i + 1])) {
                    return false;
                }
            }
            return true;
        });
    }

    // Leaves out each older street led on to the border street that covers some of an older
    // building of which those led on together cover more than kMaxBuildingOnLandSquareM, as two
    // wide streets beside an older road can where the older Block beside it reaches past their
    // ends (#365): it ends where it did. Returns false when Clipper2 fails.
    bool KeepLedOnOffBuildings(const Layout& layout) {
        std::vector<Street> streets;
        std::vector<std::size_t> ledOf;
        for (std::size_t i = 0; i < mLedOn.size(); ++i) {
            const LedOn& led = mLedOn[i];
            if (led.mFrom != led.mEnd.mPoint) {
                streets.push_back({.mCentreLine = {led.mFrom, led.mEnd.mPoint},
                                   .mHalfWidthGu = led.mHalfWidthGu,
                                   .mIsMainStreet = false});
                ledOf.push_back(i);
            }
        }
        const std::optional<std::vector<bool>> covers = CoverBuildings(streets, layout.mFootprints);
        if (!covers.has_value()) {
            return false;
        }
        for (std::size_t i = streets.size(); i-- > 0;) {
            if ((*covers)[i]) {
                mLedOn.erase(mLedOn.begin() + static_cast<std::ptrdiff_t>(ledOf[i]));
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

    // How far point `point` of the edge of side `side` moves in or out, as a factor.
    [[nodiscard]] double MovesOf(std::size_t side, std::size_t point) const noexcept {
        return 1.0 + ((Roll(LaterRoll::EdgePoint, side, point) - 0.5) * 2.0 * kEdgeMoves);
    }

    // How far the tip on Main Street `street` moves in or out, as a factor.
    [[nodiscard]] double TipMovesOf(std::size_t street) const noexcept {
        return 1.0 + ((Roll(LaterRoll::Tip, street) - 0.5) * 2.0 * kEdgeMoves);
    }

    // How far the edge of side `side` moves in or out at `share` of it, as a factor: between the
    // points of its edge, and its tips at 0 and 1, in a straight line. So the end of a part that
    // gets to a point of the edge lies where that point lies.
    [[nodiscard]] double MovesAt(const SideFrame& frame, std::size_t side,
                                 double share) const noexcept {
        double fromShare = 0.0;
        double fromMoves = TipMovesOf(frame.mFirst);
        for (std::size_t i = 0; i <= frame.mShares.size(); ++i) {
            const bool last = i == frame.mShares.size();
            const double toShare = last ? 1.0 : frame.mShares[i];
            const double toMoves = last ? TipMovesOf(frame.mSecond) : MovesOf(side, i);
            if (share <= toShare) {
                const double within = (share - fromShare) / (toShare - fromShare);
                return fromMoves + ((toMoves - fromMoves) * within);
            }
            fromShare = toShare;
            fromMoves = toMoves;
        }
        return fromMoves;
    }

    // Moves each point of `edge` between its ends towards the straight line from the point
    // before, as moved, to the one after, along its direction from the Centre: by 1 less what it
    // `keeps` of its own place, from 0 to 1.
    void Fade(Path& edge, const std::vector<double>& keeps) const {
        for (std::size_t k = 0; k < keeps.size(); ++k) {
            if (keeps[k] >= 1.0) {
                continue;
            }
            const PointM own = ToMetres(edge[k + 1]);
            const PointM before = ToMetres(edge[k]);
            const PointM after = ToMetres(edge[k + 2]);
            const double alongEastM = after.mEastM - before.mEastM;
            const double alongNorthM = after.mNorthM - before.mNorthM;
            const double outEastM = own.mEastM - mCentre.mEastM;
            const double outNorthM = own.mNorthM - mCentre.mNorthM;
            // Where the line from the Centre through the point crosses the line between its
            // neighbours, as a share of the way out to the point.
            const double across = (outEastM * alongNorthM) - (outNorthM * alongEastM);
            if (across == 0.0) {
                continue;
            }
            const double at = (((before.mEastM - mCentre.mEastM) * alongNorthM) -
                               ((before.mNorthM - mCentre.mNorthM) * alongEastM)) /
                              across;
            if (!(at > 0.0)) {
                continue;
            }
            const double share = at + ((1.0 - at) * keeps[k]);
            edge[k + 1] = ToGrid(
                PointM{mCentre.mEastM + (outEastM * share), mCentre.mNorthM + (outNorthM * share)});
        }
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

    // Sets how much further out each point of `edge` lies, in `extraM`, so that each line between
    // two of them passes kOutsideBorderM outside every point of the border street between their
    // directions from the Centre: both its ends move out by the same distance, the least that
    // does it, which grows with the reach without a jump. Whether any point moves.
    bool ClearOfBorder(const Path& edge, std::vector<double>& extraM) const {
        bool moves = false;
        for (std::size_t k = 0; k + 1 < edge.size(); ++k) {
            const PointM from = ToMetres(edge[k]);
            const PointM to = ToMetres(edge[k + 1]);
            const double fromM = DistanceBetweenM(mCentre, from);
            const double toM = DistanceBetweenM(mCentre, to);
            const Direction fromWay = DirectionFrom(mCentre, from);
            const Direction toWay = DirectionFrom(mCentre, to);
            const double wedge = Cross(fromWay, toWay);
            if (!(fromM > 0.0) || !(toM > 0.0) || !(wedge > 0.0)) {
                continue;
            }
            double outM = 0.0;
            for (const GridPoint& point : mBorder) {
                const PointM at = ToMetres(point);
                const Direction way = DirectionFrom(mCentre, at);
                // One over how far out the line lies in the direction of the point is the sum of
                // one over how far out each end lies, each with this weight.
                const double fromWeight = Cross(way, toWay) / wedge;
                const double toWeight = Cross(fromWay, way) / wedge;
                if (!(fromWeight > 0.0) || !(toWeight > 0.0)) {
                    continue;
                }
                const double neededM = DistanceBetweenM(mCentre, at) + kOutsideBorderM;
                // With both ends d further out: d² + d b + c = 0 where the line gets there.
                const double c =
                    (fromM * toM) - (neededM * ((fromWeight * toM) + (toWeight * fromM)));
                if (!(c < 0.0)) {
                    continue;
                }
                const double b = fromM + toM - (neededM * (fromWeight + toWeight));
                outM = std::max(outM, (std::sqrt((b * b) - (4.0 * c)) - b) / 2.0);
            }
            if (outM > 0.0) {
                moves = true;
                extraM[k] = std::max(extraM[k], outM);
                extraM[k + 1] = std::max(extraM[k + 1], outM);
            }
        }
        return moves;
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

    // Whether the segment from `from` to `to` meets `line` only at points that both hold, as an
    // edge meets the Main Streets beside it at their tips.
    [[nodiscard]] static bool MeetsOnlyAtEnds(const GridPoint& from, const GridPoint& to,
                                              const Path& line) noexcept {
        if (from == to) {
            return true;
        }
        for (std::size_t i = 0; i + 1 < line.size(); ++i) {
            if (!MeetWell(from, to, line[i], line[i + 1])) {
                return false;
            }
        }
        return true;
    }

    // How far from the Centre the tip on Main Street `street` lies, at the reach `reachM`, along
    // `line`.
    [[nodiscard]] double TipM(std::size_t street, double reachM, bool stops,
                              const Path& line) const {
        double tipM = reachM * (1.0 + kTipsFurther) * TipMovesOf(street);
        const double startM = DistanceBetweenM(ToMetres(line.front()), mCentre);
        if (stops && tipM > startM) {
            tipM = startM + ((tipM - startM) * kStopShare);
        }
        return std::max(tipM, startM + kOutsideBorderM);
    }

    // Whether `point` lies behind the end of the older street `older`, against the way it runs
    // out, and less than half its width from that end: on the street's land there.
    [[nodiscard]] static bool NearBehind(const GridPoint& point, const LastSegment& older) {
        const PointM at = ToMetres(point);
        const PointM end = ToMetres(older.mEnd);
        const Direction out = DirectionFrom(ToMetres(older.mBefore), end);
        const double aheadM =
            ((at.mEastM - end.mEastM) * out.mEast) + ((at.mNorthM - end.mNorthM) * out.mNorth);
        return aheadM <= 0.0 && DistanceBetweenM(at, end) < GuToMetres(older.mHalfWidthGu);
    }

    // Where `at`, the place where the border street bends through the end of the older street
    // `older`, lies on an edge with a corner behind that end, less than half its width from it
    // (NearBehind): a point takes that corner's place, so that the border street runs straight
    // through the end. It lies on the edge after the corner, on the line from the corner before it
    // through the end, or on the edge before, on the line from the corner after it through the
    // end, whichever lies nearer the end of those whose segments from the end and on to the next
    // corner meet no older street of `streets` but `olderStreet` at the end. So no corner of the
    // land of the streets there, as between the border street and a street that goes on from the
    // end, reaches over the old edge. Then `at` keeps its point, and its place moves only as far as
    // it must to lie on the corner's side of the point's place.
    void Straighten(BorderAt& at, const LastSegment& older, std::span<const Street> streets,
                    const Street& olderStreet) {
        const std::size_t count = mBorder.size();
        std::optional<std::size_t> corner;
        for (const std::size_t vertex : {at.mEdge, (at.mEdge + 1) % count}) {
            if (NearBehind(mBorder[vertex], older) &&
                (!corner.has_value() ||
                 DistanceBetweenM(ToMetres(mBorder[vertex]), ToMetres(older.mEnd)) <
                     DistanceBetweenM(ToMetres(mBorder[*corner]), ToMetres(older.mEnd)))) {
                corner = vertex;
            }
        }
        if (!corner.has_value()) {
            return;
        }
        const PointM end = ToMetres(older.mEnd);
        const PointM cornerAt = ToMetres(mBorder[*corner]);
        const std::size_t previous = (*corner + count - 1) % count;
        const std::size_t next = (*corner + 1) % count;
        // The share of the edge from the corner to corner `to` where the line from corner `from`
        // through the end meets it, beyond the end.
        const auto meets = [&](std::size_t from, std::size_t to) -> std::optional<double> {
            const PointM start = ToMetres(mBorder[from]);
            const PointM stop = ToMetres(mBorder[to]);
            const double wayEast = end.mEastM - start.mEastM;
            const double wayNorth = end.mNorthM - start.mNorthM;
            const double edgeEast = stop.mEastM - cornerAt.mEastM;
            const double edgeNorth = stop.mNorthM - cornerAt.mNorthM;
            const double across = (wayEast * edgeNorth) - (wayNorth * edgeEast);
            if (across == 0.0) {
                return std::nullopt;
            }
            const double offEast = cornerAt.mEastM - end.mEastM;
            const double offNorth = cornerAt.mNorthM - end.mNorthM;
            const double beyond = ((offEast * edgeNorth) - (offNorth * edgeEast)) / across;
            const double share = ((offEast * wayNorth) - (offNorth * wayEast)) / across;
            if (beyond <= 0.0 || share < 0.0 || share >= 1.0) {
                return std::nullopt;
            }
            return share;
        };
        // Whether the segments from the end to `point` and on to `onTo` meet no older street but
        // `olderStreet` at the end.
        const auto clear = [&](const GridPoint& point, const GridPoint& onTo) {
            const Path& line = olderStreet.mCentreLine;
            for (std::size_t i = 0; i + 1 < line.size(); ++i) {
                const SegmentIntersection meet =
                    IntersectSegments(older.mEnd, point, line[i], line[i + 1]);
                if (meet.mContact != SegmentContact::None &&
                    (meet.mContact != SegmentContact::Touching || meet.mPoint != older.mEnd)) {
                    return false;
                }
            }
            return point != older.mEnd &&
                   !SegmentMeetsStreets(older.mEnd, point, streets, &olderStreet) &&
                   !SegmentMeetsStreets(point, onTo, streets, nullptr);
        };
        std::optional<StraightCorner> best;
        double bestM = 0.0;
        // The share of an edge from the corner to the point of `best`: above 0 on the edge after
        // the corner, below 0 on the edge before.
        double bestShare = 0.0;
        for (const bool after : {true, false}) {
            const std::size_t onTo = after ? next : previous;
            const std::optional<double> share = meets(after ? previous : next, onTo);
            if (!share.has_value()) {
                continue;
            }
            const PointM stop = ToMetres(mBorder[onTo]);
            const PointM point{
                .mEastM = cornerAt.mEastM + (*share * (stop.mEastM - cornerAt.mEastM)),
                .mNorthM = cornerAt.mNorthM + (*share * (stop.mNorthM - cornerAt.mNorthM))};
            const GridPoint grid = ToGrid(point);
            const double distanceM = DistanceBetweenM(point, end);
            if (clear(grid, mBorder[onTo]) && (!best.has_value() || distanceM < bestM)) {
                const double place = static_cast<double>(*corner) + (after ? *share : -*share);
                best = StraightCorner{.mCorner = *corner,
                                      .mPoint = grid,
                                      .mPlace =
                                          place < 0.0 ? place + static_cast<double>(count) : place};
                bestM = distanceM;
                bestShare = after ? *share : -*share;
            }
        }
        if (best.has_value()) {
            mStraight.push_back(*best);
            // Where `at` lies from the corner, as a share of an edge like bestShare. It moves only
            // as far as the point's place, so that the border street comes to the end after the
            // point on the edge before the corner, and before it on the edge after. Moved to the
            // corner itself, it could pass the end of another older street just beside the corner,
            // and the border street ran back across the older street (#365).
            const double fromCorner = at.mEdge == *corner ? at.mAlong : at.mAlong - 1.0;
            const double moved =
                bestShare > 0.0 ? std::min(fromCorner, bestShare) : std::max(fromCorner, bestShare);
            if (moved >= 0.0) {
                at.mEdge = *corner;
                at.mAlong = moved;
            } else {
                at.mEdge = previous;
                at.mAlong = 1.0 + moved;
            }
        }
    }

    // Whether the segment from `from` to `to` meets the older streets only at points that both
    // hold as an end, or not at all (MeetWell).
    [[nodiscard]] bool MeetsOlderWell(const GridPoint& from, const GridPoint& to) const noexcept {
        return std::ranges::all_of(mOlderStreets, [&](const Street& street) {
            const Path& line = street.mCentreLine;
            for (std::size_t i = 0; i + 1 < line.size(); ++i) {
                if (!MeetWell(from, to, line[i], line[i + 1])) {
                    return false;
                }
            }
            return true;
        });
    }

    // Whether the border street turns at `corner`, from `before` to `after`, by more than a right
    // angle towards the old land, in a notch less deep than half its width, with both segments
    // longer than kLeastNotchSideM: the point of its land there reaches far onto the old land.
    [[nodiscard]] bool TurnsSharplyIn(const GridPoint& before, const GridPoint& corner,
                                      const GridPoint& after) const {
        const PointM from = ToMetres(before);
        const PointM at = ToMetres(corner);
        const PointM to = ToMetres(after);
        const double inEast = at.mEastM - from.mEastM;
        const double inNorth = at.mNorthM - from.mNorthM;
        const double outEast = to.mEastM - at.mEastM;
        const double outNorth = to.mNorthM - at.mNorthM;
        const double cross = (inEast * outNorth) - (inNorth * outEast);
        const double acrossM = DistanceBetweenM(from, to);
        return cross < 0.0 && (inEast * outEast) + (inNorth * outNorth) < 0.0 &&
               DistanceBetweenM(from, at) > kLeastNotchSideM &&
               DistanceBetweenM(at, to) > kLeastNotchSideM && acrossM > 0.0 &&
               -cross / acrossM < mRequest.mValues.mBorderWidthM / 2.0;
    }

    // Leaves out each corner of the border street `border` where its land would reach onto the
    // older Blocks beside it (#365), next to the end of an older street that the border street
    // bends through. That is a corner behind that end, less than half that street's width from it
    // (NearBehind), where Straighten found no point to take its place, as where the end lies
    // outside a corner that bends out; and a notch where the border street turns by more than a
    // right angle towards the old land (TurnsSharplyIn), whose mitre reaches far beyond its width.
    // The border street then runs from the point before the corner straight on to the one after,
    // if that segment passes outside the corner and meets the older streets only at points they
    // hold. After a notch the next corner is not looked at again, so that no more than the notch
    // goes. `corners` says which points of `border` are corners; the first and the last never are.
    void DropBendsBehindEnds(Path& border, std::vector<bool>& corners) const {
        for (std::size_t k = 1; k + 1 < border.size();) {
            const GridPoint& before = border[k - 1];
            const GridPoint& after = border[k + 1];
            // The border street runs counter-clockwise round the old land: the corner has to lie
            // on its left of the segment, so that the segment passes outside it and the border
            // street moves out, never onto the old land.
            const bool outside =
                corners[k] && before != after && Orientation(before, after, border[k]) > 0;
            const auto nextToEnd = [&](const LastSegment& segment) {
                return segment.mEnd == before || segment.mEnd == after;
            };
            const bool sharp = outside && TurnsSharplyIn(before, border[k], after) &&
                               std::ranges::any_of(mBentThrough, nextToEnd);
            const bool drop =
                sharp ||
                (outside && std::ranges::any_of(mBentThrough, [&](const LastSegment& segment) {
                     return nextToEnd(segment) && NearBehind(border[k], segment);
                 }));
            if (drop && MeetsOlderWell(before, after)) {
                border.erase(border.begin() + static_cast<std::ptrdiff_t>(k));
                corners.erase(corners.begin() + static_cast<std::ptrdiff_t>(k));
                if (sharp) {
                    ++k;
                }
            } else {
                ++k;
            }
        }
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
        std::vector<BorderPoint> between;
        for (std::size_t i = 0; i < mBorder.size(); ++i) {
            const double place = past(static_cast<double>(i));
            // A point of the border street on the last segment of an older street that ends
            // beyond it would touch that street where it holds no point: the border street bends
            // through its end instead.
            const bool onOlder = std::ranges::any_of(mBentThrough, [&](const LastSegment& segment) {
                return mBorder[i] != segment.mEnd &&
                       PointNearerSegment(mBorder[i], segment.mBefore, segment.mEnd, kRoundingGu);
            });
            // A corner where the border street runs straight through the end of an older street
            // instead (Straighten) gives way to its point.
            const bool straight =
                std::ranges::find(mStraight, i, &StraightCorner::mCorner) != mStraight.end();
            if (place > 0.0 && place < end && !onOlder && !straight) {
                between.push_back({.mPlace = place, .mPoint = mBorder[i], .mCorner = true});
            }
        }
        for (const StraightCorner& straight : mStraight) {
            const double place = past(straight.mPlace);
            if (place > 0.0 && place < end) {
                between.push_back({.mPlace = place, .mPoint = straight.mPoint});
            }
        }
        std::vector<const LedOn*> older;
        for (const LedOn& led : mLedOn) {
            const double place = past(static_cast<double>(led.mAt.mEdge) + led.mAt.mAlong);
            if (place > 0.0 && place < end) {
                between.push_back({.mPlace = place, .mPoint = led.mAt.mPoint});
                older.push_back(&led);
            }
        }
        std::ranges::sort(between, [](const BorderPoint& a, const BorderPoint& b) {
            if (a.mPlace != b.mPlace) {
                return a.mPlace < b.mPlace;
            }
            if (a.mPoint.mNorth != b.mPoint.mNorth) {
                return a.mPoint.mNorth < b.mPoint.mNorth;
            }
            if (a.mPoint.mEast != b.mPoint.mEast) {
                return a.mPoint.mEast < b.mPoint.mEast;
            }
            return a.mCorner < b.mCorner;
        });
        shape.mBorder = {to.mPoint};
        std::vector<bool> corners = {false};
        for (const BorderPoint& point : between) {
            if (shape.mBorder.back() != point.mPoint) {
                shape.mBorder.push_back(point.mPoint);
                corners.push_back(point.mCorner);
            }
        }
        if (shape.mBorder.back() != from.mPoint) {
            shape.mBorder.push_back(from.mPoint);
            corners.push_back(false);
        }
        DropBendsBehindEnds(shape.mBorder, corners);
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
            if (led->mFrom != led->mEnd.mPoint) {
                shape.mLedOn.push_back({.mCentreLine = {led->mFrom, led->mEnd.mPoint},
                                        .mHalfWidthGu = led->mHalfWidthGu,
                                        .mIsMainStreet = false});
            }
        }
    }

    const LaterMainStreets* mMain;
    // The streets of the older Phases.
    std::span<const Street> mOlderStreets;
    OutlineRequest mRequest;
    PointM mCentre;
    Ring mBorder;
    std::vector<StreetLine> mLines;
    std::vector<SideFrame> mFrames;
    std::vector<LedOn> mLedOn;
    // The last segments of the older streets that end beyond the border street, through whose
    // ends it bends.
    std::vector<LastSegment> mBentThrough;
    // The corners of the border street that points take the place of (Straighten).
    std::vector<StraightCorner> mStraight;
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

// Whether `squareM` is the land `askedSquareM` asked for, to within kLandWithin.
bool IsAsked(double squareM, double askedSquareM) {
    return std::abs((squareM / askedSquareM) - 1.0) <= kLandWithin;
}

// Whether some size of `sides` gives `squareM`, to within kLandWithin.
bool GivesLand(const OutlineSketch& sketch, const std::vector<std::size_t>& sides, double squareM) {
    const std::optional<double> reach = SolveReach(sketch, sides, squareM);
    return reach.has_value() && IsAsked(sketch.SquareMAt(sides, *reach, std::nullopt), squareM);
}

// Whether `piece` holds some of the land of a side in `lands`. Yes when Clipper2 fails, so that no
// land is left out unseen.
bool HoldsLandOf(const Rings& piece, const std::vector<SideLand>& lands) {
    return std::ranges::any_of(lands, [&](const SideLand& land) {
        const std::array<Ring, 1> ring = {land.mLand.mRing};
        const std::optional<Rings> common = Boolean(BooleanOperation::Intersection, piece, ring);
        return !common.has_value() || !common->empty();
    });
}

double DepthOf(const OutlineSketch& sketch, const std::vector<std::size_t>& sides, double reachM) {
    double depthM = 0.0;
    for (const std::size_t side : sides) {
        depthM += reachM - sketch.Frame(side).mOldAcrossM;
    }
    return depthM / static_cast<double>(sides.size());
}

// The sides that a Phase too small for a full ring takes, how far they reach from the Centre, in
// metres, and how much of its only side it takes, if not all.
struct TakenSides {
    std::vector<std::size_t> mSides = {};
    double mReachM = 0.0;
    std::optional<double> mPart = std::nullopt;
};

// Whether one of the streets of `taken` starts at an older one, so that they aren't a network of
// their own: one of its Main Streets that isn't a new road, nor forks off one, or an older street
// led on to its border street.
bool MeetsAnOlderStreet(const OutlineSketch& sketch, const LaterMainStreets& mainStreets,
                        const TakenSides& taken) {
    const auto startsAtOlder = [&](std::size_t street) {
        while (mainStreets.mStreets[street].mForkOf.has_value()) {
            street = *mainStreets.mStreets[street].mForkOf;
        }
        return mainStreets.mStreets[street].mStart != MainStreetStart::NewRoad;
    };
    const std::vector<bool> built = sketch.BuiltOf(taken.mSides);
    return std::ranges::any_of(taken.mSides, [&](std::size_t side) {
        // A part of a side lies beside its first Main Street only.
        const SideFrame& frame = sketch.Frame(side);
        return startsAtOlder(frame.mFirst) ||
               (!taken.mPart.has_value() && startsAtOlder(frame.mSecond)) ||
               !sketch.Shape(side, taken.mReachM, built, taken.mPart).mLedOn.empty();
    });
}

// Whether `line` runs from `from` straight to `to`.
bool HasSegment(const Path& line, const GridPoint& from, const GridPoint& to) {
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        if (line[i] == from && line[i + 1] == to) {
            return true;
        }
    }
    return false;
}

// Puts into the ring of `land` the points that a Main Street of `streets` holds between the two
// ends of an edge along it, so that each such edge runs along one of its segments.
void FollowMainStreets(NewLand& land, const std::vector<Street>& streets) {
    Ring ring;
    std::vector<LandEdge> edges;
    for (std::size_t i = 0; i < land.mRing.size(); ++i) {
        const GridPoint& from = land.mRing[i];
        const GridPoint& to = land.mRing[(i + 1) % land.mRing.size()];
        const LandEdge& edge = land.mEdges[i];
        ring.push_back(from);
        edges.push_back(edge);
        if (!edge.mIsMainStreet) {
            continue;
        }
        for (const Street& street : streets) {
            const Path& line = street.mCentreLine;
            if (!street.mIsMainStreet) {
                continue;
            }
            const auto a = std::ranges::find(line, from);
            const auto b = std::ranges::find(line, to);
            if (a == line.end() || b == line.end()) {
                continue;
            }
            const std::ptrdiff_t apart = b - a;
            if (apart >= -1 && apart <= 1) {
                break;
            }
            for (std::ptrdiff_t k = apart > 0 ? 1 : -1; k != apart; k += apart > 0 ? 1 : -1) {
                ring.push_back(*(a + k));
                edges.push_back(edge);
            }
            break;
        }
    }
    land.mRing = std::move(ring);
    land.mEdges = std::move(edges);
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
    // Whether whole sides `sides`, reaching `reachM` from the Centre, are as deep as they have to
    // be.
    const auto deepEnough = [&](const std::vector<std::size_t>& sides, double reachM) {
        return DepthOf(sketch, sides, reachM) >= kWholeSideDepth * leastDepthM;
    };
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
        // The sides next to each other from `first` on, in the order they were taken, and their
        // reach, if some size of them gives the land.
        const auto grow = [&](std::size_t first) {
            std::vector<std::size_t> grown = {first};
            std::vector<std::size_t> taken = grown;
            std::optional<double> grownReach = SolveReach(sketch, grown, askedM);
            while (grown.size() < count &&
                   (!grownReach.has_value() ||
                    DepthOf(sketch, grown, *grownReach) > request.mValues.mLargestDepthM)) {
                const std::size_t before = (grown.front() + count - 1) % count;
                const std::size_t after = (grown.back() + 1) % count;
                const bool hasBefore = std::ranges::find(grown, before) != grown.end();
                const bool hasAfter = std::ranges::find(grown, after) != grown.end();
                if (hasBefore && hasAfter) {
                    break;
                }
                const bool takeBefore = hasAfter || (!hasBefore && offOf(before) < offOf(after));
                if (takeBefore) {
                    grown.insert(grown.begin(), before);
                    taken.push_back(before);
                } else {
                    grown.push_back(after);
                    taken.push_back(after);
                }
                grownReach = SolveReach(sketch, grown, askedM);
            }
            return std::pair{taken, grownReach};
        };
        // The candidates for the first side, best first; the land between a Main Street and its
        // fork is none.
        std::vector<std::size_t> firsts;
        for (std::size_t side = 0; side < count; ++side) {
            if (!sketch.Frame(side).mForkLand) {
                firsts.push_back(side);
            }
        }
        if (firsts.empty()) {
            firsts.push_back(0);
        }
        std::ranges::stable_sort(firsts,
                                 [&](std::size_t a, std::size_t b) { return offOf(a) < offOf(b); });
        // The sides that are built, from the first of `candidates` that gives the land, and how.
        const auto take =
            [&](std::span<const std::size_t> candidates) -> std::optional<TakenSides> {
            // Where the sides grown from the best one are too thin, those from the next one that
            // aren't are taken instead.
            auto [taken, sidesReach] = grow(candidates.front());
            for (std::size_t k = 1; k < candidates.size() && taken.size() > 1 &&
                                    sidesReach.has_value() && !deepEnough(taken, *sidesReach);
                 ++k) {
                auto [nextTaken, nextReach] = grow(candidates[k]);
                if (nextReach.has_value() &&
                    (nextTaken.size() == 1 || deepEnough(nextTaken, *nextReach))) {
                    taken = std::move(nextTaken);
                    sidesReach = nextReach;
                }
            }
            if (!sidesReach.has_value()) {
                return std::nullopt;
            }
            TakenSides result{.mSides = std::move(taken), .mReachM = *sidesReach};
            if (result.mSides.size() == 1) {
                const double partReachM =
                    sketch.Frame(result.mSides.front()).mOldAcrossM + (kPartDepth * leastDepthM);
                // A part, too, where no size of the whole side gives the land, as one whose edge
                // has to go round an older Phase in front of it.
                if (sketch.SquareMAt(result.mSides, partReachM, std::nullopt) >
                    askedM * kPartOver) {
                    double low = 0.0;
                    double high = 1.0;
                    for (int step = 0; step < kSearchSteps; ++step) {
                        const double middle = (low + high) / 2.0;
                        (sketch.SquareMAt(result.mSides, partReachM, middle) < askedM ? low
                                                                                      : high) =
                            middle;
                    }
                    // Where even the least part is larger than asked, as beside a Main Street that
                    // bends away from the side, the whole side is less deep instead. Where that
                    // would be too thin, or gives no land asked for, the least part is less deep,
                    // as deep as gives the land, but at least as deep as a whole side; else the
                    // part stays, and no size gives the land.
                    const bool partGives =
                        IsAsked(sketch.SquareMAt(result.mSides, partReachM, high), askedM);
                    const bool wholeGives = GivesLand(sketch, result.mSides, askedM) &&
                                            deepEnough(result.mSides, result.mReachM);
                    if (partGives || !wholeGives) {
                        result.mPart = high;
                        result.mReachM = partReachM;
                    }
                    if (!partGives && !wholeGives) {
                        double nearM = sketch.Frame(result.mSides.front()).mOldAcrossM +
                                       (kWholeSideDepth * leastDepthM);
                        double farM = partReachM;
                        if (sketch.SquareMAt(result.mSides, nearM, 0.0) < askedM) {
                            for (int step = 0; step < kSearchSteps; ++step) {
                                const double middle = (nearM + farM) / 2.0;
                                (sketch.SquareMAt(result.mSides, middle, 0.0) < askedM ? nearM
                                                                                       : farM) =
                                    middle;
                            }
                            low = 0.0;
                            high = 1.0;
                            for (int step = 0; step < kSearchSteps; ++step) {
                                const double middle = (low + high) / 2.0;
                                (sketch.SquareMAt(result.mSides, farM, middle) < askedM ? low
                                                                                        : high) =
                                    middle;
                            }
                            result.mPart = high;
                            result.mReachM = farM;
                        }
                    }
                }
            }
            return result;
        };
        std::optional<TakenSides> best = take(firsts);
        if (!best.has_value()) {
            return Mistake("No size of the later Phase gives the land it asks for.");
        }
        // Where no street there would meet an older one, as in a part of a side beside a new road,
        // those from the next first side whose streets do are taken instead, if there is one.
        if (!MeetsAnOlderStreet(sketch, mainStreets, *best)) {
            const auto gives = [&](const TakenSides& each) {
                return IsAsked(sketch.SquareMAt(each.mSides, each.mReachM, each.mPart), askedM) &&
                       (each.mPart.has_value() || each.mSides.size() == count ||
                        deepEnough(each.mSides, each.mReachM));
            };
            for (std::size_t k = 1; k < firsts.size(); ++k) {
                std::optional<TakenSides> next = take(std::span(firsts).subspan(k));
                if (next.has_value() && gives(*next) &&
                    MeetsAnOlderStreet(sketch, mainStreets, *next)) {
                    best = std::move(next);
                    break;
                }
            }
        }
        sides = std::move(best->mSides);
        reach = best->mReachM;
        part = best->mPart;
    }
    // A Phase of whole sides that isn't a full ring, one side or several, is at least
    // kWholeSideDepth times the least depth deep, or no size gives the land.
    if (const double depthM = DepthOf(sketch, sides, *reach);
        sides.size() < count && !part.has_value() && depthM < kWholeSideDepth * leastDepthM) {
        return Mistake(std::format("No size of the later Phase gives the land it asks for: {} "
                                   "only {:.0f} m deep.",
                                   sides.size() == 1 ? std::string("a whole side")
                                                     : std::format("{} whole sides", sides.size()),
                                   depthM));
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
    // The search may end at a size where the land jumps past what was asked for, as where the
    // smallest part of a side is already larger: then no size gives it.
    if (std::abs((outline.mLandSquareM / askedM) - 1.0) > kLandWithin) {
        return Mistake(std::format("No size of the later Phase gives the land it asks for: {:.0f} "
                                   "m² instead of {:.0f} m².",
                                   outline.mLandSquareM, askedM));
    }
    const std::optional<Rings> joined = Boolean(BooleanOperation::Union, wedges, {});
    const std::array<Ring, 1> old = {mainStreets.mOldEdge};
    if (joined.has_value()) {
        const std::optional<std::vector<Rings>> pieces =
            BooleanAreas(BooleanOperation::Difference, *joined, old);
        if (pieces.has_value() && !pieces->empty()) {
            // The old place cuts pieces off from the rest, as between the old edge and an older
            // road that runs out of it and back in, or beside a line back to the Centre that
            // passes a notch of the old edge. They hold no land of a side and are left out: what
            // is kept is the largest piece, the first of those as large, and any other that does
            // hold some, which would be a mistake of the sketch.
            const auto largest =
                std::ranges::max_element(*pieces, [](const Rings& a, const Rings& b) {
                    return TwiceSignedArea(std::span<const Ring>(a)) <
                           TwiceSignedArea(std::span<const Ring>(b));
                });
            outline.mOutline = {*largest};
            for (auto piece = pieces->begin(); piece != pieces->end(); ++piece) {
                if (piece != largest && HoldsLandOf(*piece, outline.mLands)) {
                    outline.mOutline.push_back(*piece);
                }
            }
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
        // Each line, from where its Main Street starts.
        for (const auto& [street, line, of] :
             {std::tuple{frame.mFirst, &shapes[i].mFirstLine, SideOf::First},
              std::tuple{frame.mSecond, &shapes[i].mSecondLine, SideOf::Second}}) {
            if (line->empty()) {
                continue;
            }
            // In the land of a fork, the lines start where it parts.
            const Path& full = sketch.Line(street).mFull;
            const auto at =
                frame.mForkLand
                    ? std::ranges::find(full, line->front())
                    : full.begin() + static_cast<std::ptrdiff_t>(
                                         sketch.Line(street).mFrom[StreetLine::Index(of)]);
            Path whole(full.begin(), at);
            whole.insert(whole.end(), line->begin(), line->end());
            keep(street, whole);
        }
    }
    // A fork that is built without its Main Street starts where it parts all the same: its Main
    // Street is built up to there, or as far as the fork would be when it doesn't get there, so
    // that no two streets run along the same road.
    for (std::size_t street = 0; street < streetCount; ++street) {
        const std::optional<std::size_t> forkOf = mainStreets.mStreets[street].mForkOf;
        if (!forkOf.has_value() || builtLines[street].empty() || !builtLines[*forkOf].empty()) {
            continue;
        }
        Path& line = builtLines[street];
        const auto at = std::ranges::find(line, mainStreets.mStreets[street].mWay.front());
        if (at == line.end()) {
            builtLines[*forkOf] = std::move(line);
            line.clear();
        } else {
            builtLines[*forkOf].assign(line.begin(), at + 1);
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
        // A fork whose Main Street is built starts where it parts.
        const bool parentBuilt = later.mForkOf.has_value() && !builtLines[*later.mForkOf].empty();
        if (parentBuilt) {
            centreLine.assign(builtLines[street].begin() +
                                  static_cast<std::ptrdiff_t>(
                                      std::min(line.mOwnFrom, builtLines[street].size() - 1)),
                              builtLines[street].end());
        } else {
            centreLine = builtLines[street];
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
            const Path& outer = sketch.Line(*later.mForkOf).mFull;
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
    // A side whose tip on a Main Street lies nearer than the other side's, as where its edge moved
    // out, ends at a point that the Main Street holds too.
    for (std::size_t i = 0; i < shapes.size(); ++i) {
        const SideFrame& frame = sketch.Frame(bySide[i]);
        for (const auto& [street, line] : {std::pair{frame.mFirst, &shapes[i].mFirstLine},
                                           std::pair{frame.mSecond, &shapes[i].mSecondLine}}) {
            if (line->size() < 2) {
                continue;
            }
            const Path& outer = sketch.Line(street).mFull;
            const auto before = std::ranges::find(outer, (*line)[line->size() - 2]);
            if (before == outer.end() || before + 1 == outer.end()) {
                continue;
            }
            const GridPoint& tip = line->back();
            const GridPoint& after = *(before + 1);
            for (const std::optional<std::size_t> holder :
                 {std::optional<std::size_t>(street), mainStreets.mStreets[street].mForkOf}) {
                if (!holder.has_value() || !outline.mStreetOf[*holder].has_value() ||
                    !HasSegment(sketch.Line(*holder).mFull, *before, after)) {
                    continue;
                }
                Path& centreLine = outline.mStreets[*outline.mStreetOf[*holder]].mCentreLine;
                const auto from = std::ranges::find(centreLine, *before);
                if (from == centreLine.end() ||
                    std::ranges::find(centreLine, tip) != centreLine.end()) {
                    continue;
                }
                // After the tips nearer `before` on the same segment, up to `after`.
                const PointM beforeM = ToMetres(*before);
                const double tipM = DistanceBetweenM(beforeM, ToMetres(tip));
                auto at = from + 1;
                while (at != centreLine.end() && *at != after &&
                       DistanceBetweenM(beforeM, ToMetres(*at)) < tipM) {
                    ++at;
                }
                if (at != centreLine.end()) {
                    centreLine.insert(at, tip);
                }
            }
        }
    }
    // So does the land of the side beyond it, which runs along it past that point.
    outline.mLandSquareM = 0.0;
    for (SideLand& land : outline.mLands) {
        FollowMainStreets(land.mLand, outline.mStreets);
        land.mSquareM = TwiceAreaToSquareMetres(TwiceSignedArea(land.mLand.mRing));
        outline.mLandSquareM += land.mSquareM;
    }
    const std::int64_t borderHalfGu = MetresToGu(request.mValues.mBorderWidthM / 2.0);
    for (const SideShape& shape : shapes) {
        if (shape.mBorder.size() >= 2) {
            outline.mStreets.push_back({.mCentreLine = shape.mBorder,
                                        .mHalfWidthGu = borderHalfGu,
                                        .mIsMainStreet = false});
        }
        outline.mLedOn.insert(outline.mLedOn.end(), shape.mLedOn.begin(), shape.mLedOn.end());
    }
    return outline;
}

} // namespace CityGrammar::Detail
