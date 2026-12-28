#include "Placement/DistrictPlacement.hpp"

#include "Basics/Assert.hpp"
#include "Basics/RunTasks.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Placement/LotFrame.hpp"
#include "Placement/Placement.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The rings of an area with their rectangles, to pick those that may hold a point quickly.
struct BoundedRings {
    Rings mRings = {};
    std::vector<Bounds> mBounds = {};

    explicit BoundedRings(Rings rings) : mRings(std::move(rings)) {
        for (const Ring& ring : mRings) {
            mBounds.push_back(BoundsOf(ring));
        }
    }

    // The rings whose rectangles touch `bounds`, in their order. A ring winds around no point
    // outside its rectangle, so on `bounds` they make the same land as all of them.
    [[nodiscard]] Rings Near(const Bounds& bounds) const {
        Rings near;
        for (std::size_t i = 0; i < mRings.size(); ++i) {
            if (Touch(bounds, mBounds[i])) {
                near.push_back(mRings[i]);
            }
        }
        return near;
    }
};

// Whether the middle of the edge from `from` to `to` lies inside the area `rings`, not on its
// edges: inside an outer ring and neither inside a hole nor on its edge. Exact.
bool MiddleInside(std::span<const Ring> rings, const GridPoint& from, const GridPoint& to) {
    std::int64_t outer = 0;
    std::int64_t holes = 0;
    for (const Ring& ring : rings) {
        const RingSide side = LocateMiddle(ring, from, to);
        if (TwiceSignedArea(std::span(&ring, 1)).Sign() > 0) {
            outer += side == RingSide::Inside ? 1 : 0;
        } else {
            holes += side != RingSide::Outside ? 1 : 0;
        }
    }
    return outer > holes;
}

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
                      Executor* executor) {
    std::vector<Footprint>& footprints = layout.mFootprints;
    // Every Footprint grown by kRoundingGu. When Clipper2 fails, which on the grid is our bug, the
    // Footprint itself counts.
    std::vector<Rings> grown(footprints.size());
    std::vector<Bounds> bounds(footprints.size());
    RunTasks(executor, footprints.size(), [&](std::size_t i) {
        const Ring& outline = footprints[i].mOutline;
        grown[i] = OffsetRings(std::span(&outline, 1), kRoundingGu, OffsetJoin::Mitre)
                       .value_or(Rings{outline});
        Bounds around = BoundsOf(outline);
        for (const Ring& ring : grown[i]) {
            const Bounds ofRing = BoundsOf(ring);
            around = Bounds{.mWest = std::min(around.mWest, ofRing.mWest),
                            .mSouth = std::min(around.mSouth, ofRing.mSouth),
                            .mEast = std::max(around.mEast, ofRing.mEast),
                            .mNorth = std::max(around.mNorth, ofRing.mNorth)};
        }
        bounds[i] = around;
    });
    // The Footprints that each new one may share a wall with, in Layout order.
    std::vector<std::vector<std::size_t>> near(footprints.size() - first);
    for (const auto& [a, b] : TouchingPairs(bounds)) {
        if (a >= first) {
            near[a - first].push_back(b);
        }
        if (b >= first) {
            near[b - first].push_back(a);
        }
    }
    for (std::vector<std::size_t>& others : near) {
        std::ranges::sort(others);
    }
    RunTasks(executor, footprints.size() - first, [&](std::size_t task) {
        const std::size_t i = first + task;
        Footprint& footprint = footprints[i];
        const Ring& outline = footprint.mOutline;
        const std::size_t edges = outline.size();
        const Rings streets = reach.Near(Grown(BoundsOf(outline), kRoundingGu));
        const Rings& lot = layout.mLots[footprint.mLot].mArea;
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
                if (MiddleOnLand(grown[other], from, to)) {
                    footprint.mSharedWalls[edge] = true;
                    footprint.mNeighbourEavesGu[edge] = footprints[other].mEavesHeightGu;
                    break;
                }
            }
            if (MiddleOnLand(streets, from, to)) {
                footprint.mFaces[edge] = WallFace::Street;
            } else if (footprint.mSharedWalls[edge] || !MiddleInside(inner, from, to)) {
                footprint.mFaces[edge] = WallFace::Neighbour;
            }
        }
    });
}

} // namespace

Result<void> PlaceDistrict(Layout& layout, std::uint32_t district, std::span<const RuleFile> files,
                           const PlacementSettings& settings, Executor* executor) noexcept {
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

    // The land of the streets, worked out once for every Lot rather than once for each.
    const BoundedRings reach(StreetReach(layout).value_or(Rings{}));
    const std::vector<std::uint32_t> lots = LotsOf(layout, district);
    std::vector<LotPlacement> placed(lots.size());
    std::vector<std::optional<Error>> mistakes(lots.size());
    RunTasks(executor, lots.size(), [&](std::size_t task) {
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
    for (std::optional<Error>& mistake : mistakes) {
        if (mistake.has_value()) {
            return Unexpected(std::move(*mistake));
        }
    }

    const std::size_t first = layout.mFootprints.size();
    for (LotPlacement& lot : placed) {
        AddLotPlacement(layout, std::move(lot));
    }
    FinishFootprints(layout, first, reach, executor);
    return {};
}

} // namespace CityGrammar::Detail
