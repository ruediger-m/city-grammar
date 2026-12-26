#include "Roofs/RoofCheck.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/StraightSkeleton.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numeric>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

// The roof's nodes carry rounding, so the check compares them within tolerances: far above the
// rounding of `double` on a building, far below anything it would show. Every comparison is
// written so that a value that isn't finite fails it.

namespace CityGrammar::Detail {

namespace {

// Heights and distances from a face's plane are compared within this times the outline's extent.
constexpr double kPlaneRelative = 1e-10;

// Nodes nearer than this times the outline's extent are taken as one when a face is checked
// simple: events that nearly coincide, as on outlines turned and rounded to the grid, leave arcs
// only about 1e-14 of the extent long, whose ends rounding may put in any order.
constexpr double kTouchRelative = 1e-12;

// Positions are kept relative to the outline's first point while the skeleton runs, and moved
// out to where the outline stands at the end, which rounds them by half a unit in the last place of
// their distance from the Settlement's origin. The tolerances grow by 16 such units, 2^-48 of that
// distance.
constexpr double kRoundingRelative = 0x1p-48;

// What the check compares within, in metres, or square metres for twice an area.
struct Tolerances {
    // Heights, and distances from a vertical face's plane.
    double mPlaneM = 0.0;
    // Nodes nearer than this in a face's plane are taken as one.
    double mTouchM = 0.0;
    // Twice the outline's area, against the sloping faces' areas.
    double mTwiceAreaSquareM = 0.0;
};

// A point in a face's own plane, in metres: east and north for a sloping face, which lies over
// the ground as a simple polygon, or along its edge and up for a vertical one.
struct FacePoint {
    double mX = 0.0;
    double mY = 0.0;
};

double Cross(const FacePoint& origin, const FacePoint& a, const FacePoint& b) noexcept {
    return (a.mX - origin.mX) * (b.mY - origin.mY) - (a.mY - origin.mY) * (b.mX - origin.mX);
}

// Whether the arcs join every node into one tree.
bool IsTree(const StraightSkeleton& skeleton) {
    const std::size_t count = skeleton.mNodes.size();
    if (skeleton.mArcs.size() + 1 != count) {
        return false;
    }
    std::vector<std::size_t> parent(count);
    std::iota(parent.begin(), parent.end(), std::size_t{0});
    const auto root = [&parent](std::size_t node) {
        while (parent[node] != node) {
            parent[node] = parent[parent[node]];
            node = parent[node];
        }
        return node;
    };
    for (const SkeletonArc& arc : skeleton.mArcs) {
        if (arc.mFrom >= count || arc.mTo >= count) {
            return false;
        }
        const std::size_t from = root(arc.mFrom);
        const std::size_t to = root(arc.mTo);
        if (from == to) {
            return false;
        }
        parent[from] = to;
    }
    return true;
}

// The outline's geometry, in metres relative to its first point, where the numbers stay small.
class OutlineGeometry {
public:
    OutlineGeometry(const Ring& outline, std::span<const EdgeSpeed> speeds, double pitch)
        : mOutline(outline), mSpeeds(speeds), mPitch(pitch),
          mOriginEastM(GuToMetres(outline.front().mEast)),
          mOriginNorthM(GuToMetres(outline.front().mNorth)) {
        double extentM = 1.0;
        for (const GridPoint& point : outline) {
            mPoints.push_back(Local(point));
            extentM =
                std::max({extentM, std::fabs(mPoints.back().mX), std::fabs(mPoints.back().mY)});
        }
        const double distanceM = std::max(std::fabs(mOriginEastM), std::fabs(mOriginNorthM));
        const double roundingM = kRoundingRelative * (distanceM + extentM);
        const double steepness = std::max(1.0, pitch);
        mTolerances.mPlaneM = (kPlaneRelative * extentM + roundingM) * steepness;
        mTolerances.mTouchM = kTouchRelative * extentM + roundingM;
        mTolerances.mTwiceAreaSquareM = kPlaneRelative * TwiceArea(mPoints) +
                                        roundingM * extentM * static_cast<double>(outline.size());
    }

    [[nodiscard]] const Tolerances& Within() const noexcept { return mTolerances; }

    // A node's place in plan, relative to the outline's first point.
    [[nodiscard]] FacePoint Plan(const SkeletonNode& node) const noexcept {
        return {.mX = node.mEast - mOriginEastM, .mY = node.mNorth - mOriginNorthM};
    }

    // Whether a node is outline point i, exactly, at height zero.
    [[nodiscard]] bool IsPoint(const SkeletonNode& node, std::size_t i) const noexcept {
        return node.mEast == GuToMetres(mOutline[i].mEast) &&
               node.mNorth == GuToMetres(mOutline[i].mNorth) && node.mHeight == 0.0;
    }

    // Whether a node lies in the plane of edge i's face: at the pitch times its distance from
    // the edge's line for a Pitched edge, and on that line for a Vertical one.
    [[nodiscard]] bool InPlane(std::size_t edge, const SkeletonNode& node) const noexcept {
        const double distanceM = DistanceFromEdge(edge, Plan(node));
        const double offM =
            mSpeeds[edge] == EdgeSpeed::Vertical ? distanceM : node.mHeight - mPitch * distanceM;
        return std::fabs(offM) <= mTolerances.mPlaneM;
    }

    // A node in the plane of edge i's face: in plan for a Pitched edge, and for a Vertical one,
    // along the edge from its start and up.
    [[nodiscard]] FacePoint InFace(std::size_t edge, const SkeletonNode& node) const noexcept {
        const FacePoint plan = Plan(node);
        if (mSpeeds[edge] == EdgeSpeed::Pitched) {
            return plan;
        }
        const FacePoint& from = mPoints[edge];
        const FacePoint& to = mPoints[(edge + 1) % mPoints.size()];
        const double eastM = to.mX - from.mX;
        const double northM = to.mY - from.mY;
        const double lengthM = std::sqrt(eastM * eastM + northM * northM);
        return {.mX = (eastM * (plan.mX - from.mX) + northM * (plan.mY - from.mY)) / lengthM,
                .mY = node.mHeight};
    }

    // How near two points in edge i's face must be to be taken as one: heights carry the
    // pitch's share of rounding.
    [[nodiscard]] double TouchIn(std::size_t edge) const noexcept {
        return mSpeeds[edge] == EdgeSpeed::Vertical ? mTolerances.mTouchM * std::max(1.0, mPitch)
                                                    : mTolerances.mTouchM;
    }

    [[nodiscard]] double TwiceOutlineArea() const { return TwiceArea(mPoints); }

    // Twice the signed area of a polygon, about its first point so its products stay small.
    static double TwiceArea(const std::vector<FacePoint>& polygon) noexcept {
        double sum = 0.0;
        for (std::size_t i = 1; i + 1 < polygon.size(); ++i) {
            sum += Cross(polygon.front(), polygon[i], polygon[i + 1]);
        }
        return sum;
    }

private:
    [[nodiscard]] FacePoint Local(const GridPoint& point) const noexcept {
        return {.mX = GuToMetres(point.mEast - mOutline.front().mEast),
                .mY = GuToMetres(point.mNorth - mOutline.front().mNorth)};
    }

    // The signed distance from a point to edge i's line, positive on its left, inside the outline.
    [[nodiscard]] double DistanceFromEdge(std::size_t edge, const FacePoint& at) const noexcept {
        const FacePoint& from = mPoints[edge];
        const FacePoint& to = mPoints[(edge + 1) % mPoints.size()];
        const double eastM = to.mX - from.mX;
        const double northM = to.mY - from.mY;
        return Cross(from, to, at) / std::sqrt(eastM * eastM + northM * northM);
    }

    const Ring& mOutline;
    std::span<const EdgeSpeed> mSpeeds;
    double mPitch;
    double mOriginEastM;
    double mOriginNorthM;
    std::vector<FacePoint> mPoints;
    Tolerances mTolerances;
};

// Whether the skeleton's nodes and faces stand on the outline: the outline's points first, every
// other node above them, and each face on its own edge, in its plane.
bool StandsOnItsEdges(const Ring& outline, const OutlineGeometry& geometry,
                      const StraightSkeleton& skeleton) {
    const std::size_t count = outline.size();
    const std::vector<SkeletonNode>& nodes = skeleton.mNodes;
    if (nodes.size() < count || skeleton.mFaces.size() != count) {
        return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
        if (!geometry.IsPoint(nodes[i], i)) {
            return false;
        }
    }
    if (!std::all_of(nodes.begin() + static_cast<std::ptrdiff_t>(count), nodes.end(),
                     [](const SkeletonNode& node) { return node.mHeight > 0.0; })) {
        return false;
    }
    std::vector<std::size_t> sorted;
    for (std::size_t edge = 0; edge < count; ++edge) {
        const std::vector<std::size_t>& face = skeleton.mFaces[edge];
        if (face.size() < 2 || face[0] != edge || face[1] != (edge + 1) % count) {
            return false;
        }
        for (std::size_t i = 2; i < face.size(); ++i) {
            if (face[i] < count || face[i] >= nodes.size() ||
                !geometry.InPlane(edge, nodes[face[i]])) {
                return false;
            }
        }
        sorted.assign(face.begin(), face.end());
        std::sort(sorted.begin(), sorted.end());
        if (std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end()) {
            return false;
        }
    }
    return true;
}

// The distance from p to the segment from a to b.
double DistanceToSegment(const FacePoint& p, const FacePoint& a, const FacePoint& b) noexcept {
    const double x = b.mX - a.mX;
    const double y = b.mY - a.mY;
    const double lengthSquared = x * x + y * y;
    double along = 0.0;
    if (lengthSquared > 0.0) {
        along = std::clamp(((p.mX - a.mX) * x + (p.mY - a.mY) * y) / lengthSquared, 0.0, 1.0);
    }
    const double offX = p.mX - (a.mX + along * x);
    const double offY = p.mY - (a.mY + along * y);
    return std::sqrt(offX * offX + offY * offY);
}

// Which side of the line through a and b a point lies on, by more than `touch`: 1 on its left,
// -1 on its right, 0 within `touch` of it.
int SideOf(const FacePoint& p, const FacePoint& a, const FacePoint& b, double touch) noexcept {
    const double x = b.mX - a.mX;
    const double y = b.mY - a.mY;
    const double length = std::sqrt(x * x + y * y);
    const double distance = Cross(a, b, p) / length;
    if (distance > touch) {
        return 1;
    }
    return distance < -touch ? -1 : 0;
}

// Whether the segments a-b and c-d cross, or come within `touch` of each other. A crossing counts
// only where each segment's ends lie further than `touch` on opposite sides of the other's line.
bool SegmentsMeet(const FacePoint& a, const FacePoint& b, const FacePoint& c, const FacePoint& d,
                  double touch) noexcept {
    // Segments whose boxes lie further apart than `touch` don't meet: most of a face's pairs,
    // skipped without a square root.
    if (std::min(a.mX, b.mX) - touch > std::max(c.mX, d.mX) ||
        std::min(c.mX, d.mX) - touch > std::max(a.mX, b.mX) ||
        std::min(a.mY, b.mY) - touch > std::max(c.mY, d.mY) ||
        std::min(c.mY, d.mY) - touch > std::max(a.mY, b.mY)) {
        return false;
    }
    const int sideC = SideOf(c, a, b, touch);
    const int sideD = SideOf(d, a, b, touch);
    const int sideA = SideOf(a, c, d, touch);
    const int sideB = SideOf(b, c, d, touch);
    if (sideC * sideD < 0 && sideA * sideB < 0) {
        return true;
    }
    return !(std::min({DistanceToSegment(a, c, d), DistanceToSegment(b, c, d),
                       DistanceToSegment(c, a, b), DistanceToSegment(d, a, b)}) > touch);
}

// Whether a face is a simple polygon in its own plane, after taking each corner within `touch`
// of the one before it, and the last within `touch` of the first, as that corner.
bool IsSimple(const OutlineGeometry& geometry, std::size_t edge, const StraightSkeleton& skeleton,
              std::vector<FacePoint>& corners) {
    const double touch = geometry.TouchIn(edge);
    const auto apart = [touch](const FacePoint& a, const FacePoint& b) {
        return !(std::fabs(a.mX - b.mX) <= touch && std::fabs(a.mY - b.mY) <= touch);
    };
    corners.clear();
    for (const std::size_t node : skeleton.mFaces[edge]) {
        const FacePoint corner = geometry.InFace(edge, skeleton.mNodes[node]);
        if (corners.empty() || apart(corners.back(), corner)) {
            corners.push_back(corner);
        }
    }
    if (corners.size() > 1 && !apart(corners.back(), corners.front())) {
        corners.pop_back();
    }
    const std::size_t count = corners.size();
    if (count < 3 || !(OutlineGeometry::TwiceArea(corners) > 0.0)) {
        return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
        const FacePoint& a = corners[i];
        const FacePoint& b = corners[(i + 1) % count];
        const FacePoint& c = corners[(i + 2) % count];
        // Neighbouring sides meet only at their shared corner.
        if (!(DistanceToSegment(a, b, c) > touch) || !(DistanceToSegment(c, a, b) > touch)) {
            return false;
        }
        for (std::size_t j = i + 2; j < count; ++j) {
            if (i == 0 && j + 1 == count) {
                continue;
            }
            if (SegmentsMeet(a, b, corners[j], corners[(j + 1) % count], touch)) {
                return false;
            }
        }
    }
    return true;
}

// Whether the faces close up over the outline: each side of a face but its edge is an arc, and
// each arc is the side of exactly two faces, once each way; and the sloping faces' areas in plan
// add up to the outline's, so they cover it once, with vertical faces where the roof steps.
bool IsClosed(const OutlineGeometry& geometry, std::span<const EdgeSpeed> speeds,
              const StraightSkeleton& skeleton) {
    // Each arc as (lower node, higher node), and each side as (lower node, higher node, whether
    // it runs from the higher), so that an arc's two sides sort next to it, one each way.
    std::vector<std::pair<std::size_t, std::size_t>> arcs;
    arcs.reserve(skeleton.mArcs.size());
    for (const SkeletonArc& arc : skeleton.mArcs) {
        arcs.emplace_back(std::min(arc.mFrom, arc.mTo), std::max(arc.mFrom, arc.mTo));
    }
    std::vector<std::tuple<std::size_t, std::size_t, bool>> sides;
    sides.reserve(2 * arcs.size());
    double twiceSlopesSquareM = 0.0;
    std::vector<FacePoint> plan;
    for (std::size_t edge = 0; edge < skeleton.mFaces.size(); ++edge) {
        const std::vector<std::size_t>& face = skeleton.mFaces[edge];
        for (std::size_t i = 1; i < face.size(); ++i) {
            const std::size_t from = face[i];
            const std::size_t to = face[(i + 1) % face.size()];
            sides.emplace_back(std::min(from, to), std::max(from, to), from > to);
        }
        if (speeds[edge] == EdgeSpeed::Pitched) {
            plan.clear();
            for (const std::size_t node : face) {
                plan.push_back(geometry.Plan(skeleton.mNodes[node]));
            }
            twiceSlopesSquareM += OutlineGeometry::TwiceArea(plan);
        }
    }
    if (sides.size() != 2 * arcs.size()) {
        return false;
    }
    std::sort(arcs.begin(), arcs.end());
    std::sort(sides.begin(), sides.end());
    for (std::size_t i = 0; i < arcs.size(); ++i) {
        const auto& [lowA, highA, downA] = sides[2 * i];
        const auto& [lowB, highB, downB] = sides[2 * i + 1];
        if (lowA != arcs[i].first || highA != arcs[i].second || lowB != arcs[i].first ||
            highB != arcs[i].second || downA == downB) {
            return false;
        }
    }
    return std::fabs(twiceSlopesSquareM - geometry.TwiceOutlineArea()) <=
           geometry.Within().mTwiceAreaSquareM;
}

} // namespace

RoofFault CheckRoof(const Ring& outline, std::span<const EdgeSpeed> speeds, double pitch,
                    const StraightSkeleton& skeleton) {
    CITY_GRAMMAR_ASSERT(std::isfinite(pitch) && pitch > 0.0,
                        "CheckRoof takes a finite pitch greater than zero");
    if (!IsTree(skeleton)) {
        return RoofFault::NotATree;
    }
    if (outline.empty() || speeds.size() != outline.size()) {
        return RoofFault::FaceOffItsEdge;
    }
    const OutlineGeometry geometry(outline, speeds, pitch);
    if (!StandsOnItsEdges(outline, geometry, skeleton)) {
        return RoofFault::FaceOffItsEdge;
    }
    std::vector<FacePoint> corners;
    for (std::size_t edge = 0; edge < outline.size(); ++edge) {
        if (!IsSimple(geometry, edge, skeleton, corners)) {
            return RoofFault::FaceNotSimple;
        }
    }
    if (!IsClosed(geometry, speeds, skeleton)) {
        return RoofFault::NotClosed;
    }
    return RoofFault::None;
}

} // namespace CityGrammar::Detail
