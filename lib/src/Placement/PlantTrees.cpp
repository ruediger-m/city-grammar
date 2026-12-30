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
#include "Placement/TreePlanter.hpp"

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

// Whether Lot `lot` is a farm: its kept Choice kFarmChoice is kFarmWord.
bool IsFarm(const Lot& lot) {
    return std::ranges::any_of(lot.mKeptChoices, [](const KeptChoice& kept) {
        const std::string* word = std::get_if<std::string>(&kept.mResult);
        return kept.mChoice == kFarmChoice && word != nullptr && *word == kFarmWord;
    });
}

void PlantOrchard(const Layout& layout, std::uint32_t lot, std::span<const Ring> reach,
                  std::span<const std::size_t> footprints, const TreeObstacles& obstacles,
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
    const TreePlanter planter(seed, TreeSite::Orchard, lot, obstacles);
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

void PlantChurchyard(const Layout& layout, std::uint32_t block, const TreeObstacles& obstacles,
                     std::uint64_t seed, std::vector<Tree>& trees) {
    const Rings& area = layout.mBlocks[block].mArea;
    const std::optional<GridPoint> centre = Centroid(area);
    if (!centre.has_value()) {
        return;
    }
    const TreePlanter planter(seed, TreeSite::Churchyard, block, obstacles);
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
                const TreeObstacles& obstacles, std::uint64_t seed, std::vector<Tree>& trees) {
    if (middle.size() < 2) {
        return;
    }
    std::vector<double> startM(middle.size(), 0.0);
    for (std::size_t i = 1; i < middle.size(); ++i) {
        startM[i] = startM[i - 1] + DistanceBetweenM(middle[i - 1], middle[i]);
    }
    const double lengthM = startM.back();
    const Rings& area = layout.mBlocks[block].mArea;
    const TreePlanter planter(seed, TreeSite::Green, block, obstacles);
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
        const Direction left = LeftOf(DirectionFrom(from, to));
        const PointM at{.mEastM = from.mEastM + (share * (to.mEastM - from.mEastM)),
                        .mNorthM = from.mNorthM + (share * (to.mNorthM - from.mNorthM))};
        for (std::size_t side = 0; side < 2; ++side) {
            const std::size_t tree = (2 * step) + side;
            if (planter.Draw(tree, TreeRoll::Chance) >= kGreenTreeChance) {
                continue;
            }
            const double asideM =
                (side == 0 ? -1.0 : 1.0) * planter.Draw(tree, TreeRoll::Across) * kGreenTreeAsideM;
            planter.Plant(trees, tree, ToGrid(Moved(at, left, asideM)), area,
                          MetresToGu(kGreenTreeFromEdgeM), MetresToGu(kGreenTreeFromBuildingM));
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
    const TreeObstacles obstacles(layout, *streetLand);
    std::vector<std::vector<std::size_t>> footprintsOf(layout.mLots.size());
    for (std::size_t i = 0; i < layout.mFootprints.size(); ++i) {
        if (layout.mFootprints[i].mLot < footprintsOf.size()) {
            footprintsOf[layout.mFootprints[i].mLot].push_back(i);
        }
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
