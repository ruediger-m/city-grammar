#pragma once

#include "Basics/Hash.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Placement/PlantTrees.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// What PlantTrees and FurnishAmenityLand share to plant a tree: the test of where it may stand,
// and its draws from Hash(seed, StreamId::Trees, TreeSite, element, tree, TreeRoll) (ADR 0001).

namespace CityGrammar::Detail {

/// Whether `point` lies inside the land `rings`, outer rings counter-clockwise and holes clockwise,
/// in any order: inside more outer rings than holes, and on no edge. Exact.
[[nodiscard]] bool InsideLand(std::span<const Ring> rings, const GridPoint& point);

/// Whether `point` lies less than `distanceGu` from an edge of `rings`. Exact.
[[nodiscard]] bool NearerEdges(std::span<const Ring> rings, const GridPoint& point,
                               std::int64_t distanceGu);

/// What a tree must keep clear of in a Layout: its Footprints, its water and the land of its
/// streets, worked out once.
class TreeObstacles {
public:
    /// The obstacles of `layout`, whose streets take the land `streetLand`. It keeps a pointer to
    /// each Footprint of `layout`, which must outlive it and keep its Footprints.
    TreeObstacles(const Layout& layout, Rings streetLand);

    /// Whether a tree at `point` keeps clear of every Footprint by `fromBuildingGu`, of the water
    /// by kTreeFromWaterM, and of the land of the streets. Exact.
    [[nodiscard]] bool Clear(const GridPoint& point, std::int64_t fromBuildingGu) const;

private:
    // A ring with its rectangle, to skip it quickly where it is far away.
    struct BoundedRing {
        const Ring* mRing = nullptr;
        Bounds mBounds = {};
    };

    Rings mStreetLand;
    std::vector<BoundedRing> mBuildings;
    Rings mWater;
};

/// Plants the trees of one site, element `element` of a TreeSite, such as a Lot or a Block.
class TreePlanter {
public:
    /// A planter whose draws come from Hash(seed, StreamId::Trees, site, element, …), and whose
    /// trees keep clear of `obstacles`, which must outlive it.
    TreePlanter(std::uint64_t seed, TreeSite site, std::uint32_t element,
                const TreeObstacles& obstacles);

    /// The draw for `roll` of tree `tree`, from 0 to below 1.
    [[nodiscard]] double Draw(std::size_t tree, TreeRoll roll) const;

    /// Adds tree `tree` at `place` to `trees` when it stands there: inside `land`, at least
    /// `fromEdgeGu` from its edges, and clear of the obstacles by `fromBuildingGu`, all decided
    /// exactly. Its crown radius is drawn from kMinCrownRadiusM to kMaxCrownRadiusM, and its model
    /// is TreeModel::Light for kLightTreeShare of trees, else TreeModel::Dark.
    void Plant(std::vector<Tree>& trees, std::size_t tree, const GridPoint& place,
               std::span<const Ring> land, std::int64_t fromEdgeGu,
               std::int64_t fromBuildingGu) const;

private:
    HashPrefix mHash;
    const TreeObstacles& mObstacles;
};

} // namespace CityGrammar::Detail
