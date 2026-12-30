#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "tools/FacadeTools.hpp"

#include <CityGrammar/Plan.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <vector>

// Pictures of a whole Layout in 3D, which the GLB tools of whole Layouts share: at an angle from
// above, and from a street at the height of a person's eyes, with the cameras of FacadeTools. The
// tools beside the tests use it, never the library. A failure throws.
namespace LayoutPictures {

using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using FacadeTools::Camera;
using FacadeTools::Space;

/// The pixels along the longer side of each picture.
inline constexpr std::int32_t kPicturePx = 2400;
/// How high a person's eyes are, in metres.
inline constexpr double kEyesM = 1.6;
/// How far ahead a camera on a street looks, in metres, at the height of its eyes.
inline constexpr double kLookAheadM = 50.0;

/// A point of the ground at `upM`, in metres from `zero`: x to the east, y up and z to the south.
inline Space SpaceOf(const GridPoint& point, const GridPoint& zero, double upM) {
    return {CityGrammar::Detail::GuToMetres(point.mEast - zero.mEast), upM,
            -CityGrammar::Detail::GuToMetres(point.mNorth - zero.mNorth)};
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

} // namespace LayoutPictures
