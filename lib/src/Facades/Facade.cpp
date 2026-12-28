#include "Facades/Facade.hpp"

#include "Basics/Assert.hpp"
#include "Buildings/BuildingMesh.hpp"
#include "Facades/FacadeShapes.hpp"
#include "Facades/SurfaceRules.hpp"
#include "Facades/WallFrame.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// A number fact of the building, which the caller has set.
double NumberFact(const FactValues& facts, std::string_view name) noexcept {
    const auto* value = std::get_if<double>(&facts.Get(name));
    CITY_GRAMMAR_ASSERT(value != nullptr, "the fact is a number");
    return value != nullptr ? *value : 0.0;
}

// The heights of the storeys of a building, in metres.
struct Storeys {
    // Where the ground floor ends, and the floor it stands on.
    double mGroundFloorTopM = 0.0;
    double mGroundFloorM = 0.0;
    double mStoreyHeightM = 0.0;
    std::size_t mCount = 1;

    // The number of the storey that the height `upM` lies in.
    [[nodiscard]] std::size_t NumberAt(double upM) const noexcept {
        if (upM < mGroundFloorTopM) {
            return 1;
        }
        if (!(mStoreyHeightM > 0.0)) {
            return mCount;
        }
        const double above = std::floor((upM - mGroundFloorTopM) / mStoreyHeightM);
        if (above >= static_cast<double>(mCount)) {
            return mCount;
        }
        return std::min(mCount, 2 + static_cast<std::size_t>(above));
    }

    // The height of the floor of storey `number`, in metres.
    [[nodiscard]] double FloorOf(std::size_t number) const noexcept {
        if (number <= 1) {
            return mGroundFloorM;
        }
        return mGroundFloorTopM + (static_cast<double>(number - 2) * mStoreyHeightM);
    }
};

Storeys StoreysOf(const FactValues& facts) noexcept {
    const double baseM = NumberFact(facts, "building.base_height");
    const double storeys = std::floor(NumberFact(facts, "building.storeys"));
    return Storeys{.mGroundFloorTopM = baseM + NumberFact(facts, "building.ground_floor_height"),
                   .mGroundFloorM = baseM,
                   .mStoreyHeightM = NumberFact(facts, "building.storey_height"),
                   .mCount = storeys >= 1.0 ? static_cast<std::size_t>(storeys) : 1};
}

// A wall that the rules of `buildings` are carried out on: the facts of each piece, from its
// storey, and the faces of its Shapes.
class WallSurface final : public Surface {
public:
    WallSurface(const FactValues& facts, const ShapeSettings& settings, bool atStreet) noexcept
        : mFacts(facts), mSettings(settings), mStoreys(StoreysOf(facts)),
          mWallFaces(atStreet ? "street" : "courtyard") {}

    // The facts on `piece`: the building's, and those of its storey and wall.
    [[nodiscard]] FactValues FactsOf(const RulePiece& piece) const override {
        FactValues facts = mFacts;
        const std::size_t storey = StoreyOf(piece);
        facts.Set("wall.faces", std::string(mWallFaces));
        facts.Set("storey.number", static_cast<double>(storey));
        facts.Set("storey.top", storey == mStoreys.mCount);
        return facts;
    }

    void MakeShape(std::string_view shape, const RulePiece& piece) override {
        const std::size_t storey = StoreyOf(piece);
        const ShapePiece shapePiece{.mLeftM = piece.mLeftM,
                                    .mRightM = piece.mRightM,
                                    .mBottomM = piece.mBottomM,
                                    .mTopM = piece.mTopM,
                                    .mFloorM = std::max(mStoreys.FloorOf(storey), piece.mBottomM),
                                    .mStorey = storey};
        AddShape(shape, shapePiece, mSettings, mFaces);
    }

    // The faces of the Shapes.
    std::vector<WallFace>& Faces() noexcept { return mFaces; }

private:
    [[nodiscard]] std::size_t StoreyOf(const RulePiece& piece) const noexcept {
        return mStoreys.NumberAt((piece.mBottomM + piece.mTopM) / 2.0);
    }

    const FactValues& mFacts;
    const ShapeSettings& mSettings;
    Storeys mStoreys;
    std::string_view mWallFaces;
    std::vector<WallFace> mFaces = {};
};

// The mesh of `faces`, joined by colour in the order of Colours(), and in their own order within a
// colour.
FacadeMesh MeshOf(std::vector<WallFace>& faces, const WallFrame& frame) {
    std::ranges::stable_sort(faces, {}, &WallFace::mColour);
    FacadeMesh mesh;
    mesh.mPoints.reserve(faces.size() * 4);
    mesh.mTriangles.reserve(faces.size() * 2);
    for (const WallFace& face : faces) {
        if (mesh.mParts.empty() || mesh.mParts.back().mColour != face.mColour) {
            mesh.mParts.push_back(FacadePart{.mColour = face.mColour,
                                             .mFirstPoint = mesh.mPoints.size(),
                                             .mFirstTriangle = mesh.mTriangles.size()});
        }
        const auto first = static_cast<std::uint32_t>(mesh.mPoints.size());
        const std::array<float, 3> normal = frame.NormalOf(face.mSide);
        for (const WallPoint& corner : face.mCorners) {
            mesh.mPoints.push_back(
                MeshPoint{.mPosition = frame.PositionOf(corner), .mNormal = normal});
        }
        mesh.mTriangles.push_back({first, first + 1, first + 2});
        mesh.mTriangles.push_back({first, first + 2, first + 3});
        FacadePart& part = mesh.mParts.back();
        part.mPointCount += 4;
        part.mTriangleCount += 2;
    }
    return mesh;
}

} // namespace

Result<FacadeMesh> MakeFacade(const FacadeWall& wall, Evaluator& evaluator,
                              const DistrictKind& kind, const FactValues& facts,
                              const BuildingLook& look, const Place& place,
                              LevelOfDetail detail) noexcept {
    CITY_GRAMMAR_ASSERT(wall.mEavesM > 0.0, "a wall has a height");
    if (wall.mSide == EdgeSide::SharedWall || detail == LevelOfDetail::WallsAndRoofs) {
        return FacadeMesh{};
    }
    const bool atStreet = wall.mSide == EdgeSide::Street;
    const std::optional<std::size_t> rule =
        FindRule(kind, atStreet ? "StreetWall" : "CourtyardWall");
    if (!rule.has_value()) {
        return FacadeMesh{};
    }
    const WallFrame frame(wall.mStart, wall.mEnd, wall.mZero);
    const ShapeSettings settings{.mDetail = detail,
                                 .mAtStreet = atStreet,
                                 .mLook = look,
                                 .mGroundFloorHeightM =
                                     NumberFact(facts, "building.ground_floor_height")};
    WallSurface surface(facts, settings, atStreet);
    const RulePiece whole{.mLeftM = 0.0,
                          .mRightM = frame.LengthM(),
                          .mBottomM = 0.0,
                          .mTopM = wall.mEavesM,
                          .mKey = place.mPiece};
    if (std::optional<Error> error =
            CarryOutRules(*rule, whole, "wall", evaluator, kind, place, surface)) {
        return Unexpected(std::move(*error));
    }
    return MeshOf(surface.Faces(), frame);
}

} // namespace CityGrammar::Detail
