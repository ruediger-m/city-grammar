#include "Placement/ParkFacts.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/BlockSides.hpp"
#include "Layout/Layout.hpp"

#include <cstddef>
#include <optional>
#include <utility>

namespace CityGrammar::Detail {

bool EdgeFacesPark(const Rings& blockArea, const SidesOfBlock& sides, const GridPoint& from,
                   const GridPoint& to) noexcept {
    if (sides.mRings.size() != blockArea.size()) {
        return false;
    }
    const GridPoint middle{.mEast = (from.mEast + to.mEast) / 2,
                           .mNorth = (from.mNorth + to.mNorth) / 2};
    std::optional<std::pair<std::size_t, std::size_t>> nearest;
    SquaredDistance nearestDistance;
    for (std::size_t r = 0; r < blockArea.size(); ++r) {
        const Ring& ring = blockArea[r];
        if (sides.mRings[r].size() != ring.size()) {
            return false;
        }
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const SquaredDistance distance =
                SquaredDistanceToSegment(middle, ring[i], ring[(i + 1) % ring.size()]);
            if (!nearest.has_value() || distance < nearestDistance) {
                nearest = std::pair(r, i);
                nearestDistance = distance;
            }
        }
    }
    if (!nearest.has_value()) {
        return false;
    }
    const auto [r, i] = *nearest;
    const Ring& ring = blockArea[r];
    return PointNearerSegment(middle, ring[i], ring[(i + 1) % ring.size()],
                              MetresToGu(kOnBlockSideM)) &&
           sides.mRings[r][i].mFaces == SideFaces::Park;
}

} // namespace CityGrammar::Detail
