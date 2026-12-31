#include "Facades/Facade.hpp"

#include "Basics/Assert.hpp"
#include "Buildings/BuildingMesh.hpp"
#include "Facades/Bay.hpp"
#include "Facades/FacadeShapes.hpp"
#include "Facades/FaceMesh.hpp"
#include "Facades/SurfaceRules.hpp"
#include "Facades/WallFrame.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Colours.hpp"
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
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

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

    // The floors of the storeys above the ground floor, in metres, from the second up, without one
    // that isn't above the one before.
    [[nodiscard]] std::vector<double> UpperFloors() const {
        std::vector<double> floors;
        for (std::size_t number = 2; number <= mCount; ++number) {
            const double floorM = FloorOf(number);
            if (floors.empty() || floorM > floors.back()) {
                floors.push_back(floorM);
            }
        }
        return floors;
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
    return Storeys{.mGroundFloorTopM = baseM + NumberFact(facts, "building.ground_floor_height"),
                   .mGroundFloorM = baseM,
                   .mStoreyHeightM = NumberFact(facts, "building.storey_height"),
                   .mCount = StoreyCountOf(facts)};
}

// A wall that the rules of `buildings` are carried out on: the facts of each piece, from its
// storey, and the faces of its Shapes.
class WallSurface final : public Surface {
public:
    WallSurface(const FactValues& facts, const ShapeSettings& settings, bool atStreet) noexcept
        : mFacts(facts), mSettings(settings), mStoreys(StoreysOf(facts)),
          mUpperFloors(mStoreys.UpperFloors()), mWallFaces(atStreet ? "street" : "courtyard") {}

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
        if (shape == "Bay") {
            AddBay(shapePiece, mUpperFloors, mSettings, BayRoof::Pointed, mFrameFaces);
        } else if (shape == "FlatBay") {
            AddBay(shapePiece, mUpperFloors, mSettings, BayRoof::Flat, mFrameFaces);
        } else {
            AddShape(shape, shapePiece, mSettings, mFaces);
        }
    }

    // The faces of the Shapes, but those of bays.
    [[nodiscard]] const std::vector<ShapeFace>& Faces() const noexcept { return mFaces; }
    // The faces of the bays.
    [[nodiscard]] const std::vector<FrameFace>& FrameFaces() const noexcept { return mFrameFaces; }

private:
    [[nodiscard]] std::size_t StoreyOf(const RulePiece& piece) const noexcept {
        return mStoreys.NumberAt((piece.mBottomM + piece.mTopM) / 2.0);
    }

    const FactValues& mFacts;
    const ShapeSettings& mSettings;
    Storeys mStoreys;
    std::vector<double> mUpperFloors;
    std::string_view mWallFaces;
    std::vector<ShapeFace> mFaces = {};
    std::vector<FrameFace> mFrameFaces = {};
};

// The mesh of `faces` and `frameFaces`, joined by colour in the order of Colours(): within a colour
// first `faces` and then `frameFaces`, each in their own order.
FacadeMesh MeshOf(const std::vector<ShapeFace>& faces, const std::vector<FrameFace>& frameFaces,
                  const WallFrame& frame) {
    std::vector<MeshFace> meshFaces;
    meshFaces.reserve(faces.size() + frameFaces.size());
    for (const ShapeFace& face : faces) {
        meshFaces.push_back(MeshFace{
            .mColour = face.mColour,
            .mPositions = {frame.PositionOf(face.mCorners[0]), frame.PositionOf(face.mCorners[1]),
                           frame.PositionOf(face.mCorners[2]), frame.PositionOf(face.mCorners[3])},
            .mNormal = frame.NormalOf(face.mSide)});
    }
    for (const FrameFace& face : frameFaces) {
        std::vector<std::array<float, 3>> positions;
        positions.reserve(face.mCorners.size());
        for (const WallPoint& corner : face.mCorners) {
            positions.push_back(frame.PositionOf(corner));
        }
        const std::array<double, 3> normal = frame.DirectionOf(face.mNormal);
        meshFaces.push_back(
            MeshFace{.mColour = face.mColour,
                     .mPositions = std::move(positions),
                     .mNormal = {static_cast<float>(normal[0]), static_cast<float>(normal[1]),
                                 static_cast<float>(normal[2])}});
    }
    return MeshOf(std::move(meshFaces));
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
    return MeshOf(surface.Faces(), surface.FrameFaces(), frame);
}

} // namespace CityGrammar::Detail
