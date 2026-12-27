#include "Buildings/BuildingMesh.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Logging.hpp"
#include "Buildings/Gables.hpp"
#include "Buildings/Triangulate.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Roofs/StraightSkeleton.hpp"

#include <CityGrammar/Log.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

// The walls and the roof become pieces first, each a flat polygon in `double` with its normal, and
// then triangles in `float`. The corners that two pieces share come from one node of the roof or
// one point of the outline, worked out the same way for both, so they are the same `float`s, and
// the triangulation keeps every corner, so no gap opens along a side.

namespace CityGrammar::Detail {

namespace {

// The parapet's thickness, in metres.
constexpr double kParapetThicknessM = 0.3;

// The slope of the hipped roof that a building with three corners always gets.
constexpr double kThreeCornersSlope = 0.65;

// A hipped roof on a building deeper than this, in metres, becomes nearly flat on top: from
// kNearlyFlatFromM above the eaves on, its slope is kNearlyFlatSlope.
constexpr double kDeepM = 17.0;
constexpr double kNearlyFlatFromM = 5.3;
constexpr double kNearlyFlatSlope = 0.05;

// A point or a direction in metres: x to the east, y up, z to the south.
struct Point3 {
    double mX = 0.0;
    double mY = 0.0;
    double mZ = 0.0;
};

// A point on the ground in metres east and north of the zero point.
struct PlanPoint {
    double mEast = 0.0;
    double mNorth = 0.0;
};

// A flat piece before it becomes triangles: its corners counter-clockwise as seen from outside.
struct Piece {
    PieceKind mKind = PieceKind::WallBelowEaves;
    std::optional<std::size_t> mEdge;
    std::vector<Point3> mCorners;
    Point3 mNormal;
};

// The direction of an edge of the outline, in grid units.
struct EdgeVector {
    std::int64_t mEast = 0;
    std::int64_t mNorth = 0;
};

EdgeVector EdgeOf(const Ring& outline, std::size_t edge) {
    const GridPoint& from = outline[edge];
    const GridPoint& to = outline[(edge + 1) % outline.size()];
    return {.mEast = to.mEast - from.mEast, .mNorth = to.mNorth - from.mNorth};
}

// Where the building's points go, relative to its zero point. The difference is taken on the grid
// before it becomes a `double`, and the roof's nodes are moved by the zero point in `double`, so a
// building far from the Settlement's origin is as precise as one near it.
class Placement {
public:
    explicit Placement(const Building& building)
        : mBuilding(building), mZeroEastM(GuToMetres(building.mZero.mEast)),
          mZeroNorthM(GuToMetres(building.mZero.mNorth)) {}

    [[nodiscard]] PlanPoint OnGround(const GridPoint& point) const {
        return {.mEast = GuToMetres(point.mEast - mBuilding.mZero.mEast),
                .mNorth = GuToMetres(point.mNorth - mBuilding.mZero.mNorth)};
    }

    [[nodiscard]] static Point3 At(const PlanPoint& point, double upM) noexcept {
        return {.mX = point.mEast, .mY = upM, .mZ = 0.0 - point.mNorth};
    }

    [[nodiscard]] Point3 At(const GridPoint& point, double upM) const {
        return At(OnGround(point), upM);
    }

    // A node of a roof, whose first nodes are the outline's points.
    [[nodiscard]] Point3 AtNode(std::span<const SkeletonNode> nodes, std::size_t node) const {
        const double upM = mBuilding.mEavesM + nodes[node].mHeight;
        if (node < mBuilding.mOutline.size()) {
            return At(mBuilding.mOutline[node], upM);
        }
        return {.mX = nodes[node].mEast - mZeroEastM,
                .mY = upM,
                .mZ = mZeroNorthM - nodes[node].mNorth};
    }

private:
    const Building& mBuilding;
    double mZeroEastM;
    double mZeroNorthM;
};

double LengthOf(const EdgeVector& edge) {
    const auto east = static_cast<double>(edge.mEast);
    const auto north = static_cast<double>(edge.mNorth);
    return std::sqrt((east * east) + (north * north));
}

Point3 Normalised(const Point3& v) {
    const double length = std::sqrt((v.mX * v.mX) + (v.mY * v.mY) + (v.mZ * v.mZ));
    return {.mX = v.mX / length, .mY = v.mY / length, .mZ = v.mZ / length};
}

// The outward normal of an upright face on an edge: to the right of a counter-clockwise outline.
Point3 WallNormal(const EdgeVector& edge) {
    const double length = LengthOf(edge);
    return {.mX = static_cast<double>(edge.mNorth) / length,
            .mY = 0.0,
            .mZ = static_cast<double>(edge.mEast) / length};
}

// The outward normal of a face that rises from an edge at a slope.
Point3 SlopeNormal(const EdgeVector& edge, double slope) {
    const Point3 wall = WallNormal(edge);
    return Normalised({.mX = slope * wall.mX, .mY = 1.0, .mZ = slope * wall.mZ});
}

constexpr Point3 kUp{.mX = 0.0, .mY = 1.0, .mZ = 0.0};

std::vector<Piece> WallsBelowEaves(const Building& building, const Placement& placement) {
    const Ring& outline = building.mOutline;
    std::vector<Piece> walls;
    for (std::size_t edge = 0; edge < outline.size(); ++edge) {
        const GridPoint& from = outline[edge];
        const GridPoint& to = outline[(edge + 1) % outline.size()];
        walls.push_back(
            {.mKind = PieceKind::WallBelowEaves,
             .mEdge = edge,
             .mCorners = {placement.At(from, building.mWallBottomM),
                          placement.At(to, building.mWallBottomM),
                          placement.At(to, building.mEavesM), placement.At(from, building.mEavesM)},
             .mNormal = WallNormal(EdgeOf(outline, edge))});
    }
    return walls;
}

std::vector<Piece> SkeletonPieces(const Building& building, const Placement& placement,
                                  const StraightSkeleton& skeleton,
                                  std::span<const EdgeSpeed> speeds, double slope) {
    std::vector<Piece> pieces;
    for (std::size_t edge = 0; edge < skeleton.mFaces.size(); ++edge) {
        const EdgeVector direction = EdgeOf(building.mOutline, edge);
        const bool wall = speeds[edge] == EdgeSpeed::Vertical;
        Piece piece{.mKind = wall ? PieceKind::WallAboveEaves : PieceKind::FirstSlope,
                    .mEdge = edge,
                    .mCorners = {},
                    .mNormal = wall ? WallNormal(direction) : SlopeNormal(direction, slope)};
        for (const std::size_t node : skeleton.mFaces[edge]) {
            piece.mCorners.push_back(placement.AtNode(skeleton.mNodes, node));
        }
        pieces.push_back(std::move(piece));
    }
    return pieces;
}

std::vector<Piece> ProfiledPieces(const Building& building, const Placement& placement,
                                  const ProfiledRoof& roof, std::span<const EdgeProfile> profiles) {
    std::vector<Piece> pieces;
    for (const RoofPiece& roofPiece : roof.mPieces) {
        const EdgeVector direction = EdgeOf(building.mOutline, roofPiece.mEdge);
        const EdgeProfile& profile = profiles[roofPiece.mEdge];
        Piece piece{.mKind = PieceKind::WallAboveEaves,
                    .mEdge = roofPiece.mEdge,
                    .mCorners = {},
                    .mNormal = WallNormal(direction)};
        switch (roofPiece.mPart) {
        case RoofPart::Wall:
            break;
        case RoofPart::Upright:
            piece.mKind = PieceKind::Upright;
            break;
        case RoofPart::FirstSlope:
            piece.mKind = PieceKind::FirstSlope;
            piece.mNormal = SlopeNormal(direction, profile.mSlope);
            break;
        case RoofPart::SecondSlope:
            piece.mKind = PieceKind::SecondSlope;
            piece.mNormal = SlopeNormal(direction, profile.mChange.value_or(SlopeChange{}).mSlope);
            break;
        }
        for (const std::size_t node : roofPiece.mNodes) {
            piece.mCorners.push_back(placement.AtNode(roof.mNodes, node));
        }
        pieces.push_back(std::move(piece));
    }
    return pieces;
}

double TwiceArea(const PlanPoint& a, const PlanPoint& b, const PlanPoint& c) noexcept {
    return ((b.mEast - a.mEast) * (c.mNorth - a.mNorth)) -
           ((b.mNorth - a.mNorth) * (c.mEast - a.mEast));
}

double Sign(double value) noexcept {
    return value > 0.0 ? 1.0 : (value < 0.0 ? -1.0 : 0.0);
}

// Whether two segments meet, touching included.
bool SegmentsMeet(const PlanPoint& p, const PlanPoint& q, const PlanPoint& r, const PlanPoint& s) {
    const double pqr = Sign(TwiceArea(p, q, r));
    const double pqs = Sign(TwiceArea(p, q, s));
    const double rsp = Sign(TwiceArea(r, s, p));
    const double rsq = Sign(TwiceArea(r, s, q));
    if (pqr == 0.0 && pqs == 0.0) {
        // On one line: they meet where their extents overlap on both axes.
        const auto overlap = [](double a, double b, double c, double d) {
            return std::max(std::min(a, b), std::min(c, d)) <=
                   std::min(std::max(a, b), std::max(c, d));
        };
        return overlap(p.mEast, q.mEast, r.mEast, s.mEast) &&
               overlap(p.mNorth, q.mNorth, r.mNorth, s.mNorth);
    }
    return pqr * pqs <= 0.0 && rsp * rsq <= 0.0;
}

// The parapet's inner line, kParapetThicknessM inside the outline, one point per outline point, or
// nothing where it would lose a corner or fall apart: where one of its edges would vanish or turn
// round, or two of them, or one of them and the outline, would meet.
std::optional<std::vector<PlanPoint>> InnerLine(const Building& building,
                                                const Placement& placement) {
    const Ring& outline = building.mOutline;
    const std::size_t count = outline.size();
    std::vector<PlanPoint> outer;
    for (const GridPoint& point : outline) {
        outer.push_back(placement.OnGround(point));
    }
    std::vector<PlanPoint> inner;
    for (std::size_t corner = 0; corner < count; ++corner) {
        const EdgeVector before = EdgeOf(outline, (corner + count - 1) % count);
        const EdgeVector after = EdgeOf(outline, corner);
        // Inward normals: to the left of a counter-clockwise outline.
        const double beforeLength = LengthOf(before);
        const double afterLength = LengthOf(after);
        const PlanPoint inBefore{.mEast = -static_cast<double>(before.mNorth) / beforeLength,
                                 .mNorth = static_cast<double>(before.mEast) / beforeLength};
        const PlanPoint inAfter{.mEast = -static_cast<double>(after.mNorth) / afterLength,
                                .mNorth = static_cast<double>(after.mEast) / afterLength};
        // Where both edges' inner lines cross: the sum of the normals, scaled so that it lies at
        // the parapet's thickness from both. Along one straight line, simply off the corner.
        double scale = kParapetThicknessM;
        if ((before.mEast * after.mNorth) - (before.mNorth * after.mEast) != 0) {
            scale /= 1.0 + (inBefore.mEast * inAfter.mEast) + (inBefore.mNorth * inAfter.mNorth);
        } else {
            scale /= 2.0;
        }
        inner.push_back(
            {.mEast = outer[corner].mEast + (scale * (inBefore.mEast + inAfter.mEast)),
             .mNorth = outer[corner].mNorth + (scale * (inBefore.mNorth + inAfter.mNorth))});
    }
    for (std::size_t edge = 0; edge < count; ++edge) {
        const std::size_t next = (edge + 1) % count;
        const EdgeVector direction = EdgeOf(outline, edge);
        const double along =
            ((inner[next].mEast - inner[edge].mEast) * static_cast<double>(direction.mEast)) +
            ((inner[next].mNorth - inner[edge].mNorth) * static_cast<double>(direction.mNorth));
        if (!(along > 0.0)) {
            return std::nullopt;
        }
        for (std::size_t other = 0; other < count; ++other) {
            const std::size_t otherNext = (other + 1) % count;
            if (SegmentsMeet(inner[edge], inner[next], outer[other], outer[otherNext])) {
                return std::nullopt;
            }
            const bool neighbours = other == edge || other == next || otherNext == edge;
            if (!neighbours &&
                SegmentsMeet(inner[edge], inner[next], inner[other], inner[otherNext])) {
                return std::nullopt;
            }
        }
    }
    return inner;
}

// The flat roof at the eaves, with its parapet if `parapet`, or nothing when the parapet can't be
// made.
std::optional<std::vector<Piece>> FlatPieces(const Building& building, const Placement& placement,
                                             bool parapet) {
    const Ring& outline = building.mOutline;
    const std::size_t count = outline.size();
    const double eavesM = building.mEavesM;
    std::vector<Piece> pieces;
    Piece roof{.mKind = PieceKind::FlatRoof, .mEdge = std::nullopt, .mCorners = {}, .mNormal = kUp};
    if (!parapet) {
        for (const GridPoint& point : outline) {
            roof.mCorners.push_back(placement.At(point, eavesM));
        }
        pieces.push_back(std::move(roof));
        return pieces;
    }
    const std::optional<std::vector<PlanPoint>> inner = InnerLine(building, placement);
    if (!inner) {
        return std::nullopt;
    }
    const double topM = eavesM + building.mParapetM;
    for (std::size_t edge = 0; edge < count; ++edge) {
        const std::size_t next = (edge + 1) % count;
        const Point3 normal = WallNormal(EdgeOf(outline, edge));
        const PlanPoint from = placement.OnGround(outline[edge]);
        const PlanPoint to = placement.OnGround(outline[next]);
        const PlanPoint& innerFrom = (*inner)[edge];
        const PlanPoint& innerTo = (*inner)[next];
        pieces.push_back({.mKind = PieceKind::Parapet,
                          .mEdge = edge,
                          .mCorners = {Placement::At(from, eavesM), Placement::At(to, eavesM),
                                       Placement::At(to, topM), Placement::At(from, topM)},
                          .mNormal = normal});
        pieces.push_back(
            {.mKind = PieceKind::Parapet,
             .mEdge = edge,
             .mCorners = {Placement::At(from, topM), Placement::At(to, topM),
                          Placement::At(innerTo, topM), Placement::At(innerFrom, topM)},
             .mNormal = kUp});
        pieces.push_back(
            {.mKind = PieceKind::Parapet,
             .mEdge = edge,
             .mCorners = {Placement::At(innerTo, eavesM), Placement::At(innerFrom, eavesM),
                          Placement::At(innerFrom, topM), Placement::At(innerTo, topM)},
             .mNormal = {.mX = -normal.mX, .mY = 0.0, .mZ = -normal.mZ}});
        roof.mCorners.push_back(Placement::At(innerFrom, eavesM));
    }
    pieces.push_back(std::move(roof));
    return pieces;
}

// The pieces of a sloping roof, or nothing when it can't be made.
std::optional<std::vector<Piece>> SlopingPieces(RoofKind kind, const Building& building,
                                                const Placement& placement,
                                                std::span<const EdgeSide> sides, double slope) {
    const Ring& outline = building.mOutline;
    std::vector<EdgeSpeed> speeds;
    std::vector<EdgeProfile> profiles;
    switch (kind) {
    case RoofKind::Flat:
        CITY_GRAMMAR_ASSERT(false, "a flat roof has no slopes");
        return std::nullopt;
    case RoofKind::Gabled:
        speeds = GabledSpeeds(outline, sides, RidgeOf(outline, sides));
        break;
    case RoofKind::Hipped:
        if (IsDeeperThan(RidgeOf(outline, sides), MetresToGu(kDeepM))) {
            const EdgeProfile face{
                .mWall = false,
                .mUprightM = 0.0,
                .mSlope = slope,
                .mChange = SlopeChange{.mHeightM = kNearlyFlatFromM, .mSlope = kNearlyFlatSlope}};
            for (const EdgeSide side : sides) {
                profiles.push_back(side == EdgeSide::SharedWall ? kWallFace : face);
            }
        } else {
            speeds = HippedSpeeds(sides);
        }
        break;
    case RoofKind::Mansard:
        profiles = MansardProfiles(sides);
        break;
    case RoofKind::SteepToStreet:
        profiles = SteepToStreetProfiles(sides);
        break;
    }
    if (!profiles.empty()) {
        const std::optional<ProfiledRoof> roof = MakeProfiledRoof(outline, profiles);
        if (!roof) {
            return std::nullopt;
        }
        return ProfiledPieces(building, placement, *roof, profiles);
    }
    const std::optional<StraightSkeleton> skeleton = MakeStraightSkeleton(outline, slope, speeds);
    if (!skeleton) {
        return std::nullopt;
    }
    return SkeletonPieces(building, placement, *skeleton, speeds, slope);
}

std::array<float, 3> ToFloats(const Point3& point) noexcept {
    return {static_cast<float>(point.mX), static_cast<float>(point.mY),
            static_cast<float>(point.mZ)};
}

// Adds a piece's points and triangles to the mesh. A piece whose corners all become one or two
// points in `float` has gone, which leaves no gap: its neighbours' corners became the same points.
// False when it can't be cut into triangles.
bool AddPiece(const Piece& piece, BuildingMesh& mesh) {
    std::vector<std::array<float, 3>> corners;
    for (const Point3& corner : piece.mCorners) {
        const std::array<float, 3> at = ToFloats(corner);
        if (corners.empty() || corners.back() != at) {
            corners.push_back(at);
        }
    }
    while (corners.size() > 1 && corners.back() == corners.front()) {
        corners.pop_back();
    }
    if (corners.size() < 3) {
        return true;
    }
    // Seen along the normal's largest axis, the two others turn counter-clockwise in this order,
    // and the coordinates stay the `float`s themselves.
    const std::array<double, 3> normal{piece.mNormal.mX, piece.mNormal.mY, piece.mNormal.mZ};
    std::size_t axis = 0;
    for (std::size_t i = 1; i < 3; ++i) {
        if (std::fabs(normal[i]) > std::fabs(normal[axis])) {
            axis = i;
        }
    }
    std::size_t first = (axis + 1) % 3;
    std::size_t second = (axis + 2) % 3;
    if (normal[axis] < 0.0) {
        std::swap(first, second);
    }
    std::vector<PlanePoint> plane;
    plane.reserve(corners.size());
    for (const std::array<float, 3>& corner : corners) {
        plane.push_back(
            {.mX = static_cast<double>(corner[first]), .mY = static_cast<double>(corner[second])});
    }
    const std::optional<std::vector<std::array<std::size_t, 3>>> triangles = Triangulate(plane);
    if (!triangles) {
        return false;
    }
    CITY_GRAMMAR_ASSERT(mesh.mPoints.size() + corners.size() <=
                            std::numeric_limits<std::uint32_t>::max(),
                        "a building's points fit 32-bit indices");
    const auto base = static_cast<std::uint32_t>(mesh.mPoints.size());
    const std::array<float, 3> normalFloats = ToFloats(piece.mNormal);
    mesh.mPieces.push_back({.mKind = piece.mKind,
                            .mEdge = piece.mEdge,
                            .mFirstPoint = mesh.mPoints.size(),
                            .mPointCount = corners.size(),
                            .mFirstTriangle = mesh.mTriangles.size(),
                            .mTriangleCount = triangles->size()});
    for (const std::array<float, 3>& corner : corners) {
        mesh.mPoints.push_back({.mPosition = corner, .mNormal = normalFloats});
    }
    for (const std::array<std::size_t, 3>& triangle : *triangles) {
        mesh.mTriangles.push_back({base + static_cast<std::uint32_t>(triangle[0]),
                                   base + static_cast<std::uint32_t>(triangle[1]),
                                   base + static_cast<std::uint32_t>(triangle[2])});
    }
    return true;
}

// The mesh of the walls and a roof, or nothing when a piece can't be cut into triangles.
std::optional<BuildingMesh> Assemble(std::span<const Piece> walls, std::span<const Piece> roof,
                                     RoofKind kind) {
    BuildingMesh mesh;
    mesh.mRoof = kind;
    for (const std::span<const Piece> pieces : {walls, roof}) {
        for (const Piece& piece : pieces) {
            if (!AddPiece(piece, mesh)) {
                return std::nullopt;
            }
        }
    }
    return mesh;
}

bool IsWithinReach(const Building& building) noexcept {
    for (const GridPoint& point : building.mOutline) {
        if (point.mEast - building.mZero.mEast > kBuildingReachGu ||
            building.mZero.mEast - point.mEast > kBuildingReachGu ||
            point.mNorth - building.mZero.mNorth > kBuildingReachGu ||
            building.mZero.mNorth - point.mNorth > kBuildingReachGu) {
            return false;
        }
    }
    return true;
}

} // namespace

const char* NameOf(RoofKind roof) noexcept {
    switch (roof) {
    case RoofKind::Flat:
        return "flat";
    case RoofKind::Gabled:
        return "gabled";
    case RoofKind::Hipped:
        return "hipped";
    case RoofKind::Mansard:
        return "mansard";
    case RoofKind::SteepToStreet:
        return "steep to the street";
    }
    return "unknown";
}

BuildingMesh MakeBuildingMesh(const Building& building, LogSink* logSink) {
    const Ring& outline = building.mOutline;
    CITY_GRAMMAR_ASSERT(outline.size() >= 3 && outline.size() <= 12,
                        "a building's outline has 3 to 12 points");
    CITY_GRAMMAR_ASSERT(building.mSides.size() == outline.size(), "one side per edge");
    CITY_GRAMMAR_ASSERT(IsWithinReach(building), "a building lies near its zero point");
    CITY_GRAMMAR_ASSERT(std::isfinite(building.mWallBottomM) && std::isfinite(building.mEavesM) &&
                            building.mWallBottomM < building.mEavesM,
                        "a building's walls begin below its eaves");
    CITY_GRAMMAR_ASSERT(std::isfinite(building.mSlope) && building.mSlope > 0.0,
                        "a building's slope is finite and above zero");
    CITY_GRAMMAR_ASSERT(std::isfinite(building.mParapetM) && building.mParapetM >= 0.0,
                        "a parapet is finite and zero or more high");
    const Placement placement(building);
    const std::vector<EdgeSide> sides = SidesAlongLines(outline, building.mSides);
    const std::vector<Piece> walls = WallsBelowEaves(building, placement);

    RoofKind asked = building.mRoof;
    double slope = building.mSlope;
    const bool threeCorners = outline.size() == 3;
    if (threeCorners && asked != RoofKind::Flat) {
        asked = RoofKind::Hipped;
        slope = kThreeCornersSlope;
    }
    std::optional<BuildingMesh> mesh;
    if (asked != RoofKind::Flat) {
        std::vector<RoofKind> tries{asked};
        for (const RoofKind simpler : {RoofKind::Gabled, RoofKind::Hipped}) {
            if (simpler != asked && !(threeCorners && simpler == RoofKind::Gabled)) {
                tries.push_back(simpler);
            }
        }
        for (const RoofKind kind : tries) {
            if (const std::optional<std::vector<Piece>> roof =
                    SlopingPieces(kind, building, placement, sides, slope)) {
                mesh = Assemble(walls, *roof, kind);
                if (mesh) {
                    break;
                }
            }
        }
    }
    if (!mesh && building.mParapetM > 0.0) {
        if (const std::optional<std::vector<Piece>> roof = FlatPieces(building, placement, true)) {
            mesh = Assemble(walls, *roof, RoofKind::Flat);
        }
    }
    if (!mesh) {
        // Every point of the outline is exact as a `float`, so the walls and this roof always
        // become triangles.
        mesh =
            Assemble(walls, FlatPieces(building, placement, false).value_or(std::vector<Piece>{}),
                     RoofKind::Flat);
        CITY_GRAMMAR_ASSERT(mesh.has_value(), "a flat roof can always be made");
        if (!mesh) {
            return {};
        }
    }
    if (mesh->mRoof != asked) {
        Log(logSink, LogLevel::Debug, LogSource::Settlement,
            "A building with {} corners got a {} roof, because its {} roof couldn't be made.",
            outline.size(), NameOf(mesh->mRoof), NameOf(asked));
    }
    return std::move(*mesh);
}

} // namespace CityGrammar::Detail
