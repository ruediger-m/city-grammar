#include "Facades/Solids.hpp"

#include "Basics/Assert.hpp"
#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"
#include "Facades/FacadeShapes.hpp"
#include "Rules/Colours.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The position of a point of a mesh: x to the east, y up, z to the south.
std::array<double, 3> MeshPositionOf(const SpacePoint& point) noexcept {
    return {point.mEast, point.mUp, 0.0 - point.mNorth};
}

std::array<double, 3> CrossOf(const std::array<double, 3>& a,
                              const std::array<double, 3>& b) noexcept {
    return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]),
            (a[0] * b[1]) - (a[1] * b[0])};
}

// Twice the area of the triangle a, b, c times its normal.
std::array<double, 3> TwiceAreaNormal(const std::array<double, 3>& a,
                                      const std::array<double, 3>& b,
                                      const std::array<double, 3>& c) noexcept {
    return CrossOf({b[0] - a[0], b[1] - a[1], b[2] - a[2]},
                   {c[0] - a[0], c[1] - a[1], c[2] - a[2]});
}

double LengthSquared(const std::array<double, 3>& v) noexcept {
    return (v[0] * v[0]) + (v[1] * v[1]) + (v[2] * v[2]);
}

std::array<double, 3> FloatsOf(const std::array<float, 3>& position) noexcept {
    return {static_cast<double>(position[0]), static_cast<double>(position[1]),
            static_cast<double>(position[2])};
}

} // namespace

double Dot(const GroundPoint& a, const GroundPoint& b) noexcept {
    return (a.mEast * b.mEast) + (a.mNorth * b.mNorth);
}

GroundPoint Minus(const GroundPoint& a, const GroundPoint& b) noexcept {
    return {.mEast = a.mEast - b.mEast, .mNorth = a.mNorth - b.mNorth};
}

SpacePoint BodyWall::At(double alongM, double upM, double outM) const noexcept {
    // Out is the right of the direction along the wall.
    return {.mEast = mStart.mEast + (alongM * mAlong.mEast) + (outM * mAlong.mNorth),
            .mNorth = mStart.mNorth + (alongM * mAlong.mNorth) - (outM * mAlong.mEast),
            .mUp = upM};
}

BodyWall WallBetween(GroundPoint start, GroundPoint end) noexcept {
    const double east = end.mEast - start.mEast;
    const double north = end.mNorth - start.mNorth;
    const double length = std::sqrt((east * east) + (north * north));
    CITY_GRAMMAR_ASSERT(length > 0.0, "a wall has a length");
    return {.mStart = start,
            .mAlong = {.mEast = east / length, .mNorth = north / length},
            .mLengthM = length};
}

SolidFace ConvexFace(std::size_t colour, std::vector<SpacePoint> corners) {
    CITY_GRAMMAR_ASSERT(corners.size() >= 3, "a face has three corners");
    SolidFace face{.mColour = colour, .mPoints = std::move(corners), .mTriangles = {}};
    for (std::uint32_t i = 1; i + 1 < face.mPoints.size(); ++i) {
        face.mTriangles.push_back({0, i, i + 1});
    }
    return face;
}

std::optional<SolidFace> FlatFace(std::size_t colour, std::span<const SpacePoint> corners) {
    const auto lengthBetween = [](const SpacePoint& a, const SpacePoint& b) {
        const std::array<double, 3> side{b.mEast - a.mEast, b.mNorth - a.mNorth, b.mUp - a.mUp};
        return std::sqrt(LengthSquared(side));
    };
    std::vector<SpacePoint> kept;
    for (const SpacePoint& corner : corners) {
        if (kept.empty() || !(lengthBetween(kept.back(), corner) < kLeastFaceSideM)) {
            kept.push_back(corner);
        }
    }
    while (kept.size() > 1 && lengthBetween(kept.back(), kept.front()) < kLeastFaceSideM) {
        kept.pop_back();
    }
    const std::size_t count = kept.size();
    if (count < 3) {
        return std::nullopt;
    }
    // Twice the area of the smallest triangle of the fan from each corner.
    std::vector<double> smallestOf(count, std::numeric_limits<double>::infinity());
    std::size_t best = 0;
    for (std::size_t start = 0; start < count; ++start) {
        const std::array<double, 3> from = MeshPositionOf(kept[start]);
        for (std::size_t i = 1; i + 1 < count; ++i) {
            const std::array<double, 3> twice =
                TwiceAreaNormal(from, MeshPositionOf(kept[(start + i) % count]),
                                MeshPositionOf(kept[(start + i + 1) % count]));
            smallestOf[start] = std::min(smallestOf[start], std::sqrt(LengthSquared(twice)));
        }
        if (smallestOf[start] > smallestOf[best]) {
            best = start;
        }
    }
    if (!(smallestOf[best] > kBetterFanStart * smallestOf[0])) {
        best = 0;
    }
    std::ranges::rotate(kept, kept.begin() + static_cast<std::ptrdiff_t>(best));
    return ConvexFace(colour, std::move(kept));
}

void AddWalls(std::size_t colour, std::span<const GroundPoint> base, double bottomM, double topM,
              std::vector<SolidFace>& faces) {
    for (std::size_t i = 0; i < base.size(); ++i) {
        const GroundPoint& a = base[i];
        const GroundPoint& b = base[(i + 1) % base.size()];
        faces.push_back(ConvexFace(colour, {{a.mEast, a.mNorth, bottomM},
                                            {b.mEast, b.mNorth, bottomM},
                                            {b.mEast, b.mNorth, topM},
                                            {a.mEast, a.mNorth, topM}}));
    }
}

void AddPyramid(std::size_t colour, std::span<const GroundPoint> base, double upM,
                const SpacePoint& tip, std::vector<SolidFace>& faces) {
    for (std::size_t i = 0; i < base.size(); ++i) {
        const GroundPoint& a = base[i];
        const GroundPoint& b = base[(i + 1) % base.size()];
        faces.push_back(
            ConvexFace(colour, {{a.mEast, a.mNorth, upM}, {b.mEast, b.mNorth, upM}, tip}));
    }
}

void AddBox(std::size_t colour, const BodyWall& wall, const std::array<double, 2>& alongM,
            const std::array<double, 2>& upM, const std::array<double, 2>& outM, bool withBottom,
            std::vector<SolidFace>& faces) {
    const auto [left, right] = alongM;
    const auto [bottom, top] = upM;
    const auto [back, front] = outM;
    const auto at = [&wall](double along, double up, double out) {
        return wall.At(along, up, out);
    };
    faces.push_back(ConvexFace(colour, {at(left, bottom, front), at(right, bottom, front),
                                        at(right, top, front), at(left, top, front)}));
    faces.push_back(ConvexFace(colour, {at(right, bottom, back), at(left, bottom, back),
                                        at(left, top, back), at(right, top, back)}));
    faces.push_back(ConvexFace(colour, {at(left, top, back), at(left, top, front),
                                        at(right, top, front), at(right, top, back)}));
    faces.push_back(ConvexFace(colour, {at(left, bottom, back), at(left, bottom, front),
                                        at(left, top, front), at(left, top, back)}));
    faces.push_back(ConvexFace(colour, {at(right, bottom, back), at(right, top, back),
                                        at(right, top, front), at(right, bottom, front)}));
    if (withBottom) {
        faces.push_back(ConvexFace(colour, {at(left, bottom, back), at(right, bottom, back),
                                            at(right, bottom, front), at(left, bottom, front)}));
    }
}

void AddLathe(std::size_t colour, const GroundPoint& middle, const GroundPoint& along,
              std::span<const LatheRing> rings, std::vector<SolidFace>& faces) {
    // The corners lie at 22.5 degrees and every 45 degrees on from there, counter-clockwise from
    // `along`, so the sides between them face along, across and diagonally.
    const double root2 = std::sqrt(2.0);
    const double cosine = std::sqrt(2.0 + root2) / 2.0;
    const double sine = std::sqrt(2.0 - root2) / 2.0;
    const std::array<GroundPoint, 8> turns = {{{cosine, sine},
                                               {sine, cosine},
                                               {-sine, cosine},
                                               {-cosine, sine},
                                               {-cosine, -sine},
                                               {-sine, -cosine},
                                               {sine, -cosine},
                                               {cosine, -sine}}};
    const GroundPoint left{.mEast = -along.mNorth, .mNorth = along.mEast};
    const auto corner = [&](const LatheRing& ring, std::size_t i) {
        const GroundPoint& turn = turns[i % turns.size()];
        return SpacePoint{
            .mEast = middle.mEast +
                     (ring.mRadiusM * ((turn.mEast * along.mEast) + (turn.mNorth * left.mEast))),
            .mNorth = middle.mNorth +
                      (ring.mRadiusM * ((turn.mEast * along.mNorth) + (turn.mNorth * left.mNorth))),
            .mUp = ring.mUpM};
    };
    for (std::size_t j = 0; j + 1 < rings.size(); ++j) {
        const LatheRing& lower = rings[j];
        const LatheRing& upper = rings[j + 1];
        CITY_GRAMMAR_ASSERT(lower.mRadiusM > 0.0, "only the last ring is a tip");
        for (std::size_t i = 0; i < turns.size(); ++i) {
            if (upper.mRadiusM > 0.0) {
                faces.push_back(ConvexFace(colour, {corner(lower, i), corner(lower, i + 1),
                                                    corner(upper, i + 1), corner(upper, i)}));
            } else {
                faces.push_back(ConvexFace(colour, {corner(lower, i),
                                                    corner(lower, i + 1),
                                                    {middle.mEast, middle.mNorth, upper.mUpM}}));
            }
        }
    }
}

std::vector<SolidFace> FacesOf(const BuildingMesh& mesh, std::size_t wallColour,
                               std::size_t roofColour) {
    std::vector<SolidFace> faces;
    for (const MeshPiece& piece : mesh.mPieces) {
        const bool wall = piece.mKind == PieceKind::WallBelowEaves ||
                          piece.mKind == PieceKind::WallAboveEaves ||
                          piece.mKind == PieceKind::Parapet;
        SolidFace face{.mColour = wall ? wallColour : roofColour, .mPoints = {}, .mTriangles = {}};
        for (std::size_t p = piece.mFirstPoint; p < piece.mFirstPoint + piece.mPointCount; ++p) {
            const std::array<float, 3>& position = mesh.mPoints[p].mPosition;
            face.mPoints.push_back({.mEast = static_cast<double>(position[0]),
                                    .mNorth = 0.0 - static_cast<double>(position[2]),
                                    .mUp = static_cast<double>(position[1])});
        }
        const auto first = static_cast<std::uint32_t>(piece.mFirstPoint);
        for (std::size_t t = piece.mFirstTriangle; t < piece.mFirstTriangle + piece.mTriangleCount;
             ++t) {
            const std::array<std::uint32_t, 3>& triangle = mesh.mTriangles[t];
            face.mTriangles.push_back(
                {triangle[0] - first, triangle[1] - first, triangle[2] - first});
        }
        faces.push_back(std::move(face));
    }
    return faces;
}

FacadeMesh MeshOfFaces(std::span<const SolidFace* const> faces) {
    FacadeMesh mesh;
    for (std::size_t colour = 0; colour < Colours().size(); ++colour) {
        FacadePart part{.mColour = colour,
                        .mFirstPoint = mesh.mPoints.size(),
                        .mPointCount = 0,
                        .mFirstTriangle = mesh.mTriangles.size(),
                        .mTriangleCount = 0};
        for (const SolidFace* face : faces) {
            if (face->mColour != colour) {
                continue;
            }
            std::vector<std::array<double, 3>> positions;
            std::vector<std::array<float, 3>> floats;
            for (const SpacePoint& point : face->mPoints) {
                positions.push_back(MeshPositionOf(point));
                const std::array<double, 3>& position = positions.back();
                floats.push_back({static_cast<float>(position[0]), static_cast<float>(position[1]),
                                  static_cast<float>(position[2])});
            }
            // The normal of the plane, from the triangles' areas in `double`.
            std::array<double, 3> sum{};
            std::vector<std::array<std::uint32_t, 3>> kept;
            for (const std::array<std::uint32_t, 3>& triangle : face->mTriangles) {
                const std::array<double, 3> twice = TwiceAreaNormal(
                    positions[triangle[0]], positions[triangle[1]], positions[triangle[2]]);
                for (std::size_t axis = 0; axis < 3; ++axis) {
                    sum[axis] += twice[axis];
                }
                const std::array<double, 3> asFloats =
                    TwiceAreaNormal(FloatsOf(floats[triangle[0]]), FloatsOf(floats[triangle[1]]),
                                    FloatsOf(floats[triangle[2]]));
                if (asFloats[0] != 0.0 || asFloats[1] != 0.0 || asFloats[2] != 0.0) {
                    kept.push_back(triangle);
                }
            }
            const double length =
                std::sqrt((sum[0] * sum[0]) + (sum[1] * sum[1]) + (sum[2] * sum[2]));
            if (kept.empty() || !(length > 0.0)) {
                continue;
            }
            const std::array<float, 3> normal = {static_cast<float>(sum[0] / length),
                                                 static_cast<float>(sum[1] / length),
                                                 static_cast<float>(sum[2] / length)};
            const auto first = static_cast<std::uint32_t>(mesh.mPoints.size());
            for (const std::array<float, 3>& position : floats) {
                mesh.mPoints.push_back({.mPosition = position, .mNormal = normal});
            }
            for (const std::array<std::uint32_t, 3>& triangle : kept) {
                mesh.mTriangles.push_back(
                    {first + triangle[0], first + triangle[1], first + triangle[2]});
            }
        }
        part.mPointCount = mesh.mPoints.size() - part.mFirstPoint;
        part.mTriangleCount = mesh.mTriangles.size() - part.mFirstTriangle;
        if (part.mTriangleCount > 0) {
            mesh.mParts.push_back(part);
        }
    }
    return mesh;
}

FacadeMesh MeshOfFaces(std::span<const SolidFace> faces) {
    std::vector<const SolidFace*> pointers;
    pointers.reserve(faces.size());
    for (const SolidFace& face : faces) {
        pointers.push_back(&face);
    }
    return MeshOfFaces(pointers);
}

} // namespace CityGrammar::Detail
