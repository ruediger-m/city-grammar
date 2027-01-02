#include "Objects/SheetFaces.hpp"

#include "Facades/FaceMesh.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Predicates.hpp"
#include "Objects/CutSheet.hpp"
#include "Objects/LineBeside.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

std::array<float, 3> PositionOf(const SheetPoint& point) noexcept {
    return {static_cast<float>(point.mEast), static_cast<float>(point.mUp),
            static_cast<float>(-point.mNorth)};
}

} // namespace

SheetPoint AtHeight(SheetPoint point, double upM) noexcept {
    point.mUp = upM;
    return point;
}

void AddSheetTriangle(std::vector<MeshFace>& faces, std::size_t colour, const SheetPoint& a,
                      const SheetPoint& b, const SheetPoint& c) {
    const std::array<double, 3> ab{b.mEast - a.mEast, b.mUp - a.mUp, a.mNorth - b.mNorth};
    const std::array<double, 3> ac{c.mEast - a.mEast, c.mUp - a.mUp, a.mNorth - c.mNorth};
    const double x = (ab[1] * ac[2]) - (ab[2] * ac[1]);
    const double y = (ab[2] * ac[0]) - (ab[0] * ac[2]);
    const double z = (ab[0] * ac[1]) - (ab[1] * ac[0]);
    const double length = std::sqrt((x * x) + (y * y) + (z * z));
    if (length == 0.0) {
        return;
    }
    faces.push_back({.mColour = colour,
                     .mPositions = {PositionOf(a), PositionOf(b), PositionOf(c)},
                     .mNormal = {static_cast<float>(x / length), static_cast<float>(y / length),
                                 static_cast<float>(z / length)}});
}

void AddSheetWall(std::vector<MeshFace>& faces, std::size_t colour, const SheetPoint& from,
                  const SheetPoint& to, double bottomM) {
    const SheetPoint fromBottom = AtHeight(from, bottomM);
    const SheetPoint toBottom = AtHeight(to, bottomM);
    if (from.mUp + to.mUp < 2.0 * bottomM) {
        // It rises: the same wall, with its lower edge given.
        AddSheetTriangle(faces, colour, from, to, toBottom);
        AddSheetTriangle(faces, colour, from, toBottom, fromBottom);
    } else {
        AddSheetTriangle(faces, colour, fromBottom, toBottom, to);
        AddSheetTriangle(faces, colour, fromBottom, to, from);
    }
}

void AddSheetTriangles(std::vector<MeshFace>& faces, const Sheet& sheet,
                       const std::vector<bool>& kept) {
    for (std::size_t i = 0; i < sheet.mTriangles.size(); ++i) {
        if (kept[i]) {
            const auto& [corners, colour] = sheet.mTriangles[i];
            AddSheetTriangle(faces, colour, sheet.mPoints[corners[0]], sheet.mPoints[corners[1]],
                             sheet.mPoints[corners[2]]);
        }
    }
}

void AddSheetWalls(std::vector<MeshFace>& faces, const Sheet& sheet, const std::vector<bool>& kept,
                   std::size_t colour, double bottomM) {
    for (const SheetSide& side : SidesOf(sheet, kept)) {
        AddSheetWall(faces, colour, sheet.mPoints[side.mFrom], sheet.mPoints[side.mTo], bottomM);
    }
}

void StripBuilder::Add(const StripLine& left, const StripLine& right, LineEnds ends,
                       std::size_t colour) {
    const std::size_t pointCount = left.mPoints.size();
    const std::size_t edgeCount = ends == LineEnds::Loop ? pointCount : pointCount - 1;
    for (std::size_t i = 0; i < edgeCount; ++i) {
        const std::size_t next = (i + 1) % pointCount;
        const GridPoint& a = left.mPoints[i];
        const GridPoint& b = right.mPoints[i];
        const GridPoint& c = right.mPoints[next];
        const GridPoint& d = left.mPoints[next];
        const std::array<std::uint32_t, 4> corners{IndexOf(a, left.mUpM), IndexOf(b, right.mUpM),
                                                   IndexOf(c, right.mUpM), IndexOf(d, left.mUpM)};
        // The diagonal that leaves the larger of the two smaller triangles.
        const std::int64_t withoutD = TwiceSignedArea(a, b, c);
        const std::int64_t withoutB = TwiceSignedArea(a, c, d);
        const std::int64_t withoutC = TwiceSignedArea(a, b, d);
        const std::int64_t withoutA = TwiceSignedArea(b, c, d);
        if (std::min(withoutD, withoutB) >= std::min(withoutC, withoutA)) {
            AddTriangle(withoutD, {corners[0], corners[1], corners[2]}, colour);
            AddTriangle(withoutB, {corners[0], corners[2], corners[3]}, colour);
        } else {
            AddTriangle(withoutC, {corners[0], corners[1], corners[3]}, colour);
            AddTriangle(withoutA, {corners[1], corners[2], corners[3]}, colour);
        }
    }
}

Sheet StripBuilder::Take() {
    return std::move(mSheet);
}

std::uint32_t StripBuilder::IndexOf(const GridPoint& point, double upM) {
    const auto [place, added] = mPlaces.try_emplace(
        std::pair{point, upM}, static_cast<std::uint32_t>(mSheet.mPoints.size()));
    if (added) {
        mSheet.mPoints.push_back({.mEast = GuToMetres(point.mEast - mZero.mEast),
                                  .mNorth = GuToMetres(point.mNorth - mZero.mNorth),
                                  .mUp = upM});
    }
    return place->second;
}

void StripBuilder::AddTriangle(std::int64_t twiceArea, const std::array<std::uint32_t, 3>& corners,
                               std::size_t colour) {
    if (twiceArea > 0) {
        mSheet.mTriangles.push_back({.mCorners = corners, .mColour = colour});
    }
}

} // namespace CityGrammar::Detail
