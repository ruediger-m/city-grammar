#include "Plan/Platforms.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Objects/Platforms.hpp"

#include <optional>
#include <span>
#include <vector>

namespace CityGrammar::Detail {

std::optional<std::vector<Rings>> PlatformsOf(const Layout& layout) noexcept {
    if (!layout.mStation.has_value() || !layout.mRailway.has_value()) {
        return std::vector<Rings>{};
    }
    const Path stretch = PlatformStretch(layout.mRailway->mCentreLine, layout.mStation->mMiddle);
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
