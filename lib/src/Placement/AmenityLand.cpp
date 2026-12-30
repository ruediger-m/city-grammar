#include "Placement/AmenityLand.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/Directions.hpp"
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

// The dot product of `point`, as a vector from the origin, with `direction`, in metres.
double Along(const PointM& point, const Direction& direction) {
    return (point.mEastM * direction.mEast) + (point.mNorthM * direction.mNorth);
}

// The point `alongM` along `direction` and `asideM` along its left-hand direction, from the
// origin.
PointM PointOf(const Direction& direction, double alongM, double asideM) {
    const Direction left = LeftOf(direction);
    return {.mEastM = (alongM * direction.mEast) + (asideM * left.mEast),
            .mNorthM = (alongM * direction.mNorth) + (asideM * left.mNorth)};
}

// The least and the greatest extent of `ring` along `direction`, in metres.
struct Extent {
    double mFromM = 0.0;
    double mToM = 0.0;
};

Extent ExtentAlong(std::span<const PointM> ring, const Direction& direction) {
    Extent extent{.mFromM = Along(ring.front(), direction), .mToM = Along(ring.front(), direction)};
    for (const PointM& point : ring) {
        extent.mFromM = std::min(extent.mFromM, Along(point, direction));
        extent.mToM = std::max(extent.mToM, Along(point, direction));
    }
    return extent;
}

// Where the line through `through` along `direction` first and last crosses `ring`, in metres
// along `direction`, or std::nullopt when it misses it.
std::optional<Extent> CrossingsOf(std::span<const PointM> ring, const PointM& through,
                                  const Direction& direction) {
    const Direction left = LeftOf(direction);
    std::optional<Extent> found;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const PointM& from = ring[i];
        const PointM& to = ring[(i + 1) % ring.size()];
        const PointM fromRelative{.mEastM = from.mEastM - through.mEastM,
                                  .mNorthM = from.mNorthM - through.mNorthM};
        const PointM toRelative{.mEastM = to.mEastM - through.mEastM,
                                .mNorthM = to.mNorthM - through.mNorthM};
        const double fromAside = Along(fromRelative, left);
        const double toAside = Along(toRelative, left);
        // Each edge counts with its start but not its end, so a corner on the line counts once.
        if ((fromAside > 0.0) == (toAside > 0.0)) {
            continue;
        }
        const double share = fromAside / (fromAside - toAside);
        const double fromAlong = Along(fromRelative, direction);
        const double atM = Along(through, direction) + fromAlong +
                           (share * (Along(toRelative, direction) - fromAlong));
        found = found.has_value() ? Extent{.mFromM = std::min(found->mFromM, atM),
                                           .mToM = std::max(found->mToM, atM)}
                                  : Extent{.mFromM = atM, .mToM = atM};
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
        mLongest = DirectionFrom(mOuter[longest], mOuter[(longest + 1) % mOuter.size()]);
        mCentre = ToMetres(Centroid(mArea).value_or(outer.front()));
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
            const double alongM =
                along.mFromM + ((along.mToM - along.mFromM) * mPlanter.Draw(tree, TreeRoll::Along));
            const double acrossM = across.mFromM + ((across.mToM - across.mFromM) *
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
    [[nodiscard]] const PointM& Centre() const { return mCentre; }
    [[nodiscard]] std::span<const PointM> Outer() const { return mOuter; }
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
    Direction mLongest;
    PointM mCentre;
    std::vector<Tree> mTrees;
    std::vector<Footpath> mFootpaths;
    std::vector<WallLine> mWalls;
};

void FurnishSquare(AmenityBlock& block) {
    block.PlantRows(kSquareTreeRowInsetM);
}

void FurnishPark(AmenityBlock& block) {
    const std::optional<Extent> crossings =
        CrossingsOf(block.Outer(), block.Centre(), block.Longest());
    if (crossings.has_value()) {
        block.AddFootpath(block.Longest(), crossings->mFromM, crossings->mToM);
    }
    const double perTree = block.AreaSquareM() / kParkSquareMPerTree;
    block.PlantScattered(static_cast<std::size_t>(std::floor(perTree + 0.5)));
}

void FurnishCemetery(AmenityBlock& block) {
    for (const Direction& direction : {block.Longest(), LeftOf(block.Longest())}) {
        const Extent extent = ExtentAlong(block.Outer(), direction);
        const double fromM = extent.mFromM + kCemeteryFootpathFromEndM;
        const double toM = extent.mToM - kCemeteryFootpathFromEndM;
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
