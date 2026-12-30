#include "Placement/DistrictPlacement.hpp"

#include "Basics/Assert.hpp"
#include "Basics/RunTasks.hpp"
#include "Basics/Stop.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"
#include "Placement/LotFrame.hpp"
#include "Placement/Placement.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The indices of the Lots of District `district`, in Lot order.
std::vector<std::uint32_t> LotsOf(const Layout& layout, std::uint32_t district) {
    std::vector<std::uint32_t> lots;
    for (std::size_t i = 0; i < layout.mLots.size(); ++i) {
        const std::uint32_t block = layout.mLots[i].mBlock;
        CITY_GRAMMAR_ASSERT(block < layout.mBlocks.size(), "the Lot's Block exists");
        if (block < layout.mBlocks.size() && layout.mBlocks[block].mDistrict == district) {
            lots.push_back(static_cast<std::uint32_t>(i));
        }
    }
    return lots;
}

// Works out the shared walls, the neighbours' eaves and the faces of the Footprints from `first`
// on, against all Footprints of `layout`, as PlaceDistrict says.
void FinishFootprints(Layout& layout, std::size_t first, const BoundedRings& reach,
                      Executor* executor, const std::atomic<bool>* stop) {
    std::vector<Footprint>& footprints = layout.mFootprints;
    // A Footprint grown by kRoundingGu with mitred corners reaches at most twice that beyond its
    // rectangle (the mitre limit in Geometry/Clipper.cpp), plus rounding. Rectangles grown by more
    // than that find every Footprint whose grown ring may hold the middle of a new one's edge,
    // without growing every ring of the Layout.
    constexpr std::int64_t kBeyondMitreGu = 4 * kRoundingGu;
    std::vector<Bounds> bounds(footprints.size());
    for (std::size_t i = 0; i < footprints.size(); ++i) {
        bounds[i] = Grown(BoundsOf(footprints[i].mOutline), kBeyondMitreGu);
    }
    // The Footprints that each new one may share a wall with, in Layout order.
    std::vector<std::vector<std::size_t>> near(footprints.size() - first);
    // Only the new Footprints and the older ones near them are grown, not every one of the Layout.
    std::vector<bool> toBeGrown(footprints.size(), false);
    std::fill(toBeGrown.begin() + static_cast<std::ptrdiff_t>(first), toBeGrown.end(), true);
    for (const auto& [a, b] : TouchingPairs(bounds)) {
        if (a >= first) {
            near[a - first].push_back(b);
            toBeGrown[b] = true;
        }
        if (b >= first) {
            near[b - first].push_back(a);
            toBeGrown[a] = true;
        }
    }
    for (std::vector<std::size_t>& others : near) {
        std::ranges::sort(others);
    }
    std::vector<std::size_t> toGrow;
    for (std::size_t i = 0; i < footprints.size(); ++i) {
        if (toBeGrown[i]) {
            toGrow.push_back(i);
        }
    }
    std::vector<Rings> grown(footprints.size());
    RunTasks(executor, toGrow.size(), [&](std::size_t task) {
        if (IsStopped(stop)) {
            return;
        }
        grown[toGrow[task]] = GrownByRounding(footprints[toGrow[task]].mOutline);
    });
    // Each task writes only the walls of its own Footprint, and reads only the outlines of others.
    const std::span<Footprint> added = std::span(footprints).subspan(first);
    RunTasks(executor, added.size(), [&](std::size_t task) {
        if (IsStopped(stop)) {
            return;
        }
        Footprint& footprint = added[task];
        const Ring& outline = footprint.mOutline;
        const std::size_t edges = outline.size();
        const Rings& lot = layout.mLots[footprint.mLot].mArea;
        // A building reaches at most kRoundingGu beyond its Lot.
        const Rings streets = reach.Near(Grown(BoundsOf(lot.front()), 2 * kRoundingGu));
        // The buildings of the Lot, which are all new and stand together, in Lot order.
        const std::span<const Footprint> onLot =
            std::ranges::equal_range(added, footprint.mLot, {}, &Footprint::mLot);
        // The Lot without a band of kRoundingGu along its edges: a middle outside it lies on the
        // Lot's edge. When Clipper2 fails, which on the grid is our bug, the Lot itself counts.
        const Rings inner = OffsetRings(lot, -kRoundingGu, OffsetJoin::Mitre).value_or(lot);
        footprint.mSharedWalls.assign(edges, false);
        footprint.mNeighbourEavesGu.assign(edges, std::nullopt);
        footprint.mFaces.assign(edges, WallFace::Courtyard);
        for (std::size_t edge = 0; edge < edges; ++edge) {
            const GridPoint& from = outline[edge];
            const GridPoint& to = outline[(edge + 1) % edges];
            for (const std::size_t other : near[task]) {
                // A Bay stands on the wall of its building, which goes on beside it. The Bay's own
                // wall against the building is a shared one.
                if (footprints[other].mPart == BuildingPart::Bay &&
                    footprint.mPart != BuildingPart::Bay &&
                    footprints[other].mLot == footprint.mLot) {
                    continue;
                }
                if (MiddleOnLand(grown[other], from, to)) {
                    footprint.mSharedWalls[edge] = true;
                    footprint.mNeighbourEavesGu[edge] = footprints[other].mEavesHeightGu;
                    break;
                }
            }
            const bool atNeighbour =
                footprint.mSharedWalls[edge] || !MiddleInsideLand(inner, from, to);
            if (MiddleOnLand(streets, from, to) ||
                (!atNeighbour && LooksAtStreet(from, to, lot, onLot, streets))) {
                footprint.mFaces[edge] = WallFace::Street;
            } else if (atNeighbour) {
                footprint.mFaces[edge] = WallFace::Neighbour;
            }
        }
    });
}

} // namespace

Result<void> PlaceDistrict(Layout& layout, std::uint32_t district, std::span<const RuleFile> files,
                           const PlacementSettings& settings, Executor* executor,
                           const std::atomic<bool>* stop) noexcept {
    CITY_GRAMMAR_ASSERT(district < layout.mDistricts.size(), "the District exists");
    if (district >= layout.mDistricts.size()) {
        return {};
    }
    const District& theDistrict = layout.mDistricts[district];
    const auto file = std::ranges::find(files, theDistrict.mEra, &RuleFile::mEra);
    if (file == files.end()) {
        return Unexpected(Error{.mCode = ErrorCode::OutOfRange,
                                .mMessage = std::format("District {} is of the Era {}, which no "
                                                        "Rule File describes",
                                                        district, theDistrict.mEra)});
    }
    if (std::ranges::find(file->mDistrictKinds, theDistrict.mDistrictKind, &DistrictKind::mName) ==
        file->mDistrictKinds.end()) {
        return Unexpected(
            Error{.mCode = ErrorCode::OutOfRange,
                  .mMessage = std::format("District {} is of the District Kind {}, which the Rule "
                                          "File of the Era {} lacks",
                                          district, theDistrict.mDistrictKind, theDistrict.mEra)});
    }

    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    // The land of the streets, worked out once for every Lot rather than once for each.
    const BoundedRings reach(StreetReach(layout).value_or(Rings{}));
    const std::vector<std::uint32_t> lots = LotsOf(layout, district);
    std::vector<LotPlacement> placed(lots.size());
    std::vector<std::optional<Error>> mistakes(lots.size());
    RunTasks(executor, lots.size(), [&](std::size_t task) {
        // A stopped task skips its work: what is placed then is thrown away below.
        if (IsStopped(stop)) {
            return;
        }
        const Rings& area = layout.mLots[lots[task]].mArea;
        const Rings near =
            area.empty() ? Rings{} : reach.Near(Grown(BoundsOf(area.front()), kRoundingGu));
        Result<LotPlacement> lot = PlaceLot(layout, lots[task], *file, settings, near);
        if (lot.has_value()) {
            placed[task] = std::move(lot).value();
        } else {
            mistakes[task] = std::move(lot).error();
        }
    });
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    for (std::optional<Error>& mistake : mistakes) {
        if (mistake.has_value()) {
            return Unexpected(std::move(*mistake));
        }
    }

    const std::size_t first = layout.mFootprints.size();
    for (LotPlacement& lot : placed) {
        AddLotPlacement(layout, std::move(lot));
    }
    FinishFootprints(layout, first, reach, executor, stop);
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    return {};
}

} // namespace CityGrammar::Detail
