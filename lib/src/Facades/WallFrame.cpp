#include "Facades/WallFrame.hpp"

#include "Basics/Assert.hpp"
#include "Facades/FacadeShapes.hpp"
#include "Facades/FaceMesh.hpp"
#include "Geometry/Grid.hpp"

#include <array>
#include <cmath>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

WallFrame::WallFrame(const GridPoint& start, const GridPoint& end, const GridPoint& zero) noexcept
    : mStartEastM(GuToMetres(start.mEast - zero.mEast)),
      mStartNorthM(GuToMetres(start.mNorth - zero.mNorth)) {
    const double eastM = GuToMetres(end.mEast - start.mEast);
    const double northM = GuToMetres(end.mNorth - start.mNorth);
    mLengthM = std::sqrt((eastM * eastM) + (northM * northM));
    CITY_GRAMMAR_ASSERT(mLengthM > 0.0, "a wall has a length");
    if (mLengthM > 0.0) {
        mAlongEast = eastM / mLengthM;
        mAlongNorth = northM / mLengthM;
    }
}

std::array<float, 3> WallFrame::PositionOf(const WallPoint& point) const noexcept {
    const double eastM = mStartEastM + (point.mAlongM * mAlongEast) + (point.mOutM * mAlongNorth);
    const double northM = mStartNorthM + (point.mAlongM * mAlongNorth) - (point.mOutM * mAlongEast);
    return {static_cast<float>(eastM), static_cast<float>(point.mUpM), static_cast<float>(-northM)};
}

std::array<float, 3> WallFrame::NormalOf(FaceSide side) const noexcept {
    const auto alongX = static_cast<float>(mAlongEast);
    const auto alongZ = static_cast<float>(-mAlongNorth);
    switch (side) {
    case FaceSide::Front:
        // Out is (north, -east) of the way along, on the ground.
        return {static_cast<float>(mAlongNorth), 0.0F, static_cast<float>(mAlongEast)};
    case FaceSide::Top:
        return {0.0F, 1.0F, 0.0F};
    case FaceSide::Bottom:
        return {0.0F, -1.0F, 0.0F};
    case FaceSide::Left:
        return {-alongX, 0.0F, -alongZ};
    case FaceSide::Right:
        break;
    }
    return {alongX, 0.0F, alongZ};
}

std::array<double, 3> WallFrame::DirectionOf(const WallPoint& vector) const noexcept {
    const double east = (vector.mAlongM * mAlongEast) + (vector.mOutM * mAlongNorth);
    const double north = (vector.mAlongM * mAlongNorth) - (vector.mOutM * mAlongEast);
    return {east, vector.mUpM, -north};
}

WallPoint WallFrame::PointOf(const std::array<float, 3>& position) const noexcept {
    const double eastM = static_cast<double>(position[0]) - mStartEastM;
    const double northM = -static_cast<double>(position[2]) - mStartNorthM;
    return {.mAlongM = (eastM * mAlongEast) + (northM * mAlongNorth),
            .mUpM = static_cast<double>(position[1]),
            .mOutM = (eastM * mAlongNorth) - (northM * mAlongEast)};
}

MeshFace MeshFaceOf(const ShapeFace& face, const WallFrame& frame) {
    return MeshFace{
        .mColour = face.mColour,
        .mPositions = {frame.PositionOf(face.mCorners[0]), frame.PositionOf(face.mCorners[1]),
                       frame.PositionOf(face.mCorners[2]), frame.PositionOf(face.mCorners[3])},
        .mNormal = frame.NormalOf(face.mSide)};
}

FacadeMesh MeshOf(const std::vector<ShapeFace>& faces, const WallFrame& frame) {
    std::vector<MeshFace> meshFaces;
    meshFaces.reserve(faces.size());
    for (const ShapeFace& face : faces) {
        meshFaces.push_back(MeshFaceOf(face, frame));
    }
    return MeshOf(std::move(meshFaces));
}

} // namespace CityGrammar::Detail
