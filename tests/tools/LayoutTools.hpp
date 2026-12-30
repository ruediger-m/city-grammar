#pragma once

#include "Export/Glb.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Rules/Colours.hpp"
#include "Rules/RuleFile.hpp"
#include "tools/FacadeTools.hpp"
#include "unit/Objects/WholeDistricts.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// What the GLB tools of whole Layouts share: a Layout with what its buildings are made from, its
// buildings in 3D, as objects of a GLB file and as a camera sees them, and pictures of it at an
// angle from above and from a street at the height of a person's eyes, with the cameras of
// FacadeTools. The tools beside the tests use it, never the library. A failure throws.
namespace LayoutTools {

using CityGrammar::Detail::BuildingObject;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::GlbScene;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using FacadeTools::Camera;
using FacadeTools::Space;

/// The pixels along the longer side of each picture.
inline constexpr std::int32_t kPicturePx = 3200;
/// How high a person's eyes are, in metres.
inline constexpr double kEyesM = 1.6;
/// How far ahead a camera on a street looks, in metres, at the height of its eyes.
inline constexpr double kLookAheadM = 50.0;

/// A point of the ground at `upM`, in metres from `zero`: x to the east, y up and z to the south.
inline Space SpaceOf(const GridPoint& point, const GridPoint& zero, double upM) {
    return {CityGrammar::Detail::GuToMetres(point.mEast - zero.mEast), upM,
            -CityGrammar::Detail::GuToMetres(point.mNorth - zero.mNorth)};
}

/// A Layout, and what MakeBuildingObjects needs beside it.
struct LayoutToShow {
    Layout mLayout;
    /// The Rule File of the Era of all its Districts.
    CityGrammar::Detail::RuleFile mFile;
    /// The Settlement's seed.
    std::uint64_t mSeed = 0;
    CityGrammar::Region mRegion = CityGrammar::Region::North;
};

/// Bent net 1 of BentNet as a District of `kind`, one of WholeDistricts::kKinds, with its Blocks,
/// Lots and buildings.
inline LayoutToShow NetToShow(std::string_view kind, CityGrammar::Executor* executor) {
    const std::optional<std::string_view> era = WholeDistricts::EraOf(kind);
    if (!era.has_value()) {
        throw std::runtime_error("no District Kind `" + std::string(kind) + "` is shown");
    }
    std::optional<CityGrammar::Detail::RuleFile> file = WholeDistricts::ShippedFile(*era);
    if (!file.has_value()) {
        throw std::runtime_error("no Rule File ships for the Era " + std::string(*era));
    }
    std::optional<Layout> layout = WholeDistricts::Built(kind, 1, *file, executor);
    if (!layout.has_value()) {
        throw std::runtime_error("the District can't be built");
    }
    return {.mLayout = std::move(*layout),
            .mFile = std::move(*file),
            .mSeed = WholeDistricts::kSeed,
            .mRegion = CityGrammar::Region::North};
}

/// The buildings of `shown` in 3D, in the level `detail`.
inline std::vector<BuildingObject> BuildingsOf(const LayoutToShow& shown,
                                               CityGrammar::Detail::LevelOfDetail detail,
                                               CityGrammar::Executor* executor,
                                               CityGrammar::LogSink* sink = nullptr) {
    const CityGrammar::Detail::BuildingObjectsSettings settings{.mFiles =
                                                                    std::span(&shown.mFile, 1),
                                                                .mSeed = shown.mSeed,
                                                                .mRegion = shown.mRegion,
                                                                .mDetail = detail};
    CityGrammar::Result<std::vector<BuildingObject>> objects =
        CityGrammar::Detail::MakeBuildingObjects(shown.mLayout, settings, executor, sink);
    if (!objects.has_value()) {
        throw std::runtime_error("the buildings can't be made: " + objects.error().mMessage);
    }
    return std::move(objects).value();
}

/// Adds each of `buildings` to `scene` as an object under its first one, at its zero point, in
/// metres from `zero`, and turned to its front. The materials of the scene begin with
/// FacadeTools::ColourMaterials().
inline void AddBuildings(GlbScene& scene, const std::vector<BuildingObject>& buildings,
                         const GridPoint& zero) {
    for (const BuildingObject& building : buildings) {
        if (building.mMesh.mTriangles.empty()) {
            continue;
        }
        const std::string name = "building " + std::to_string(building.mFootprints.front());
        scene.mObjects.push_back(
            {.mName = name,
             .mMesh = scene.mMeshes.size(),
             .mParent = std::size_t{0},
             .mPositionM = SpaceOf(building.mZero, zero, 0.0),
             .mFacing =
                 CityGrammar::Detail::GlbFacing{
                     .mEast = static_cast<double>(building.mFacing.mEast),
                     .mNorth = static_cast<double>(building.mFacing.mNorth)},
             .mExtras = {{.mName = "footprints",
                          .mValue = static_cast<std::int64_t>(building.mFootprints.size())}}});
        scene.mMeshes.push_back(FacadeTools::GlbMeshOf(name, building.mMesh));
    }
}

/// Adds every triangle of `mesh` that `camera` sees to `seen`: `place` gives the place of a
/// position of the mesh, in metres, and `turn` the direction of a normal.
template <class Place, class Turn>
void SeeMeshFrom(const Camera& camera, const FacadeMesh& mesh, const Place& place, const Turn& turn,
                 std::vector<FacadeTools::Seen>& seen) {
    for (const CityGrammar::Detail::FacadePart& part : mesh.mParts) {
        for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
             ++t) {
            const auto& triangle = mesh.mTriangles[t];
            std::array<Space, 3> corners{};
            for (std::size_t k = 0; k < 3; ++k) {
                corners.at(k) = place(mesh.mPoints[triangle.at(k)].mPosition);
            }
            FacadeTools::SeeFrom(camera, corners, turn(mesh.mPoints[triangle[0]].mNormal),
                                 CityGrammar::Detail::Colours()[part.mColour].mRgb, seen);
        }
    }
}

/// Adds every triangle of `buildings` that `camera` sees to `seen`, in metres from `zero`.
inline void SeeBuildings(const Camera& camera, const std::vector<BuildingObject>& buildings,
                         const GridPoint& zero, std::vector<FacadeTools::Seen>& seen) {
    const Space origin = SpaceOf(zero, {}, 0.0);
    for (const BuildingObject& building : buildings) {
        SeeMeshFrom(
            camera, building.mMesh,
            [&](const std::array<float, 3>& position) {
                return SpaceVectors::Minus(WholeDistricts::InPlace(building, position), origin);
            },
            [&](const std::array<float, 3>& normal) {
                const Space turned = WholeDistricts::InPlace(building, normal, true);
                return std::array<float, 3>{static_cast<float>(turned[0]),
                                            static_cast<float>(turned[1]),
                                            static_cast<float>(turned[2])};
            },
            seen);
    }
}

/// The middle of the rectangle round the Layout's Districts, on the ground, in metres from `zero`.
inline Space MiddleOf(const Layout& layout, const GridPoint& zero) {
    std::int64_t west = std::numeric_limits<std::int64_t>::max();
    std::int64_t east = std::numeric_limits<std::int64_t>::min();
    std::int64_t south = west;
    std::int64_t north = east;
    for (const auto& district : layout.mDistricts) {
        for (const GridPoint& point : district.mOutline.at(0)) {
            west = std::min(west, point.mEast);
            east = std::max(east, point.mEast);
            south = std::min(south, point.mNorth);
            north = std::max(north, point.mNorth);
        }
    }
    if (layout.mDistricts.empty()) {
        throw std::runtime_error("the Layout has no District");
    }
    return SpaceOf({.mEast = west + ((east - west) / 2), .mNorth = south + ((north - south) / 2)},
                   zero, 0.0);
}

/// A picture of what the camera `camera`, without perspective, sees of the rectangle round the
/// Layout's Districts, grown by `marginM` on each side, on the ground; in metres from `zero`.
inline CityGrammar::PlanImage PictureOfDistricts(const std::vector<FacadeTools::Seen>& seen,
                                                 const Camera& camera, const Layout& layout,
                                                 const GridPoint& zero, double marginM) {
    std::vector<GridPoint> points;
    for (const auto& district : layout.mDistricts) {
        points.insert(points.end(), district.mOutline.at(0).begin(), district.mOutline.at(0).end());
    }
    if (points.empty()) {
        throw std::runtime_error("the Layout has no District");
    }
    const std::int64_t margin = CityGrammar::Detail::MetresToGu(marginM);
    const auto [west, east] = std::ranges::minmax(points, {}, &GridPoint::mEast);
    const auto [south, north] = std::ranges::minmax(points, {}, &GridPoint::mNorth);
    double left = std::numeric_limits<double>::infinity();
    double right = -left;
    double bottom = left;
    double top = -left;
    for (const std::int64_t eastGu : {west.mEast - margin, east.mEast + margin}) {
        for (const std::int64_t northGu : {south.mNorth - margin, north.mNorth + margin}) {
            const Space relative = SpaceVectors::Minus(
                SpaceOf({.mEast = eastGu, .mNorth = northGu}, zero, 0.0), camera.mEye);
            const double across = SpaceVectors::DotOf(relative, camera.mRight);
            const double up = SpaceVectors::DotOf(relative, camera.mUp);
            left = std::min(left, across);
            right = std::max(right, across);
            bottom = std::min(bottom, up);
            top = std::max(top, up);
        }
    }
    return FacadeTools::DrawSeen(seen, left, bottom, right - left, top - bottom, kPicturePx);
}

/// From the south-west, `distanceM` east and north of `middle` and `heightM` above it, looking
/// down at it at an angle, without perspective.
inline Camera FromAbove(const Space& middle, double distanceM, double heightM) {
    return FacadeTools::LookingAt({middle[0] - distanceM, heightM, middle[2] + distanceM}, middle,
                                  false);
}

/// From the middle of the street nearest `middle`, at the height of a person's eyes, looking along
/// the segment of it whose middle lies nearest, from a quarter of its length, level. Positions are
/// in metres from `zero`.
inline Camera FromStreet(const Layout& layout, const GridPoint& zero, const Space& middle) {
    const GridPoint centre{.mEast = zero.mEast + CityGrammar::Detail::MetresToGu(middle[0]),
                           .mNorth = zero.mNorth - CityGrammar::Detail::MetresToGu(middle[2])};
    const std::optional<std::size_t> street =
        CityGrammar::Detail::NearestStreet(layout.mStreets, centre);
    if (!street.has_value()) {
        throw std::runtime_error("the Layout has no street");
    }
    const CityGrammar::Detail::Path& line = layout.mStreets[*street].mCentreLine;
    std::size_t nearest = 0;
    double nearestM = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        const Space from = SpaceOf(line[i], zero, kEyesM);
        const Space to = SpaceOf(line[i + 1], zero, kEyesM);
        const double east = ((from[0] + to[0]) / 2.0) - middle[0];
        const double south = ((from[2] + to[2]) / 2.0) - middle[2];
        const double distanceM = std::sqrt((east * east) + (south * south));
        if (distanceM < nearestM) {
            nearest = i;
            nearestM = distanceM;
        }
    }
    const Space from = SpaceOf(line[nearest], zero, kEyesM);
    const Space to = SpaceOf(line[nearest + 1], zero, kEyesM);
    const Space eye{((3.0 * from[0]) + to[0]) / 4.0, kEyesM, ((3.0 * from[2]) + to[2]) / 4.0};
    // Level, whatever the length of the segment.
    const Space along = SpaceVectors::Unit(SpaceVectors::Minus(to, from));
    return FacadeTools::LookingAt(
        eye, {eye[0] + (kLookAheadM * along[0]), kEyesM, eye[2] + (kLookAheadM * along[2])}, true);
}

/// A picture of what a camera FromStreet sees: a quarter turn wide, tan 45° = 1 to either side,
/// and half as high.
inline CityGrammar::PlanImage StreetPicture(const std::vector<FacadeTools::Seen>& seen) {
    return FacadeTools::DrawSeen(seen, -1.0, -0.35, 2.0, 1.0, kPicturePx);
}

} // namespace LayoutTools
