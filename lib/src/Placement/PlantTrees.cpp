#include "Placement/PlantTrees.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Hash.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/Directions.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Placement/LotFrame.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Whether `point` lies inside the land `rings`, outer rings counter-clockwise and holes clockwise,
// in any order: inside more outer rings than holes, and on no edge. Exact.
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

// Whether `point` lies less than `distanceGu` from an edge of `rings`. Exact.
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

// A ring with its rectangle, to skip it quickly where it is far away.
struct BoundedRing {
    const Ring* mRing = nullptr;
    Bounds mBounds = {};
};

// What a tree must keep clear of, worked out once for the District.
class Obstacles {
public:
    Obstacles(const Layout& layout, Rings streetLand) : mStreetLand(std::move(streetLand)) {
        for (const Footprint& footprint : layout.mFootprints) {
            mBuildings.push_back(
                {.mRing = &footprint.mOutline, .mBounds = BoundsOf(footprint.mOutline)});
        }
        for (const Rings& area : layout.mWater) {
            mWater.insert(mWater.end(), area.begin(), area.end());
        }
    }

    // Whether a tree at `point` keeps clear of every building by `fromBuildingGu`, of the water by
    // kTreeFromWaterM, and of the land of the streets.
    [[nodiscard]] bool Clear(const GridPoint& point, std::int64_t fromBuildingGu) const {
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

private:
    Rings mStreetLand;
    std::vector<BoundedRing> mBuildings;
    Rings mWater;
};

// Plants the trees of one site, element `element` of `site`, each at the place `placeOf` gives for
// it, when that stands on `land`, `fromEdgeGu` inside it and clear of the obstacles by
// `fromBuildingGu`.
class Planter {
public:
    Planter(std::uint64_t seed, TreeSite site, std::uint32_t element, const Obstacles& obstacles)
        : mHash(seed, StreamId::Trees, static_cast<std::uint32_t>(site), element),
          mObstacles(obstacles) {}

    // The draw for `roll` of tree `tree`, from 0 to below 1.
    [[nodiscard]] double Draw(std::size_t tree, TreeRoll roll) const {
        return ToUnitDouble(mHash.Hash(tree, static_cast<std::uint32_t>(roll)));
    }

    // Plants tree `tree` at `place` when it stands there.
    void Plant(std::vector<Tree>& trees, std::size_t tree, const GridPoint& place,
               std::span<const Ring> land, std::int64_t fromEdgeGu,
               std::int64_t fromBuildingGu) const {
        if (!InsideLand(land, place) || NearerEdges(land, place, fromEdgeGu) ||
            !mObstacles.Clear(place, fromBuildingGu)) {
            return;
        }
        const double radiusM = kMinCrownRadiusM + (Draw(tree, TreeRoll::CrownRadius) *
                                                   (kMaxCrownRadiusM - kMinCrownRadiusM));
        trees.push_back(
            Tree{.mPlace = place,
                 .mCrownRadiusGu = MetresToGu(radiusM),
                 .mModel = Draw(tree, TreeRoll::Model) < 0.5 ? TreeModel::Light : TreeModel::Dark});
    }

private:
    HashPrefix mHash;
    const Obstacles& mObstacles;
};

// Whether Lot `lot` is a farm: its kept Choice kFarmChoice is kFarmWord.
bool IsFarm(const Lot& lot) {
    return std::ranges::any_of(lot.mKeptChoices, [](const KeptChoice& kept) {
        const std::string* word = std::get_if<std::string>(&kept.mResult);
        return kept.mChoice == kFarmChoice && word != nullptr && *word == kFarmWord;
    });
}

void PlantOrchard(const Layout& layout, std::uint32_t lot, std::span<const Ring> reach,
                  std::span<const std::size_t> footprints, const Obstacles& obstacles,
                  std::uint64_t seed, std::vector<Tree>& trees) {
    const Lot& theLot = layout.mLots[lot];
    const Ring& outline = theLot.mArea.front();
    const std::optional<LotFrame> frame = FrameOfLot(outline, StreetEdges(outline, reach));
    if (!frame.has_value()) {
        return;
    }
    std::optional<double> deepestM;
    for (const std::size_t footprint : footprints) {
        for (const GridPoint& corner : layout.mFootprints[footprint].mOutline) {
            const double backM = frame->BackOf(corner);
            deepestM = std::max(deepestM.value_or(backM), backM);
        }
    }
    const double fromM = deepestM.has_value() ? *deepestM + kOrchardBehindM : kOrchardFrontM;
    const double perTree =
        TwiceAreaToSquareMetres(TwiceSignedArea(theLot.mArea)) / kOrchardSquareMPerTree;
    const auto count =
        std::min(kMostOrchardTrees, static_cast<std::size_t>(std::floor(perTree + 0.5)));
    const Planter planter(seed, TreeSite::Orchard, lot, obstacles);
    const std::int64_t fromBuildingGu = MetresToGu(kOrchardTreeFromBuildingM);
    for (std::size_t tree = 0; tree < count; ++tree) {
        const double share =
            (planter.Draw(tree, TreeRoll::Across) * (1.0 + (2.0 * kOrchardBeyondSide))) -
            kOrchardBeyondSide;
        const double acrossM = frame->mLeftM + (share * frame->WidthM());
        const double backM = fromM + (planter.Draw(tree, TreeRoll::Back) * kOrchardDepthM);
        planter.Plant(trees, tree, frame->ToGrid(acrossM, backM), theLot.mArea, 0, fromBuildingGu);
    }
}

void PlantChurchyard(const Layout& layout, std::uint32_t block, const Obstacles& obstacles,
                     std::uint64_t seed, std::vector<Tree>& trees) {
    const Rings& area = layout.mBlocks[block].mArea;
    const std::optional<GridPoint> centre = Centroid(area);
    if (!centre.has_value()) {
        return;
    }
    const Planter planter(seed, TreeSite::Churchyard, block, obstacles);
    for (std::size_t tree = 0; tree < kChurchyardTrees; ++tree) {
        const Direction direction = DirectionRoundCircle(kChurchyardTreeSteps[tree]);
        const GridPoint place{
            .mEast = centre->mEast + MetresToGu(kChurchyardTreeEastM * direction.mEast),
            .mNorth = centre->mNorth + MetresToGu(kChurchyardTreeNorthM * direction.mNorth)};
        planter.Plant(trees, tree, place, area, MetresToGu(kChurchyardTreeFromEdgeM),
                      MetresToGu(kChurchyardTreeFromBuildingM));
    }
}

void PlantGreen(const Layout& layout, std::uint32_t block, std::span<const PointM> middle,
                const Obstacles& obstacles, std::uint64_t seed, std::vector<Tree>& trees) {
    if (middle.size() < 2) {
        return;
    }
    std::vector<double> startM(middle.size(), 0.0);
    for (std::size_t i = 1; i < middle.size(); ++i) {
        const double eastM = middle[i].mEastM - middle[i - 1].mEastM;
        const double northM = middle[i].mNorthM - middle[i - 1].mNorthM;
        startM[i] = startM[i - 1] + std::sqrt((eastM * eastM) + (northM * northM));
    }
    const double lengthM = startM.back();
    const Rings& area = layout.mBlocks[block].mArea;
    const Planter planter(seed, TreeSite::Green, block, obstacles);
    std::size_t segment = 1;
    for (std::size_t step = 0;; ++step) {
        const double atM = kGreenTreeFromEndM + (kGreenTreeStepM * static_cast<double>(step));
        if (atM >= lengthM - kGreenTreeFromEndM) {
            break;
        }
        while (segment + 1 < middle.size() && startM[segment] < atM) {
            ++segment;
        }
        const PointM& from = middle[segment - 1];
        const PointM& to = middle[segment];
        const double segmentM = startM[segment] - startM[segment - 1];
        const double share = segmentM > 0.0 ? (atM - startM[segment - 1]) / segmentM : 0.0;
        const Direction along = Normalised(to.mEastM - from.mEastM, to.mNorthM - from.mNorthM);
        const Direction left = LeftOf(along);
        const double eastM = from.mEastM + (share * (to.mEastM - from.mEastM));
        const double northM = from.mNorthM + (share * (to.mNorthM - from.mNorthM));
        for (std::size_t side = 0; side < 2; ++side) {
            const std::size_t tree = (2 * step) + side;
            if (planter.Draw(tree, TreeRoll::Chance) >= kGreenTreeChance) {
                continue;
            }
            const double asideM =
                (side == 0 ? -1.0 : 1.0) * planter.Draw(tree, TreeRoll::Across) * kGreenTreeAsideM;
            const GridPoint place{.mEast = MetresToGu(eastM + (asideM * left.mEast)),
                                  .mNorth = MetresToGu(northM + (asideM * left.mNorth))};
            planter.Plant(trees, tree, place, area, MetresToGu(kGreenTreeFromEdgeM),
                          MetresToGu(kGreenTreeFromBuildingM));
        }
    }
}

} // namespace

void PlantTrees(Layout& layout, std::uint32_t district, std::uint64_t seed,
                std::span<const PointM> greenMiddle) {
    CITY_GRAMMAR_ASSERT(district < layout.mDistricts.size(), "the District exists");
    // When Clipper2 fails, which on the grid is our bug, no tree stands.
    const std::optional<Rings> streetLand = StreetLand(layout.mStreets);
    const std::optional<Rings> reach = StreetReach(layout);
    if (!streetLand.has_value() || !reach.has_value()) {
        return;
    }
    const Obstacles obstacles(layout, *streetLand);
    std::vector<std::vector<std::size_t>> footprintsOf(layout.mLots.size());
    for (std::size_t i = 0; i < layout.mFootprints.size(); ++i) {
        footprintsOf[layout.mFootprints[i].mLot].push_back(i);
    }
    const auto inDistrict = [&](std::uint32_t block) {
        return layout.mBlocks[block].mDistrict == district;
    };
    std::vector<Tree> trees;
    for (std::size_t i = 0; i < layout.mLots.size(); ++i) {
        const Lot& lot = layout.mLots[i];
        if (inDistrict(lot.mBlock) && !lot.mArea.empty() && IsFarm(lot)) {
            PlantOrchard(layout, static_cast<std::uint32_t>(i), *reach, footprintsOf[i], obstacles,
                         seed, trees);
        }
    }
    for (std::size_t i = 0; i < layout.mBlocks.size(); ++i) {
        const auto block = static_cast<std::uint32_t>(i);
        const Block& theBlock = layout.mBlocks[i];
        if (!inDistrict(block) || theBlock.mArea.empty() || !theBlock.mAmenity.has_value()) {
            continue;
        }
        if (*theBlock.mAmenity == AmenityKind::Church) {
            PlantChurchyard(layout, block, obstacles, seed, trees);
        } else if (*theBlock.mAmenity == AmenityKind::Green) {
            PlantGreen(layout, block, greenMiddle, obstacles, seed, trees);
        }
    }
    layout.mTrees.insert(layout.mTrees.end(), trees.begin(), trees.end());
}

} // namespace CityGrammar::Detail
