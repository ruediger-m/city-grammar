#include "Placement/TreePlanter.hpp"

#include "Basics/Hash.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/Layout.hpp"
#include "Placement/PlantTrees.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

bool InsideLand(std::span<const Ring> rings, const GridPoint& point) {
    std::int64_t winding = 0;
    for (const Ring& ring : rings) {
        if (ring.size() < 3) {
            continue;
        }
        const RingSide side = Locate(ring, point);
        if (side == RingSide::OnEdge) {
            return false;
        }
        if (side == RingSide::Inside) {
            winding += TwiceSignedArea(ring).Sign();
        }
    }
    return winding > 0;
}

bool NearerEdges(std::span<const Ring> rings, const GridPoint& point, std::int64_t distanceGu) {
    return std::ranges::any_of(rings, [&](const Ring& ring) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            if (PointNearerSegment(point, ring[i], ring[(i + 1) % ring.size()], distanceGu)) {
                return true;
            }
        }
        return false;
    });
}

TreeObstacles::TreeObstacles(const Layout& layout, Rings streetLand)
    : mStreetLand(std::move(streetLand)) {
    for (const Footprint& footprint : layout.mFootprints) {
        mBuildings.push_back(
            {.mRing = &footprint.mOutline, .mBounds = BoundsOf(footprint.mOutline)});
    }
    for (const Rings& area : layout.mWater) {
        mWater.insert(mWater.end(), area.begin(), area.end());
    }
}

bool TreeObstacles::Clear(const GridPoint& point, std::int64_t fromBuildingGu) const {
    const Bounds near = Grown(BoundsOf(std::span<const GridPoint>(&point, 1)), fromBuildingGu);
    for (const BoundedRing& building : mBuildings) {
        if (!Touch(near, building.mBounds)) {
            continue;
        }
        const std::span<const Ring> ring(building.mRing, 1);
        if (Locate(*building.mRing, point) != RingSide::Outside ||
            NearerEdges(ring, point, fromBuildingGu)) {
            return false;
        }
    }
    if (InsideLand(mWater, point) || NearerEdges(mWater, point, MetresToGu(kTreeFromWaterM))) {
        return false;
    }
    return !InsideLand(mStreetLand, point) && !NearerEdges(mStreetLand, point, 1);
}

TreePlanter::TreePlanter(std::uint64_t seed, TreeSite site, std::uint32_t element,
                         const TreeObstacles& obstacles)
    : mHash(seed, StreamId::Trees, static_cast<std::uint32_t>(site), element),
      mObstacles(obstacles) {}

double TreePlanter::Draw(std::size_t tree, TreeRoll roll) const {
    return ToUnitDouble(mHash.Hash(tree, static_cast<std::uint32_t>(roll)));
}

void TreePlanter::Plant(std::vector<Tree>& trees, std::size_t tree, const GridPoint& place,
                        std::span<const Ring> land, std::int64_t fromEdgeGu,
                        std::int64_t fromBuildingGu) const {
    if (!InsideLand(land, place) || NearerEdges(land, place, fromEdgeGu) ||
        !mObstacles.Clear(place, fromBuildingGu)) {
        return;
    }
    const double radiusM = kMinCrownRadiusM + (Draw(tree, TreeRoll::CrownRadius) *
                                               (kMaxCrownRadiusM - kMinCrownRadiusM));
    trees.push_back(Tree{.mPlace = place,
                         .mCrownRadiusGu = MetresToGu(radiusM),
                         .mModel = Draw(tree, TreeRoll::Model) < kLightTreeShare
                                       ? TreeModel::Light
                                       : TreeModel::Dark});
}

} // namespace CityGrammar::Detail
