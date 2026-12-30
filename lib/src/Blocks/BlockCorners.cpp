#include "Blocks/BlockCorners.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Hash.hpp"
#include "Basics/Logging.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/Directions.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"

#include <CityGrammar/Log.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The outer ring of a Block, with whether each of its edges lies at a street. Edge i runs from
// point i to point i + 1, the last one back to point 0.
struct Outline {
    Ring mRing = {};
    std::vector<bool> mAtStreet = {};
};

std::size_t Before(std::size_t index, std::size_t size) {
    return (index + size - 1) % size;
}

std::size_t After(std::size_t index, std::size_t size) {
    return (index + 1) % size;
}

GridPoint Difference(const GridPoint& from, const GridPoint& to) {
    return {.mEast = to.mEast - from.mEast, .mNorth = to.mNorth - from.mNorth};
}

Int128 LengthSquared(const GridPoint& vector) {
    return Multiply(vector.mEast, vector.mEast) + Multiply(vector.mNorth, vector.mNorth);
}

// Whether the cosine of the angle between `a` and `c` is at least `above` / `below`, or above it
// when `strict`, for `above` and `below` above 0. Exact: with each coordinate within
// kLongestCornerEdgeGu, each product of two is within 2^53 and each square of a sum within 2^108,
// so the sides, at most 100 times that, fit in Int128 (ADR 0001).
bool CosineBeyond(const GridPoint& a, const GridPoint& c, std::int64_t above, std::int64_t below,
                  bool strict) {
    const Int128 dot = Multiply(a.mEast, c.mEast) + Multiply(a.mNorth, c.mNorth);
    if (dot.Sign() <= 0) {
        return false;
    }
    const Int128 left = Int128(below * below) * dot * dot;
    const Int128 right = Int128(above * above) * LengthSquared(a) * LengthSquared(c);
    return strict ? left > right : left >= right;
}

// Twice `squareM` square metres in square grid units, as TwiceSignedArea gives an area.
Int128 TwiceSquareGu(std::int64_t squareM) {
    const std::int64_t metreGu = MetresToGu(1.0);
    return Int128(2 * squareM) * Int128(metreGu) * Int128(metreGu);
}

// Whether every edge of `ring` lies within kLongestCornerEdgeGu along each grid axis.
bool EdgesWithinLimit(const Ring& ring) {
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const GridPoint edge = Difference(ring[i], ring[After(i, ring.size())]);
        if (std::abs(edge.mEast) > kLongestCornerEdgeGu ||
            std::abs(edge.mNorth) > kLongestCornerEdgeGu) {
            return false;
        }
    }
    return true;
}

// A corner of a ring in metres: the directions to the points before and after it, how far they
// lie, and the cosine and half angle between those directions. Only + - * / and square roots
// (ADR 0001), for placing the new points, not for deciding.
struct Corner {
    PointM mAt = {};
    Direction mToBefore = {};
    Direction mToAfter = {};
    double mBeforeM = 0.0;
    double mAfterM = 0.0;
    double mCosHalf = 1.0;
    double mSinHalf = 0.0;
    double mCosine = 1.0;
};

Corner CornerOf(const Ring& ring, std::size_t index) {
    const PointM at = ToMetres(ring[index]);
    const PointM before = ToMetres(ring[Before(index, ring.size())]);
    const PointM after = ToMetres(ring[After(index, ring.size())]);
    Corner corner{.mAt = at,
                  .mToBefore = DirectionFrom(at, before),
                  .mToAfter = DirectionFrom(at, after),
                  .mBeforeM = DistanceBetweenM(at, before),
                  .mAfterM = DistanceBetweenM(at, after)};
    corner.mCosine = std::clamp(Dot(corner.mToBefore, corner.mToAfter), -1.0, 1.0);
    corner.mCosHalf = std::sqrt((1.0 + corner.mCosine) / 2.0);
    corner.mSinHalf = std::sqrt((1.0 - corner.mCosine) / 2.0);
    return corner;
}

// Whether both sides of corner `index` of `outline` lie at a street.
bool StreetsOnBothSides(const Outline& outline, std::size_t index) {
    return outline.mAtStreet[Before(index, outline.mRing.size())] && outline.mAtStreet[index];
}

// `outline` with its point `index` replaced by `first` and `second`, and the new edge between them
// at a street.
Outline Replaced(const Outline& outline, std::size_t index, const GridPoint& first,
                 const GridPoint& second) {
    Outline replaced;
    for (std::size_t i = 0; i < outline.mRing.size(); ++i) {
        if (i == index) {
            replaced.mRing.push_back(first);
            replaced.mAtStreet.push_back(true);
            replaced.mRing.push_back(second);
        } else {
            replaced.mRing.push_back(outline.mRing[i]);
        }
        replaced.mAtStreet.push_back(outline.mAtStreet[i]);
    }
    return replaced;
}

// Whether `ring` is simple and runs counter-clockwise.
bool IsSoundRing(const Ring& ring) {
    return ring.size() >= 3 && !FindDefect(ring).has_value() && TwiceSignedArea(ring).Sign() > 0;
}

// A small square cut off a Block.
struct SmallSquare {
    // The cosine of its corner, to find the sharpest.
    double mCosine = 0.0;
    Ring mArea = {};
    Outline mRest = {};
    std::array<GridPoint, kSmallSquareTreesAt.size()> mTrees = {};
};

// The small square at corner `index` of `outline`, when it gets one.
std::optional<SmallSquare> SmallSquareAt(const Outline& outline, std::size_t index) {
    const Ring& ring = outline.mRing;
    const GridPoint& before = ring[Before(index, ring.size())];
    const GridPoint& at = ring[index];
    const GridPoint& after = ring[After(index, ring.size())];
    if (!StreetsOnBothSides(outline, index) || Orientation(before, at, after) <= 0 ||
        !CosineBeyond(Difference(at, before), Difference(at, after), kSmallSquareCosineAbove,
                      kSmallSquareCosineBelow, false)) {
        return std::nullopt;
    }
    const Corner corner = CornerOf(ring, index);
    // Where the lines of the sides lie kSmallSquareWidthM apart: half of it across the line that
    // halves the angle, along it, and along each side.
    const double halfWidthM = kSmallSquareWidthM / 2.0;
    const double alongMiddleM = halfWidthM * corner.mCosHalf / corner.mSinHalf;
    const double alongSidesM = halfWidthM / corner.mSinHalf;
    if (alongMiddleM > kSmallSquareFarthestM || alongSidesM >= corner.mBeforeM ||
        alongSidesM >= corner.mAfterM) {
        return std::nullopt;
    }
    const GridPoint first = ToGrid(Moved(corner.mAt, corner.mToBefore, alongSidesM));
    const GridPoint second = ToGrid(Moved(corner.mAt, corner.mToAfter, alongSidesM));
    SmallSquare square{.mCosine = corner.mCosine,
                       .mArea = {first, at, second},
                       .mRest = Replaced(outline, index, first, second)};
    if (!IsSoundRing(square.mArea) || !IsSoundRing(square.mRest.mRing) ||
        TwiceSignedArea(square.mRest.mRing) < TwiceSquareGu(kSmallSquareLeastRestSquareM)) {
        return std::nullopt;
    }
    const Direction middle = Normalised(corner.mToBefore.mEast + corner.mToAfter.mEast,
                                        corner.mToBefore.mNorth + corner.mToAfter.mNorth);
    for (std::size_t tree = 0; tree < kSmallSquareTreesAt.size(); ++tree) {
        square.mTrees[tree] =
            ToGrid(Moved(corner.mAt, middle, kSmallSquareTreesAt[tree] * alongMiddleM));
    }
    return square;
}

// How far along each of its sides corner `index` of `outline` would be cut off, in metres, when it
// turns by more than 45° towards the Block with streets on both sides; std::nullopt when not.
std::optional<double> CutAlongSidesM(const Outline& outline, std::size_t index) {
    const Ring& ring = outline.mRing;
    const GridPoint& before = ring[Before(index, ring.size())];
    const GridPoint& at = ring[index];
    const GridPoint& after = ring[After(index, ring.size())];
    if (!StreetsOnBothSides(outline, index) ||
        TurnsSharply(Difference(before, at), Difference(at, after)) != SharpTurn::Left) {
        return std::nullopt;
    }
    const GridPoint toBefore = Difference(at, before);
    const GridPoint toAfter = Difference(at, after);
    double alongMiddleM = kCutCornerM;
    if (CosineBeyond(toBefore, toAfter, kSharperCornerCosineAbove, kSharperCornerCosineBelow,
                     true)) {
        alongMiddleM = kCutSharperCornerM;
    } else if (CosineBeyond(toBefore, toAfter, kSharpCornerCosineAbove, kSharpCornerCosineBelow,
                            true)) {
        alongMiddleM = kCutSharpCornerM;
    }
    const Corner corner = CornerOf(ring, index);
    // The new edge is twice the distance times the tangent of the half angle.
    const double tanHalf = corner.mSinHalf / corner.mCosHalf;
    alongMiddleM = std::min(alongMiddleM, kLongestCutEdgeM / (2.0 * tanHalf));
    return alongMiddleM / corner.mCosHalf;
}

// The corners of `outline` cut off: the Block's ring left, and the pieces cut off in the order of
// the ring.
struct CutCorners {
    Ring mRest = {};
    std::vector<Ring> mPieces = {};
};

CutCorners CutOff(const Outline& outline) {
    const Ring& ring = outline.mRing;
    const std::size_t size = ring.size();
    std::vector<std::optional<double>> alongM(size);
    for (std::size_t i = 0; i < size; ++i) {
        alongM[i] = CutAlongSidesM(outline, i);
    }
    // The cut at the other end of a side counts when that corner could be cut too.
    const auto leftM = [&](std::size_t from, std::size_t to) {
        return DistanceM(ring[from], ring[to]) - alongM[from].value_or(0.0) -
               alongM[to].value_or(0.0);
    };
    CutCorners cut;
    for (std::size_t i = 0; i < size; ++i) {
        const std::size_t before = Before(i, size);
        const std::size_t after = After(i, size);
        const std::optional<double> along = alongM[i];
        if (!along.has_value() || leftM(before, i) < kShortestCutSideM ||
            leftM(i, after) < kShortestCutSideM) {
            cut.mRest.push_back(ring[i]);
            continue;
        }
        const Corner corner = CornerOf(ring, i);
        const GridPoint first = ToGrid(Moved(corner.mAt, corner.mToBefore, *along));
        const GridPoint second = ToGrid(Moved(corner.mAt, corner.mToAfter, *along));
        cut.mRest.push_back(first);
        cut.mRest.push_back(second);
        cut.mPieces.push_back({first, ring[i], second});
    }
    const bool sound = IsSoundRing(cut.mRest) && std::ranges::all_of(cut.mPieces, IsSoundRing);
    if (!sound) {
        // Rounding to the grid would leave a ring that isn't simple: the Block keeps its corners.
        return {.mRest = ring, .mPieces = {}};
    }
    return cut;
}

// Ring `ring` as a canonical area of its own.
Rings AreaOf(Ring ring) {
    Rings area{std::move(ring)};
    MakeCanonicalArea(area);
    return area;
}

// The Blocks that a Lot, open land or a wall line names already.
std::vector<bool> NamedBlocks(const Layout& layout) {
    std::vector<bool> named(layout.mBlocks.size(), false);
    const auto name = [&named](std::uint32_t block) {
        if (block < named.size()) {
            named[block] = true;
        }
    };
    for (const Lot& lot : layout.mLots) {
        name(lot.mBlock);
    }
    for (const OpenLand& land : layout.mOpenLand) {
        name(land.mBlock);
    }
    for (const WallLine& wall : layout.mWalls) {
        name(wall.mBlock);
    }
    return named;
}

} // namespace

void CutBlockCorners(Layout& layout, std::uint32_t district, std::uint64_t seed,
                     LogSink* logSink) noexcept {
    CITY_GRAMMAR_ASSERT(district < layout.mDistricts.size(),
                        "CutBlockCorners takes a District's index");
    // A later Phase never changes what an older one made (ADR 0005).
    if (layout.mDistricts[district].mPhase + 1 != layout.mPhases.size()) {
        return;
    }
    const std::optional<Rings> reach = StreetReach(layout);
    if (!reach.has_value()) {
        Log(logSink, LogLevel::Error, LogSource::Settlement,
            "The land of the streets could not be worked out, so the Blocks of District {} keep "
            "their corners.",
            district);
        return;
    }
    const BoundedRings nearReach(*reach);
    const std::vector<bool> named = NamedBlocks(layout);
    for (std::size_t b = 0; b < layout.mBlocks.size(); ++b) {
        Block& block = layout.mBlocks[b];
        if (block.mDistrict != district || block.mAmenity.has_value() || block.mArea.size() != 1 ||
            named[b] || !EdgesWithinLimit(block.mArea.front())) {
            continue;
        }
        Outline outline{.mRing = block.mArea.front()};
        const Rings near = nearReach.Near(Grown(BoundsOf(outline.mRing), kStreetReachGu));
        for (std::size_t i = 0; i < outline.mRing.size(); ++i) {
            outline.mAtStreet.push_back(MiddleOnLand(
                near, outline.mRing[i], outline.mRing[After(i, outline.mRing.size())]));
        }
        std::optional<SmallSquare> square;
        for (std::size_t i = 0; i < outline.mRing.size(); ++i) {
            std::optional<SmallSquare> here = SmallSquareAt(outline, i);
            // The sharpest, the first of two as sharp.
            if (here.has_value() && (!square.has_value() || here->mCosine > square->mCosine)) {
                square = std::move(here);
            }
        }
        if (square.has_value()) {
            outline = square->mRest;
            layout.mCornerLand.push_back(
                {.mKind = CornerLandKind::SmallSquare, .mArea = AreaOf(square->mArea)});
            const HashPrefix hash(seed, StreamId::BlockCorners, static_cast<std::uint32_t>(b));
            for (std::size_t tree = 0; tree < square->mTrees.size(); ++tree) {
                const double radiusM =
                    kMinCrownRadiusM +
                    (ToUnitDouble(
                         hash.Hash(tree, static_cast<std::uint32_t>(CornerTreeRoll::CrownRadius))) *
                     (kMaxCrownRadiusM - kMinCrownRadiusM));
                const double model = ToUnitDouble(
                    hash.Hash(tree, static_cast<std::uint32_t>(CornerTreeRoll::Model)));
                layout.mTrees.push_back({.mPlace = square->mTrees[tree],
                                         .mCrownRadiusGu = MetresToGu(radiusM),
                                         .mModel = model < kSmallSquareLightTreeShare
                                                       ? TreeModel::Light
                                                       : TreeModel::Dark});
            }
        }
        CutCorners cut = CutOff(outline);
        for (Ring& piece : cut.mPieces) {
            layout.mCornerLand.push_back(
                {.mKind = CornerLandKind::CutOff, .mArea = AreaOf(std::move(piece))});
        }
        Rings area{std::move(cut.mRest)};
        TidyArea(area);
        block.mArea = std::move(area);
    }
}

} // namespace CityGrammar::Detail
