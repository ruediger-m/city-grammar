#include "Roofs/RoofCheck.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/StraightSkeleton.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numeric>
#include <optional>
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
bool IsTree(std::size_t count, std::span<const SkeletonArc> arcs) {
    if (arcs.size() + 1 != count) {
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
    for (const SkeletonArc& arc : arcs) {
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
// How a face's plane stands on its edge: vertical through the edge's line, or rising at mSlope from
// mBaseM above the edge's line at mStartM from it.
struct FacePlane {
    bool mVertical = false;
    double mSlope = 0.0;
    double mBaseM = 0.0;
    double mStartM = 0.0;
};

class OutlineGeometry {
public:
    // `steepness` is the steepest slope of the roof, which the tolerances of heights grow with.
    OutlineGeometry(const Ring& outline, double steepness)
        : mOutline(outline), mOriginEastM(GuToMetres(outline.front().mEast)),
          mOriginNorthM(GuToMetres(outline.front().mNorth)) {
        double extentM = 1.0;
        for (const GridPoint& point : outline) {
            mPoints.push_back(Local(point));
            extentM =
                std::max({extentM, std::fabs(mPoints.back().mX), std::fabs(mPoints.back().mY)});
        }
        const double distanceM = std::max(std::fabs(mOriginEastM), std::fabs(mOriginNorthM));
        const double roundingM = kRoundingRelative * (distanceM + extentM);
        mSteepness = std::max(1.0, steepness);
        mTolerances.mPlaneM = (kPlaneRelative * extentM + roundingM) * mSteepness;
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

    // Whether a node lies in the plane of a face on edge i: on the edge's line for a vertical
    // one, and otherwise at its height.
    [[nodiscard]] bool InPlane(std::size_t edge, const FacePlane& plane,
                               const SkeletonNode& node) const noexcept {
        const double distanceM = DistanceFromEdge(edge, Plan(node));
        const double offM =
            plane.mVertical
                ? distanceM
                : node.mHeight - (plane.mBaseM + plane.mSlope * (distanceM - plane.mStartM));
        return std::fabs(offM) <= mTolerances.mPlaneM;
    }

    // A node in the plane of a face on edge i: in plan for a sloping one, and for a vertical one,
    // along the edge from its start and up.
    [[nodiscard]] FacePoint InFace(std::size_t edge, const FacePlane& plane,
                                   const SkeletonNode& node) const noexcept {
        const FacePoint plan = Plan(node);
        if (!plane.mVertical) {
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

    // How near two points in a face must be to be taken as one: heights in a vertical face carry
    // the steepness's share of rounding.
    [[nodiscard]] double TouchIn(const FacePlane& plane) const noexcept {
        return plane.mVertical ? mTolerances.mTouchM * mSteepness : mTolerances.mTouchM;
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

    // The signed distance from a point to edge i's line, positive on its left, inside the outline.
    [[nodiscard]] double DistanceFromEdge(std::size_t edge, const FacePoint& at) const noexcept {
        const FacePoint& from = mPoints[edge];
        const FacePoint& to = mPoints[(edge + 1) % mPoints.size()];
        const double eastM = to.mX - from.mX;
        const double northM = to.mY - from.mY;
        return Cross(from, to, at) / std::sqrt(eastM * eastM + northM * northM);
    }

private:
    [[nodiscard]] FacePoint Local(const GridPoint& point) const noexcept {
        return {.mX = GuToMetres(point.mEast - mOutline.front().mEast),
                .mY = GuToMetres(point.mNorth - mOutline.front().mNorth)};
    }

    const Ring& mOutline;
    double mSteepness = 1.0;
    double mOriginEastM;
    double mOriginNorthM;
    std::vector<FacePoint> mPoints;
    Tolerances mTolerances;
};

// Whether the skeleton's nodes and faces stand on the outline: the outline's points first, every
// other node above them, and each face on its own edge, in its plane.
// The plane of a face of the skeleton: vertical for a Vertical edge, and at the pitch otherwise.
FacePlane PlaneOf(EdgeSpeed speed, double pitch) noexcept {
    return {.mVertical = speed == EdgeSpeed::Vertical, .mSlope = pitch};
}

// Whether the first nodes are the outline's points, and every other node is above them.
bool StandsOnTheOutline(const OutlineGeometry& geometry, std::size_t count,
                        const std::vector<SkeletonNode>& nodes) {
    if (nodes.size() < count) {
        return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
        if (!geometry.IsPoint(nodes[i], i)) {
            return false;
        }
    }
    return std::all_of(nodes.begin() + static_cast<std::ptrdiff_t>(count), nodes.end(),
                       [](const SkeletonNode& node) { return node.mHeight > 0.0; });
}

// Whether a list of nodes passes a node twice.
bool PassesANodeTwice(const std::vector<std::size_t>& face, std::vector<std::size_t>& sorted) {
    sorted.assign(face.begin(), face.end());
    std::sort(sorted.begin(), sorted.end());
    return std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end();
}

bool StandsOnItsEdges(const Ring& outline, const OutlineGeometry& geometry,
                      std::span<const EdgeSpeed> speeds, double pitch,
                      const StraightSkeleton& skeleton) {
    const std::size_t count = outline.size();
    const std::vector<SkeletonNode>& nodes = skeleton.mNodes;
    if (skeleton.mFaces.size() != count || !StandsOnTheOutline(geometry, count, nodes)) {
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
                !geometry.InPlane(edge, PlaneOf(speeds[edge], pitch), nodes[face[i]])) {
                return false;
            }
        }
        if (PassesANodeTwice(face, sorted)) {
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

// Whether a face on an edge is a simple polygon in its own plane, after taking each corner within
// `touch` of the one before it, and the last within `touch` of the first, as that corner.
bool IsSimple(const OutlineGeometry& geometry, std::size_t edge, const FacePlane& plane,
              const std::vector<SkeletonNode>& nodes, const std::vector<std::size_t>& face,
              std::vector<FacePoint>& corners) {
    const double touch = geometry.TouchIn(plane);
    const auto apart = [touch](const FacePoint& a, const FacePoint& b) {
        return !(std::fabs(a.mX - b.mX) <= touch && std::fabs(a.mY - b.mY) <= touch);
    };
    corners.clear();
    for (const std::size_t node : face) {
        const FacePoint corner = geometry.InFace(edge, plane, nodes[node]);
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

// A piece of a profiled roof: the plane of its part, and the heights between which it lies.
struct PieceShape {
    FacePlane mPlane;
    double mLowM = 0.0;
    double mHighM = std::numeric_limits<double>::infinity();
};

// The shape of a part of an edge's face, or nothing when the edge's profile hasn't that part.
std::optional<PieceShape> ShapeOf(const EdgeProfile& profile, RoofPart part) noexcept {
    const double infinity = std::numeric_limits<double>::infinity();
    switch (part) {
    case RoofPart::Wall:
        if (!profile.mWall) {
            return std::nullopt;
        }
        return PieceShape{.mPlane = {.mVertical = true}, .mLowM = 0.0, .mHighM = infinity};
    case RoofPart::Upright:
        if (profile.mWall || !(profile.mUprightM > 0.0)) {
            return std::nullopt;
        }
        return PieceShape{.mPlane = {.mVertical = true}, .mLowM = 0.0, .mHighM = profile.mUprightM};
    case RoofPart::FirstSlope:
        if (profile.mWall) {
            return std::nullopt;
        }
        return PieceShape{.mPlane = {.mSlope = profile.mSlope, .mBaseM = profile.mUprightM},
                          .mLowM = profile.mUprightM,
                          .mHighM = profile.mChange ? profile.mChange->mHeightM : infinity};
    case RoofPart::SecondSlope:
        if (profile.mWall || !profile.mChange) {
            return std::nullopt;
        }
        return PieceShape{
            .mPlane = {.mSlope = profile.mChange->mSlope,
                       .mBaseM = profile.mChange->mHeightM,
                       .mStartM = (profile.mChange->mHeightM - profile.mUprightM) / profile.mSlope},
            .mLowM = profile.mChange->mHeightM,
            .mHighM = infinity};
    }
    return std::nullopt;
}

// The lowest part of an edge's face, which stands on the edge.
RoofPart LowestPart(const EdgeProfile& profile) noexcept {
    if (profile.mWall) {
        return RoofPart::Wall;
    }
    return profile.mUprightM > 0.0 ? RoofPart::Upright : RoofPart::FirstSlope;
}

// Whether a profile is one a profiled roof can have, as MakeProfiledRoof asks.
bool IsUsable(const EdgeProfile& profile) noexcept {
    if (profile.mWall) {
        return true;
    }
    return std::isfinite(profile.mSlope) && profile.mSlope > 0.0 &&
           std::isfinite(profile.mUprightM) && profile.mUprightM >= 0.0 &&
           (!profile.mChange ||
            (std::isfinite(profile.mChange->mHeightM) && std::isfinite(profile.mChange->mSlope) &&
             profile.mChange->mHeightM > profile.mUprightM && profile.mChange->mSlope > 0.0));
}

// The steepest slope of the profiles, which the tolerances of heights grow with.
double SteepnessOf(std::span<const EdgeProfile> profiles) noexcept {
    double steepness = 1.0;
    for (const EdgeProfile& profile : profiles) {
        if (!profile.mWall) {
            steepness = std::max(steepness, profile.mSlope);
            if (profile.mChange) {
                steepness = std::max(steepness, profile.mChange->mSlope);
            }
        }
    }
    return steepness;
}

// Whether a profiled roof's pieces stand on their edges: the outline's points first and every
// other node above them; every piece in a part its edge has, with its nodes in the part's plane
// and between the part's heights; one lowest piece per edge, which starts with the edge, and every
// other piece starting with a change line of its edge, at the height where its part begins.
bool PiecesStandOnTheirEdges(const Ring& outline, const OutlineGeometry& geometry,
                             std::span<const EdgeProfile> profiles, const ProfiledRoof& roof) {
    const std::size_t count = outline.size();
    const std::vector<SkeletonNode>& nodes = roof.mNodes;
    if (!StandsOnTheOutline(geometry, count, nodes)) {
        return false;
    }
    const double tolerance = geometry.Within().mPlaneM;
    for (const ChangeLine& line : roof.mChangeLines) {
        if (line.mEdge >= count || line.mFrom < count || line.mTo < count ||
            line.mFrom >= nodes.size() || line.mTo >= nodes.size() || line.mFrom == line.mTo) {
            return false;
        }
    }
    std::vector<int> lowest(count, 0);
    std::vector<std::size_t> sorted;
    for (const RoofPiece& piece : roof.mPieces) {
        if (piece.mEdge >= count || piece.mNodes.size() < 2) {
            return false;
        }
        const EdgeProfile& profile = profiles[piece.mEdge];
        const std::optional<PieceShape> shape = ShapeOf(profile, piece.mPart);
        if (!shape) {
            return false;
        }
        const std::size_t first = piece.mNodes[0];
        const std::size_t second = piece.mNodes[1];
        std::size_t inner = 0;
        if (piece.mPart == LowestPart(profile)) {
            if (first != piece.mEdge || second != (piece.mEdge + 1) % count) {
                return false;
            }
            ++lowest[piece.mEdge];
            inner = 2;
        } else if (std::none_of(roof.mChangeLines.begin(), roof.mChangeLines.end(),
                                [&](const ChangeLine& line) {
                                    return line.mEdge == piece.mEdge && line.mFrom == first &&
                                           line.mTo == second;
                                }) ||
                   std::fabs(nodes[first].mHeight - shape->mLowM) > tolerance ||
                   std::fabs(nodes[second].mHeight - shape->mLowM) > tolerance) {
            return false;
        }
        for (std::size_t i = inner; i < piece.mNodes.size(); ++i) {
            const std::size_t node = piece.mNodes[i];
            if (node < count || node >= nodes.size()) {
                return false;
            }
            const double heightM = nodes[node].mHeight;
            if (!geometry.InPlane(piece.mEdge, shape->mPlane, nodes[node]) ||
                !(heightM >= shape->mLowM - tolerance) || !(heightM <= shape->mHighM + tolerance)) {
                return false;
            }
        }
        if (PassesANodeTwice(piece.mNodes, sorted)) {
            return false;
        }
    }
    return std::all_of(lowest.begin(), lowest.end(), [](int pieces) { return pieces == 1; });
}

// Whether a profiled roof's pieces close up over the outline: each side of a piece but a lowest
// piece's edge is an arc or a change line, and each of those is the side of exactly two pieces,
// once each way. A piece above stands on its change line, so that is its side forwards, and the
// piece with the side backwards lies below, by its heights. And the sloping pieces' areas in plan
// add up to the outline's. And the sloping pieces' areas in plan add
// up to the outline's.
bool PiecesClose(const OutlineGeometry& geometry, std::span<const EdgeProfile> profiles,
                 const ProfiledRoof& roof) {
    // Each line as (lower node, higher node), and each side as (lower node, higher node, whether
    // it runs from the higher), so that a line's two sides sort next to it, one each way.
    std::vector<std::pair<std::size_t, std::size_t>> lines;
    lines.reserve(roof.mArcs.size() + roof.mChangeLines.size());
    for (const SkeletonArc& arc : roof.mArcs) {
        lines.emplace_back(std::min(arc.mFrom, arc.mTo), std::max(arc.mFrom, arc.mTo));
    }
    for (const ChangeLine& line : roof.mChangeLines) {
        lines.emplace_back(std::min(line.mFrom, line.mTo), std::max(line.mFrom, line.mTo));
    }
    std::vector<std::tuple<std::size_t, std::size_t, bool>> sides;
    sides.reserve(2 * lines.size());
    double twiceSlopesSquareM = 0.0;
    std::vector<FacePoint> plan;
    for (const RoofPiece& piece : roof.mPieces) {
        const std::vector<std::size_t>& nodes = piece.mNodes;
        const bool standsOnItsEdge = piece.mPart == LowestPart(profiles[piece.mEdge]);
        for (std::size_t i = standsOnItsEdge ? 1 : 0; i < nodes.size(); ++i) {
            const std::size_t from = nodes[i];
            const std::size_t to = nodes[(i + 1) % nodes.size()];
            sides.emplace_back(std::min(from, to), std::max(from, to), from > to);
        }
        if (piece.mPart == RoofPart::FirstSlope || piece.mPart == RoofPart::SecondSlope) {
            plan.clear();
            for (const std::size_t node : nodes) {
                plan.push_back(geometry.Plan(roof.mNodes[node]));
            }
            twiceSlopesSquareM += OutlineGeometry::TwiceArea(plan);
        }
    }
    if (sides.size() != 2 * lines.size()) {
        return false;
    }
    std::sort(lines.begin(), lines.end());
    std::sort(sides.begin(), sides.end());
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const auto& [lowA, highA, downA] = sides[2 * i];
        const auto& [lowB, highB, downB] = sides[2 * i + 1];
        if (lowA != lines[i].first || highA != lines[i].second || lowB != lines[i].first ||
            highB != lines[i].second || downA == downB) {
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
    if (!IsTree(skeleton.mNodes.size(), skeleton.mArcs)) {
        return RoofFault::NotATree;
    }
    if (outline.empty() || speeds.size() != outline.size()) {
        return RoofFault::FaceOffItsEdge;
    }
    const OutlineGeometry geometry(outline, pitch);
    if (!StandsOnItsEdges(outline, geometry, speeds, pitch, skeleton)) {
        return RoofFault::FaceOffItsEdge;
    }
    std::vector<FacePoint> corners;
    for (std::size_t edge = 0; edge < outline.size(); ++edge) {
        if (!IsSimple(geometry, edge, PlaneOf(speeds[edge], pitch), skeleton.mNodes,
                      skeleton.mFaces[edge], corners)) {
            return RoofFault::FaceNotSimple;
        }
    }
    if (!IsClosed(geometry, speeds, skeleton)) {
        return RoofFault::NotClosed;
    }
    return RoofFault::None;
}

RoofFault CheckRoof(const Ring& outline, std::span<const EdgeProfile> profiles,
                    const ProfiledRoof& roof) {
    if (!IsTree(roof.mNodes.size(), roof.mArcs)) {
        return RoofFault::NotATree;
    }
    if (outline.empty() || profiles.size() != outline.size() ||
        !std::all_of(profiles.begin(), profiles.end(), IsUsable)) {
        return RoofFault::FaceOffItsEdge;
    }
    const OutlineGeometry geometry(outline, SteepnessOf(profiles));
    if (!PiecesStandOnTheirEdges(outline, geometry, profiles, roof)) {
        return RoofFault::FaceOffItsEdge;
    }
    std::vector<FacePoint> corners;
    for (const RoofPiece& piece : roof.mPieces) {
        const std::optional<PieceShape> shape = ShapeOf(profiles[piece.mEdge], piece.mPart);
        if (!shape) {
            return RoofFault::FaceOffItsEdge;
        }
        if (!IsSimple(geometry, piece.mEdge, shape->mPlane, roof.mNodes, piece.mNodes, corners)) {
            return RoofFault::FaceNotSimple;
        }
    }
    if (!PiecesClose(geometry, profiles, roof)) {
        return RoofFault::NotClosed;
    }
    return RoofFault::None;
}

} // namespace CityGrammar::Detail
