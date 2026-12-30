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
#include <span>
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
// kLongestCornerSideGu, each product of two is within 2^53 and each square of a sum within 2^108,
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

// Whether `point` lies within kStraightSideGu of the line from `from` to `to`, two different
// points, and between them. Exact: twice the triangle's area over the line's length is the
// distance, and the area is within 2^62 and the squared length within 2^63, so both squares fit in
// Int128 (ADR 0001).
bool BendsByRounding(const GridPoint& from, const GridPoint& point, const GridPoint& to) {
    const GridPoint line = Difference(from, to);
    const GridPoint before = Difference(from, point);
    const GridPoint after = Difference(point, to);
    const auto runsAlong = [&line](const GridPoint& part) {
        return (Multiply(part.mEast, line.mEast) + Multiply(part.mNorth, line.mNorth)).Sign() > 0;
    };
    const std::int64_t twiceArea = TwiceSignedArea(from, point, to);
    return runsAlong(before) && runsAlong(after) &&
           Multiply(twiceArea, twiceArea) <=
               Int128(kStraightSideGu * kStraightSideGu) * LengthSquared(line);
}

// The corners of `outline`: the indices of the points where one side ends and the next one begins,
// in the order of the ring. A side runs on past a point that only rounding to the grid bends it at,
// as where the ends of two streets met, while its edges all lie at a street or none does.
std::vector<std::size_t> CornersOf(const Outline& outline) {
    const Ring& ring = outline.mRing;
    const std::size_t size = ring.size();
    const auto endsSide = [&](std::size_t i) {
        return outline.mAtStreet[Before(i, size)] != outline.mAtStreet[i] ||
               !BendsByRounding(ring[Before(i, size)], ring[i], ring[After(i, size)]);
    };
    // A point that ends a side whatever lies beyond its neighbours. Every ring has one, unless each
    // of its edges is only a few grid units long.
    std::size_t start = 0;
    while (start < size && !endsSide(start)) {
        ++start;
    }
    if (start == size) {
        return {};
    }
    std::vector<std::size_t> corners = {start};
    // Points from `start` on: the side from point `from` reaches `to`, and goes on to the next
    // point if every point between still lies on its line.
    std::size_t from = 0;
    for (std::size_t to = 1; to < size; ++to) {
        const std::size_t at = (start + to) % size;
        const std::size_t next = After(at, size);
        bool goesOn = outline.mAtStreet[Before(at, size)] == outline.mAtStreet[at];
        for (std::size_t between = from + 1; goesOn && between <= to; ++between) {
            goesOn = BendsByRounding(ring[(start + from) % size], ring[(start + between) % size],
                                     ring[next]);
        }
        if (!goesOn) {
            corners.push_back(at);
            from = to;
        }
    }
    std::ranges::sort(corners);
    return corners;
}

// A corner of an outline with the corners before and after it, where its two sides end, all as
// indices of points of the ring.
struct CornerSides {
    std::size_t mBefore = 0;
    std::size_t mAt = 0;
    std::size_t mAfter = 0;
};

// Each of the corners of `outline` (CornersOf) with its two sides, or none when it has fewer than
// three.
std::vector<CornerSides> SidesOf(const Outline& outline) {
    const std::vector<std::size_t> corners = CornersOf(outline);
    const std::size_t count = corners.size();
    std::vector<CornerSides> sides;
    if (count < 3) {
        return sides;
    }
    for (std::size_t i = 0; i < count; ++i) {
        sides.push_back({.mBefore = corners[Before(i, count)],
                         .mAt = corners[i],
                         .mAfter = corners[After(i, count)]});
    }
    return sides;
}

// Whether every one of `sides` of `ring` lies within kLongestCornerSideGu along each grid axis.
bool SidesWithinLimit(const Ring& ring, std::span<const CornerSides> sides) {
    return std::ranges::all_of(sides, [&ring](const CornerSides& corner) {
        const GridPoint side = Difference(ring[corner.mAt], ring[corner.mAfter]);
        return std::abs(side.mEast) <= kLongestCornerSideGu &&
               std::abs(side.mNorth) <= kLongestCornerSideGu;
    });
}

// A corner of a ring in metres: the directions to the ends of its two sides, how far they lie, and
// the cosine and half angle between those directions. Only + - * / and square roots (ADR 0001), for
// placing the new points, not for deciding.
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

Corner CornerOf(const Ring& ring, const CornerSides& sides) {
    const PointM at = ToMetres(ring[sides.mAt]);
    const PointM before = ToMetres(ring[sides.mBefore]);
    const PointM after = ToMetres(ring[sides.mAfter]);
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

// Whether both sides of `corner` lie at a street: the edges of one side all do or none does.
bool StreetsOnBothSides(const Outline& outline, const CornerSides& corner) {
    return outline.mAtStreet[Before(corner.mAt, outline.mRing.size())] &&
           outline.mAtStreet[corner.mAt];
}

// One end of a cut: its point, and how many points of the ring lie on the side between the corner
// and it.
struct CutEnd {
    GridPoint mPoint = {};
    std::size_t mPassed = 0;
};

// The end of a cut `alongM` metres from point `index` of `ring` along its edges, forwards or
// backwards. It lies on the edge that is there, so that the Corner land follows the Block's ring.
CutEnd EndOfCut(const Ring& ring, std::size_t index, double alongM, bool forwards) {
    CutEnd end;
    std::size_t from = index;
    double leftM = alongM;
    while (true) {
        const std::size_t to = forwards ? After(from, ring.size()) : Before(from, ring.size());
        const PointM fromM = ToMetres(ring[from]);
        const PointM toM = ToMetres(ring[to]);
        const double edgeM = DistanceBetweenM(fromM, toM);
        // Every caller cuts nearer than the side is long, so this ends on the side. The count of
        // passed points only bounds the loop.
        if (leftM <= edgeM || end.mPassed + 2 >= ring.size()) {
            end.mPoint = ToGrid(Moved(fromM, DirectionFrom(fromM, toM), leftM));
            return end;
        }
        leftM -= edgeM;
        from = to;
        ++end.mPassed;
    }
}

// A corner cut off straight, at point mAt of a ring, from mFirst on the side before it to mSecond
// on the side after it.
struct Cut {
    std::size_t mAt = 0;
    CutEnd mFirst = {};
    CutEnd mSecond = {};
};

// Corner `index` of `ring` cut off `alongM` metres from it along both sides.
Cut CutAlong(const Ring& ring, std::size_t index, double alongM) {
    return {.mAt = index,
            .mFirst = EndOfCut(ring, index, alongM, false),
            .mSecond = EndOfCut(ring, index, alongM, true)};
}

// Adds `point` to the end of `ring` unless it ends there, as where a cut is rounded onto a point.
void AddPoint(Ring& ring, const GridPoint& point) {
    if (ring.empty() || ring.back() != point) {
        ring.push_back(point);
    }
}

// The piece that `cut` takes off `ring`, along the ring from mFirst through the corner to mSecond.
Ring PieceOf(const Ring& ring, const Cut& cut) {
    Ring piece = {cut.mFirst.mPoint};
    const std::size_t size = ring.size();
    const std::size_t count = cut.mFirst.mPassed + 1 + cut.mSecond.mPassed;
    for (std::size_t i = 0; i < count; ++i) {
        AddPoint(piece, ring[(cut.mAt + size - cut.mFirst.mPassed + i) % size]);
    }
    AddPoint(piece, cut.mSecond.mPoint);
    return piece;
}

// `outline` without what `cuts` take off it, with each new edge at a street. No two of the cuts
// take the same point.
Outline Without(const Outline& outline, std::span<const Cut> cuts) {
    const std::size_t size = outline.mRing.size();
    std::vector<bool> taken(size, false);
    std::vector<const Cut*> cutAt(size, nullptr);
    for (const Cut& cut : cuts) {
        cutAt[cut.mAt] = &cut;
        const std::size_t count = cut.mFirst.mPassed + 1 + cut.mSecond.mPassed;
        for (std::size_t i = 0; i < count; ++i) {
            taken[(cut.mAt + size - cut.mFirst.mPassed + i) % size] = true;
        }
    }
    Outline rest;
    const auto add = [&rest](const GridPoint& point, bool atStreet) {
        if (!rest.mRing.empty() && rest.mRing.back() == point) {
            rest.mAtStreet.back() = atStreet;
            return;
        }
        rest.mRing.push_back(point);
        rest.mAtStreet.push_back(atStreet);
    };
    for (std::size_t i = 0; i < size; ++i) {
        if (const Cut* cut = cutAt[i]; cut != nullptr) {
            add(cut->mFirst.mPoint, true);
            add(cut->mSecond.mPoint, outline.mAtStreet[i]);
        } else if (!taken[i]) {
            add(outline.mRing[i], outline.mAtStreet[i]);
        }
    }
    if (rest.mRing.size() > 1 && rest.mRing.back() == rest.mRing.front()) {
        rest.mRing.pop_back();
        rest.mAtStreet.pop_back();
    }
    return rest;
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

// The small square at the corner `sides` of `outline`, when it gets one.
std::optional<SmallSquare> SmallSquareAt(const Outline& outline, const CornerSides& sides) {
    const Ring& ring = outline.mRing;
    const GridPoint& before = ring[sides.mBefore];
    const GridPoint& at = ring[sides.mAt];
    const GridPoint& after = ring[sides.mAfter];
    if (!StreetsOnBothSides(outline, sides) || Orientation(before, at, after) <= 0 ||
        !CosineBeyond(Difference(at, before), Difference(at, after), kSmallSquareCosineAbove,
                      kSmallSquareCosineBelow, false)) {
        return std::nullopt;
    }
    const Corner corner = CornerOf(ring, sides);
    // Where the lines of the sides lie kSmallSquareWidthM apart: half of it across the line that
    // halves the angle, along it, and along each side.
    const double halfWidthM = kSmallSquareWidthM / 2.0;
    const double alongMiddleM = halfWidthM * corner.mCosHalf / corner.mSinHalf;
    const double alongSidesM = halfWidthM / corner.mSinHalf;
    if (alongMiddleM > kSmallSquareFarthestM || alongSidesM >= corner.mBeforeM ||
        alongSidesM >= corner.mAfterM) {
        return std::nullopt;
    }
    const Cut cut = CutAlong(ring, sides.mAt, alongSidesM);
    SmallSquare square{.mCosine = corner.mCosine,
                       .mArea = PieceOf(ring, cut),
                       .mRest = Without(outline, std::span(&cut, 1))};
    if (!IsSoundRing(square.mArea) || !IsSoundRing(square.mRest.mRing) ||
        TwiceSignedArea(square.mRest.mRing) <
            SquareMetresToTwiceArea(kSmallSquareLeastRestSquareM)) {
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

// How far along each of its sides the corner `sides` of `outline` would be cut off, in metres, when
// it turns by more than 45° towards the Block with streets on both sides; std::nullopt when not.
std::optional<double> CutAlongSidesM(const Outline& outline, const CornerSides& sides) {
    const Ring& ring = outline.mRing;
    const GridPoint& before = ring[sides.mBefore];
    const GridPoint& at = ring[sides.mAt];
    const GridPoint& after = ring[sides.mAfter];
    if (!StreetsOnBothSides(outline, sides) ||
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
    const Corner corner = CornerOf(ring, sides);
    // The new edge is twice the distance times the tangent of the half angle.
    const double tanHalf = corner.mSinHalf / corner.mCosHalf;
    alongMiddleM = std::min(alongMiddleM, kLongestCutEdgeM / (2.0 * tanHalf));
    return alongMiddleM / corner.mCosHalf;
}

// The corners of an outline cut off: the Block's ring left, and the pieces cut off in the order of
// the ring.
struct CutCorners {
    Ring mRest = {};
    std::vector<Ring> mPieces = {};
};

CutCorners CutOff(const Outline& outline) {
    const Ring& ring = outline.mRing;
    const std::vector<CornerSides> corners = SidesOf(outline);
    const std::size_t count = corners.size();
    std::vector<std::optional<double>> alongM(count);
    for (std::size_t i = 0; i < count; ++i) {
        alongM[i] = CutAlongSidesM(outline, corners[i]);
    }
    // How much is left of the side from corner `i` to the next one. The cut at its other end counts
    // when that corner could be cut too.
    const auto leftM = [&](std::size_t i) {
        return DistanceM(ring[corners[i].mAt], ring[corners[i].mAfter]) - alongM[i].value_or(0.0) -
               alongM[After(i, count)].value_or(0.0);
    };
    std::vector<Cut> cuts;
    CutCorners cut;
    for (std::size_t i = 0; i < count; ++i) {
        const std::optional<double> along = alongM[i];
        if (along.has_value() && leftM(Before(i, count)) >= kShortestCutSideM &&
            leftM(i) >= kShortestCutSideM) {
            cuts.push_back(CutAlong(ring, corners[i].mAt, *along));
            cut.mPieces.push_back(PieceOf(ring, cuts.back()));
        }
    }
    cut.mRest = Without(outline, cuts).mRing;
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
            named[b]) {
            continue;
        }
        Outline outline{.mRing = block.mArea.front()};
        const Rings near = nearReach.Near(Grown(BoundsOf(outline.mRing), kStreetReachGu));
        for (std::size_t i = 0; i < outline.mRing.size(); ++i) {
            outline.mAtStreet.push_back(MiddleOnLand(
                near, outline.mRing[i], outline.mRing[After(i, outline.mRing.size())]));
        }
        const std::vector<CornerSides> corners = SidesOf(outline);
        if (!SidesWithinLimit(outline.mRing, corners)) {
            continue;
        }
        std::optional<SmallSquare> square;
        for (const CornerSides& corner : corners) {
            std::optional<SmallSquare> here = SmallSquareAt(outline, corner);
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
                layout.mTrees.push_back(
                    {.mPlace = square->mTrees[tree],
                     .mCrownRadiusGu = MetresToGu(radiusM),
                     .mModel = model < kLightTreeShare ? TreeModel::Light : TreeModel::Dark});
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
