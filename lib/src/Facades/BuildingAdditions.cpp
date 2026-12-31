#include "Facades/BuildingAdditions.hpp"

#include "Basics/Assert.hpp"
#include "Buildings/BuildingMesh.hpp"
#include "Buildings/Gables.hpp"
#include "Facades/Facade.hpp"
#include "Facades/FacadeShapes.hpp"
#include "Facades/FaceMesh.hpp"
#include "Facades/Solids.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Predicates.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Colours.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

// Eaves and the plinth are strips along the edges of the outline, seen from above. Each strip is
// cut off at a corner on the line from the corner to the point where its outer line meets that of
// the next strip, as a picture frame is mitred, so that neighbouring strips meet without a gap.
// Where that point lies more than kMostMitreReach times the wider strip away from the corner, as
// where two almost parallel edges have strips of different widths, both strips end on the line
// halfway between the edges' directions instead, each as wide as it is. A strip beside an edge
// without one ends straight out of its own edge then, and so does one where that line too would
// take it further, where the outline almost turns back on itself.
// The ends of a strip on a tiny edge, as rounding to the grid leaves at a corner, may cross, so
// that it vanishes. The strips before and after it then meet each other as at a corner without
// it, at the point as far out of each of their lines as each is wide, and a triangle from the
// vanished strip's edge to that point closes the gap between their inner ends. Beside an edge
// without a strip, such as a shared wall, the other strip ends where it met the vanished one: the
// edge without one may be tiny too, and its direction then says nothing about the wall. Such a
// join may cross the ends of the strip on a short edge beside it, which had its strip before. Where
// the strips beside that edge can't meet across it, the join is undone, so that the short edge
// keeps its strip.
// The points of the mesh are in metres and not on the grid, so the sign of a `double` decides, as
// for the mesh of a building.

namespace CityGrammar::Detail {

namespace {

// What a corner of a polygon seen from above says about the edge from it to the next corner.
// For a strip: whether that edge lies on the outside, where the roof's rim or the plinth's face is.
// For a floor that is set back: the edge of the building's outline whose line it lies on.
constexpr std::size_t kInside = 0;
constexpr std::size_t kOutside = 1;
constexpr std::size_t kNoEdge = std::numeric_limits<std::size_t>::max();

struct Corner {
    GroundPoint mAt;
    std::size_t mTag = kInside;
};

// A convex polygon seen from above, counter-clockwise.
using Polygon = std::vector<Corner>;

double Cross(const GroundPoint& a, const GroundPoint& b) noexcept {
    return (a.mEast * b.mNorth) - (a.mNorth * b.mEast);
}

GroundPoint Plus(const GroundPoint& a, const GroundPoint& b, double times = 1.0) noexcept {
    return {.mEast = a.mEast + (times * b.mEast), .mNorth = a.mNorth + (times * b.mNorth)};
}

double LengthOf(const GroundPoint& v) noexcept {
    return std::sqrt(Dot(v, v));
}

double TwiceAreaOf(const Polygon& polygon) noexcept {
    double twice = 0.0;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        twice += Cross(polygon[i].mAt, polygon[(i + 1) % polygon.size()].mAt);
    }
    return twice;
}

// A line seen from above, as the points where mEast * east + mNorth * north + mConstant is 0. The
// side where it is above 0 is kept.
struct Line {
    double mEast = 0.0;
    double mNorth = 0.0;
    double mConstant = 0.0;

    [[nodiscard]] double At(const GroundPoint& point) const noexcept {
        return (mEast * point.mEast) + (mNorth * point.mNorth) + mConstant;
    }
};

// The side of the line through `point` that `normal` points to, from `byM` beyond it on.
Line Beyond(const GroundPoint& point, const GroundPoint& normal, double byM) noexcept {
    return {.mEast = normal.mEast, .mNorth = normal.mNorth, .mConstant = -Dot(normal, point) - byM};
}

// What of `polygon` lies on the kept side of `line`. The new edge along the line gets `cutTag`.
Polygon Clipped(const Polygon& polygon, const Line& line, std::size_t cutTag) {
    Polygon kept;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const Corner& from = polygon[i];
        const Corner& to = polygon[(i + 1) % polygon.size()];
        const double fromAt = line.At(from.mAt);
        const double toAt = line.At(to.mAt);
        if (fromAt >= 0.0) {
            kept.push_back(from);
        }
        if ((fromAt >= 0.0) != (toAt >= 0.0)) {
            const double share = fromAt / (fromAt - toAt);
            const GroundPoint cut = Plus(from.mAt, Minus(to.mAt, from.mAt), share);
            kept.push_back({.mAt = cut, .mTag = fromAt >= 0.0 ? cutTag : from.mTag});
        }
    }
    return kept;
}

// A rectangle 1 m larger on every side than `polygon`, its edges tagged `tag`.
Polygon BoxAround(const Polygon& polygon, std::size_t tag) {
    double westM = polygon[0].mAt.mEast;
    double eastM = westM;
    double southM = polygon[0].mAt.mNorth;
    double northM = southM;
    for (const Corner& corner : polygon) {
        westM = std::min(westM, corner.mAt.mEast);
        eastM = std::max(eastM, corner.mAt.mEast);
        southM = std::min(southM, corner.mAt.mNorth);
        northM = std::max(northM, corner.mAt.mNorth);
    }
    return {{.mAt = {westM - 1.0, southM - 1.0}, .mTag = tag},
            {.mAt = {eastM + 1.0, southM - 1.0}, .mTag = tag},
            {.mAt = {eastM + 1.0, northM + 1.0}, .mTag = tag},
            {.mAt = {westM - 1.0, northM + 1.0}, .mTag = tag}};
}

// One edge of the outline, in metres from the zero point.
struct Edge {
    GroundPoint mStart;
    GroundPoint mEnd;
    // Of unit length, along it, and out of the building, to its right.
    GroundPoint mAlong;
    GroundPoint mOut;
    double mLengthM = 0.0;
};

std::vector<Edge> EdgesOf(const Building& building) {
    const Ring& outline = building.mOutline;
    std::vector<Edge> edges;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const auto at = [&](const GridPoint& point) {
            return GroundPoint{.mEast = GuToMetres(point.mEast - building.mZero.mEast),
                               .mNorth = GuToMetres(point.mNorth - building.mZero.mNorth)};
        };
        Edge edge{.mStart = at(outline[i]),
                  .mEnd = at(outline[(i + 1) % outline.size()]),
                  .mAlong = {},
                  .mOut = {},
                  .mLengthM = 0.0};
        const GroundPoint vector = Minus(edge.mEnd, edge.mStart);
        edge.mLengthM = LengthOf(vector);
        edge.mAlong = {.mEast = vector.mEast / edge.mLengthM,
                       .mNorth = vector.mNorth / edge.mLengthM};
        edge.mOut = {.mEast = edge.mAlong.mNorth, .mNorth = -edge.mAlong.mEast};
        edges.push_back(edge);
    }
    return edges;
}

// The point that lies `firstM` out of the line of `first` and `secondM` out of that of `second`,
// or nothing where the two lines are parallel.
std::optional<GroundPoint> OutOfBoth(const Edge& first, double firstM, const Edge& second,
                                     double secondM) noexcept {
    const double turn = Cross(first.mOut, second.mOut);
    if (turn == 0.0) {
        return std::nullopt;
    }
    // Measured from the end of `first`, which is where `second` starts when they are neighbours.
    const GroundPoint& point = first.mEnd;
    const double fromPointM = secondM - Dot(second.mOut, Minus(point, second.mStart));
    return Plus(
        point, {.mEast = ((firstM * second.mOut.mNorth) - (fromPointM * first.mOut.mNorth)) / turn,
                .mNorth = ((first.mOut.mEast * fromPointM) - (second.mOut.mEast * firstM)) / turn});
}

// Strips along the edges of an outline, each as wide as its edge asks, cut off where they meet.
class Strips {
public:
    // The strips `widthsM` wide on the edges of `building`, one width per edge, 0 for none.
    Strips(const Building& building, std::vector<Edge> edges, std::vector<double> widthsM)
        : mEdges(std::move(edges)), mWidthsM(std::move(widthsM)) {
        const std::size_t count = mEdges.size();
        mOuterStarts.resize(count);
        mOuterEnds.resize(count);
        mAlongLine.resize(count);
        for (std::size_t corner = 0; corner < count; ++corner) {
            mAlongLine[corner] = GoesOnAlongLine(building.mOutline, corner);
        }
        for (std::size_t corner = 0; corner < count; ++corner) {
            const std::size_t before = (corner + count - 1) % count;
            mOuterEnds[before] = MitreAt(corner, before);
            mOuterStarts[corner] = MitreAt(corner, corner);
        }
        mMitreStarts = mOuterStarts;
        mMitreEnds = mOuterEnds;
        JoinAcrossVanished();
    }

    [[nodiscard]] std::size_t Count() const noexcept { return mEdges.size(); }
    [[nodiscard]] const Edge& EdgeAt(std::size_t edge) const noexcept { return mEdges[edge]; }
    [[nodiscard]] double WidthOf(std::size_t edge) const noexcept { return mWidthsM[edge]; }

    // The edge whose strip the one on edge `edge` meets at its start: the edge before it, or the
    // last one before it whose strip didn't vanish.
    [[nodiscard]] std::size_t Before(std::size_t edge) const noexcept { return mBefore[edge]; }
    // The edge whose strip it meets at its end: the edge after it, or the first one after it whose
    // strip didn't vanish.
    [[nodiscard]] std::size_t After(std::size_t edge) const noexcept { return mAfter[edge]; }

    // The point where the lines of edge `edge` and of the edge Before it meet: the point it starts
    // at, unless strips between them vanished.
    [[nodiscard]] const GroundPoint& MeetAt(std::size_t edge) const noexcept {
        return mMeetAt[edge];
    }

    // Whether edge `edge` starts at no corner, because it goes on along the line of the one before
    // it.
    [[nodiscard]] bool GoesOn(std::size_t edge) const noexcept {
        return mAlongLine[edge] && mBefore[edge] == (edge + Count() - 1) % Count();
    }

    // Whether the outline turns outwards from the edge Before edge `edge` to it.
    [[nodiscard]] bool TurnsOutwards(std::size_t edge) const noexcept {
        return Cross(mEdges[mBefore[edge]].mAlong, mEdges[edge].mAlong) > 0.0;
    }

    // Where the outer line of the strip on edge `edge` ends at its start, or at its end.
    [[nodiscard]] const GroundPoint& OuterStart(std::size_t edge) const noexcept {
        return mOuterStarts[edge];
    }
    [[nodiscard]] const GroundPoint& OuterEnd(std::size_t edge) const noexcept {
        return mOuterEnds[edge];
    }

    // The strip on edge `edge`, or nothing where it has no width or its ends cross. The edge along
    // its outer line, and its ends beside a strip without width, are kOutside.
    [[nodiscard]] std::optional<Polygon> StripOf(std::size_t edge) const {
        const Edge& on = mEdges[edge];
        if (mJoined[edge] || !(mWidthsM[edge] > 0.0) || EndsCross(edge)) {
            return std::nullopt;
        }
        const bool openBefore = !(mWidthsM[mBefore[edge]] > 0.0);
        const bool openAfter = !(mWidthsM[mAfter[edge]] > 0.0);
        Polygon strip{{.mAt = on.mStart, .mTag = openBefore ? kOutside : kInside},
                      {.mAt = OuterStart(edge), .mTag = kOutside},
                      {.mAt = OuterEnd(edge), .mTag = openAfter ? kOutside : kInside},
                      {.mAt = on.mEnd, .mTag = kInside}};
        if (!(TwiceAreaOf(strip) > 0.0)) {
            return std::nullopt;
        }
        return strip;
    }

    // Where the strip on edge `edge` vanished and two strips beside it meet across it, the
    // triangle between its ends and the point where they meet, all its edges kInside: it closes
    // the gap that the outline leaves between their inner ends. Nothing for any other edge, or
    // where the triangle has no area.
    [[nodiscard]] std::optional<Polygon> WedgeOf(std::size_t edge) const {
        if (!mJoined[edge]) {
            return std::nullopt;
        }
        const auto [before, after] = BesideWedge(edge);
        if (!BothHaveStrips(before, after)) {
            return std::nullopt;
        }
        Polygon wedge{{.mAt = mEdges[edge].mStart, .mTag = kInside},
                      {.mAt = OuterEnd(before), .mTag = kInside},
                      {.mAt = mEdges[edge].mEnd, .mTag = kInside}};
        if (!(TwiceAreaOf(wedge) > 0.0)) {
            return std::nullopt;
        }
        return wedge;
    }

    // The edges beside the vanished strip on edge `edge`, whose strips meet across it if both have
    // one: the last one before it and the first one after it whose strips didn't vanish.
    [[nodiscard]] std::array<std::size_t, 2> BesideWedge(std::size_t edge) const noexcept {
        std::size_t before = mBefore[edge];
        while (mJoined[before]) {
            before = mBefore[before];
        }
        return {before, mAfter[before]};
    }

private:
    // Whether the strips on edges `before` and `after` both have a width.
    [[nodiscard]] bool BothHaveStrips(std::size_t before, std::size_t after) const noexcept {
        return mWidthsM[before] > 0.0 && mWidthsM[after] > 0.0;
    }

    // Whether the ends of the outer line of the strip on edge `edge` cross, so that it vanishes.
    [[nodiscard]] bool EndsCross(std::size_t edge) const noexcept {
        return Crosses(edge, OuterStart(edge), OuterEnd(edge));
    }

    // Whether the outer line of the strip on edge `edge`, from `start` to `end`, has its ends
    // crossed.
    [[nodiscard]] bool Crosses(std::size_t edge, const GroundPoint& start,
                               const GroundPoint& end) const noexcept {
        return !(Dot(Minus(end, start), mEdges[edge].mAlong) > 0.0);
    }

    // Where the strip on an edge vanishes, as on an edge of a grid unit or two at a corner, the
    // strips before and after it meet each other, as at a corner without that edge: at the point
    // as far out of each of their lines as each is wide. The ends of the strips before and after
    // it may vanish then too, and so on. Where that point would lie further than kMostMitreReach
    // times the wider strip from the ends of the edges between, as where they are almost
    // parallel, the strips end where they met the vanished one. So does the only strip beside an
    // edge without one, but that edge is Before or After it then, so its end is open.
    // A join never takes away the strip of an edge that had one unless the strips beside it then
    // meet across it: where they can't, the join that made it vanish is undone, and the strips end
    // where they did before it. The joins are then made again from the start without it, because
    // later ones may have built on it.
    void JoinAcrossVanished() {
        // Edges whose joins were undone.
        std::vector<bool> undone(Count(), false);
        for (std::optional<std::size_t> undo = JoinAll(undone); undo.has_value();
             undo = JoinAll(undone)) {
            undone[*undo] = true;
        }
    }

    // Joins the strips across every vanished one but those whose joins are `undone`, starting from
    // the strips as mitred at each corner. Stops at the first join that takes away the strip of an
    // edge that had one before the joins, without the strips beside it meeting across it, and
    // gives the edge whose join that was; else nothing.
    [[nodiscard]] std::optional<std::size_t> JoinAll(const std::vector<bool>& undone) {
        const std::size_t count = Count();
        // Edges whose strips vanished but whose neighbours don't meet across them.
        std::vector<bool> stays = undone;
        mOuterStarts = mMitreStarts;
        mOuterEnds = mMitreEnds;
        mBefore.resize(count);
        mAfter.resize(count);
        mMeetAt.resize(count);
        mJoined.assign(count, false);
        for (std::size_t edge = 0; edge < count; ++edge) {
            mBefore[edge] = (edge + count - 1) % count;
            mAfter[edge] = (edge + 1) % count;
            mMeetAt[edge] = mEdges[edge].mStart;
        }
        // For each edge, the vanished edge whose join last moved the start, or the end, of its
        // strip, or kNoEdge.
        std::vector<std::size_t> startMovedBy(count, kNoEdge);
        std::vector<std::size_t> endMovedBy(count, kNoEdge);
        for (bool changed = true; changed;) {
            changed = false;
            for (std::size_t edge = 0; edge < count && !changed; ++edge) {
                if (mJoined[edge] || stays[edge] || !(mWidthsM[edge] > 0.0) || !EndsCross(edge)) {
                    continue;
                }
                const std::size_t before = mBefore[edge];
                const std::size_t after = mAfter[edge];
                const std::optional<GroundPoint> meeting = MeetingAcross(before, after);
                if (!meeting.has_value()) {
                    if (!Crosses(edge, mMitreStarts[edge], mMitreEnds[edge])) {
                        // Only joins move the ends of a strip, so one of them moved this one's,
                        // which didn't cross before. Moving its start back alone may be enough;
                        // else its end goes back too, once this join is undone.
                        CITY_GRAMMAR_ASSERT(startMovedBy[edge] != kNoEdge ||
                                                endMovedBy[edge] != kNoEdge,
                                            "a strip vanished without a join");
                        const bool startAlone = startMovedBy[edge] != kNoEdge &&
                                                !Crosses(edge, mMitreStarts[edge], OuterEnd(edge));
                        return startAlone || endMovedBy[edge] == kNoEdge ? startMovedBy[edge]
                                                                         : endMovedBy[edge];
                    }
                    if (BothHaveStrips(before, after)) {
                        stays[edge] = true;
                        continue;
                    }
                }
                mJoined[edge] = true;
                mAfter[before] = after;
                mBefore[after] = before;
                changed = true;
                if (!meeting.has_value()) {
                    continue;
                }
                mOuterEnds[before] = *meeting;
                mOuterStarts[after] = *meeting;
                endMovedBy[before] = edge;
                startMovedBy[after] = edge;
                const Edge& first = mEdges[before];
                const Edge& second = mEdges[after];
                mMeetAt[after] = OutOfBoth(first, 0.0, second, 0.0).value_or(second.mStart);
            }
        }
        return std::nullopt;
    }

    // Where the strips on edges `before` and `after` meet across the vanished strips between
    // them, or nothing where that is further than kMostMitreReach allows, where one of them has no
    // strip, or where only one edge is left.
    [[nodiscard]] std::optional<GroundPoint> MeetingAcross(std::size_t before,
                                                           std::size_t after) const noexcept {
        if (before == after || !BothHaveStrips(before, after)) {
            return std::nullopt;
        }
        const double beforeM = mWidthsM[before];
        const double afterM = mWidthsM[after];
        const double mostM = kMostMitreReach * std::max(beforeM, afterM);
        const Edge& first = mEdges[before];
        const Edge& second = mEdges[after];
        const std::optional<GroundPoint> meeting = OutOfBoth(first, beforeM, second, afterM);
        if (!meeting.has_value() || !(LengthOf(Minus(*meeting, first.mEnd)) <= mostM) ||
            !(LengthOf(Minus(*meeting, second.mStart)) <= mostM)) {
            return std::nullopt;
        }
        return meeting;
    }

    // Where the outer line of the strip on edge `edge` ends at the point that edge `corner` starts
    // at, which edge `edge` starts or ends at.
    [[nodiscard]] GroundPoint MitreAt(std::size_t corner, std::size_t edge) const noexcept {
        const std::size_t before = (corner + Count() - 1) % Count();
        const Edge& first = mEdges[before];
        const Edge& second = mEdges[corner];
        const GroundPoint& point = second.mStart;
        const double widthM = mWidthsM[edge];
        const GroundPoint& out = mEdges[edge].mOut;
        const double firstM = mWidthsM[before];
        const double secondM = mWidthsM[corner];
        if (!mAlongLine[corner]) {
            // The point that lies as far out of each edge as its strip is wide. Where the edges are
            // almost parallel and the strips aren't equally wide, it lies far away: its distance
            // grows with the difference of the widths divided by the turn.
            const std::optional<GroundPoint> mitre = OutOfBoth(first, firstM, second, secondM);
            if (mitre.has_value() &&
                LengthOf(Minus(*mitre, point)) <= kMostMitreReach * std::max(firstM, secondM)) {
                return *mitre;
            }
        }
        // Each strip ends on the line halfway between the two edges' directions, as wide as it is.
        // Beside an edge without a strip, such as a shared wall, it ends straight out of its own
        // edge instead, so it reaches less far beyond that edge's line, and so it does where the
        // outline almost turns back on itself, and the line halfway lies almost along the strips.
        const double otherM = edge == corner ? firstM : secondM;
        GroundPoint half = Plus(first.mOut, second.mOut);
        const double length = LengthOf(half);
        if (!(otherM > 0.0) || !(length > 0.0)) {
            return Plus(point, out, widthM);
        }
        half = {.mEast = half.mEast / length, .mNorth = half.mNorth / length};
        const double share = Dot(half, out);
        if (!(share * kMostMitreReach >= 1.0)) {
            return Plus(point, out, widthM);
        }
        return Plus(point, half, widthM / share);
    }

    std::vector<Edge> mEdges;
    std::vector<double> mWidthsM;
    // For each edge, the ends of the outer line of its strip.
    std::vector<GroundPoint> mOuterStarts;
    std::vector<GroundPoint> mOuterEnds;
    // The same where each strip is mitred at its corners, before any are joined across vanished
    // ones.
    std::vector<GroundPoint> mMitreStarts;
    std::vector<GroundPoint> mMitreEnds;
    std::vector<bool> mAlongLine;
    // For each edge, the edges whose strips its strip meets, and where its line meets that of the
    // one before.
    std::vector<std::size_t> mBefore;
    std::vector<std::size_t> mAfter;
    std::vector<GroundPoint> mMeetAt;
    // Whether the strip of each edge vanished and is left out, so that the edges beside it are each
    // other's Before and After.
    std::vector<bool> mJoined;
};

// The plane of a slope: its height over a point seen from above.
struct Plane {
    double mUpM = 0.0;
    double mRiseEast = 0.0;
    double mRiseNorth = 0.0;

    [[nodiscard]] double UpAt(const GroundPoint& point) const noexcept {
        return mUpM + (mRiseEast * point.mEast) + (mRiseNorth * point.mNorth);
    }
};

// A slope of the roof that eaves go on from.
struct Slope {
    std::size_t mPiece = 0;
    Plane mPlane;
    std::size_t mColour = 0;
    // Its corners seen from above.
    std::vector<GroundPoint> mCorners;
};

GroundPoint GroundOf(const MeshPoint& point) noexcept {
    return {.mEast = static_cast<double>(point.mPosition[0]),
            .mNorth = -static_cast<double>(point.mPosition[2])};
}

Slope SlopeOf(const BuildingMesh& mesh, std::size_t index, std::size_t colour) {
    const MeshPiece& piece = mesh.mPieces[index];
    Slope slope{.mPiece = index, .mPlane = {}, .mColour = colour, .mCorners = {}};
    // The normal as east, north and up, and the middle of the corners.
    const std::array<float, 3>& normal = mesh.mPoints[piece.mFirstPoint].mNormal;
    const double east = static_cast<double>(normal[0]);
    const double north = -static_cast<double>(normal[2]);
    const double up = static_cast<double>(normal[1]);
    GroundPoint middle;
    double middleUpM = 0.0;
    for (std::size_t p = piece.mFirstPoint; p < piece.mFirstPoint + piece.mPointCount; ++p) {
        slope.mCorners.push_back(GroundOf(mesh.mPoints[p]));
        middle = Plus(middle, slope.mCorners.back());
        middleUpM += static_cast<double>(mesh.mPoints[p].mPosition[1]);
    }
    const auto count = static_cast<double>(piece.mPointCount);
    middle = {.mEast = middle.mEast / count, .mNorth = middle.mNorth / count};
    middleUpM /= count;
    slope.mPlane = {.mUpM = middleUpM + (((east * middle.mEast) + (north * middle.mNorth)) / up),
                    .mRiseEast = -east / up,
                    .mRiseNorth = -north / up};
    return slope;
}

// A face of the eaves seen from above, with the slope it goes on from.
struct EavesPart {
    Polygon mPolygon;
    std::size_t mSlope = 0;
};

// The slopes that end on the line of `edge`, each with where along the edge it does, sorted.
struct Touch {
    double mFromM = 0.0;
    double mToM = 0.0;
    std::size_t mSlope = 0;
};

std::vector<Touch> TouchesOf(const Edge& edge, const std::vector<Slope>& slopes) {
    std::vector<Touch> touches;
    for (std::size_t s = 0; s < slopes.size(); ++s) {
        const std::vector<GroundPoint>& corners = slopes[s].mCorners;
        for (std::size_t i = 0; i < corners.size(); ++i) {
            const GroundPoint from = Minus(corners[i], edge.mStart);
            const GroundPoint to = Minus(corners[(i + 1) % corners.size()], edge.mStart);
            const double fromM = Dot(from, edge.mAlong);
            const double toM = Dot(to, edge.mAlong);
            const auto onEdge = [&](const GroundPoint& offset, double alongM) {
                return std::fabs(Dot(offset, edge.mOut)) <= kOnWallM && alongM >= -kOnWallM &&
                       alongM <= edge.mLengthM + kOnWallM;
            };
            if (onEdge(from, fromM) && onEdge(to, toM) && std::fabs(toM - fromM) > kOnWallM) {
                touches.push_back(
                    {.mFromM = std::min(fromM, toM), .mToM = std::max(fromM, toM), .mSlope = s});
            }
        }
    }
    std::ranges::sort(touches, [](const Touch& a, const Touch& b) {
        return a.mFromM < b.mFromM || (a.mFromM == b.mFromM && a.mSlope < b.mSlope);
    });
    return touches;
}

// The line along which `first` and `second` are equally high, kept where `first` is lower.
Line WhereLower(const Plane& first, const Plane& second) noexcept {
    return {.mEast = second.mRiseEast - first.mRiseEast,
            .mNorth = second.mRiseNorth - first.mRiseNorth,
            .mConstant = second.mUpM - first.mUpM};
}

Line Reversed(const Line& line) noexcept {
    return {.mEast = -line.mEast, .mNorth = -line.mNorth, .mConstant = -line.mConstant};
}

void AddConvex(std::size_t colour, std::vector<SpacePoint> corners, std::vector<SolidFace>& faces) {
    if (corners.size() >= 3) {
        faces.push_back(ConvexFace(colour, std::move(corners)));
    }
}

// Adds the upright faces of `colour` on the edges of `polygon` tagged kOutside, from `bottomM(p)`
// to `topM(p)` over each corner p.
template <class Bottom, class Top>
void AddRims(std::size_t colour, const Polygon& polygon, const Bottom& bottomM, const Top& topM,
             std::vector<SolidFace>& faces) {
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        if (polygon[i].mTag != kOutside) {
            continue;
        }
        const GroundPoint& a = polygon[i].mAt;
        const GroundPoint& b = polygon[(i + 1) % polygon.size()].mAt;
        if (LengthOf(Minus(b, a)) < kLeastFaceSideM) {
            continue;
        }
        faces.push_back(ConvexFace(colour, {{a.mEast, a.mNorth, bottomM(a)},
                                            {b.mEast, b.mNorth, bottomM(b)},
                                            {b.mEast, b.mNorth, topM(b)},
                                            {a.mEast, a.mNorth, topM(a)}}));
    }
}

// Adds `polygon` at the heights `upM(p)`, seen from above, or from below with `fromBelow`, as
// FlatFace makes it, since its corners come from cuts that may lie almost on a corner or a line.
template <class Up>
void AddFlat(std::size_t colour, const Polygon& polygon, const Up& upM, bool fromBelow,
             std::vector<SolidFace>& faces) {
    std::vector<SpacePoint> corners;
    for (const Corner& corner : polygon) {
        corners.push_back({corner.mAt.mEast, corner.mAt.mNorth, upM(corner.mAt)});
    }
    if (fromBelow) {
        std::ranges::reverse(corners);
    }
    if (std::optional<SolidFace> face = FlatFace(colour, corners); face.has_value()) {
        faces.push_back(std::move(*face));
    }
}

bool HasArea(const Polygon& polygon) noexcept {
    return polygon.size() >= 3 && TwiceAreaOf(polygon) >= kLeastTwiceAreaSquareM;
}

// The colour of the eaves that go on from a piece of `kind` above an edge that stands at `side`.
std::size_t EavesColourOf(PieceKind kind, EdgeSide side, RoofKind roof, const BuildingLook& look) {
    const bool upper = kind == PieceKind::SecondSlope ||
                       (roof == RoofKind::SteepToStreet && side != EdgeSide::Street);
    return upper ? look.mUpperRoofColour : look.mRoofColour;
}

void AddEaves(const Building& building, const BuildingMesh& mesh, const std::vector<Edge>& edges,
              std::span<const EdgeSide> sides, const BuildingLook& look, LevelOfDetail detail,
              std::vector<SolidFace>& faces) {
    const double overhangM = look.mEavesOverhangM;
    if (detail == LevelOfDetail::WallsAndRoofs || mesh.mRoof == RoofKind::Flat ||
        !(overhangM > 0.0)) {
        return;
    }
    const std::size_t count = edges.size();
    // The slopes, and the first slope above each edge that has one.
    std::vector<Slope> slopes;
    std::vector<std::optional<std::size_t>> eaves(count);
    for (std::size_t p = 0; p < mesh.mPieces.size(); ++p) {
        const MeshPiece& piece = mesh.mPieces[p];
        if (piece.mKind != PieceKind::FirstSlope && piece.mKind != PieceKind::SecondSlope) {
            continue;
        }
        const std::size_t edge = piece.mEdge.value_or(0);
        slopes.push_back(
            SlopeOf(mesh, p, EavesColourOf(piece.mKind, sides[edge], mesh.mRoof, look)));
        if (piece.mKind == PieceKind::FirstSlope && piece.mEdge.has_value() &&
            !eaves[edge].has_value()) {
            eaves[edge] = slopes.size() - 1;
        }
    }
    // The width of each strip, and the slopes that go on over a gable.
    const double gableM = std::min(overhangM, kMostGableOverhangM);
    std::vector<double> widthsM(count, 0.0);
    std::vector<std::vector<Touch>> touches(count);
    for (std::size_t edge = 0; edge < count; ++edge) {
        if (sides[edge] == EdgeSide::SharedWall) {
            continue;
        }
        if (eaves[edge].has_value()) {
            widthsM[edge] = overhangM;
            continue;
        }
        touches[edge] = TouchesOf(edges[edge], slopes);
        if (!touches[edge].empty()) {
            widthsM[edge] = gableM;
        }
    }
    const Strips strips(building, edges, widthsM);

    // The parts of each strip: one above an edge with eaves, one per slope above a gable, cut
    // across the gable halfway between where two slopes end.
    std::vector<std::vector<EavesPart>> parts(count);
    for (std::size_t edge = 0; edge < count; ++edge) {
        const std::optional<Polygon> strip = strips.StripOf(edge);
        if (!strip.has_value()) {
            continue;
        }
        if (const std::optional<std::size_t>& first = eaves[edge]; first.has_value()) {
            parts[edge].push_back({.mPolygon = *strip, .mSlope = *first});
            continue;
        }
        const Edge& on = edges[edge];
        const std::vector<Touch>& along = touches[edge];
        for (std::size_t t = 0; t < along.size(); ++t) {
            Polygon polygon = *strip;
            if (t > 0) {
                const double fromM = (along[t - 1].mToM + along[t].mFromM) / 2.0;
                polygon = Clipped(polygon, Beyond(on.mStart, on.mAlong, fromM), kInside);
            }
            if (t + 1 < along.size()) {
                const double toM = (along[t].mToM + along[t + 1].mFromM) / 2.0;
                const GroundPoint back{.mEast = -on.mAlong.mEast, .mNorth = -on.mAlong.mNorth};
                polygon = Clipped(polygon, Beyond(on.mStart, back, -toM), kInside);
            }
            if (HasArea(polygon)) {
                parts[edge].push_back({.mPolygon = std::move(polygon), .mSlope = along[t].mSlope});
            }
        }
    }

    // At a corner where the two slopes aren't equally high, the lower one goes on beyond the mitre
    // where the outline turns outwards, and the higher one where it turns inwards.
    std::vector<EavesPart> beyond;
    const auto split = [&](EavesPart& part, std::size_t other, bool outwards) {
        const Line ownLower = WhereLower(slopes[part.mSlope].mPlane, slopes[other].mPlane);
        const Line own = outwards ? ownLower : Reversed(ownLower);
        EavesPart theirs{.mPolygon = Clipped(part.mPolygon, Reversed(own), kInside),
                         .mSlope = other};
        part.mPolygon = Clipped(part.mPolygon, own, kInside);
        if (HasArea(theirs.mPolygon)) {
            beyond.push_back(std::move(theirs));
        }
    };
    std::vector<std::array<std::optional<std::size_t>, 2>> splits(count);
    for (std::size_t corner = 0; corner < count; ++corner) {
        const std::size_t before = strips.Before(corner);
        if (strips.GoesOn(corner) || parts[before].empty() || parts[corner].empty()) {
            continue;
        }
        const std::size_t first = parts[before].back().mSlope;
        const std::size_t second = parts[corner].front().mSlope;
        const Plane& a = slopes[first].mPlane;
        const Plane& b = slopes[second].mPlane;
        const GroundPoint& point = strips.MeetAt(corner);
        const GroundPoint& mitre = strips.OuterStart(corner);
        if (std::fabs(a.UpAt(point) - b.UpAt(point)) <= kEavesMeetM &&
            std::fabs(a.UpAt(mitre) - b.UpAt(mitre)) <= kEavesMeetM) {
            continue;
        }
        splits[before][1] = second;
        splits[corner][0] = first;
    }
    for (std::size_t edge = 0; edge < count; ++edge) {
        if (parts[edge].empty()) {
            continue;
        }
        const auto& [atStart, atEnd] = splits[edge];
        if (atStart.has_value()) {
            split(parts[edge].front(), *atStart, strips.TurnsOutwards(edge));
        }
        if (atEnd.has_value()) {
            split(parts[edge].back(), *atEnd, strips.TurnsOutwards(strips.After(edge)));
        }
    }
    // Where strips meet across a vanished one, the wedge between their inner ends goes on from the
    // slope of the strip before it, or of the one after where that has none.
    for (std::size_t edge = 0; edge < count; ++edge) {
        std::optional<Polygon> wedge = strips.WedgeOf(edge);
        const auto [before, after] = strips.BesideWedge(edge);
        if (!wedge.has_value() || (parts[before].empty() && parts[after].empty())) {
            continue;
        }
        const std::size_t slope =
            parts[before].empty() ? parts[after].front().mSlope : parts[before].back().mSlope;
        beyond.push_back({.mPolygon = std::move(*wedge), .mSlope = slope});
    }

    const std::size_t edgeColour = ColourIndex("roof_edge");
    const bool full = detail == LevelOfDetail::Full;
    const double thicknessM = full ? kRoofThicknessM : 0.0;
    const auto addPart = [&](const EavesPart& part) {
        if (!HasArea(part.mPolygon)) {
            return;
        }
        const Slope& slope = slopes[part.mSlope];
        const auto top = [&](const GroundPoint& point) {
            return slope.mPlane.UpAt(point);
        };
        const auto under = [&](const GroundPoint& point) {
            return top(point) - thicknessM;
        };
        AddFlat(slope.mColour, part.mPolygon, top, false, faces);
        AddFlat(edgeColour, part.mPolygon, under, true, faces);
        if (full) {
            AddRims(edgeColour, part.mPolygon, under, top, faces);
        }
    };
    for (const std::vector<EavesPart>& onEdge : parts) {
        for (const EavesPart& part : onEdge) {
            addPart(part);
        }
    }
    for (const EavesPart& part : beyond) {
        addPart(part);
    }
}

void AddPlinth(const Building& building, const std::vector<Edge>& edges,
               std::span<const EdgeSide> sides, const BuildingLook& look, LevelOfDetail detail,
               std::vector<SolidFace>& faces) {
    const double bottomM = building.mWallBottomM;
    const double topM = std::min(look.mPlinthHeightM, building.mEavesM);
    if (detail == LevelOfDetail::WallsAndRoofs || !(look.mPlinthHeightM > 0.0) ||
        !(topM > bottomM)) {
        return;
    }
    std::vector<double> widthsM;
    for (const EdgeSide side : sides) {
        widthsM.push_back(side == EdgeSide::SharedWall ? 0.0 : kPlinthOutM);
    }
    const Strips strips(building, edges, widthsM);
    const std::size_t colour = ColourIndex("plinth");
    const auto bottom = [&](const GroundPoint& /*point*/) {
        return bottomM;
    };
    const auto top = [&](const GroundPoint& /*point*/) {
        return topM;
    };
    for (std::size_t edge = 0; edge < strips.Count(); ++edge) {
        const std::optional<Polygon> strip = strips.StripOf(edge);
        if (strip.has_value()) {
            AddRims(colour, *strip, bottom, top, faces);
            AddFlat(colour, *strip, top, false, faces);
        }
        if (const std::optional<Polygon> wedge = strips.WedgeOf(edge); wedge.has_value()) {
            AddFlat(colour, *wedge, top, false, faces);
        }
    }
}

// The outline of the floor that is set back, each edge tagged with the edge of the building's
// outline whose line it lies on, or nothing where it is left out.
std::optional<Polygon> SetBackOutline(const Building& building, const std::vector<Edge>& edges,
                                      std::span<const EdgeSide> sides, double setBackM) {
    const Ring& outline = building.mOutline;
    const std::size_t count = outline.size();
    for (std::size_t point = 0; point < count; ++point) {
        const GridPoint& before = outline[(point + count - 1) % count];
        const GridPoint& after = outline[(point + 1) % count];
        if (Orientation(before, outline[point], after) < 0 && !GoesOnAlongLine(outline, point)) {
            return std::nullopt;
        }
    }
    // Every edge's line, moved inwards, cuts off what lies beyond it from a rectangle around all.
    Polygon outer;
    for (const Edge& edge : edges) {
        outer.push_back({.mAt = edge.mStart, .mTag = kNoEdge});
    }
    Polygon floor = BoxAround(outer, kNoEdge);
    for (std::size_t edge = 0; edge < edges.size() && floor.size() >= 3; ++edge) {
        const double byM = sides[edge] == EdgeSide::SharedWall ? 0.0 : setBackM;
        const GroundPoint in{.mEast = -edges[edge].mOut.mEast, .mNorth = -edges[edge].mOut.mNorth};
        floor = Clipped(floor, Beyond(edges[edge].mStart, in, byM), edge);
    }
    // Edges along one line of the outline, moved inwards, leave short edges, which nobody sees, and
    // which would give walls without an area.
    Polygon kept;
    for (std::size_t i = 0; i < floor.size(); ++i) {
        const Corner& next = floor[(i + 1) % floor.size()];
        if (LengthOf(Minus(next.mAt, floor[i].mAt)) >= kLeastFaceSideM) {
            kept.push_back(floor[i]);
        }
    }
    if (kept.size() < 3 || TwiceAreaOf(kept) / 2.0 < kLeastSetBackFloorSquareM) {
        return std::nullopt;
    }
    return kept;
}

void AddSetBackFloor(const Building& building, const BuildingMesh& mesh,
                     const std::vector<Edge>& edges, std::span<const EdgeSide> sides,
                     const BuildingLook& look, LevelOfDetail detail,
                     std::vector<SolidFace>& faces) {
    const double setBackM = look.mSetBackFloorM;
    if (mesh.mRoof != RoofKind::Flat || !(setBackM > 0.0)) {
        return;
    }
    const std::optional<Polygon> floor = SetBackOutline(building, edges, sides, setBackM);
    if (!floor.has_value()) {
        return;
    }
    const double eavesM = building.mEavesM;
    const double wallsTopM = eavesM + kSetBackWallsM;
    const double slabTopM = wallsTopM + kSetBackSlabM;
    const std::size_t white = ColourIndex("white");
    const std::size_t wallColour = look.mWallColour == white ? ColourIndex("grey") : white;
    const std::size_t dark = ColourIndex("dark_frame");
    const double slabOverhangM = std::min(kMostSlabOverhangM, setBackM);
    const auto isFree = [&](std::size_t tag) {
        return tag != kNoEdge && sides[tag] != EdgeSide::SharedWall;
    };

    const Polygon& ring = *floor;
    std::vector<GroundPoint> base;
    for (const Corner& corner : ring) {
        base.push_back(corner.mAt);
    }
    AddWalls(wallColour, base, eavesM, wallsTopM, faces);
    // The windows, and the slab's outline, each edge moved out where its wall is free.
    Polygon slab = BoxAround(ring, kOutside);
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const GroundPoint& start = ring[i].mAt;
        const GroundPoint& end = ring[(i + 1) % ring.size()].mAt;
        const std::size_t tag = ring[i].mTag;
        const BodyWall wall = WallBetween(start, end);
        const GroundPoint out{.mEast = wall.mAlong.mNorth, .mNorth = -wall.mAlong.mEast};
        const double outM = isFree(tag) ? slabOverhangM : 0.0;
        slab = Clipped(slab, Beyond(start, {.mEast = -out.mEast, .mNorth = -out.mNorth}, -outM),
                       kOutside);
        if (!isFree(tag) || detail == LevelOfDetail::WallsAndRoofs) {
            continue;
        }
        const auto windows = static_cast<std::size_t>(
            std::floor((wall.mLengthM + kLimitRoundingM) / kSetBackWindowPieceM));
        const ShapeSettings settings{.mDetail = detail,
                                     .mAtStreet = sides[tag] == EdgeSide::Street,
                                     .mLook = look,
                                     .mGroundFloorHeightM = 0.0};
        std::vector<ShapeFace> windowFaces;
        for (std::size_t w = 0; w < windows; ++w) {
            const double middleM =
                wall.mLengthM * (static_cast<double>(w) + 0.5) / static_cast<double>(windows);
            AddWindowAt(middleM - (kSetBackWindowWidthM / 2.0),
                        middleM + (kSetBackWindowWidthM / 2.0), eavesM + kSetBackWindowBottomM,
                        eavesM + kSetBackWindowTopM, settings, windowFaces);
        }
        for (const ShapeFace& face : windowFaces) {
            std::vector<SpacePoint> corners;
            for (const WallPoint& corner : face.mCorners) {
                corners.push_back(wall.At(corner.mAlongM, corner.mUpM, corner.mOutM));
            }
            AddConvex(face.mColour, std::move(corners), faces);
        }
    }
    const auto bottom = [&](const GroundPoint& /*point*/) {
        return wallsTopM;
    };
    const auto top = [&](const GroundPoint& /*point*/) {
        return slabTopM;
    };
    AddFlat(ColourIndex("gravel"), slab, top, false, faces);
    AddFlat(dark, slab, bottom, true, faces);
    AddRims(dark, slab, bottom, top, faces);
}

} // namespace

FacadeMesh MakeBuildingAdditions(const Building& building, const BuildingMesh& mesh,
                                 const BuildingLook& look, LevelOfDetail detail) {
    const std::vector<Edge> edges = EdgesOf(building);
    const std::vector<EdgeSide> sides = SidesAlongLines(building.mOutline, building.mSides);
    std::vector<SolidFace> faces;
    AddEaves(building, mesh, edges, sides, look, detail, faces);
    AddPlinth(building, edges, sides, look, detail, faces);
    AddSetBackFloor(building, mesh, edges, sides, look, detail, faces);
    return MeshOfFaces(faces);
}

} // namespace CityGrammar::Detail
