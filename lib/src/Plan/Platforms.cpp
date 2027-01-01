#include "Plan/Platforms.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// A point in metres, east and north.
struct Metres {
    double mEast = 0.0;
    double mNorth = 0.0;
};

Metres InMetres(const GridPoint& point) noexcept {
    return {.mEast = GuToMetres(point.mEast), .mNorth = GuToMetres(point.mNorth)};
}

GridPoint OnGrid(const Metres& point) noexcept {
    return {.mEast = MetresToGu(point.mEast), .mNorth = MetresToGu(point.mNorth)};
}

// The point `share` of the way from `a` to `b`.
Metres Between(const Metres& a, const Metres& b, double share) noexcept {
    return {.mEast = a.mEast + ((b.mEast - a.mEast) * share),
            .mNorth = a.mNorth + ((b.mNorth - a.mNorth) * share)};
}

// The stretch of `line` that the platforms follow, around the point nearest `middle`.
Path Stretch(const Path& line, const GridPoint& middle) {
    const Metres at = InMetres(middle);
    std::vector<Metres> points;
    points.reserve(line.size());
    for (const GridPoint& point : line) {
        points.push_back(InMetres(point));
    }
    // How far along the line each point lies, and where the point nearest the middle lies.
    std::vector<double> alongM{0.0};
    double nearestAlongM = 0.0;
    double nearestSquareM = -1.0;
    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        const Metres& a = points[i];
        const Metres& b = points[i + 1];
        const double east = b.mEast - a.mEast;
        const double north = b.mNorth - a.mNorth;
        const double lengthSquare = (east * east) + (north * north);
        const double lengthM = std::sqrt(lengthSquare);
        const double share = std::clamp(
            (((at.mEast - a.mEast) * east) + ((at.mNorth - a.mNorth) * north)) / lengthSquare, 0.0,
            1.0);
        const Metres foot = Between(a, b, share);
        const double squareM = ((at.mEast - foot.mEast) * (at.mEast - foot.mEast)) +
                               ((at.mNorth - foot.mNorth) * (at.mNorth - foot.mNorth));
        if (nearestSquareM < 0.0 || squareM < nearestSquareM) {
            nearestSquareM = squareM;
            nearestAlongM = alongM.back() + (share * lengthM);
        }
        alongM.push_back(alongM.back() + lengthM);
    }
    const double fromM = std::max(0.0, nearestAlongM - (kPlatformLengthM / 2.0));
    const double toM = std::min(alongM.back(), nearestAlongM + (kPlatformLengthM / 2.0));
    Path stretch;
    const auto add = [&stretch](const GridPoint& point) {
        if (stretch.empty() || stretch.back() != point) {
            stretch.push_back(point);
        }
    };
    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        const double startM = alongM[i];
        const double endM = alongM[i + 1];
        if (endM <= fromM || startM >= toM) {
            continue;
        }
        const double lengthM = endM - startM;
        add(startM >= fromM
                ? line[i]
                : OnGrid(Between(points[i], points[i + 1], (fromM - startM) / lengthM)));
        add(endM <= toM ? line[i + 1]
                        : OnGrid(Between(points[i], points[i + 1], (toM - startM) / lengthM)));
    }
    return stretch;
}

} // namespace

std::optional<std::vector<Rings>> PlatformsOf(const Layout& layout) noexcept {
    if (!layout.mStation.has_value() || !layout.mRailway.has_value()) {
        return std::vector<Rings>{};
    }
    const Path stretch = Stretch(layout.mRailway->mCentreLine, layout.mStation->mMiddle);
    if (stretch.size() < 2) {
        return std::vector<Rings>{};
    }
    const std::span<const Path> paths(&stretch, 1);
    const std::optional<Rings> outer =
        WidenPaths(paths, MetresToGu(kPlatformFromCentreM + (kPlatformWidthM / 2.0)),
                   OffsetJoin::Mitre, PathCap::Butt);
    const std::optional<Rings> inner =
        WidenPaths(paths, MetresToGu(kPlatformFromCentreM - (kPlatformWidthM / 2.0)),
                   OffsetJoin::Mitre, PathCap::Butt);
    if (!outer.has_value() || !inner.has_value()) {
        return std::nullopt;
    }
    return BooleanAreas(BooleanOperation::Difference, *outer, *inner);
}

} // namespace CityGrammar::Detail
