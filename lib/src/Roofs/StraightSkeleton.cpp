#include "Roofs/StraightSkeleton.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Roofs/RoofCheck.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <limits>
#include <numeric>
#include <optional>
#include <queue>
#include <span>
#include <utility>
#include <vector>

// How the wavefront is run:
// - Each Pitched outline edge moves inwards at unit speed along its normal, so at time t its line
//   lies at distance t from the edge. A node's height is its time times the pitch. A Vertical edge
//   doesn't move: its line stays where it is, and its face rises from it as a vertical wall.
// - The wavefront is one or more loops of vertices. Each vertex sits between two moving lines, its
//   incoming and its outgoing edge, and moves at a constant velocity from where it started.
// - An edge event collapses a shrinking edge: its two vertices meet, and one new vertex joins the
//   edges before and after it. A split event is a reflex vertex reaching the interior of another
//   edge, which splits its loop in two; when it reaches a vertex exactly, that vertex is split too.
// - Which way an edge turns into the next is decided exactly from the outline's edges on the grid,
//   because a moving edge keeps its direction. So whether a vertex is convex or reflex, whether an
//   edge shrinks and whether two edges are parallel never depend on rounding.
// - Right angles put antiparallel edges next to each other: a rectangle's long sides, once a short
//   side has collapsed. Their lines meet exactly when the vertex between them appears, so the
//   wavefront between them has closed into a sliver of no width. The sliver is closed at once, by
//   running the vertex along the shared line to the nearer of its neighbours, or to both when they
//   are as near. That gives the ridges of rectangles and of L, T and U shapes. A Pitched line that
//   reaches a Vertical one closes the same way, which gives the top of a wall a roof leans on.
// - A vertex next to a Vertical edge slides along that edge's line, and one between two Vertical
//   edges stays where it is, so its arc rises straight up. Neighbouring outline edges along one
//   line must have the same speed.
// - A Pitched line that reaches a Vertical one pointing the same way, next to it, overruns it once
//   the other events at that time are done: the wall's top closes along the line, and the roof
//   goes on past it, as the lowest of the roof's planes does there.
// - Where an edge and both its neighbours are Pitched, whether it shrinks is decided exactly from
//   the turns, as above. Where one of them is Vertical, it is decided from the velocities of the
//   vertices at its ends, in `double`. An edge that keeps its length there has its ends on
//   parallel lines, whose unit vectors are exact copies or negations, so its event's lines never
//   meet, whatever the rounding.
// - Events at one time and place share one node. Whether two events are at one time and place is
//   decided exactly, as below, so rounding can't split a node in two, and events that only nearly
//   coincide never share one. The same exact test decides whether a reflex vertex reaches another
//   vertex, and whether the two ends of a sliver meet.
//
// Where events coincide exactly. In (east, north, time), each outline edge's moving line sweeps a
// plane, and every node of the skeleton is a point where three such planes meet: the planes of the
// lines a vertex moves between, and for a vertex between two edges along one line, the vertical
// plane it moves in. On the grid, each plane is a * east + b * north - r * sqrt(l) * time = d, with
// whole numbers a, b, l and d, and r one for a moving line or zero for a vertical plane. A
// Vertical edge's line sweeps a vertical plane, so two speeds need nothing more. Whether a
// fourth plane passes through a node is whether their 4 x 4 determinant is zero: a sum of square
// roots of whole numbers times whole numbers, which is decided exactly, because square roots of
// different square-free numbers are linearly independent over the rationals. Only events that
// `double` puts within a hair of each other are tested, so the test costs nothing elsewhere.
// Where a node isn't known as planes, events there are compared by their coordinates: for a
// vertex that goes straight on from a node whose planes give no vertical plane in whole numbers,
// and for outlines beyond kExactReachGu.

namespace CityGrammar::Detail {

namespace {

constexpr std::size_t kMinOutlinePoints = 3;
constexpr std::size_t kMaxOutlinePoints = 12;
constexpr std::size_t kNone = std::numeric_limits<std::size_t>::max();

// A run that changes the wavefront more often than this per outline point has gone wrong, so it
// stops: a correct run changes it about twice per point at most, since each edge event removes a
// vertex and each split event uses up a reflex one.
constexpr std::size_t kEventsPerPoint = 8;

// The exact tests hold for outlines whose points all lie within this many grid units of the
// first, about 8 km, far beyond any building: there every value in Concurrent fits in Int128.
// Larger outlines fall back to comparing coordinates.
constexpr std::int64_t kExactReachGu = std::int64_t{1} << 23;

// Events whose nodes `double` puts nearer than this, relative to the outline's size, are tested
// exactly for being at one time and place. Rounding moves a node by far less, so the test never
// misses two that coincide; nodes further apart are certainly different.
constexpr double kNearRelative = 1e-6;

// A vector in the plane, in metres: a position relative to the outline's first point, a velocity
// or a direction.
struct Vector {
    double mEast = 0.0;
    double mNorth = 0.0;

    friend bool operator==(const Vector&, const Vector&) noexcept = default;
};

double Dot(const Vector& a, const Vector& b) noexcept {
    return a.mEast * b.mEast + a.mNorth * b.mNorth;
}

Vector Minus(const Vector& a, const Vector& b) noexcept {
    return {.mEast = a.mEast - b.mEast, .mNorth = a.mNorth - b.mNorth};
}

// The point p where Dot(row1, p) == value1 and Dot(row2, p) == value2, by Cramer's rule, or
// nothing when the rows are parallel or the point isn't finite.
std::optional<Vector> Solve(const Vector& row1, double value1, const Vector& row2,
                            double value2) noexcept {
    const double determinant = row1.mEast * row2.mNorth - row1.mNorth * row2.mEast;
    if (determinant == 0.0) {
        return std::nullopt;
    }
    const Vector point{.mEast = (value1 * row2.mNorth - value2 * row1.mNorth) / determinant,
                       .mNorth = (row1.mEast * value2 - row2.mEast * value1) / determinant};
    if (!std::isfinite(point.mEast) || !std::isfinite(point.mNorth)) {
        return std::nullopt;
    }
    return point;
}

// An outline edge as it moves inwards: at time t, its line is every point p with
// Dot(mNormal, p) == mOffset + t.
struct MovingLine {
    // The edge's direction on the grid, divided by the greatest common divisor of its two
    // components, so that parallel edges get the same unit vectors, bit for bit.
    std::int64_t mStepEastGu = 0;
    std::int64_t mStepNorthGu = 0;
    // The unit vector along the edge.
    Vector mDirection;
    // The unit vector to the edge's left, into a counter-clockwise outline.
    Vector mNormal;
    double mOffset = 0.0;
    // How fast the line moves along its normal: 1 for a Pitched edge, 0 for a Vertical one.
    double mSpeed = 1.0;
};

MovingLine MakeLine(const GridPoint& from, const GridPoint& to, const Vector& fromLocal,
                    EdgeSpeed speed) noexcept {
    const std::int64_t eastGu = to.mEast - from.mEast;
    const std::int64_t northGu = to.mNorth - from.mNorth;
    // Not zero: the outline has no repeated points.
    const std::int64_t divisor = std::gcd(eastGu, northGu);
    MovingLine line;
    line.mStepEastGu = eastGu / divisor;
    line.mStepNorthGu = northGu / divisor;
    // Both steps lie within ±2^31, so they are exact in `double`.
    const auto east = static_cast<double>(line.mStepEastGu);
    const auto north = static_cast<double>(line.mStepNorthGu);
    const double length = std::sqrt(east * east + north * north);
    line.mDirection = {.mEast = east / length, .mNorth = north / length};
    line.mNormal = {.mEast = -line.mDirection.mNorth, .mNorth = line.mDirection.mEast};
    line.mOffset = Dot(line.mNormal, fromLocal);
    line.mSpeed = speed == EdgeSpeed::Pitched ? 1.0 : 0.0;
    return line;
}

// A condition on where and when an event happens: Dot(mRow, p) - mSpeed * t == mValue, where p is
// the event's point and t its time. Each speed is 0 or 1.
struct Condition {
    Vector mRow;
    double mSpeed = 0.0;
    double mValue = 0.0;
};

// That the point lies on a line as it has moved by the time.
Condition OnLine(const MovingLine& line) noexcept {
    return {.mRow = line.mNormal, .mSpeed = line.mSpeed, .mValue = line.mOffset};
}

// That the point lies on the perpendicular across a line through `start`: the path of a vertex
// that goes straight on from there.
Condition Across(const MovingLine& line, const Vector& start) noexcept {
    return {.mRow = line.mDirection, .mSpeed = 0.0, .mValue = Dot(line.mDirection, start)};
}

// Where and when an event happens.
struct Meeting {
    Vector mPoint;
    double mTime = 0.0;
};

// Where and when three conditions hold together, or nothing when none of them moves, so nothing
// fixes the time, or they don't fix one point. The time is taken out by subtracting the first
// condition that moves, `main` if it does, from the others that move. So where they all move, the
// numbers are those of the lines' differences from `main`, as with one speed.
std::optional<Meeting> Meet(const Condition& main, const Condition& first,
                            const Condition& second) noexcept {
    const Condition* reference = nullptr;
    for (const Condition* condition : {&main, &first, &second}) {
        if (reference == nullptr && condition->mSpeed != 0.0) {
            reference = condition;
        }
    }
    if (reference == nullptr) {
        return std::nullopt;
    }
    std::array<Condition, 2> rows{};
    std::size_t count = 0;
    for (const Condition* condition : {&main, &first, &second}) {
        if (condition == reference) {
            continue;
        }
        rows[count++] = condition->mSpeed != 0.0
                            ? Condition{.mRow = Minus(condition->mRow, reference->mRow),
                                        .mSpeed = 0.0,
                                        .mValue = condition->mValue - reference->mValue}
                            : *condition;
    }
    const std::optional<Vector> point =
        Solve(rows[0].mRow, rows[0].mValue, rows[1].mRow, rows[1].mValue);
    if (!point) {
        return std::nullopt;
    }
    return Meeting{.mPoint = *point, .mTime = Dot(reference->mRow, *point) - reference->mValue};
}

// The sign of the cross product of two edges' directions, exactly: each product of steps within
// ±2^31 is at most 2^62, so their difference fits in Int128.
int CrossSign(const MovingLine& a, const MovingLine& b) noexcept {
    return (Multiply(a.mStepEastGu, b.mStepNorthGu) - Multiply(a.mStepNorthGu, b.mStepEastGu))
        .Sign();
}

// How the wavefront turns at a vertex, from its incoming edge into its outgoing one.
enum class Turn : std::uint8_t {
    // Left: the vertex is convex.
    Left,
    // Right: the vertex is reflex.
    Right,
    // Straight on: the two edges lie along one line, and the vertex moves along its normal.
    Straight,
    // Back: the edges are antiparallel, so their lines coincide where the vertex is and the
    // wavefront between them has closed.
    Back,
};

Turn TurnBetween(const MovingLine& from, const MovingLine& to) noexcept {
    if (const int cross = CrossSign(from, to); cross != 0) {
        return cross > 0 ? Turn::Left : Turn::Right;
    }
    const int dot =
        (Multiply(from.mStepEastGu, to.mStepEastGu) + Multiply(from.mStepNorthGu, to.mStepNorthGu))
            .Sign();
    return dot > 0 ? Turn::Straight : Turn::Back;
}

// Whether the edge between a vertex turning `start` and one turning `end` gets shorter, where
// `before` and `after` are the edges on either side of it and all three move. It does when the
// two turns add up to a left turn. With one left and one right turn, or one straight on, the sum
// lies strictly between -180 and 180 degrees, so its sign is that of the cross product of `before`
// and `after`.
bool Shrinks(Turn start, Turn end, const MovingLine& before, const MovingLine& after) noexcept {
    if (start == Turn::Left && end == Turn::Left) {
        return true;
    }
    if (start == Turn::Right && end == Turn::Right) {
        return false;
    }
    return CrossSign(before, after) > 0;
}

// Whether that edge gets longer, where all three move: when the two turns add up to a right turn.
// Between parallel lines, it keeps its length.
bool Grows(Turn start, Turn end, const MovingLine& before, const MovingLine& after) noexcept {
    if (start == Turn::Right && end == Turn::Right) {
        return true;
    }
    if (start == Turn::Left && end == Turn::Left) {
        return false;
    }
    return CrossSign(before, after) < 0;
}

// A plane in (east, north, time), all in grid units, with whole numbers:
// mA * east + mB * north - sqrt(mL) * time == mD. A moving line's mL is the squared length of its
// step, and a vertical plane's is zero.
struct Plane {
    std::int64_t mA = 0;
    std::int64_t mB = 0;
    std::int64_t mD = 0;
    std::int64_t mL = 0;
};

// The bounds on every plane's whole numbers, which keep Concurrent within Int128: a and b within
// ±2^24, d within ±2^48 and l within 2^49.
constexpr std::int64_t kMaxPlaneNormal = std::int64_t{1} << 24;
constexpr std::int64_t kMaxPlaneOffset = std::int64_t{1} << 48;

// The value as an int64, or nothing when it doesn't fit. The least int64 is left out, so that
// every value has a magnitude and std::gcd takes it.
std::optional<std::int64_t> Narrow(const Int128& value) noexcept {
    if (!value.FitsInt64() || (value.High() < 0 && value.Low() == std::uint64_t{1} << 63U)) {
        return std::nullopt;
    }
    return static_cast<std::int64_t>(value.Low());
}

// The vertical plane a * east + b * north == d in one form for each plane: its whole numbers
// divided by their greatest common divisor, and its normal pointing east, or north where it points
// neither way. Nothing when a and b are both zero, or when it doesn't fit the bounds.
std::optional<Plane> VerticalPlane(const Int128& a, const Int128& b, const Int128& d) noexcept {
    const std::optional<std::int64_t> east = Narrow(a);
    const std::optional<std::int64_t> north = Narrow(b);
    const std::optional<std::int64_t> offset = Narrow(d);
    if (!east || !north || !offset || (*east == 0 && *north == 0)) {
        return std::nullopt;
    }
    const std::int64_t divisor = std::gcd(std::gcd(*east, *north), *offset);
    const std::int64_t sign = *east < 0 || (*east == 0 && *north < 0) ? -1 : 1;
    const Plane plane{.mA = sign * *east / divisor,
                      .mB = sign * *north / divisor,
                      .mD = sign * *offset / divisor,
                      .mL = 0};
    if (std::abs(plane.mA) > kMaxPlaneNormal || std::abs(plane.mB) > kMaxPlaneNormal ||
        std::abs(plane.mD) > kMaxPlaneOffset) {
        return std::nullopt;
    }
    return plane;
}

// Three planes that meet in one point, or two whose line a vertex moves along, as indices into the
// wavefront's planes. kNone marks a node or a path that isn't known as planes.
using PointPlanes = std::array<std::size_t, 3>;
using PathPlanes = std::array<std::size_t, 2>;

constexpr PointPlanes kUnknownPoint{kNone, kNone, kNone};

// The square root of a perfect square, or nothing when the value isn't one. Precondition: the
// value lies within [0, 2^52], where `double` holds it and its root exactly.
std::optional<std::int64_t> ExactRoot(std::int64_t value) noexcept {
    auto root = static_cast<std::int64_t>(std::llround(std::sqrt(static_cast<double>(value))));
    while (root * root > value) {
        --root;
    }
    while ((root + 1) * (root + 1) <= value) {
        ++root;
    }
    if (root * root != value) {
        return std::nullopt;
    }
    return root;
}

// Whether sqrt(a) / sqrt(b) is rational: with g their greatest common divisor, a / g and b / g
// have no common factor, so a * b is a square exactly when both are.
bool RootsCommensurate(std::int64_t a, std::int64_t b) noexcept {
    if (a == b) {
        return true;
    }
    const std::int64_t divisor = std::gcd(a, b);
    return ExactRoot(a / divisor).has_value() && ExactRoot(b / divisor).has_value();
}

// Whether the sum of coefficients[i] * sqrt(radicands[i]) is zero, exactly. Roots whose ratios are
// rational form a class, whose radicands are f * m_i^2 for one square-free f; their greatest common
// divisor g is f * gcd(m)^2, so each root is sqrt(radicand / g), a whole number, times sqrt(g).
// Square roots of different square-free numbers are linearly independent over the rationals, so
// the sum is zero exactly when each class's whole-number sum is. A radicand of zero adds nothing.
// Precondition: each coefficient times the root of its radicand lies within ±2^125.
bool RootsSumToZero(const std::array<Int128, 4>& coefficients,
                    const std::array<std::int64_t, 4>& radicands, std::size_t count) {
    std::array<bool, 4> done{};
    for (std::size_t i = 0; i < count; ++i) {
        if (done[i] || radicands[i] == 0) {
            continue;
        }
        std::array<bool, 4> inClass{};
        std::int64_t common = radicands[i];
        for (std::size_t j = i; j < count; ++j) {
            if (!done[j] && radicands[j] != 0 && RootsCommensurate(radicands[i], radicands[j])) {
                inClass[j] = true;
                done[j] = true;
                common = std::gcd(common, radicands[j]);
            }
        }
        Int128 sum;
        for (std::size_t j = i; j < count; ++j) {
            if (inClass[j]) {
                const std::optional<std::int64_t> root = ExactRoot(radicands[j] / common);
                CITY_GRAMMAR_ASSERT(root.has_value(),
                                    "a class's radicands are squares over their gcd");
                sum = sum + coefficients[j] * Int128(root.value_or(0));
            }
        }
        if (sum.Sign() != 0) {
            return false;
        }
    }
    return true;
}

// The 3 x 3 determinant of three planes' a, b and d.
Int128 MinorOf(const Plane& p, const Plane& q, const Plane& r) noexcept {
    return Int128(p.mA) * (Multiply(q.mB, r.mD) - Multiply(r.mB, q.mD)) -
           Int128(p.mB) * (Multiply(q.mA, r.mD) - Multiply(r.mA, q.mD)) +
           Int128(p.mD) * (Multiply(q.mA, r.mB) - Multiply(r.mA, q.mB));
}

// Whether four planes pass through one point: whether their 4 x 4 determinant, with rows
// (a, b, -sqrt(l), d), is zero. Expanded along its third column it is the sum of
// ±sqrt(l_i) times the minor of the other three rows' a, b and d. Within kExactReachGu, |a| and
// |b| are at most 2^24 and |d| at most 2^48, so each minor is at most 6 * 2^96 < 2^99, and each
// term at most 2^99 * sqrt(2^49) < 2^124: RootsSumToZero's precondition.
bool Concurrent(const Plane& p0, const Plane& p1, const Plane& p2, const Plane& p3) {
    return RootsSumToZero(
        {MinorOf(p1, p2, p3), -MinorOf(p0, p2, p3), MinorOf(p0, p1, p3), -MinorOf(p0, p1, p2)},
        {p0.mL, p1.mL, p2.mL, p3.mL}, 4);
}

// Whether three planes meet in exactly one point: whether the determinant of their rows
// (a, b, -sqrt(l)) isn't zero.
bool Independent(const Plane& p0, const Plane& p1, const Plane& p2) {
    const auto cross = [](const Plane& p, const Plane& q) {
        return Multiply(p.mA, q.mB) - Multiply(p.mB, q.mA);
    };
    return !RootsSumToZero({cross(p1, p2), -cross(p0, p2), cross(p0, p1), Int128()},
                           {p0.mL, p1.mL, p2.mL, 0}, 3);
}

// A vertex of the wavefront, alive until an event stops it.
struct WaveVertex {
    // The outline edges it lies between.
    std::size_t mIncoming = 0;
    std::size_t mOutgoing = 0;
    // Its neighbours in its loop.
    std::size_t mPrevious = kNone;
    std::size_t mNext = kNone;
    // The nodes where it started and stopped: its arc, unless they are the same node.
    std::size_t mStartNode = kNone;
    std::size_t mEndNode = kNone;
    // The two planes whose line it moves along.
    PathPlanes mPath{kNone, kNone};
    double mStartTime = 0.0;
    Vector mStart;
    Vector mVelocity;
    Turn mTurn = Turn::Left;
    bool mAlive = true;
};

struct Node {
    Vector mPosition;
    double mTime = 0.0;
    // The three planes that meet at the node, where it was made by an event.
    PointPlanes mPlanes = kUnknownPoint;
};

// An overrun waits for the other events at its time, which may close the wall's piece first.
enum class EventKind : std::uint8_t { Edge, Split, Overrun };

struct Event {
    double mTime = 0.0;
    // The order in which events were queued: the stable id that breaks ties in time.
    std::uint64_t mId = 0;
    EventKind mKind = EventKind::Edge;
    // For an edge event, the vertex at the edge's start; for a split event, the reflex vertex;
    // for an overrun, the vertex between the Pitched and the Vertical edge.
    std::size_t mVertex = 0;
    // For an edge event, the vertex at the edge's end; for a split event, the outline edge whose
    // line the reflex vertex reaches.
    std::size_t mOther = 0;
    Vector mPoint;
    // The three planes that meet where the event happens.
    PointPlanes mPlanes = kUnknownPoint;
};

// The queue's total order: an earlier event first, and of two at the same time, the one queued
// first. Times are finite, so the order is total.
struct ComesAfter {
    bool operator()(const Event& a, const Event& b) const noexcept {
        if (a.mTime != b.mTime) {
            return a.mTime > b.mTime;
        }
        return a.mId > b.mId;
    }
};

// Whether an outline is one this skeleton takes: 3 to 12 grid points
// within the grid limit, counter-clockwise and simple. Neighbouring edges may continue along one
// line, but not double back over each other.
bool IsUsableOutline(const Ring& outline) {
    const std::size_t count = outline.size();
    if (count < kMinOutlinePoints || count > kMaxOutlinePoints) {
        return false;
    }
    if (!std::all_of(outline.begin(), outline.end(),
                     [](const GridPoint& point) { return IsWithinGridLimit(point); })) {
        return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
        if (outline[i] == outline[(i + 1) % count]) {
            return false;
        }
    }
    if (TwiceSignedArea(outline).Sign() <= 0) {
        return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
        for (std::size_t j = i + 1; j < count; ++j) {
            const bool neighbours = j == i + 1 || (i == 0 && j == count - 1);
            const SegmentContact contact = IntersectSegments(outline[i], outline[(i + 1) % count],
                                                             outline[j], outline[(j + 1) % count])
                                               .mContact;
            if (neighbours ? contact == SegmentContact::Overlapping
                           : contact != SegmentContact::None) {
                return false;
            }
        }
    }
    return true;
}

class Wavefront {
public:
    Wavefront(const Ring& outline, std::span<const EdgeSpeed> speeds) : mOutline(outline) {
        const std::size_t count = outline.size();
        // Positions are kept in metres relative to the first point, which is exact for grid
        // points and keeps the numbers small, so the skeleton doesn't depend on where the
        // building stands.
        const GridPoint& origin = outline.front();
        std::vector<Vector> corners;
        corners.reserve(count);
        std::int64_t reachGu = 0;
        for (const GridPoint& point : outline) {
            corners.push_back({.mEast = GuToMetres(point.mEast - origin.mEast),
                               .mNorth = GuToMetres(point.mNorth - origin.mNorth)});
            reachGu = std::max({reachGu, std::abs(point.mEast - origin.mEast),
                                std::abs(point.mNorth - origin.mNorth)});
        }
        mNearM = kNearRelative * std::max(1.0, GuToMetres(reachGu));
        mLines.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            mLines.push_back(MakeLine(outline[i], outline[(i + 1) % count], corners[i], speeds[i]));
        }
        if (reachGu <= kExactReachGu) {
            MakePlanes();
        }
        mParents.reserve(3 * count);
        for (std::size_t i = 0; i < count; ++i) {
            mNodes.push_back({.mPosition = corners[i], .mTime = 0.0, .mPlanes = kUnknownPoint});
            mParents.push_back(i);
        }
        for (std::size_t i = 0; i < count; ++i) {
            WaveVertex vertex;
            vertex.mIncoming = (i + count - 1) % count;
            vertex.mOutgoing = i;
            vertex.mPrevious = (i + count - 1) % count;
            vertex.mNext = (i + 1) % count;
            vertex.mStartNode = i;
            vertex.mStart = corners[i];
            vertex.mTurn = TurnBetween(mLines[vertex.mIncoming], mLines[vertex.mOutgoing]);
            const std::optional<Vector> velocity = VelocityOf(vertex);
            // Edges along one line at different speeds would leave the wall between them no
            // height.
            mFailed = mFailed || !velocity || Overruns(vertex);
            vertex.mVelocity = velocity.value_or(Vector{});
            vertex.mPath = PathOf(vertex);
            mVertices.push_back(vertex);
        }
    }

    // Runs the events until the wavefront has gone. False when the run fails.
    bool Run() {
        if (mFailed) {
            return false;
        }
        const std::size_t count = mLines.size();
        for (std::size_t i = 0; i < count; ++i) {
            PushEdgeEvent(i, (i + 1) % count);
        }
        for (std::size_t i = 0; i < count; ++i) {
            if (mVertices[i].mTurn == Turn::Right) {
                PushSplitEvents(i);
            }
        }
        const std::size_t budget = kEventsPerPoint * count;
        std::size_t changes = 0;
        while (!mQueue.empty() && !mFailed) {
            const Event event = mQueue.top();
            mQueue.pop();
            if (!IsCurrent(event)) {
                continue;
            }
            mNow = event.mTime;
            const bool changed = Handle(event);
            if (changed && ++changes > budget) {
                return false;
            }
        }
        return !mFailed && std::none_of(mVertices.begin(), mVertices.end(),
                                        [](const WaveVertex& vertex) { return vertex.mAlive; });
    }

    // The skeleton the run left, at `pitch`, or nothing when a face doesn't close into one
    // cycle. CheckRoof checks the rest.
    [[nodiscard]] std::optional<StraightSkeleton> Assemble(double pitch) const {
        StraightSkeleton skeleton;
        const GridPoint& origin = mOutline.front();
        const double originEastM = GuToMetres(origin.mEast);
        const double originNorthM = GuToMetres(origin.mNorth);
        skeleton.mNodes.reserve(mNodes.size());
        for (const Node& node : mNodes) {
            // Exact for the outline's points: both terms and their sum are multiples of 1/1024
            // within ±2^20.
            skeleton.mNodes.push_back({.mEast = originEastM + node.mPosition.mEast,
                                       .mNorth = originNorthM + node.mPosition.mNorth,
                                       .mHeight = node.mTime * pitch});
        }
        for (const WaveVertex& vertex : mVertices) {
            if (vertex.mEndNode != vertex.mStartNode) {
                skeleton.mArcs.push_back({.mFrom = vertex.mStartNode, .mTo = vertex.mEndNode});
            }
        }
        skeleton.mFaces.reserve(mLines.size());
        for (std::size_t edge = 0; edge < mLines.size(); ++edge) {
            std::optional<std::vector<std::size_t>> face = TraceFace(edge);
            if (!face) {
                return std::nullopt;
            }
            skeleton.mFaces.push_back(std::move(*face));
        }
        return skeleton;
    }

private:
    // The planes of the exact tests, in grid units relative to the outline's first point: each
    // edge's moving line, and for each point the vertical plane through it across its outgoing
    // edge, along which a vertex there moves when the edges on either side lie along one line.
    // Steps lie within ±2^24 and points within ±2^23, so every plane is within the bounds.
    void MakePlanes() {
        const std::size_t count = mOutline.size();
        const GridPoint& origin = mOutline.front();
        mPlanes.reserve(3 * count);
        mPlaneOfLine.reserve(count);
        mAcrossPoint.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            const std::int64_t a = mLines[i].mStepEastGu;
            const std::int64_t b = mLines[i].mStepNorthGu;
            const std::int64_t east = mOutline[i].mEast - origin.mEast;
            const std::int64_t north = mOutline[i].mNorth - origin.mNorth;
            if (mLines[i].mSpeed == 0.0) {
                // A Vertical edge's line stays put, so it sweeps a vertical plane, in the form the
                // planes across the outline's points take too, so that each plane has one index.
                const std::optional<Plane> wall = VerticalPlane(-b, a, -b * east + a * north);
                CITY_GRAMMAR_ASSERT(wall.has_value(),
                                    "an outline edge's plane is within the bounds");
                mPlaneOfLine.push_back(wall ? IndexOf(*wall) : kNone);
                continue;
            }
            // The line moves along its left normal (-b, a), at unit speed: sqrt(l) per step.
            // Edges along one line, pointing the same way, sweep one plane, so they share it.
            mPlaneOfLine.push_back(
                IndexOf({.mA = -b, .mB = a, .mD = -b * east + a * north, .mL = a * a + b * b}));
        }
        for (std::size_t i = 0; i < count; ++i) {
            const std::int64_t a = mLines[i].mStepEastGu;
            const std::int64_t b = mLines[i].mStepNorthGu;
            const std::int64_t east = mOutline[i].mEast - origin.mEast;
            const std::int64_t north = mOutline[i].mNorth - origin.mNorth;
            const std::optional<Plane> across = VerticalPlane(a, b, a * east + b * north);
            CITY_GRAMMAR_ASSERT(across.has_value(),
                                "an outline point's plane is within the bounds");
            mAcrossPoint.push_back(across ? IndexOf(*across) : kNone);
        }
    }

    // The index of a plane, added if it is new, so that each plane has one index.
    std::size_t IndexOf(const Plane& plane) {
        for (std::size_t i = 0; i < mPlanes.size(); ++i) {
            const Plane& known = mPlanes[i];
            if (known.mA == plane.mA && known.mB == plane.mB && known.mD == plane.mD &&
                known.mL == plane.mL) {
                return i;
            }
        }
        mPlanes.push_back(plane);
        return mPlanes.size() - 1;
    }

    // The vertical plane through a node across an edge's line, along which a vertex that goes
    // straight on from the node moves, or kNone when it isn't known in whole numbers. The node's
    // own planes give vertical planes through it: one that is vertical, and two moving lines whose
    // roots have a rational ratio, sqrt(l_p) / sqrt(l_q) == u_p / u_q, give u_q * p - u_p * q, in
    // which time cancels. One across the edge is the plane; two that cross put the node at
    // fractions of a grid unit, through which the plane is had in whole numbers.
    std::size_t AcrossAt(std::size_t node, std::size_t edge) {
        const PointPlanes point = mNodes[node].mPlanes;
        if (!IsKnown(point)) {
            return kNone;
        }
        std::array<Plane, 6> verticals{};
        std::size_t count = 0;
        for (std::size_t i = 0; i < point.size(); ++i) {
            const Plane p = mPlanes[point[i]];
            if (p.mL == 0) {
                verticals[count++] = p;
                continue;
            }
            for (std::size_t j = i + 1; j < point.size(); ++j) {
                const Plane q = mPlanes[point[j]];
                if (q.mL == 0 || !RootsCommensurate(p.mL, q.mL)) {
                    continue;
                }
                const std::int64_t common = std::gcd(p.mL, q.mL);
                const std::int64_t rootP = ExactRoot(p.mL / common).value_or(0);
                const std::int64_t rootQ = ExactRoot(q.mL / common).value_or(0);
                if (const std::optional<Plane> vertical =
                        VerticalPlane(Multiply(rootQ, p.mA) - Multiply(rootP, q.mA),
                                      Multiply(rootQ, p.mB) - Multiply(rootP, q.mB),
                                      Multiply(rootQ, p.mD) - Multiply(rootP, q.mD))) {
                    verticals[count++] = *vertical;
                }
            }
        }
        const std::int64_t a = mLines[edge].mStepEastGu;
        const std::int64_t b = mLines[edge].mStepNorthGu;
        for (std::size_t k = 0; k < count; ++k) {
            if ((Multiply(verticals[k].mA, b) - Multiply(verticals[k].mB, a)).Sign() == 0) {
                return IndexOf(verticals[k]);
            }
        }
        for (std::size_t k = 0; k < count; ++k) {
            for (std::size_t m = k + 1; m < count; ++m) {
                const Plane& p = verticals[k];
                const Plane& q = verticals[m];
                // The node is at (east, north) / determinant, by Cramer's rule: the determinant is
                // within 2^49 and east and north within 2^73.
                const Int128 determinant = Multiply(p.mA, q.mB) - Multiply(q.mA, p.mB);
                if (determinant.Sign() == 0) {
                    continue;
                }
                const std::optional<std::int64_t> scale = Narrow(determinant);
                const std::optional<std::int64_t> east =
                    Narrow(Multiply(p.mD, q.mB) - Multiply(q.mD, p.mB));
                const std::optional<std::int64_t> north =
                    Narrow(Multiply(p.mA, q.mD) - Multiply(q.mA, p.mD));
                if (!scale || !east || !north) {
                    return kNone;
                }
                const std::int64_t divisor = std::gcd(std::gcd(*scale, *east), *north);
                const std::optional<Plane> across =
                    VerticalPlane(Multiply(a, *scale / divisor), Multiply(b, *scale / divisor),
                                  Multiply(a, *east / divisor) + Multiply(b, *north / divisor));
                return across ? IndexOf(*across) : kNone;
            }
        }
        return kNone;
    }

    // The index of the plane that an edge's moving line sweeps.
    [[nodiscard]] std::size_t PlaneOf(std::size_t line) const noexcept {
        return mPlaneOfLine.empty() ? line : mPlaneOfLine[line];
    }

    // How a vertex moves, or nothing when it can't, where rounding leaves its lines no crossing.
    [[nodiscard]] std::optional<Vector> VelocityOf(const WaveVertex& vertex) const noexcept {
        const MovingLine& incoming = mLines[vertex.mIncoming];
        const MovingLine& outgoing = mLines[vertex.mOutgoing];
        switch (vertex.mTurn) {
        case Turn::Straight:
            // Along its edges' normal, with them, or not at all between two Vertical edges. One
            // between a Pitched and a Vertical edge never moves: it overruns the wall at its time.
            return incoming.mSpeed != 0.0 && outgoing.mSpeed != 0.0 ? incoming.mNormal : Vector{};
        case Turn::Back:
            // Never moves: it is closed as soon as it appears.
            return Vector{};
        case Turn::Left:
        case Turn::Right:
            break;
        }
        // The velocity keeps the vertex on both lines, each moving at its own speed: along a
        // Vertical edge's line, or not at all between two.
        return Solve(incoming.mNormal, incoming.mSpeed, outgoing.mNormal, outgoing.mSpeed);
    }

    // Whether a vertex lies between a Pitched and a Vertical edge along one line: the Pitched
    // line has just reached the Vertical one, and overruns it.
    [[nodiscard]] bool Overruns(const WaveVertex& vertex) const noexcept {
        return vertex.mTurn == Turn::Straight &&
               mLines[vertex.mIncoming].mSpeed != mLines[vertex.mOutgoing].mSpeed;
    }

    // Whether the lines of the edge from vertex `start` to vertex `end`, and those on either side
    // of it, all move.
    [[nodiscard]] bool AllMove(std::size_t start, std::size_t end) const noexcept {
        return mLines[mVertices[start].mIncoming].mSpeed != 0.0 &&
               mLines[mVertices[start].mOutgoing].mSpeed != 0.0 &&
               mLines[mVertices[end].mOutgoing].mSpeed != 0.0;
    }

    // How fast the edge from vertex `start` to vertex `end` gets longer, from its ends' velocities.
    [[nodiscard]] double LengthRate(std::size_t start, std::size_t end) const noexcept {
        const Vector& direction = mLines[mVertices[start].mOutgoing].mDirection;
        return Dot(direction, Minus(mVertices[end].mVelocity, mVertices[start].mVelocity));
    }

    // Whether the edge from vertex `start` to vertex `end` gets shorter: exactly from the turns
    // where all its lines move, and from its ends' velocities otherwise.
    [[nodiscard]] bool EdgeShrinks(std::size_t start, std::size_t end) const noexcept {
        const WaveVertex& first = mVertices[start];
        const WaveVertex& last = mVertices[end];
        if (AllMove(start, end)) {
            return Shrinks(first.mTurn, last.mTurn, mLines[first.mIncoming],
                           mLines[last.mOutgoing]);
        }
        return LengthRate(start, end) < 0.0;
    }

    // Whether the edge from vertex `start` to vertex `end` gets longer, in the same way.
    [[nodiscard]] bool EdgeGrows(std::size_t start, std::size_t end) const noexcept {
        const WaveVertex& first = mVertices[start];
        const WaveVertex& last = mVertices[end];
        if (AllMove(start, end)) {
            return Grows(first.mTurn, last.mTurn, mLines[first.mIncoming], mLines[last.mOutgoing]);
        }
        return LengthRate(start, end) > 0.0;
    }

    // The planes whose line a vertex moves along: its two edges' moving lines, or where they lie
    // along one line, that line and the vertical plane across it where it started, when that is
    // known.
    [[nodiscard]] PathPlanes PathOf(const WaveVertex& vertex) {
        if (vertex.mTurn != Turn::Straight) {
            return {PlaneOf(vertex.mIncoming), PlaneOf(vertex.mOutgoing)};
        }
        if (mPlanes.empty()) {
            return {kNone, kNone};
        }
        const std::size_t across = vertex.mStartNode < mLines.size()
                                       ? mAcrossPoint[vertex.mStartNode]
                                       : AcrossAt(vertex.mStartNode, vertex.mIncoming);
        if (across == kNone) {
            return {kNone, kNone};
        }
        return {PlaneOf(vertex.mIncoming), across};
    }

    // The three distinct planes of a path and another plane, or of two paths, or kUnknownPoint
    // when there aren't exactly three or one isn't known.
    [[nodiscard]] static PointPlanes PointOf(std::initializer_list<std::size_t> planes) noexcept {
        PointPlanes point = kUnknownPoint;
        std::size_t count = 0;
        for (const std::size_t plane : planes) {
            if (plane == kNone) {
                return kUnknownPoint;
            }
            if (std::find(point.begin(), point.begin() + static_cast<std::ptrdiff_t>(count),
                          plane) != point.begin() + static_cast<std::ptrdiff_t>(count)) {
                continue;
            }
            if (count == point.size()) {
                return kUnknownPoint;
            }
            point[count++] = plane;
        }
        return count == point.size() ? point : kUnknownPoint;
    }

    [[nodiscard]] bool IsKnown(const PointPlanes& point) const noexcept {
        return !mPlanes.empty() && point[0] != kNone;
    }

    // Whether each of `planes` passes through the point where `point`'s three planes meet, or
    // nothing when they aren't all known or `point`'s planes don't meet in one point.
    [[nodiscard]] std::optional<bool> PassThrough(const PointPlanes& point,
                                                  std::initializer_list<std::size_t> planes) const {
        if (!IsKnown(point) || std::find(planes.begin(), planes.end(), kNone) != planes.end()) {
            return std::nullopt;
        }
        const Plane& p0 = mPlanes[point[0]];
        const Plane& p1 = mPlanes[point[1]];
        const Plane& p2 = mPlanes[point[2]];
        if (!Independent(p0, p1, p2)) {
            return std::nullopt;
        }
        for (const std::size_t plane : planes) {
            if (std::find(point.begin(), point.end(), plane) == point.end() &&
                !Concurrent(p0, p1, p2, mPlanes[plane])) {
                return false;
            }
        }
        return true;
    }

    // Whether two points given as planes are the same point, or nothing when that isn't known.
    [[nodiscard]] std::optional<bool> SamePoint(const PointPlanes& a, const PointPlanes& b) const {
        if (!IsKnown(b)) {
            return std::nullopt;
        }
        return PassThrough(a, {b[0], b[1], b[2]});
    }

    // Whether a vertex passes through the point where `point`'s planes meet: exactly where its
    // path is known as planes, and where it isn't, when that point is the node it started from.
    // Nothing when that isn't known.
    [[nodiscard]] std::optional<bool> VertexAt(const PointPlanes& point, std::size_t index) const {
        const WaveVertex& vertex = mVertices[index];
        if (vertex.mPath[0] != kNone) {
            return PassThrough(point, {vertex.mPath[0], vertex.mPath[1]});
        }
        if (SamePoint(point, mNodes[vertex.mStartNode].mPlanes) == true) {
            return true;
        }
        return std::nullopt;
    }

    // Where a vertex is when it meets two planes, as three planes: its path and those planes, or
    // where its path isn't known, the node it started from when both planes pass through it.
    [[nodiscard]] PointPlanes WhereMeets(std::size_t index, std::size_t plane0,
                                         std::size_t plane1) const {
        const WaveVertex& vertex = mVertices[index];
        if (vertex.mPath[0] != kNone) {
            return PointOf({vertex.mPath[0], vertex.mPath[1], plane0, plane1});
        }
        const PointPlanes& start = mNodes[vertex.mStartNode].mPlanes;
        return PassThrough(start, {plane0, plane1}) == true ? start : kUnknownPoint;
    }

    // Whether a vertex is at `point` now, where `at` is where `double` puts it: certainly not
    // when they are further apart than rounding can explain, and otherwise exactly, or nothing
    // when that isn't known.
    [[nodiscard]] std::optional<bool> IsAt(const PointPlanes& point, const Vector& eventPoint,
                                           std::size_t index, const Vector& at) const {
        if (!IsNear(eventPoint, at)) {
            return false;
        }
        return VertexAt(point, index);
    }

    [[nodiscard]] bool IsNear(const Vector& a, const Vector& b) const noexcept {
        return std::fabs(a.mEast - b.mEast) <= mNearM && std::fabs(a.mNorth - b.mNorth) <= mNearM;
    }

    [[nodiscard]] Vector PositionAt(std::size_t index, double time) const noexcept {
        const WaveVertex& vertex = mVertices[index];
        const double elapsed = time - vertex.mStartTime;
        return {.mEast = vertex.mStart.mEast + vertex.mVelocity.mEast * elapsed,
                .mNorth = vertex.mStart.mNorth + vertex.mVelocity.mNorth * elapsed};
    }

    void Push(EventKind kind, double time, std::size_t vertex, std::size_t other,
              const Vector& point, const PointPlanes& planes) {
        if (!std::isfinite(time)) {
            return;
        }
        // An event computed a rounding error before now happens now, so time never runs back.
        mQueue.push({.mTime = std::max(time, mNow),
                     .mId = mNextEventId++,
                     .mKind = kind,
                     .mVertex = vertex,
                     .mOther = other,
                     .mPoint = point,
                     .mPlanes = planes});
    }

    // Queues the collapse of the edge from vertex `start` to vertex `end`, if it shrinks, or now
    // if it has no length and doesn't grow. The edge's vertices meet where the edge's line meets
    // the line before it and the line after it. A vertex that goes straight on keeps to the
    // perpendicular through its start instead.
    void PushEdgeEvent(std::size_t start, std::size_t end) {
        const WaveVertex& first = mVertices[start];
        const WaveVertex& last = mVertices[end];
        const MovingLine& line = mLines[first.mOutgoing];
        if (first.mIncoming == last.mOutgoing) {
            return;
        }
        // An edge that has no length now collapses now, unless it gets longer. One whose lines
        // before and after are parallel keeps its length, so it would never collapse otherwise:
        // the edge of a notch whose other edges collapsed with it.
        if (const std::optional<std::size_t> node = SharedStart(start, end)) {
            if (!EdgeGrows(start, end)) {
                Push(EventKind::Edge, mNow, start, end, mNodes[*node].mPosition,
                     mNodes[*node].mPlanes);
            }
            return;
        }
        if (!EdgeShrinks(start, end)) {
            return;
        }
        const Condition atStart = first.mTurn == Turn::Straight ? Across(line, first.mStart)
                                                                : OnLine(mLines[first.mIncoming]);
        const Condition atEnd = last.mTurn == Turn::Straight ? Across(line, last.mStart)
                                                             : OnLine(mLines[last.mOutgoing]);
        if (const std::optional<Meeting> meeting = Meet(OnLine(line), atStart, atEnd)) {
            Push(EventKind::Edge, meeting->mTime, start, end, meeting->mPoint,
                 EdgeEventPlanes(start, end));
        }
    }

    // The node where both ends of an edge are now, when one started there now and the other is
    // there exactly, or nothing.
    [[nodiscard]] std::optional<std::size_t> SharedStart(std::size_t start, std::size_t end) const {
        for (const auto& [here, other] : {std::pair{start, end}, std::pair{end, start}}) {
            const WaveVertex& vertex = mVertices[here];
            if (vertex.mStartTime != mNow) {
                continue;
            }
            const Node& node = mNodes[vertex.mStartNode];
            if (IsNear(node.mPosition, PositionAt(other, mNow)) &&
                VertexAt(node.mPlanes, other) == true) {
                return vertex.mStartNode;
            }
        }
        return std::nullopt;
    }

    // Where the edge from `start` to `end` collapses, as planes: where their paths meet, or
    // where one's path isn't known, the node it started from when the other is there too, so
    // that the edge has no length.
    [[nodiscard]] PointPlanes EdgeEventPlanes(std::size_t start, std::size_t end) const {
        const WaveVertex& first = mVertices[start];
        const WaveVertex& last = mVertices[end];
        if (first.mPath[0] != kNone && last.mPath[0] != kNone) {
            return PointOf({first.mPath[0], first.mPath[1], last.mPath[0], last.mPath[1]});
        }
        for (const auto& [unknown, other] : {std::pair{start, end}, std::pair{end, start}}) {
            const PointPlanes& from = mNodes[mVertices[unknown].mStartNode].mPlanes;
            if (mVertices[unknown].mPath[0] == kNone && IsKnown(from) &&
                VertexAt(from, other) == true) {
                return from;
            }
        }
        return kUnknownPoint;
    }

    // Queues where the reflex vertex `reflex` reaches the line of each other edge in its loop:
    // where that line, as it has moved, meets the vertex's own two. Whether it reaches the edge
    // itself there is checked when the event comes.
    void PushSplitEvents(std::size_t reflex) {
        const WaveVertex& vertex = mVertices[reflex];
        const MovingLine& incoming = mLines[vertex.mIncoming];
        const MovingLine& outgoing = mLines[vertex.mOutgoing];
        std::vector<std::size_t> edges;
        std::size_t steps = 0;
        for (std::size_t other = vertex.mNext; other != reflex && steps < mVertices.size();
             other = mVertices[other].mNext, ++steps) {
            const std::size_t edge = mVertices[other].mOutgoing;
            if (edge != vertex.mIncoming && edge != vertex.mOutgoing &&
                std::find(edges.begin(), edges.end(), edge) == edges.end()) {
                edges.push_back(edge);
            }
        }
        for (const std::size_t edge : edges) {
            const MovingLine& line = mLines[edge];
            // A line that points the same way as one of the vertex's own keeps its distance from
            // it, so the vertex never reaches it.
            if (TurnBetween(incoming, line) == Turn::Straight ||
                TurnBetween(outgoing, line) == Turn::Straight) {
                continue;
            }
            const std::optional<Meeting> meeting =
                Meet(OnLine(line), OnLine(incoming), OnLine(outgoing));
            if (!meeting) {
                continue;
            }
            // Only ahead of the vertex, and only reached from the inner side of the line.
            const double startDistance =
                Dot(line.mNormal, vertex.mStart) - line.mOffset - line.mSpeed * vertex.mStartTime;
            if (meeting->mTime >= vertex.mStartTime && startDistance >= 0.0) {
                Push(EventKind::Split, meeting->mTime, reflex, edge, meeting->mPoint,
                     PointOf({vertex.mPath[0], vertex.mPath[1], PlaneOf(edge)}));
            }
        }
    }

    // Queues what a new vertex can do: collapse either of its edges and, if it is reflex, split
    // another edge.
    void PushEvents(std::size_t index) {
        PushEdgeEvent(mVertices[index].mPrevious, index);
        PushEdgeEvent(index, mVertices[index].mNext);
        if (mVertices[index].mTurn == Turn::Right) {
            PushSplitEvents(index);
        }
    }

    // Whether an event still applies: its vertices are alive and, for an edge event, still
    // neighbours. Events are never removed from the queue, only skipped.
    [[nodiscard]] bool IsCurrent(const Event& event) const noexcept {
        const WaveVertex& vertex = mVertices[event.mVertex];
        if (!vertex.mAlive) {
            return false;
        }
        if (event.mKind != EventKind::Edge) {
            return true;
        }
        return mVertices[event.mOther].mAlive && vertex.mNext == event.mOther;
    }

    // Runs an event. False when it changed nothing.
    bool Handle(const Event& event) {
        switch (event.mKind) {
        case EventKind::Edge:
            return HandleEdgeEvent(event);
        case EventKind::Split:
            return HandleSplitEvent(event);
        case EventKind::Overrun:
            return HandleOverrun(event);
        }
        return false;
    }

    // The node where `vertices` stop now, at `point`, where `planes` meet: a node that an event
    // already made at that time and place, so that events there share it, or else a new one.
    // Whether an earlier node is at that time and place is decided exactly where both are known
    // as planes, and by equal coordinates and times otherwise. A node isn't shared where the
    // arcs to it would close a cycle, which only rounding could ask for.
    std::size_t NodeAt(const Vector& point, const PointPlanes& planes,
                       std::initializer_list<std::size_t> vertices) {
        // Nodes are made in the order of time, so the search stops at the first that is too old.
        for (std::size_t node = mNodes.size(); node-- > mLines.size();) {
            const Node& candidate = mNodes[node];
            if (candidate.mTime < mNow - mNearM) {
                break;
            }
            if (!IsNear(candidate.mPosition, point)) {
                continue;
            }
            const bool same =
                SamePoint(planes, candidate.mPlanes)
                    .value_or(candidate.mPosition == point && candidate.mTime == mNow);
            if (same && !ClosesCycle(node, vertices)) {
                return node;
            }
        }
        mNodes.push_back({.mPosition = point, .mTime = mNow, .mPlanes = planes});
        mParents.push_back(mNodes.size() - 1);
        return mNodes.size() - 1;
    }

    // The root of a node's tree among the arcs so far.
    std::size_t RootOf(std::size_t node) noexcept {
        while (mParents[node] != node) {
            mParents[node] = mParents[mParents[node]];
            node = mParents[node];
        }
        return node;
    }

    // Whether arcs from where `vertices` started to `node` would close a cycle with the arcs so
    // far.
    bool ClosesCycle(std::size_t node, std::initializer_list<std::size_t> vertices) noexcept {
        const std::size_t root = RootOf(node);
        return std::any_of(vertices.begin(), vertices.end(), [&](std::size_t index) {
            const std::size_t start = mVertices[index].mStartNode;
            return start != node && RootOf(start) == root;
        });
    }

    void Stop(std::size_t index, std::size_t node) noexcept {
        WaveVertex& vertex = mVertices[index];
        vertex.mEndNode = node;
        vertex.mAlive = false;
        if (vertex.mStartNode != node) {
            mParents[RootOf(vertex.mStartNode)] = RootOf(node);
        }
    }

    // Adds a vertex that starts now at `node`, between `previous` and `next` in their loop.
    std::size_t AddVertex(std::size_t incoming, std::size_t outgoing, std::size_t node,
                          std::size_t previous, std::size_t next) {
        WaveVertex vertex;
        vertex.mIncoming = incoming;
        vertex.mOutgoing = outgoing;
        vertex.mPrevious = previous;
        vertex.mNext = next;
        vertex.mStartNode = node;
        vertex.mStartTime = mNow;
        vertex.mStart = mNodes[node].mPosition;
        vertex.mTurn = TurnBetween(mLines[incoming], mLines[outgoing]);
        const std::optional<Vector> velocity = VelocityOf(vertex);
        mFailed = mFailed || !velocity;
        vertex.mVelocity = velocity.value_or(Vector{});
        vertex.mPath = PathOf(vertex);
        const std::size_t index = mVertices.size();
        mVertices.push_back(vertex);
        mVertices[previous].mNext = index;
        mVertices[next].mPrevious = index;
        return index;
    }

    bool HandleEdgeEvent(const Event& event) {
        const std::size_t start = event.mVertex;
        const std::size_t end = event.mOther;
        const std::size_t previous = mVertices[start].mPrevious;
        const std::size_t next = mVertices[end].mNext;
        if (next == previous) {
            // The loop is a triangle, and it collapses to the point.
            const std::size_t node = NodeAt(event.mPoint, event.mPlanes, {start, end, next});
            Stop(start, node);
            Stop(end, node);
            Stop(next, node);
            return true;
        }
        const std::size_t node = NodeAt(event.mPoint, event.mPlanes, {start, end});
        Stop(start, node);
        Stop(end, node);
        const std::size_t joined =
            AddVertex(mVertices[start].mIncoming, mVertices[end].mOutgoing, node, previous, next);
        Settle({joined});
        return true;
    }

    // Finds the piece of the event's edge that the reflex vertex reaches, in its own loop. A piece
    // next to one of its neighbours is left out: reaching it would mean the edge between them had
    // collapsed, which is an edge event. Whether it reaches one end of a piece exactly, a vertex
    // event, is decided before which piece it lies on, so rounding can't put it just outside.
    bool HandleSplitEvent(const Event& event) {
        const std::size_t reflex = event.mVertex;
        const WaveVertex& vertex = mVertices[reflex];
        const MovingLine& line = mLines[event.mOther];
        const double along = Dot(line.mDirection, event.mPoint);
        std::size_t steps = 0;
        for (std::size_t start = vertex.mNext; start != reflex && steps < mVertices.size();
             start = mVertices[start].mNext, ++steps) {
            const std::size_t end = mVertices[start].mNext;
            if (mVertices[start].mOutgoing != event.mOther || start == vertex.mNext ||
                end == vertex.mPrevious) {
                continue;
            }
            const Vector startAt = PositionAt(start, mNow);
            const Vector endAt = PositionAt(end, mNow);
            const std::optional<bool> atStart = IsAt(event.mPlanes, event.mPoint, start, startAt);
            const std::optional<bool> atEnd = IsAt(event.mPlanes, event.mPoint, end, endAt);
            if (atStart == true || atEnd == true) {
                MeetVertex(reflex, atStart == true ? start : end, event);
                return true;
            }
            const double startAlong = Dot(line.mDirection, startAt);
            const double endAlong = Dot(line.mDirection, endAt);
            if (along < startAlong || along > endAlong) {
                continue;
            }
            // Where exactness isn't known, equal coordinates make a vertex event.
            if (!atStart.has_value() && along == startAlong) {
                MeetVertex(reflex, start, event);
            } else if (!atEnd.has_value() && along == endAlong) {
                MeetVertex(reflex, end, event);
            } else {
                SplitEdge(reflex, start, end, event);
            }
            return true;
        }
        return false;
    }

    // The reflex vertex reaches the edge from `start` to `end` inside it: the edge is cut in two,
    // and the loop with it.
    void SplitEdge(std::size_t reflex, std::size_t start, std::size_t end, const Event& event) {
        const WaveVertex vertex = mVertices[reflex];
        const std::size_t node = NodeAt(event.mPoint, event.mPlanes, {reflex});
        Stop(reflex, node);
        const std::size_t right =
            AddVertex(event.mOther, vertex.mOutgoing, node, start, vertex.mNext);
        const std::size_t left =
            AddVertex(vertex.mIncoming, event.mOther, node, vertex.mPrevious, end);
        Settle({right, left});
    }

    // The reflex vertex reaches another vertex exactly: each one's incoming edge is joined to
    // the other's outgoing edge, which cuts the loop in two.
    void MeetVertex(std::size_t reflex, std::size_t other, const Event& event) {
        const WaveVertex vertex = mVertices[reflex];
        const WaveVertex met = mVertices[other];
        const std::size_t node = NodeAt(event.mPoint, event.mPlanes, {reflex, other});
        Stop(reflex, node);
        Stop(other, node);
        const std::size_t right =
            AddVertex(met.mIncoming, vertex.mOutgoing, node, met.mPrevious, vertex.mNext);
        const std::size_t left =
            AddVertex(vertex.mIncoming, met.mOutgoing, node, vertex.mPrevious, met.mNext);
        Settle({right, left});
    }

    // A Pitched line has reached the Vertical one along it, and goes on past it. The wall's piece
    // of the wavefront ends at the neighbour on its side: the vertex runs along the piece to
    // there, which closes the wall's top. Where the roof's piece has no length now, the roof's
    // line has gone here instead, and its piece is closed.
    bool HandleOverrun(const Event& event) {
        const std::size_t index = event.mVertex;
        const WaveVertex& vertex = mVertices[index];
        const bool wallBefore = mLines[vertex.mIncoming].mSpeed == 0.0;
        const bool roofGone = wallBefore ? SharedStart(index, vertex.mNext).has_value()
                                         : SharedStart(vertex.mPrevious, index).has_value();
        Settle({RunTo(index, wallBefore != roofGone)});
        return true;
    }

    // Closes what new vertices leave closed, then queues the events of those that stay: a loop
    // of two vertices has no area and collapses, and a vertex between antiparallel edges closes
    // its sliver, which may leave another such vertex. A vertex where a Pitched line reaches a
    // Vertical one queues its overrun.
    void Settle(std::initializer_list<std::size_t> vertices) {
        std::vector<std::size_t> pending(vertices);
        while (!pending.empty()) {
            const std::size_t index = pending.back();
            pending.pop_back();
            if (!mVertices[index].mAlive) {
                continue;
            }
            const std::size_t next = mVertices[index].mNext;
            if (next == index) {
                Stop(index, mVertices[index].mStartNode);
            } else if (mVertices[next].mNext == index) {
                CollapsePair(index, next);
            } else if (mVertices[index].mTurn == Turn::Back) {
                if (const std::optional<std::size_t> joined = CloseSliver(index)) {
                    pending.push_back(*joined);
                }
            } else if (Overruns(mVertices[index])) {
                Push(EventKind::Overrun, mNow, index, index, mVertices[index].mStart,
                     kUnknownPoint);
            } else {
                PushEvents(index);
            }
        }
    }

    // A loop of two vertices: both stop where the newer one is, which is where it started. When
    // their edges are antiparallel, the loop is a segment, and the newer vertex runs along it to
    // the older one.
    void CollapsePair(std::size_t first, std::size_t second) {
        const auto isNewer = [this](std::size_t a, std::size_t b) {
            if (mVertices[a].mStartTime != mVertices[b].mStartTime) {
                return mVertices[a].mStartTime > mVertices[b].mStartTime;
            }
            return a > b;
        };
        const std::size_t newer = isNewer(first, second) ? first : second;
        const std::size_t older = newer == first ? second : first;
        const std::size_t ending = mVertices[newer].mTurn == Turn::Back ? older : newer;
        // A vertex that started now is still at its start node.
        const PointPlanes planes = mVertices[ending].mStartTime == mNow
                                       ? mNodes[mVertices[ending].mStartNode].mPlanes
                                       : kUnknownPoint;
        const std::size_t node = NodeAt(PositionAt(ending, mNow), planes, {newer, older});
        Stop(newer, node);
        Stop(older, node);
    }

    // Closes the sliver at a vertex between antiparallel edges: the vertex runs along their shared
    // line to the nearer neighbour, which stops there with it, and the edge between them is gone.
    // A neighbour exactly as near stops there too. Returns the vertex that joins what is left,
    // or nothing when the loop has gone.
    std::optional<std::size_t> CloseSliver(std::size_t sliver) {
        const WaveVertex vertex = mVertices[sliver];
        const WaveVertex before = mVertices[vertex.mPrevious];
        const WaveVertex after = mVertices[vertex.mNext];
        const Vector beforeAt = PositionAt(vertex.mPrevious, mNow);
        const Vector afterAt = PositionAt(vertex.mNext, mNow);
        // Each neighbour is where its path meets the sliver's two lines, which meet only now.
        const std::size_t incoming = PlaneOf(vertex.mIncoming);
        const std::size_t outgoing = PlaneOf(vertex.mOutgoing);
        const PointPlanes beforePlanes = WhereMeets(vertex.mPrevious, incoming, outgoing);
        const PointPlanes afterPlanes = WhereMeets(vertex.mNext, incoming, outgoing);
        // Along the incoming edge's direction, both neighbours lie behind the sliver's vertex,
        // and the nearer one lies further along.
        const Vector& direction = mLines[vertex.mIncoming].mDirection;
        const double beforeAlong = Dot(direction, beforeAt);
        const double afterAlong = Dot(direction, afterAt);
        const bool together =
            IsNear(beforeAt, afterAt) &&
            SamePoint(beforePlanes, afterPlanes).value_or(beforeAlong == afterAlong);
        if (together) {
            const std::size_t node =
                NodeAt(beforeAt, beforePlanes, {sliver, vertex.mPrevious, vertex.mNext});
            Stop(sliver, node);
            Stop(vertex.mPrevious, node);
            Stop(vertex.mNext, node);
            if (before.mPrevious == vertex.mNext) {
                return std::nullopt;
            }
            return AddVertex(before.mIncoming, after.mOutgoing, node, before.mPrevious,
                             after.mNext);
        }
        return RunTo(sliver, beforeAlong >= afterAlong);
    }

    // Runs a vertex along its line, now, to its previous neighbour or to its next one, which
    // stops there with it, and returns the vertex that joins the edges on either side of them.
    // The neighbour is where its path meets the vertex's two lines, which meet only now.
    std::size_t RunTo(std::size_t index, bool toPrevious) {
        const WaveVertex vertex = mVertices[index];
        const std::size_t other = toPrevious ? vertex.mPrevious : vertex.mNext;
        const WaveVertex met = mVertices[other];
        const PointPlanes planes =
            WhereMeets(other, PlaneOf(vertex.mIncoming), PlaneOf(vertex.mOutgoing));
        const std::size_t node = NodeAt(PositionAt(other, mNow), planes, {index, other});
        Stop(index, node);
        Stop(other, node);
        if (toPrevious) {
            return AddVertex(met.mIncoming, vertex.mOutgoing, node, met.mPrevious, vertex.mNext);
        }
        return AddVertex(vertex.mIncoming, met.mOutgoing, node, vertex.mPrevious, met.mNext);
    }

    // The face above an outline edge, as one cycle counter-clockwise from the edge's start: the
    // edge itself, then each arc of a vertex at the end of one of the edge's pieces, upwards, and
    // each arc of a vertex at the start of one, downwards. Nothing when the sides don't make
    // exactly one cycle with one way on from each node.
    [[nodiscard]] std::optional<std::vector<std::size_t>> TraceFace(std::size_t edge) const {
        const std::size_t first = edge;
        std::vector<std::pair<std::size_t, std::size_t>> sides{{first, (edge + 1) % mLines.size()}};
        for (const WaveVertex& vertex : mVertices) {
            if (vertex.mEndNode == vertex.mStartNode) {
                continue;
            }
            if (vertex.mIncoming == edge) {
                sides.emplace_back(vertex.mStartNode, vertex.mEndNode);
            }
            if (vertex.mOutgoing == edge) {
                sides.emplace_back(vertex.mEndNode, vertex.mStartNode);
            }
        }
        std::vector<std::size_t> face{first};
        std::vector<bool> used(sides.size(), false);
        std::size_t at = first;
        for (std::size_t step = 0; step < sides.size(); ++step) {
            std::size_t way = kNone;
            for (std::size_t side = 0; side < sides.size(); ++side) {
                if (sides[side].first == at) {
                    if (way != kNone) {
                        return std::nullopt;
                    }
                    way = side;
                }
            }
            if (way == kNone || used[way]) {
                return std::nullopt;
            }
            used[way] = true;
            at = sides[way].second;
            if (at == first) {
                break;
            }
            face.push_back(at);
        }
        if (at != first || std::find(used.begin(), used.end(), false) != used.end()) {
            return std::nullopt;
        }
        return face;
    }

    const Ring& mOutline;
    std::vector<MovingLine> mLines;
    // The planes of the exact tests, or none where the outline reaches beyond kExactReachGu.
    std::vector<Plane> mPlanes;
    // The index of the plane that each edge's moving line sweeps.
    std::vector<std::size_t> mPlaneOfLine;
    // The index of the vertical plane through each outline point across its outgoing edge.
    std::vector<std::size_t> mAcrossPoint;
    std::vector<Node> mNodes;
    // Each node's parent in a union-find of the arcs so far, so no shared node closes a cycle.
    std::vector<std::size_t> mParents;
    std::vector<WaveVertex> mVertices;
    std::priority_queue<Event, std::vector<Event>, ComesAfter> mQueue;
    std::uint64_t mNextEventId = 0;
    double mNow = 0.0;
    // How near, in metres, two nodes must be for the exact test to ask whether they are one.
    double mNearM = 0.0;
    bool mFailed = false;
};

} // namespace

std::optional<StraightSkeleton> MakeStraightSkeleton(const Ring& outline, double pitch,
                                                     std::span<const EdgeSpeed> speeds) {
    CITY_GRAMMAR_ASSERT(std::isfinite(pitch) && pitch > 0.0,
                        "MakeStraightSkeleton takes a finite pitch greater than zero");
    CITY_GRAMMAR_ASSERT(speeds.size() == outline.size(),
                        "MakeStraightSkeleton takes a speed per edge");
    if (speeds.size() != outline.size() || !IsUsableOutline(outline) ||
        std::none_of(speeds.begin(), speeds.end(),
                     [](EdgeSpeed speed) { return speed == EdgeSpeed::Pitched; })) {
        return std::nullopt;
    }
    Wavefront wavefront(outline, speeds);
    if (!wavefront.Run()) {
        return std::nullopt;
    }
    std::optional<StraightSkeleton> skeleton = wavefront.Assemble(pitch);
    if (!skeleton || CheckRoof(outline, speeds, pitch, *skeleton) != RoofFault::None) {
        return std::nullopt;
    }
    return skeleton;
}

std::optional<StraightSkeleton> MakeStraightSkeleton(const Ring& outline, double pitch) {
    std::array<EdgeSpeed, kMaxOutlinePoints> pitched{};
    pitched.fill(EdgeSpeed::Pitched);
    if (outline.size() > pitched.size()) {
        return std::nullopt;
    }
    return MakeStraightSkeleton(outline, pitch, std::span(pitched).first(outline.size()));
}

} // namespace CityGrammar::Detail
