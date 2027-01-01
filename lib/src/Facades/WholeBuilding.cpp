#include "Facades/WholeBuilding.hpp"

#include "Buildings/BuildingMesh.hpp"
#include "Buildings/Gables.hpp"
#include "Facades/BuildingAdditions.hpp"
#include "Facades/Facade.hpp"
#include "Facades/FacadeShapes.hpp"
#include "Facades/FaceMesh.hpp"
#include "Facades/GablesAndRoof.hpp"
#include "Facades/SurfaceRules.hpp"
#include "Facades/Turret.hpp"
#include "Facades/WallFrame.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Colours.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

using Position = std::array<float, 3>;

// How much longer, in metres, one wall must be than another to count as the longer one for the
// door of a shed or a garage.
constexpr double kLongerWallM = 0.01;

// Triangles of one colour with points of their own.
struct Chunk {
    std::size_t mColour = 0;
    std::vector<MeshPoint> mPoints;
    std::vector<std::array<std::uint32_t, 3>> mTriangles;
};

// The chunks joined into one mesh, by colour in the order of Colours(), and in their own order
// within a colour.
FacadeMesh Join(std::vector<Chunk> chunks) {
    std::ranges::stable_sort(chunks, {}, &Chunk::mColour);
    FacadeMesh mesh;
    for (const Chunk& chunk : chunks) {
        if (chunk.mTriangles.empty()) {
            continue;
        }
        if (mesh.mParts.empty() || mesh.mParts.back().mColour != chunk.mColour) {
            mesh.mParts.push_back(FacadePart{.mColour = chunk.mColour,
                                             .mFirstPoint = mesh.mPoints.size(),
                                             .mFirstTriangle = mesh.mTriangles.size()});
        }
        const auto first = static_cast<std::uint32_t>(mesh.mPoints.size());
        mesh.mPoints.insert(mesh.mPoints.end(), chunk.mPoints.begin(), chunk.mPoints.end());
        for (std::array<std::uint32_t, 3> triangle : chunk.mTriangles) {
            for (std::uint32_t& index : triangle) {
                index += first;
            }
            mesh.mTriangles.push_back(triangle);
        }
        FacadePart& part = mesh.mParts.back();
        part.mPointCount += chunk.mPoints.size();
        part.mTriangleCount += chunk.mTriangles.size();
    }
    return mesh;
}

// Adds the points and triangles of `mesh` from `firstPoint` and `firstTriangle` on, `pointCount`
// and `triangleCount` of them, as a chunk of `colour`. MeshPiece and FacadePart both say so.
template <class Mesh, class Part>
void AddChunk(std::size_t colour, const Mesh& mesh, const Part& part, std::vector<Chunk>& chunks) {
    Chunk chunk{.mColour = colour, .mPoints = {}, .mTriangles = {}};
    const auto begin = mesh.mPoints.begin() + static_cast<std::ptrdiff_t>(part.mFirstPoint);
    chunk.mPoints.assign(begin, begin + static_cast<std::ptrdiff_t>(part.mPointCount));
    const auto first = static_cast<std::uint32_t>(part.mFirstPoint);
    for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount; ++t) {
        std::array<std::uint32_t, 3> triangle = mesh.mTriangles[t];
        for (std::uint32_t& index : triangle) {
            index -= first;
        }
        chunk.mTriangles.push_back(triangle);
    }
    chunks.push_back(std::move(chunk));
}

void AddChunks(const FacadeMesh& mesh, std::vector<Chunk>& chunks) {
    for (const FacadePart& part : mesh.mParts) {
        AddChunk(part.mColour, mesh, part, chunks);
    }
}

// Adds the convex face `corners`, counter-clockwise, to `chunk` as a fan of triangles from its
// first corner, with the normal `normal`.
void AddFan(const std::vector<Position>& corners, const Position& normal, Chunk& chunk) {
    const auto first = static_cast<std::uint32_t>(chunk.mPoints.size());
    for (const Position& corner : corners) {
        chunk.mPoints.push_back(MeshPoint{.mPosition = corner, .mNormal = normal});
    }
    for (std::uint32_t i = 1; i + 1 < corners.size(); ++i) {
        chunk.mTriangles.push_back({first, first + i, first + i + 1});
    }
}

// Where the side between `a` and `b`, one below `cutM` and one above it, crosses that height.
// It is worked out from the lesser of the two positions, so that the two triangles beside the side
// get the very same point, and on an upright side it keeps east and south as they are.
Position CrossingOf(Position a, Position b, float cutM) noexcept {
    if (b < a) {
        std::swap(a, b);
    }
    const double t = (static_cast<double>(cutM) - static_cast<double>(a[1])) /
                     (static_cast<double>(b[1]) - static_cast<double>(a[1]));
    const auto along = [t, &a, &b](std::size_t axis) {
        return static_cast<float>(
            static_cast<double>(a[axis]) +
            (t * (static_cast<double>(b[axis]) - static_cast<double>(a[axis]))));
    };
    return {along(0), cutM, along(2)};
}

// Adds the piece `piece` of `mesh` to `below` and `above`, cut at the height `cutM`: what lies
// below it to `below`, and what lies above to `above`.
void AddCutPiece(const BuildingMesh& mesh, const MeshPiece& piece, float cutM, Chunk& below,
                 Chunk& above) {
    for (std::size_t t = piece.mFirstTriangle; t < piece.mFirstTriangle + piece.mTriangleCount;
         ++t) {
        std::array<Position, 3> corners{};
        std::array<int, 3> signs{};
        bool anyBelow = false;
        bool anyAbove = false;
        for (std::size_t k = 0; k < 3; ++k) {
            corners[k] = mesh.mPoints[mesh.mTriangles[t][k]].mPosition;
            signs[k] = corners[k][1] < cutM ? -1 : (corners[k][1] > cutM ? 1 : 0);
            anyBelow = anyBelow || signs[k] < 0;
            anyAbove = anyAbove || signs[k] > 0;
        }
        const Position& normal = mesh.mPoints[mesh.mTriangles[t][0]].mNormal;
        if (!anyBelow || !anyAbove) {
            AddFan({corners.begin(), corners.end()}, normal, anyBelow ? below : above);
            continue;
        }
        std::vector<Position> lower;
        std::vector<Position> upper;
        for (std::size_t k = 0; k < 3; ++k) {
            const std::size_t next = (k + 1) % 3;
            if (signs[k] <= 0) {
                lower.push_back(corners[k]);
            }
            if (signs[k] >= 0) {
                upper.push_back(corners[k]);
            }
            if (signs[k] * signs[next] < 0) {
                const Position crossing = CrossingOf(corners[k], corners[next], cutM);
                lower.push_back(crossing);
                upper.push_back(crossing);
            }
        }
        AddFan(lower, normal, below);
        AddFan(upper, normal, above);
    }
}

// The colour of a piece of `mesh` that stands on an edge whose side is `side`, or on none: for a
// wall below the eaves, that above the top of the ground floor.
std::size_t ColourOfPiece(PieceKind kind, std::optional<EdgeSide> side, RoofKind roof,
                          const BuildingLook& look, std::size_t fireWall) noexcept {
    switch (kind) {
    case PieceKind::FirstSlope:
        return roof == RoofKind::SteepToStreet && side != EdgeSide::Street ? look.mUpperRoofColour
                                                                           : look.mRoofColour;
    case PieceKind::SecondSlope:
        return look.mUpperRoofColour;
    case PieceKind::FlatRoof:
        return look.mRoofColour;
    case PieceKind::WallBelowEaves:
    case PieceKind::WallAboveEaves:
        return side == EdgeSide::SharedWall ? fireWall : look.mWallColour;
    case PieceKind::Upright:
    case PieceKind::Parapet:
        break;
    }
    return look.mWallColour;
}

// Whether the building is plain, a shed or a garage, and which: the Shape of its door, or none.
std::optional<std::string_view> DoorShapeOf(const FactValues& facts) noexcept {
    const auto* part = std::get_if<std::string>(&facts.Get("building.part"));
    if (part != nullptr && *part == "shed") {
        return "Door";
    }
    if (part != nullptr && *part == "garage") {
        return "Gateway";
    }
    return std::nullopt;
}

// The edge that the door of a shed or a garage goes on: its longest wall at the street, or its
// longest free wall where none is, the first of those as long to kLongerWallM. None when every
// wall is shared.
std::optional<std::size_t> DoorEdgeOf(const Building& building,
                                      const std::vector<EdgeSide>& sides) {
    const Ring& outline = building.mOutline;
    const bool anyStreet = std::ranges::find(sides, EdgeSide::Street) != sides.end();
    std::optional<std::size_t> best;
    double bestM = 0.0;
    for (std::size_t edge = 0; edge < outline.size(); ++edge) {
        if (sides[edge] == EdgeSide::SharedWall || (anyStreet && sides[edge] != EdgeSide::Street)) {
            continue;
        }
        const double lengthM =
            WallFrame(outline[edge], outline[(edge + 1) % outline.size()], building.mZero)
                .LengthM();
        if (!best.has_value() || lengthM > bestM + kLongerWallM) {
            best = edge;
            bestM = lengthM;
        }
    }
    return best;
}

// The door `shape` of a shed or a garage, made by AddShape on the whole wall of `edge` below the
// eaves.
FacadeMesh DoorOf(std::string_view shape, const Building& building, std::size_t edge, EdgeSide side,
                  const FactValues& facts, const BuildingLook& look, LevelOfDetail detail) {
    const Ring& outline = building.mOutline;
    const WallFrame frame(outline[edge], outline[(edge + 1) % outline.size()], building.mZero);
    const ShapeSettings settings{.mDetail = detail,
                                 .mAtStreet = side == EdgeSide::Street,
                                 .mLook = look,
                                 .mGroundFloorHeightM =
                                     NumberFact(facts, "building.ground_floor_height")};
    const ShapePiece piece{
        .mLeftM = 0.0,
        .mRightM = frame.LengthM(),
        .mBottomM = 0.0,
        .mTopM = building.mEavesM,
        .mFloorM = std::min(NumberFact(facts, "building.base_height"), building.mEavesM),
        .mStorey = 1};
    std::vector<ShapeFace> faces;
    AddShape(shape, piece, settings, faces);
    std::vector<MeshFace> meshFaces;
    meshFaces.reserve(faces.size());
    for (const ShapeFace& face : faces) {
        meshFaces.push_back(MeshFace{
            .mColour = face.mColour,
            .mPositions = {frame.PositionOf(face.mCorners[0]), frame.PositionOf(face.mCorners[1]),
                           frame.PositionOf(face.mCorners[2]), frame.PositionOf(face.mCorners[3])},
            .mNormal = frame.NormalOf(face.mSide)});
    }
    return MeshOf(std::move(meshFaces));
}

} // namespace

FacadeMesh ColourWallsAndRoof(const Building& building, const BuildingMesh& mesh,
                              const BuildingLook& look, double groundFloorTopM) {
    const std::vector<EdgeSide> sides = SidesAlongLines(building.mOutline, building.mSides);
    const std::size_t fireWall = ColourIndex("fire_wall");
    const auto cutM = static_cast<float>(groundFloorTopM);
    // The Layout rounds the eaves to its grid, so they may lie a little above a ground floor that
    // reaches them.
    const bool reachesEaves = groundFloorTopM >= building.mEavesM - GuToMetres(kFacadeRoundingGu);
    const bool cut = look.mGroundFloorColour != look.mWallColour && !reachesEaves &&
                     cutM > static_cast<float>(building.mWallBottomM);
    std::vector<Chunk> chunks;
    for (const MeshPiece& piece : mesh.mPieces) {
        const std::optional<EdgeSide> side =
            piece.mEdge.has_value() ? std::optional<EdgeSide>(sides[*piece.mEdge]) : std::nullopt;
        if (piece.mKind != PieceKind::WallBelowEaves) {
            AddChunk(ColourOfPiece(piece.mKind, side, mesh.mRoof, look, fireWall), mesh, piece,
                     chunks);
            continue;
        }
        const bool shared = side == EdgeSide::SharedWall;
        const std::size_t lower = shared ? fireWall : look.mGroundFloorColour;
        const std::size_t upper = shared ? fireWall : look.mWallColour;
        if (!cut) {
            AddChunk(reachesEaves ? lower : upper, mesh, piece, chunks);
            continue;
        }
        Chunk below{.mColour = lower, .mPoints = {}, .mTriangles = {}};
        Chunk above{.mColour = upper, .mPoints = {}, .mTriangles = {}};
        AddCutPiece(mesh, piece, cutM, below, above);
        chunks.push_back(std::move(below));
        chunks.push_back(std::move(above));
    }
    return Join(std::move(chunks));
}

FacadeMesh JoinMeshes(std::span<const FacadeMesh> meshes) {
    std::vector<Chunk> chunks;
    for (const FacadeMesh& mesh : meshes) {
        AddChunks(mesh, chunks);
    }
    return Join(std::move(chunks));
}

Result<WholeBuilding> MakeWholeBuilding(const WholeBuildingInput& input, Evaluator& evaluator,
                                        const DistrictKind& kind) noexcept {
    const Building& building = input.mBuilding;
    const FactValues& facts = input.mFacts;
    const Place& place = input.mPlace;
    const LevelOfDetail detail = input.mDetail;
    const BuildingLook look = WorkOutBuildingLook(evaluator, kind, facts, place);
    const BuildingMesh mesh = MakeBuildingMesh(building);
    const double groundFloorTopM = NumberFact(facts, "building.base_height") +
                                   NumberFact(facts, "building.ground_floor_height");
    const std::vector<EdgeSide> sides = SidesAlongLines(building.mOutline, building.mSides);
    const Ring& outline = building.mOutline;

    std::vector<Chunk> chunks;
    AddChunks(ColourWallsAndRoof(building, mesh, look, groundFloorTopM), chunks);
    if (const std::optional<std::string_view> door = DoorShapeOf(facts)) {
        const std::optional<std::size_t> edge = DoorEdgeOf(building, sides);
        if (edge.has_value() && detail != LevelOfDetail::WallsAndRoofs) {
            AddChunks(DoorOf(*door, building, *edge, sides[*edge], facts, look, detail), chunks);
        }
    } else {
        for (std::size_t edge = 0; edge < outline.size(); ++edge) {
            const FacadeWall wall{.mStart = outline[edge],
                                  .mEnd = outline[(edge + 1) % outline.size()],
                                  .mZero = building.mZero,
                                  .mEavesM = building.mEavesM,
                                  .mSide = sides[edge]};
            Place wallPlace = place;
            wallPlace.mPiece = KeyOfPart(place.mPiece, edge);
            Result<FacadeMesh> facade =
                MakeFacade(wall, evaluator, kind, facts, look, wallPlace, detail);
            if (!facade.has_value()) {
                return Unexpected(std::move(facade).error());
            }
            AddChunks(*facade, chunks);
        }
        Result<FacadeMesh> gablesAndRoof =
            MakeGablesAndRoof(building, mesh, evaluator, kind, facts, look, place, detail);
        if (!gablesAndRoof.has_value()) {
            return Unexpected(std::move(gablesAndRoof).error());
        }
        AddChunks(*gablesAndRoof, chunks);
    }
    AddChunks(MakeBuildingAdditions(building, mesh, look, detail), chunks);
    if (input.mTownHallTurret) {
        AddChunks(MakeTownHallTurret(building, mesh), chunks);
    }
    return WholeBuilding{.mMesh = Join(std::move(chunks)),
                         .mRoof = mesh.mRoof,
                         .mIsSimplerRoof = mesh.mIsSimplerRoof};
}

} // namespace CityGrammar::Detail
