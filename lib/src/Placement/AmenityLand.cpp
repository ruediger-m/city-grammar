#include "Placement/AmenityLand.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/Directions.hpp"
#include "Growth/PieceStreets.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Placement/PlantTrees.hpp"
#include "Placement/SharedCourtyards.hpp"
#include "Placement/TreePlanter.hpp"
#include "Rules/Facts.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The point `alongM` along `direction` and `asideM` along its left-hand direction, from the
// origin.
PointM PointOf(const Direction& direction, double alongM, double asideM) {
    const Direction left = LeftOf(direction);
    return {.mEastM = (alongM * direction.mEast) + (asideM * left.mEast),
            .mNorthM = (alongM * direction.mNorth) + (asideM * left.mNorth)};
}

// Where the line through `through` along `edge`, the difference of two grid points, first and
// last crosses `ring`, in metres along `direction`, the direction of `edge`; or std::nullopt when
// it misses it. On which side of the line each corner lies is decided exactly (ADR 0001): `edge`
// and each corner's offset from `through` are within ±2^31, so each product is within 2^62 and
// their difference exact in Int128. Only where an edge crosses it is worked out in metres.
std::optional<Extent> CrossingsOf(const Ring& ring, const GridPoint& through, const GridPoint& edge,
                                  const Direction& direction) {
    const auto aside = [&](const GridPoint& point) {
        return Multiply(edge.mEast, point.mNorth - through.mNorth) -
               Multiply(edge.mNorth, point.mEast - through.mEast);
    };
    std::optional<Extent> found;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const GridPoint& from = ring[i];
        const GridPoint& to = ring[(i + 1) % ring.size()];
        const Int128 fromAside = aside(from);
        const Int128 toAside = aside(to);
        // Each edge counts with its start but not its end, so a corner on the line counts once.
        if ((fromAside.Sign() > 0) == (toAside.Sign() > 0)) {
            continue;
        }
        // The signs differ, so the difference isn't 0.
        const double share = ToDouble(fromAside) / ToDouble(fromAside - toAside);
        const double fromAlongM = Along(ToMetres(from), direction);
        const double atM = fromAlongM + (share * (Along(ToMetres(to), direction) - fromAlongM));
        found = found.has_value() ? Extent{.mLeastM = std::min(found->mLeastM, atM),
                                           .mLargestM = std::max(found->mLargestM, atM)}
                                  : Extent{.mLeastM = atM, .mLargestM = atM};
    }
    return found;
}

// The Block whose open land is furnished, with what its trees must keep clear of.
class AmenityBlock {
public:
    AmenityBlock(const Layout& layout, std::uint32_t block, TreeSite site,
                 const TreeObstacles& obstacles, std::uint64_t seed)
        : mArea(layout.mBlocks[block].mArea), mBlock(block),
          mOuter(InMetres(layout.mBlocks[block].mArea.front())),
          mPlanter(seed, site, block, obstacles), mFootpathsBefore(layout.mFootpaths) {
        const Ring& outer = mArea.front();
        const std::size_t longest = LongestEdge(outer);
        const GridPoint& longestFrom = outer[longest];
        const GridPoint& longestTo = outer[(longest + 1) % outer.size()];
        mLongestEdge = {.mEast = longestTo.mEast - longestFrom.mEast,
                        .mNorth = longestTo.mNorth - longestFrom.mNorth};
        mLongest = DirectionFrom(ToMetres(longestFrom), ToMetres(longestTo));
        mCentroid = Centroid(mArea).value_or(outer.front());
        mCentre = ToMetres(mCentroid);
    }

    // Adds a footpath through the centroid along `direction`, from `fromM` to `toM` along it.
    void AddFootpath(const Direction& direction, double fromM, double toM) {
        const double asideM = Along(mCentre, LeftOf(direction));
        const GridPoint from = ToGrid(PointOf(direction, fromM, asideM));
        const GridPoint to = ToGrid(PointOf(direction, toM, asideM));
        if (from == to) {
            return;
        }
        mFootpaths.push_back(
            Footpath{.mCentreLine = {from, to}, .mHalfWidthGu = MetresToGu(kFootpathWidthM / 2.0)});
    }

    // Plants the rows of trees along every edge of the Block inset by `insetM`.
    void PlantRows(double insetM) {
        // When Clipper2 fails, which on the grid is our bug, the rows stay empty.
        const std::optional<Rings> inset =
            OffsetRings(mArea, -MetresToGu(insetM), OffsetJoin::Mitre);
        if (!inset.has_value()) {
            return;
        }
        std::size_t tree = 0;
        for (const Ring& ring : *inset) {
            const std::vector<PointM> points = InMetres(ring);
            for (std::size_t i = 0; i < points.size(); ++i) {
                const PointM& from = points[i];
                const PointM& to = points[(i + 1) % points.size()];
                const double lengthM = DistanceBetweenM(from, to);
                const Direction direction = DirectionFrom(from, to);
                for (std::size_t step = 0;; ++step) {
                    const double atM = kTreeRowStepM * static_cast<double>(step);
                    if (atM > lengthM - kTreeRowFromEndM) {
                        break;
                    }
                    Plant(tree, ToGrid(Moved(from, direction, atM)), 0);
                    ++tree;
                }
            }
        }
    }

    // Tries `count` trees, each drawn evenly within the Block's extent along and across its
    // longest edge, kept at least kParkTreeFromEdgeM inside it.
    void PlantScattered(std::size_t count) {
        const Extent along = ExtentAlong(mOuter, mLongest);
        const Extent across = ExtentAlong(mOuter, LeftOf(mLongest));
        for (std::size_t tree = 0; tree < count; ++tree) {
            const double alongM = along.mLeastM + ((along.mLargestM - along.mLeastM) *
                                                   mPlanter.Draw(tree, TreeRoll::Along));
            const double acrossM = across.mLeastM + ((across.mLargestM - across.mLeastM) *
                                                     mPlanter.Draw(tree, TreeRoll::Across));
            Plant(tree, ToGrid(PointOf(mLongest, alongM, acrossM)), MetresToGu(kParkTreeFromEdgeM));
        }
    }

    // Adds a closed wall line round each ring of the Block inset by `insetM`.
    void AddWalls(double insetM) {
        // When Clipper2 fails, which on the grid is our bug, the wall is missing.
        const std::optional<Rings> inset =
            OffsetRings(mArea, -MetresToGu(insetM), OffsetJoin::Mitre);
        if (!inset.has_value()) {
            return;
        }
        for (const Ring& ring : *inset) {
            Path line(ring.begin(), ring.end());
            line.push_back(ring.front());
            mWalls.push_back(WallLine{.mBlock = mBlock, .mLot = std::nullopt, .mLine = line});
        }
    }

    [[nodiscard]] const Direction& Longest() const { return mLongest; }
    [[nodiscard]] std::span<const PointM> Outer() const { return mOuter; }

    // Where the line through the centroid along the longest edge first and last crosses the
    // Block's outer ring, in metres along Longest(), or std::nullopt when it misses it.
    [[nodiscard]] std::optional<Extent> LongestLineCrossings() const {
        return CrossingsOf(mArea.front(), mCentroid, mLongestEdge, mLongest);
    }
    [[nodiscard]] double AreaSquareM() const {
        return TwiceAreaToSquareMetres(TwiceSignedArea(mArea));
    }

    // Moves what it made to the ends of `trees`, `footpaths` and `walls`.
    void MoveTo(std::vector<Tree>& trees, std::vector<Footpath>& footpaths,
                std::vector<WallLine>& walls) {
        trees.insert(trees.end(), mTrees.begin(), mTrees.end());
        footpaths.insert(footpaths.end(), mFootpaths.begin(), mFootpaths.end());
        walls.insert(walls.end(), mWalls.begin(), mWalls.end());
    }

private:
    // Whether `place` lies nearer the centre line of a footpath than half its width and
    // kAmenityTreeFromFootpathEdgeM.
    [[nodiscard]] bool OnFootpath(const GridPoint& place) const {
        const auto near = [&](const Footpath& footpath) {
            const std::int64_t distanceGu =
                footpath.mHalfWidthGu + MetresToGu(kAmenityTreeFromFootpathEdgeM);
            const Path& line = footpath.mCentreLine;
            for (std::size_t i = 1; i < line.size(); ++i) {
                if (PointNearerSegment(place, line[i - 1], line[i], distanceGu)) {
                    return true;
                }
            }
            return false;
        };
        return std::ranges::any_of(mFootpathsBefore, near) || std::ranges::any_of(mFootpaths, near);
    }

    void Plant(std::size_t tree, const GridPoint& place, std::int64_t fromEdgeGu) {
        if (OnFootpath(place)) {
            return;
        }
        mPlanter.Plant(mTrees, tree, place, mArea, fromEdgeGu,
                       MetresToGu(kChurchyardTreeFromBuildingM));
    }

    const Rings& mArea;
    std::uint32_t mBlock;
    std::vector<PointM> mOuter;
    TreePlanter mPlanter;
    std::span<const Footpath> mFootpathsBefore;
    GridPoint mLongestEdge;
    Direction mLongest;
    GridPoint mCentroid;
    PointM mCentre;
    std::vector<Tree> mTrees;
    std::vector<Footpath> mFootpaths;
    std::vector<WallLine> mWalls;
};

void FurnishSquare(AmenityBlock& block) {
    block.PlantRows(kSquareTreeRowInsetM);
}

void FurnishPark(AmenityBlock& block) {
    const std::optional<Extent> crossings = block.LongestLineCrossings();
    if (crossings.has_value()) {
        block.AddFootpath(block.Longest(), crossings->mLeastM, crossings->mLargestM);
    }
    const double perTree = block.AreaSquareM() / kParkSquareMPerTree;
    block.PlantScattered(static_cast<std::size_t>(std::floor(perTree + 0.5)));
}

void FurnishCemetery(AmenityBlock& block) {
    for (const Direction& direction : {block.Longest(), LeftOf(block.Longest())}) {
        const Extent extent = ExtentAlong(block.Outer(), direction);
        const double fromM = extent.mLeastM + kCemeteryFootpathFromEndM;
        const double toM = extent.mLargestM - kCemeteryFootpathFromEndM;
        if (fromM < toM) {
            block.AddFootpath(direction, fromM, toM);
        }
    }
    block.PlantRows(kCemeteryTreeRowInsetM);
    block.AddWalls(kCemeteryWallInsetM);
}

// The TreeSite of a Block of `amenity`, or std::nullopt when FurnishAmenityLand leaves it alone.
std::optional<TreeSite> SiteOf(AmenityKind amenity) {
    switch (amenity) {
    case AmenityKind::Square:
        return TreeSite::Square;
    case AmenityKind::Park:
        return TreeSite::Park;
    case AmenityKind::Cemetery:
        return TreeSite::Cemetery;
    default:
        return std::nullopt;
    }
}

} // namespace

void FurnishAmenityLand(Layout& layout, std::uint32_t district, std::uint64_t seed) {
    CITY_GRAMMAR_ASSERT(district < layout.mDistricts.size(), "the District exists");
    // When Clipper2 fails, which on the grid is our bug, nothing is added.
    const std::optional<Rings> streetLand = StreetLand(layout.mStreets);
    if (!streetLand.has_value()) {
        return;
    }
    const TreeObstacles obstacles(layout, *streetLand);
    std::vector<Tree> trees;
    std::vector<Footpath> footpaths;
    std::vector<WallLine> walls;
    for (std::size_t i = 0; i < layout.mBlocks.size(); ++i) {
        const Block& theBlock = layout.mBlocks[i];
        if (theBlock.mDistrict != district || theBlock.mArea.empty() ||
            theBlock.mArea.front().size() < 3 || !theBlock.mAmenity.has_value()) {
            continue;
        }
        const std::optional<TreeSite> site = SiteOf(*theBlock.mAmenity);
        if (!site.has_value()) {
            continue;
        }
        AmenityBlock block(layout, static_cast<std::uint32_t>(i), *site, obstacles, seed);
        if (*site == TreeSite::Square) {
            FurnishSquare(block);
        } else if (*site == TreeSite::Park) {
            FurnishPark(block);
        } else {
            FurnishCemetery(block);
        }
        block.MoveTo(trees, footpaths, walls);
    }
    layout.mTrees.insert(layout.mTrees.end(), trees.begin(), trees.end());
    layout.mFootpaths.insert(layout.mFootpaths.end(), footpaths.begin(), footpaths.end());
    layout.mWalls.insert(layout.mWalls.end(), walls.begin(), walls.end());
}

} // namespace CityGrammar::Detail
