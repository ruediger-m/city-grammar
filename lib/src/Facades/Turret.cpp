#include "Facades/Turret.hpp"

#include "Buildings/BuildingMesh.hpp"
#include "Buildings/Gables.hpp"
#include "Facades/Facade.hpp"
#include "Facades/FacadeShapes.hpp"
#include "Facades/Solids.hpp"
#include "Roofs/RoofProfiles.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// How far the walls begin below the highest point of the roof, and at least below the lowest point
// of the roof under them, and how far they end above the highest one, in metres, and the slope of
// the pyramid on them.
constexpr double kBelowRidgeM = 1.0;
constexpr double kIntoRoofM = 0.1;
constexpr double kAboveRoofM = 2.6;
constexpr double kPyramidSlope = 2.2;
// How much lower than the highest point of the roof a point may be and still be as high, how far
// off a line a point may lie and still be on it, and how much longer than another a ridge has to be
// to count as longer, in metres. The rounding of the outline to the grid tilts a ridge, and makes
// two wings of the same depth differ, by a few millimetres.
constexpr double kSameM = 0.01;

bool IsRoof(PieceKind kind) noexcept {
    return kind != PieceKind::WallBelowEaves && kind != PieceKind::WallAboveEaves &&
           kind != PieceKind::Parapet;
}

using RoofTriangle = std::array<SpacePoint, 3>;

// The triangles of the roof, in the order of the mesh.
std::vector<RoofTriangle> RoofTrianglesOf(const BuildingMesh& mesh) {
    std::vector<RoofTriangle> triangles;
    for (const MeshPiece& piece : mesh.mPieces) {
        if (!IsRoof(piece.mKind)) {
            continue;
        }
        for (std::size_t t = piece.mFirstTriangle; t < piece.mFirstTriangle + piece.mTriangleCount;
             ++t) {
            RoofTriangle triangle{};
            for (std::size_t k = 0; k < triangle.size(); ++k) {
                const std::array<float, 3>& position =
                    mesh.mPoints[mesh.mTriangles[t].at(k)].mPosition;
                triangle.at(k) = {.mEast = static_cast<double>(position[0]),
                                  .mNorth = 0.0 - static_cast<double>(position[2]),
                                  .mUp = static_cast<double>(position[1])};
            }
            triangles.push_back(triangle);
        }
    }
    return triangles;
}

// A straight piece of a ridge, seen from above.
struct RidgePiece {
    GroundPoint mStart;
    GroundPoint mEnd;
};

double LengthOf(const RidgePiece& ridge) noexcept {
    const double east = ridge.mEnd.mEast - ridge.mStart.mEast;
    const double north = ridge.mEnd.mNorth - ridge.mStart.mNorth;
    return std::sqrt((east * east) + (north * north));
}

// The ridge that `piece` belongs to: `piece` with every one of `pieces` that goes on along its
// line, since a ridge has a point where another one meets it.
RidgePiece WholeRidge(const RidgePiece& piece, const std::vector<RidgePiece>& pieces) {
    const double length = LengthOf(piece);
    const GroundPoint along{.mEast = (piece.mEnd.mEast - piece.mStart.mEast) / length,
                            .mNorth = (piece.mEnd.mNorth - piece.mStart.mNorth) / length};
    // Where a point lies along the line, and how far to its left.
    const auto onLine = [&](const GroundPoint& point) {
        const double east = point.mEast - piece.mStart.mEast;
        const double north = point.mNorth - piece.mStart.mNorth;
        return std::array{(east * along.mEast) + (north * along.mNorth),
                          (north * along.mEast) - (east * along.mNorth)};
    };
    double fromM = 0.0;
    double toM = length;
    bool longer = true;
    while (longer) {
        longer = false;
        for (const RidgePiece& other : pieces) {
            const auto [startM, startLeftM] = onLine(other.mStart);
            const auto [endM, endLeftM] = onLine(other.mEnd);
            const auto [lowM, highM] = std::minmax({startM, endM});
            const bool goesOn = std::abs(startLeftM) <= kSameM && std::abs(endLeftM) <= kSameM &&
                                lowM <= toM + kSameM && highM >= fromM - kSameM;
            if (goesOn && (lowM < fromM || highM > toM)) {
                fromM = std::min(fromM, lowM);
                toM = std::max(toM, highM);
                longer = true;
            }
        }
    }
    const auto at = [&](double alongM) {
        return GroundPoint{.mEast = piece.mStart.mEast + (alongM * along.mEast),
                           .mNorth = piece.mStart.mNorth + (alongM * along.mNorth)};
    };
    return {.mStart = at(fromM), .mEnd = at(toM)};
}

// The middle of the longest ridge at the height `highestM`, the first in the order of the mesh of
// those as long, or the first point at that height when no ridge lies there, as on a pyramid.
GroundPoint MiddleOfHighestRidge(const std::vector<RoofTriangle>& roof, double highestM) {
    const auto isHighest = [highestM](const SpacePoint& point) {
        return point.mUp >= highestM - kSameM;
    };
    std::vector<RidgePiece> pieces;
    std::vector<GroundPoint> points;
    for (const RoofTriangle& triangle : roof) {
        for (std::size_t k = 0; k < triangle.size(); ++k) {
            const SpacePoint& a = triangle.at(k);
            const SpacePoint& b = triangle.at((k + 1) % triangle.size());
            if (!isHighest(a)) {
                continue;
            }
            points.push_back({.mEast = a.mEast, .mNorth = a.mNorth});
            const RidgePiece piece{.mStart = points.back(),
                                   .mEnd = {.mEast = b.mEast, .mNorth = b.mNorth}};
            if (isHighest(b) && LengthOf(piece) > kSameM) {
                pieces.push_back(piece);
            }
        }
    }
    GroundPoint middle = points.empty() ? GroundPoint{} : points.front();
    double longestM = 0.0;
    for (const RidgePiece& piece : pieces) {
        const RidgePiece ridge = WholeRidge(piece, pieces);
        const double lengthM = LengthOf(ridge);
        if (lengthM > longestM + kSameM) {
            longestM = lengthM;
            middle = {.mEast = (ridge.mStart.mEast + ridge.mEnd.mEast) / 2.0,
                      .mNorth = (ridge.mStart.mNorth + ridge.mEnd.mNorth) / 2.0};
        }
    }
    return middle;
}

// The part of the polygon `corners` that lies on the inner side of `wall`.
std::vector<SpacePoint> CutBehind(const std::vector<SpacePoint>& corners, const BodyWall& wall) {
    const auto insideM = [&wall](const SpacePoint& point) {
        return ((point.mNorth - wall.mStart.mNorth) * wall.mAlong.mEast) -
               ((point.mEast - wall.mStart.mEast) * wall.mAlong.mNorth);
    };
    std::vector<SpacePoint> kept;
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const SpacePoint& a = corners[i];
        const SpacePoint& b = corners[(i + 1) % corners.size()];
        const double aM = insideM(a);
        const double bM = insideM(b);
        if (aM >= 0.0) {
            kept.push_back(a);
        }
        if ((aM < 0.0) != (bM < 0.0)) {
            const double share = aM / (aM - bM);
            kept.push_back({.mEast = a.mEast + (share * (b.mEast - a.mEast)),
                            .mNorth = a.mNorth + (share * (b.mNorth - a.mNorth)),
                            .mUp = a.mUp + (share * (b.mUp - a.mUp))});
        }
    }
    return kept;
}

// The lowest height of the roof under `square`, counter-clockwise, or `highestM` when none is
// there.
double LowestRoofUnder(const std::array<GroundPoint, 4>& square,
                       const std::vector<RoofTriangle>& roof, double highestM) {
    double lowestM = highestM;
    for (const RoofTriangle& triangle : roof) {
        std::vector<SpacePoint> part(triangle.begin(), triangle.end());
        for (std::size_t i = 0; i < square.size(); ++i) {
            part = CutBehind(part, WallBetween(square.at(i), square.at((i + 1) % square.size())));
        }
        for (const SpacePoint& point : part) {
            lowestM = std::min(lowestM, point.mUp);
        }
    }
    return lowestM;
}

} // namespace

FacadeMesh MakeTownHallTurret(const Building& building, const BuildingMesh& mesh) {
    const std::vector<RoofTriangle> roof = RoofTrianglesOf(mesh);
    if (mesh.mRoof == RoofKind::Flat || roof.empty()) {
        return {};
    }
    double highestM = roof.front().front().mUp;
    for (const RoofTriangle& triangle : roof) {
        for (const SpacePoint& point : triangle) {
            highestM = std::max(highestM, point.mUp);
        }
    }
    const GroundPoint middle = MiddleOfHighestRidge(roof, highestM);
    const std::vector<EdgeSide> sides = SidesAlongLines(building.mOutline, building.mSides);
    const Ridge ridge = RidgeOf(building.mOutline, sides);
    const auto east = static_cast<double>(ridge.mEast);
    const auto north = static_cast<double>(ridge.mNorth);
    const double length = std::sqrt((east * east) + (north * north));
    const GroundPoint along{.mEast = east / length, .mNorth = north / length};
    const GroundPoint across{.mEast = -along.mNorth, .mNorth = along.mEast};
    const double half = kTurretSideM / 2.0;
    const auto corner = [&](double a, double b) {
        return GroundPoint{.mEast = middle.mEast + (a * along.mEast) + (b * across.mEast),
                           .mNorth = middle.mNorth + (a * along.mNorth) + (b * across.mNorth)};
    };
    const std::array<GroundPoint, 4> square = {corner(-half, -half), corner(half, -half),
                                               corner(half, half), corner(-half, half)};
    const double bottomM =
        std::min(highestM - kBelowRidgeM, LowestRoofUnder(square, roof, highestM) - kIntoRoofM);
    const double topM = highestM + kAboveRoofM;
    std::vector<SolidFace> faces;
    AddWalls(ColourIndex("white"), square, bottomM, topM, faces);
    AddPyramid(ColourIndex("slate"), square, topM,
               {middle.mEast, middle.mNorth, topM + (kPyramidSlope * half)}, faces);
    std::vector<const SolidFace*> pointers;
    pointers.reserve(faces.size());
    for (const SolidFace& face : faces) {
        pointers.push_back(&face);
    }
    return MeshOfFaces(pointers);
}

} // namespace CityGrammar::Detail
