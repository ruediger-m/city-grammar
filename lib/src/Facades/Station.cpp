#include "Facades/Station.hpp"

#include "Basics/Assert.hpp"
#include "Buildings/BuildingMesh.hpp"
#include "Facades/BuildingAdditions.hpp"
#include "Facades/Facade.hpp"
#include "Facades/FacadeShapes.hpp"
#include "Facades/FaceMesh.hpp"
#include "Facades/SurfaceRules.hpp"
#include "Facades/WallFrame.hpp"
#include "Facades/WholeBuilding.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Colours.hpp"
#include "Rules/CutSizes.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

constexpr std::size_t kStationCorners = 4;

// The top of the ground floor and the eaves, in metres above the ground.
constexpr double kGroundFloorTopM = kStationBaseM + kStationGroundFloorM;
constexpr double kStationEavesM =
    kGroundFloorTopM + (kStationStoreyM * static_cast<double>(kStationStoreys - 1));

// AddWallShapes lays out one storey above the ground floor.
static_assert(kStationStoreys == 2);

// Which of the station's walls an edge is.
enum class StationWall : std::uint8_t { Front, Platforms, Short };

// Adds a window in the middle of each piece of the wall from `leftM` to `rightM` in `piece`, as
// `across { repeat kStationWindowPieceM: Window }` lays them out, or one across all of it, as the
// second case of `PublicWindows` does, where no piece fits.
void AddWindows(double leftM, double rightM, const ShapePiece& piece, const ShapeSettings& settings,
                std::vector<ShapeFace>& faces) {
    const double widthM = rightM - leftM;
    const double count = std::floor((widthM + kCutRepeatSlackM) / kStationWindowPieceM);
    if (count < 1.0) {
        ShapePiece whole = piece;
        whole.mLeftM = leftM;
        whole.mRightM = rightM;
        AddShape("Window", whole, settings, faces);
        return;
    }
    const double eachM = widthM / count;
    const auto pieces = static_cast<std::size_t>(count);
    for (std::size_t i = 0; i < pieces; ++i) {
        ShapePiece one = piece;
        one.mLeftM = leftM + (eachM * static_cast<double>(i));
        one.mRightM = i + 1 == pieces ? rightM : leftM + (eachM * static_cast<double>(i + 1));
        AddShape("Window", one, settings, faces);
    }
}

// Adds the Shapes of one wall, `lengthM` long and of the kind `wall`, in its frame, to `faces`.
void AddWallShapes(StationWall wall, double lengthM, const ShapeSettings& settings,
                   std::vector<ShapeFace>& faces) {
    const bool front = wall == StationWall::Front;
    const ShapePiece ground{.mLeftM = 0.0,
                            .mRightM = lengthM,
                            .mBottomM = 0.0,
                            .mTopM = front ? kGroundFloorTopM - kStationBandM : kGroundFloorTopM,
                            .mFloorM = kStationBaseM,
                            .mStorey = 1};
    const double besideM = (lengthM - kStationDoorPieceM) / 2.0;
    if (wall != StationWall::Short &&
        besideM >= kStationBesideDoorM - GuToMetres(kFacadeRoundingGu)) {
        AddWindows(0.0, besideM, ground, settings, faces);
        const double middleM = lengthM / 2.0;
        ShapePiece door = ground;
        door.mLeftM = besideM;
        door.mRightM = middleM;
        AddShape("Door", door, settings, faces);
        door.mLeftM = middleM;
        door.mRightM = lengthM - besideM;
        AddShape("Door", door, settings, faces);
        AddWindows(lengthM - besideM, lengthM, ground, settings, faces);
    } else {
        AddWindows(0.0, lengthM, ground, settings, faces);
    }
    if (front) {
        AddShape("Band",
                 {.mLeftM = 0.0,
                  .mRightM = lengthM,
                  .mBottomM = ground.mTopM,
                  .mTopM = kGroundFloorTopM,
                  .mFloorM = ground.mTopM,
                  .mStorey = 1},
                 settings, faces);
    }
    const ShapePiece upper{.mLeftM = 0.0,
                           .mRightM = lengthM,
                           .mBottomM = kGroundFloorTopM,
                           .mTopM = front ? kStationEavesM - kStationCorniceM : kStationEavesM,
                           .mFloorM = kGroundFloorTopM,
                           .mStorey = 2};
    AddWindows(0.0, lengthM, upper, settings, faces);
    if (front) {
        AddShape("Cornice",
                 {.mLeftM = 0.0,
                  .mRightM = lengthM,
                  .mBottomM = upper.mTopM,
                  .mTopM = kStationEavesM,
                  .mFloorM = upper.mTopM,
                  .mStorey = 2},
                 settings, faces);
    }
}

// What stands on the wall of `edge` of `input`.
FacadeMesh WallMesh(const StationInput& input, std::size_t edge, const BuildingLook& look) {
    const WallFrame frame(input.mOutline[edge], input.mOutline[(edge + 1) % kStationCorners],
                          input.mZero);
    const StationWall wall = edge == input.mFront                           ? StationWall::Front
                             : edge == (input.mFront + 2) % kStationCorners ? StationWall::Platforms
                                                                            : StationWall::Short;
    const ShapeSettings settings{.mDetail = input.mDetail,
                                 .mAtStreet = wall == StationWall::Front,
                                 .mLook = look,
                                 .mGroundFloorHeightM = kStationGroundFloorM};
    std::vector<ShapeFace> faces;
    AddWallShapes(wall, frame.LengthM(), settings, faces);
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

Building StationBuilding(const StationInput& input) {
    CITY_GRAMMAR_ASSERT(input.mOutline.size() == kStationCorners && input.mFront < kStationCorners,
                        "a station has four walls, one of them its front");
    std::vector<EdgeSide> sides(kStationCorners, EdgeSide::Other);
    sides[input.mFront] = EdgeSide::Street;
    return Building{.mOutline = input.mOutline,
                    .mSides = std::move(sides),
                    .mWallBottomM = 0.0,
                    .mEavesM = kStationEavesM,
                    .mRoof = RoofKind::Hipped,
                    .mSlope = kStationSlope,
                    .mParapetM = 0.0,
                    .mZero = input.mZero};
}

BuildingLook StationLook() noexcept {
    const std::size_t brick = ColourIndex("brick");
    const std::size_t slate = ColourIndex("slate");
    return BuildingLook{.mWallColour = brick,
                        .mGroundFloorColour = brick,
                        .mRoofColour = slate,
                        .mUpperRoofColour = slate,
                        .mFrameColour = ColourIndex("white_frame"),
                        .mEavesOverhangM = kStationEavesOverhangM,
                        .mPlinthHeightM = kStationPlinthM,
                        .mWindowWidthM = kStationWindowWidthM,
                        .mWindowHeightM = kStationWindowHeightM,
                        .mWindowSillM = kStationWindowSillM,
                        .mSetBackFloorM = 0.0};
}

FacadeMesh MakeStation(const StationInput& input) {
    const Building building = StationBuilding(input);
    const BuildingMesh mesh = MakeBuildingMesh(building);
    const BuildingLook look = StationLook();
    std::vector<FacadeMesh> meshes;
    meshes.push_back(ColourWallsAndRoof(building, mesh, look, kGroundFloorTopM));
    if (input.mDetail != LevelOfDetail::WallsAndRoofs) {
        for (std::size_t edge = 0; edge < kStationCorners; ++edge) {
            meshes.push_back(WallMesh(input, edge, look));
        }
    }
    meshes.push_back(MakeBuildingAdditions(building, mesh, look, input.mDetail));
    return JoinMeshes(meshes);
}

} // namespace CityGrammar::Detail
