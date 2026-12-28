#include "Facades/Turret.hpp"

#include "Basics/Assert.hpp"
#include "Buildings/BuildingMesh.hpp"
#include "Buildings/Gables.hpp"
#include "Facades/Facade.hpp"
#include "Facades/Solids.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/Colours.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// How far the walls begin below the highest point of the roof and end above it, in metres, and
// the slope of the pyramid on them.
constexpr double kBelowRoofM = 1.0;
constexpr double kAboveRoofM = 2.6;
constexpr double kPyramidSlope = 2.2;
// How much lower than the highest point of the roof a point may be and still be as high, in
// metres: the mesh's points are `float`s.
constexpr double kAsHighM = 0.001;

std::size_t ColourIndex(std::string_view name) noexcept {
    const std::optional<std::size_t> index = FindColour(name);
    CITY_GRAMMAR_ASSERT(index.has_value(), "the colour exists");
    return index.value_or(0);
}

bool IsRoof(PieceKind kind) noexcept {
    return kind != PieceKind::WallBelowEaves && kind != PieceKind::WallAboveEaves &&
           kind != PieceKind::Parapet;
}

} // namespace

FacadeMesh MakeTownHallTurret(const Building& building, const BuildingMesh& mesh) {
    if (mesh.mRoof == RoofKind::Flat) {
        return {};
    }
    const std::vector<EdgeSide> sides = SidesAlongLines(building.mOutline, building.mSides);
    const Ridge ridge = RidgeOf(building.mOutline, sides);
    const auto east = static_cast<double>(ridge.mEast);
    const auto north = static_cast<double>(ridge.mNorth);
    const double length = std::sqrt((east * east) + (north * north));
    const FlatPoint along{.mEast = east / length, .mNorth = north / length};
    const FlatPoint across{.mEast = -along.mNorth, .mNorth = along.mEast};
    // The highest height of the roof, and the points at it that lie furthest apart along the ridge.
    double highestM = -1e300;
    for (const MeshPiece& piece : mesh.mPieces) {
        for (std::size_t p = piece.mFirstPoint; p < piece.mFirstPoint + piece.mPointCount; ++p) {
            if (IsRoof(piece.mKind)) {
                highestM = std::max(highestM, static_cast<double>(mesh.mPoints[p].mPosition[1]));
            }
        }
    }
    std::optional<FlatPoint> first;
    std::optional<FlatPoint> last;
    const auto alongOf = [&along](const FlatPoint& point) {
        return (point.mEast * along.mEast) + (point.mNorth * along.mNorth);
    };
    for (const MeshPiece& piece : mesh.mPieces) {
        for (std::size_t p = piece.mFirstPoint; p < piece.mFirstPoint + piece.mPointCount; ++p) {
            const std::array<float, 3>& position = mesh.mPoints[p].mPosition;
            if (!IsRoof(piece.mKind) || static_cast<double>(position[1]) < highestM - kAsHighM) {
                continue;
            }
            const FlatPoint point{.mEast = static_cast<double>(position[0]),
                                  .mNorth = 0.0 - static_cast<double>(position[2])};
            if (!first.has_value() || alongOf(point) < alongOf(*first)) {
                first = point;
            }
            if (!last.has_value() || alongOf(point) > alongOf(*last)) {
                last = point;
            }
        }
    }
    if (!first.has_value() || !last.has_value()) {
        return {};
    }
    const FlatPoint middle{.mEast = (first->mEast + last->mEast) / 2.0,
                           .mNorth = (first->mNorth + last->mNorth) / 2.0};
    const double half = kTurretSideM / 2.0;
    const auto corner = [&](double a, double b) {
        return FlatPoint{.mEast = middle.mEast + (a * along.mEast) + (b * across.mEast),
                         .mNorth = middle.mNorth + (a * along.mNorth) + (b * across.mNorth)};
    };
    const std::array<FlatPoint, 4> square = {corner(-half, -half), corner(half, -half),
                                             corner(half, half), corner(-half, half)};
    const double topM = highestM + kAboveRoofM;
    std::vector<SolidFace> faces;
    AddWalls(ColourIndex("white"), square, highestM - kBelowRoofM, topM, faces);
    AddPyramid(ColourIndex("slate"), square, topM,
               {middle.mEast, middle.mNorth, topM + (kPyramidSlope * half)}, faces);
    std::vector<const SolidFace*> pointers;
    for (const SolidFace& face : faces) {
        pointers.push_back(&face);
    }
    return MeshOfFaces(pointers);
}

} // namespace CityGrammar::Detail
