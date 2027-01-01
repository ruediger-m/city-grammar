#include "Layout/BlockSides.hpp"

#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// How far each piece of a cut-up area reaches beyond its own rectangle, in grid units: 1 m. A
// point within the rectangle lies at least this far from where the piece was cut, where Clipper2
// rounded new points to the grid, so the piece says of it what the whole area says.
constexpr std::int64_t kPieceMarginGu = 1024;

// A piece of a cut-up area with at most this many points is cut no further.
constexpr std::size_t kPiecePoints = 256;

// A piece whose rectangle is at most this wide and high, in grid units, is cut no further: 16 m.
constexpr std::int64_t kLeastPieceGu = 16384;

// The street index puts each segment of a centre line into the squares of the grid it reaches,
// each 2^16 grid units, 64 m, wide, so a square is found by a shift.
constexpr int kSquareShift = 16;

// An area, such as the land of the streets, cut into small pieces once, so that what lies near an
// edge is found without going over the whole area: a tree of rectangles, each cut in two across
// its longer side, with the land of each leaf cut off at its rectangle grown by kPieceMarginGu.
// The leaves' rectangles cover the area's without overlapping, so the leaves whose rectangles touch
// a region hold, together, the same land on it as the whole area; where they overlap, they agree.
class CutArea {
public:
    // Cuts `rings`, an area of outer rings and holes, into pieces; std::nullopt when Clipper2
    // fails, which on the grid is our bug.
    static std::optional<CutArea> Cut(Rings rings) noexcept;

    // The rings of every leaf whose rectangle touches `bounds`, in the order of the tree.
    // Concatenated, they are read as one area: by the non-zero fill rule with Clipper2, and by
    // counting outer rings against holes with MiddleOnLand, which both give what the whole area
    // gives at each point of `bounds`.
    [[nodiscard]] Rings Near(const Bounds& bounds) const;

private:
    struct Node {
        Bounds mRectangle = {};
        // The index of the first of its two children, which lie next to each other; 0 for a leaf,
        // because the root is no child.
        std::size_t mChildren = 0;
        // A leaf's land; empty for any other node.
        Rings mRings = {};
    };

    std::vector<Node> mNodes;
};

// The ring of `bounds`, counter-clockwise.
Ring RingOf(const Bounds& bounds) {
    return {{.mEast = bounds.mWest, .mNorth = bounds.mSouth},
            {.mEast = bounds.mEast, .mNorth = bounds.mSouth},
            {.mEast = bounds.mEast, .mNorth = bounds.mNorth},
            {.mEast = bounds.mWest, .mNorth = bounds.mNorth}};
}

// The rectangle around every point of `rings`.
Bounds BoundsOfRings(std::span<const Ring> rings) {
    std::vector<GridPoint> points;
    for (const Ring& ring : rings) {
        points.insert(points.end(), ring.begin(), ring.end());
    }
    return BoundsOf(points);
}

std::optional<CutArea> CutArea::Cut(Rings rings) noexcept {
    CutArea area;
    if (rings.empty()) {
        return area;
    }
    const Bounds whole = BoundsOfRings(rings);
    area.mNodes.push_back({.mRectangle = whole, .mChildren = 0, .mRings = std::move(rings)});
    std::vector<std::size_t> open = {0};
    while (!open.empty()) {
        const std::size_t node = open.back();
        open.pop_back();
        const Bounds rectangle = area.mNodes[node].mRectangle;
        std::size_t points = 0;
        for (const Ring& ring : area.mNodes[node].mRings) {
            points += ring.size();
        }
        const std::int64_t widthGu = rectangle.mEast - rectangle.mWest;
        const std::int64_t heightGu = rectangle.mNorth - rectangle.mSouth;
        if (points <= kPiecePoints || (widthGu <= kLeastPieceGu && heightGu <= kLeastPieceGu)) {
            continue;
        }
        Bounds low = rectangle;
        Bounds high = rectangle;
        if (widthGu >= heightGu) {
            low.mEast = rectangle.mWest + (widthGu / 2);
            high.mWest = low.mEast;
        } else {
            low.mNorth = rectangle.mSouth + (heightGu / 2);
            high.mSouth = low.mNorth;
        }
        const Rings land = std::move(area.mNodes[node].mRings);
        area.mNodes[node].mRings.clear();
        area.mNodes[node].mChildren = area.mNodes.size();
        for (const Bounds& half : {low, high}) {
            const Ring cut = RingOf(Grown(half, kPieceMarginGu));
            std::optional<Rings> piece =
                Boolean(BooleanOperation::Intersection, land, std::span(&cut, 1));
            if (!piece.has_value()) {
                return std::nullopt;
            }
            open.push_back(area.mNodes.size());
            area.mNodes.push_back(
                {.mRectangle = half, .mChildren = 0, .mRings = std::move(*piece)});
        }
    }
    return area;
}

Rings CutArea::Near(const Bounds& bounds) const {
    Rings near;
    if (mNodes.empty()) {
        return near;
    }
    std::vector<std::size_t> open = {0};
    while (!open.empty()) {
        const std::size_t node = open.back();
        open.pop_back();
        const Node& each = mNodes[node];
        if (!Touch(each.mRectangle, bounds)) {
            continue;
        }
        if (each.mChildren == 0) {
            near.insert(near.end(), each.mRings.begin(), each.mRings.end());
        } else {
            // The higher child first, so that the lower one comes out first.
            open.push_back(each.mChildren + 1);
            open.push_back(each.mChildren);
        }
    }
    return near;
}

// The rectangle around the middle of the edge from `from` to `to`, which lies on the grid or
// halfway between two of its points. An arithmetic shift rounds towards -∞.
Bounds MiddleBounds(const GridPoint& from, const GridPoint& to) {
    const std::int64_t twiceEast = from.mEast + to.mEast;
    const std::int64_t twiceNorth = from.mNorth + to.mNorth;
    const std::int64_t west = twiceEast >> 1;
    const std::int64_t south = twiceNorth >> 1;
    return {.mWest = west,
            .mSouth = south,
            .mEast = west + (twiceEast & 1),
            .mNorth = south + (twiceNorth & 1)};
}

// A point as `double`s, in grid units: the middle of an edge, which is exact as a `double`, because
// twice each of its coordinates lies within ±2^31.
struct Middle {
    double mEast = 0.0;
    double mNorth = 0.0;
};

Middle MiddleOf(const GridPoint& from, const GridPoint& to) {
    return {.mEast = static_cast<double>(from.mEast + to.mEast) * 0.5,
            .mNorth = static_cast<double>(from.mNorth + to.mNorth) * 0.5};
}

// The squared distance from `point` to the segment from `from` to `to`, in square grid units.
// Only `+ - * /` on values from the grid, so every system gets the same result (ADR 0001).
double SquaredDistanceGu(const Middle& point, const GridPoint& from, const GridPoint& to) {
    const auto segmentEast = static_cast<double>(to.mEast - from.mEast);
    const auto segmentNorth = static_cast<double>(to.mNorth - from.mNorth);
    const double pointEast = point.mEast - static_cast<double>(from.mEast);
    const double pointNorth = point.mNorth - static_cast<double>(from.mNorth);
    const double lengthSquared = (segmentEast * segmentEast) + (segmentNorth * segmentNorth);
    double along = 0.0;
    if (lengthSquared > 0.0) {
        along = std::clamp(
            ((pointEast * segmentEast) + (pointNorth * segmentNorth)) / lengthSquared, 0.0, 1.0);
    }
    const double east = pointEast - (along * segmentEast);
    const double north = pointNorth - (along * segmentNorth);
    return (east * east) + (north * north);
}

// The square of the grid that a coordinate lies in.
std::int64_t SquareOf(std::int64_t gu) {
    return gu >> kSquareShift;
}

// How much farther than its half width the land of a street may reach from its centre line, at the
// tip of a mitred corner: a mitre reaches at most twice as far (OffsetJoin::Mitre).
constexpr std::int64_t kMitreReach = 2;

// The segments of the streets' centre lines by the squares of the grid they reach, to find the
// streets near a point without going over all of them, and the land of each street by itself.
class StreetIndex {
public:
    // The index of `streets`, which must outlive it; std::nullopt when Clipper2 fails, which on the
    // grid is our bug.
    static std::optional<StreetIndex> Of(std::span<const Street> streets);

    // The street of the side from `from` to `to`, as BlockSide::mStreet says; std::nullopt without
    // streets.
    [[nodiscard]] std::optional<std::uint32_t> StreetOfSide(const GridPoint& from,
                                                            const GridPoint& to) const;

private:
    explicit StreetIndex(std::span<const Street> streets);

    struct Entry {
        std::int64_t mSquareNorth = 0;
        std::int64_t mSquareEast = 0;
        std::uint32_t mStreet = 0;
        std::uint32_t mSegment = 0;

        friend auto operator<=>(const Entry&, const Entry&) = default;
    };

    // The nearest street, as (squared distance, street), so that a tie goes to the lower index.
    using Nearest = std::optional<std::pair<double, std::uint32_t>>;

    // Takes every segment in the square (`east`, `north`) into `nearest`, by its distance from the
    // middle of the side from `from` to `to`: with `reach`, which has the land of each street, only
    // those of a street whose land there lies at that middle.
    void Visit(std::int64_t east, std::int64_t north, const GridPoint& from, const GridPoint& to,
               const std::vector<Rings>* reach, Nearest& nearest) const;

    std::span<const Street> mStreets;
    // The land of each street alone (StreetLand), with its flat ends and without the corners filled
    // where streets meet, grown by kStreetReachGu.
    std::vector<Rings> mOwnReach;
    // The same with each end of the street run on by its half width, which reaches into the corners
    // filled where it meets others.
    std::vector<Rings> mCornerReach;
    std::vector<Entry> mEntries;
    std::int64_t mLargestHalfWidthGu = 0;
    Bounds mSquares = {};
};

StreetIndex::StreetIndex(std::span<const Street> streets) : mStreets(streets) {
    std::vector<GridPoint> squares;
    for (std::size_t street = 0; street < streets.size(); ++street) {
        const Path& line = streets[street].mCentreLine;
        mLargestHalfWidthGu = std::max(mLargestHalfWidthGu, streets[street].mHalfWidthGu);
        for (std::size_t i = 0; i + 1 < line.size(); ++i) {
            const std::int64_t west = SquareOf(std::min(line[i].mEast, line[i + 1].mEast));
            const std::int64_t east = SquareOf(std::max(line[i].mEast, line[i + 1].mEast));
            const std::int64_t south = SquareOf(std::min(line[i].mNorth, line[i + 1].mNorth));
            const std::int64_t north = SquareOf(std::max(line[i].mNorth, line[i + 1].mNorth));
            for (std::int64_t squareNorth = south; squareNorth <= north; ++squareNorth) {
                for (std::int64_t squareEast = west; squareEast <= east; ++squareEast) {
                    mEntries.push_back({.mSquareNorth = squareNorth,
                                        .mSquareEast = squareEast,
                                        .mStreet = static_cast<std::uint32_t>(street),
                                        .mSegment = static_cast<std::uint32_t>(i)});
                }
            }
            squares.push_back({.mEast = west, .mNorth = south});
            squares.push_back({.mEast = east, .mNorth = north});
        }
    }
    std::ranges::sort(mEntries);
    mSquares = BoundsOf(squares);
}

std::optional<StreetIndex> StreetIndex::Of(std::span<const Street> streets) {
    StreetIndex index(streets);
    index.mOwnReach.reserve(streets.size());
    index.mCornerReach.reserve(streets.size());
    for (const Street& street : streets) {
        const std::optional<Rings> own = StreetLand(std::span(&street, 1));
        const std::optional<Rings> longer =
            WidenPaths(std::span(&street.mCentreLine, 1), street.mHalfWidthGu, OffsetJoin::Mitre,
                       PathCap::Square);
        if (!own.has_value() || !longer.has_value()) {
            return std::nullopt;
        }
        std::optional<Rings> ownReach = OffsetRings(*own, kStreetReachGu, OffsetJoin::Mitre);
        std::optional<Rings> cornerReach = OffsetRings(*longer, kStreetReachGu, OffsetJoin::Mitre);
        if (!ownReach.has_value() || !cornerReach.has_value()) {
            return std::nullopt;
        }
        index.mOwnReach.push_back(std::move(*ownReach));
        index.mCornerReach.push_back(std::move(*cornerReach));
    }
    return index;
}

void StreetIndex::Visit(std::int64_t east, std::int64_t north, const GridPoint& from,
                        const GridPoint& to, const std::vector<Rings>* reach,
                        Nearest& nearest) const {
    const Middle middle = MiddleOf(from, to);
    const Entry key{.mSquareNorth = north, .mSquareEast = east, .mStreet = 0, .mSegment = 0};
    auto each = std::ranges::lower_bound(mEntries, key);
    for (; each != mEntries.end() && each->mSquareNorth == north && each->mSquareEast == east;
         ++each) {
        const Street& street = mStreets[each->mStreet];
        const double squaredGu = SquaredDistanceGu(middle, street.mCentreLine[each->mSegment],
                                                   street.mCentreLine[each->mSegment + 1]);
        const std::pair<double, std::uint32_t> candidate{squaredGu, each->mStreet};
        if (nearest.has_value() && candidate >= *nearest) {
            continue;
        }
        if (reach == nullptr || MiddleOnLand((*reach)[each->mStreet], from, to)) {
            nearest = candidate;
        }
    }
}

std::optional<std::uint32_t> StreetIndex::StreetOfSide(const GridPoint& from,
                                                       const GridPoint& to) const {
    if (mEntries.empty()) {
        return std::nullopt;
    }
    // Far enough for every street whose land lies at the middle, with kRoundingGu for its points
    // rounded to the grid.
    const Bounds around =
        Grown(MiddleBounds(from, to),
              (kMitreReach * (mLargestHalfWidthGu + kStreetReachGu)) + kRoundingGu);
    Nearest nearest;
    // The corner filled where streets meet belongs to none of them alone, so the streets that reach
    // into it count only where no street's own land lies.
    for (const std::vector<Rings>* reach : {&mOwnReach, &mCornerReach}) {
        for (std::int64_t north = SquareOf(around.mSouth); north <= SquareOf(around.mNorth);
             ++north) {
            for (std::int64_t east = SquareOf(around.mWest); east <= SquareOf(around.mEast);
                 ++east) {
                Visit(east, north, from, to, reach, nearest);
            }
        }
        if (nearest.has_value()) {
            return nearest->second;
        }
    }
    // No street reaches the middle, as beside Corner land: the nearest centre line, found square by
    // square outwards. A segment not yet visited after ring `ring` lies wholly in squares farther
    // out, so at least `ring` squares away.
    const Bounds at = MiddleBounds(from, to);
    const std::int64_t east = SquareOf(at.mWest);
    const std::int64_t north = SquareOf(at.mSouth);
    const std::int64_t lastRing =
        std::max({east - mSquares.mWest, mSquares.mEast - east, north - mSquares.mSouth,
                  mSquares.mNorth - north, std::int64_t{0}});
    for (std::int64_t ring = 0; ring <= lastRing; ++ring) {
        for (std::int64_t squareNorth = north - ring; squareNorth <= north + ring; ++squareNorth) {
            const bool edgeRow = squareNorth == north - ring || squareNorth == north + ring;
            const std::int64_t step = edgeRow || ring == 0 ? 1 : 2 * ring;
            for (std::int64_t squareEast = east - ring; squareEast <= east + ring;
                 squareEast += step) {
                Visit(squareEast, squareNorth, from, to, nullptr, nearest);
            }
        }
        const auto clearGu = static_cast<double>(ring << kSquareShift);
        if (nearest.has_value() && nearest->first < clearGu * clearGu) {
            break;
        }
    }
    return nearest.has_value() ? std::optional(nearest->second) : std::nullopt;
}

// A side of a Block from `mFrom` to `mTo`, with its direction and length, in grid units, from which
// a look straight across it is measured.
struct SideFrame {
    GridPoint mFrom;
    GridPoint mTo;
    double mAlongEast = 0.0;
    double mAlongNorth = 0.0;
    double mLengthGu = 0.0;
};

// The frame of the side from `from` to `to`, with only `+ - *` and `sqrt` on values from the grid.
SideFrame FrameOf(const GridPoint& from, const GridPoint& to) {
    const auto alongEast = static_cast<double>(to.mEast - from.mEast);
    const auto alongNorth = static_cast<double>(to.mNorth - from.mNorth);
    return {.mFrom = from,
            .mTo = to,
            .mAlongEast = alongEast,
            .mAlongNorth = alongNorth,
            .mLengthGu = std::sqrt((alongEast * alongEast) + (alongNorth * alongNorth))};
}

// One segment of a ring's edge in the frame of a side: `u` along the side from its start and `v`
// away from the Block, in grid units, tagged with whether it bounds the land looked for.
struct FrameSegment {
    double mU1 = 0.0;
    double mV1 = 0.0;
    double mU2 = 0.0;
    double mV2 = 0.0;
    bool mSought = false;
};

// Where `segment` lies at `u`, which lies within its span along the side.
double VAt(const FrameSegment& segment, double u) {
    return segment.mV1 +
           ((segment.mV2 - segment.mV1) * (u - segment.mU1) / (segment.mU2 - segment.mU1));
}

// Whether `u` lies strictly within the span of `segment` along the side.
bool Spans(const FrameSegment& segment, double u) {
    return std::min(segment.mU1, segment.mU2) < u && u < std::max(segment.mU1, segment.mU2);
}

// The edges of `rings` in the frame of `side`, leaving out those at right angles to the side, along
// which no look straight across runs for any length.
void AppendInFrame(std::span<const Ring> rings, const SideFrame& side, bool sought,
                   std::vector<FrameSegment>& segments) {
    const auto frame = [&](const GridPoint& point) {
        const auto east = static_cast<double>(point.mEast - side.mFrom.mEast);
        const auto north = static_cast<double>(point.mNorth - side.mFrom.mNorth);
        // Away from the Block is to the right of the side, because the Block lies to the left of
        // each of its rings, outer rings running counter-clockwise and holes clockwise.
        return std::pair{((east * side.mAlongEast) + (north * side.mAlongNorth)) / side.mLengthGu,
                         ((east * side.mAlongNorth) - (north * side.mAlongEast)) / side.mLengthGu};
    };
    for (const Ring& ring : rings) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const auto [u1, v1] = frame(ring[i]);
            const auto [u2, v2] = frame(ring[(i + 1) % ring.size()]);
            if (u1 != u2) {
                segments.push_back({.mU1 = u1, .mV1 = v1, .mU2 = u2, .mV2 = v2, .mSought = sought});
            }
        }
    }
}

// A look straight across a side, away from the Block: its rectangle, the rectangle around that, and
// the land of the streets grown by kStreetReachGu near it.
struct Look {
    Ring mRing;
    Bounds mBounds;
    Rings mStreetReach;
};

// The look straight across `side`, `depthGu` deep, with the land of the streets near it from
// `streetReach`; std::nullopt when the side is too short for it to have an area.
std::optional<Look> LookAcross(const SideFrame& side, std::int64_t depthGu,
                               const CutArea& streetReach) {
    const auto depth = static_cast<double>(depthGu);
    // Rounded to the grid by its one rule, halves upwards, with `floor`, which is exact.
    const auto awayEast =
        static_cast<std::int64_t>(std::floor((side.mAlongNorth * depth / side.mLengthGu) + 0.5));
    const auto awayNorth =
        static_cast<std::int64_t>(std::floor((-side.mAlongEast * depth / side.mLengthGu) + 0.5));
    if (awayEast == 0 && awayNorth == 0) {
        return std::nullopt;
    }
    const GridPoint& from = side.mFrom;
    const GridPoint& to = side.mTo;
    const GridPoint awayFrom{.mEast = from.mEast + awayEast, .mNorth = from.mNorth + awayNorth};
    const GridPoint awayTo{.mEast = to.mEast + awayEast, .mNorth = to.mNorth + awayNorth};
    Look look{.mRing = Ring{from, awayFrom, awayTo, to}, .mBounds = {}, .mStreetReach = {}};
    look.mBounds = BoundsOf(look.mRing);
    look.mStreetReach = streetReach.Near(look.mBounds);
    return look;
}

// Whether, for more than half the length of `side`, a look straight across it, within `look`
// (LookAcross), meets the land `sought` before any land that is neither that nor the land of the
// streets grown by kStreetReachGu; std::nullopt when Clipper2 fails, which on the grid is our bug.
//
// Along each point of the side, the look meets first the ring whose edge lies nearest the side
// there. That order changes only where an edge starts or ends, or where two edges cross, so it is
// decided once between each two such places, in the middle. That is decided in `double`s, because
// the direction of a side isn't on the grid: the seventh exception of the coding conventions, under
// Geometry. Every value is worked out with `+ - * /` and `sqrt` alone from points on the grid, the
// same on every system (ADR 0001), so the sum compared with half the length is too.
std::optional<bool> MostlyAcross(const SideFrame& side, const Look& look,
                                 std::span<const Ring> sought) {
    const std::span<const Ring> lookRing(&look.mRing, 1);
    const std::optional<Rings> reached = Boolean(BooleanOperation::Intersection, lookRing, sought);
    if (!reached.has_value()) {
        return std::nullopt;
    }
    if (reached->empty()) {
        return false;
    }
    Rings passable = look.mStreetReach;
    passable.insert(passable.end(), sought.begin(), sought.end());
    const std::optional<Rings> blocked = Boolean(BooleanOperation::Difference, lookRing, passable);
    if (!blocked.has_value()) {
        return std::nullopt;
    }
    const double lengthGu = side.mLengthGu;
    std::vector<FrameSegment> segments;
    AppendInFrame(*reached, side, true, segments);
    AppendInFrame(*blocked, side, false, segments);

    std::vector<double> places = {0.0, lengthGu};
    const auto keep = [&](double u) {
        if (u > 0.0 && u < lengthGu) {
            places.push_back(u);
        }
    };
    for (std::size_t i = 0; i < segments.size(); ++i) {
        const FrameSegment& a = segments[i];
        keep(a.mU1);
        keep(a.mU2);
        for (std::size_t j = i + 1; j < segments.size(); ++j) {
            const FrameSegment& b = segments[j];
            const double low = std::max(std::min(a.mU1, a.mU2), std::min(b.mU1, b.mU2));
            const double high = std::min(std::max(a.mU1, a.mU2), std::max(b.mU1, b.mU2));
            if (low >= high) {
                continue;
            }
            const double atLow = VAt(a, low) - VAt(b, low);
            const double atHigh = VAt(a, high) - VAt(b, high);
            if ((atLow < 0.0 && atHigh > 0.0) || (atLow > 0.0 && atHigh < 0.0)) {
                keep(low + ((high - low) * atLow / (atLow - atHigh)));
            }
        }
    }
    std::ranges::sort(places);
    const auto [last, end] = std::ranges::unique(places);
    places.erase(last, end);

    double soughtGu = 0.0;
    for (std::size_t i = 0; i + 1 < places.size(); ++i) {
        const double u = (places[i] + places[i + 1]) * 0.5;
        std::optional<std::pair<double, bool>> first;
        for (const FrameSegment& segment : segments) {
            if (!Spans(segment, u)) {
                continue;
            }
            // On a tie, land that blocks the look wins over the land looked for.
            const std::pair<double, bool> candidate{VAt(segment, u), segment.mSought};
            if (!first.has_value() || candidate < *first) {
                first = candidate;
            }
        }
        if (first.has_value() && first->second) {
            soughtGu += places[i + 1] - places[i];
        }
    }
    return soughtGu * 2.0 > lengthGu;
}

// The land of one park Block grown by kStreetReachGu, with its rectangle.
struct ParkLand {
    // The first Block of its park: Block::mPartOf, or the Block itself.
    std::uint32_t mPark = 0;
    Rings mLand = {};
    Bounds mBounds = {};
};

// The land of every park in `parks` whose rectangle touches `bounds`, but that of the park
// `except`.
Rings ParksNear(std::span<const ParkLand> parks, const Bounds& bounds,
                std::optional<std::uint32_t> except) {
    Rings near;
    for (const ParkLand& park : parks) {
        if (park.mPark != except && Touch(park.mBounds, bounds)) {
            near.insert(near.end(), park.mLand.begin(), park.mLand.end());
        }
    }
    return near;
}

// `rings` grown by kStreetReachGu, cut up; an empty area for no rings, and std::nullopt when
// Clipper2 fails.
std::optional<CutArea> ReachOf(std::span<const Ring> rings) {
    if (rings.empty()) {
        return CutArea::Cut({});
    }
    std::optional<Rings> grown = OffsetRings(rings, kStreetReachGu, OffsetJoin::Mitre);
    if (!grown.has_value()) {
        return std::nullopt;
    }
    return CutArea::Cut(std::move(*grown));
}

// Everything the sides of the Blocks of one Layout are found against.
struct Surroundings {
    CutArea mStreetReach;
    CutArea mRiverReach;
    CutArea mRailwayReach;
    std::vector<ParkLand> mParks;
};

// What a side of a street faces behind that street: whether `reach`, a line's land grown by
// kStreetReachGu, lies at the side itself or mostly straight across within `look`.
std::optional<bool> Behind(const CutArea& reach, const SideFrame& side,
                           const std::optional<Look>& look) {
    if (MiddleOnLand(reach.Near(MiddleBounds(side.mFrom, side.mTo)), side.mFrom, side.mTo)) {
        return true;
    }
    if (!look.has_value()) {
        return false;
    }
    const Rings near = reach.Near(look->mBounds);
    if (near.empty()) {
        return false;
    }
    return MostlyAcross(side, *look, near);
}

// The side from `from` to `to` of a Block of park `park`, or of no park.
std::optional<BlockSide> SideOf(const Layout& layout, const Surroundings& around,
                                const StreetIndex& streets, std::optional<std::uint32_t> park,
                                const GridPoint& from, const GridPoint& to) {
    BlockSide side{.mLengthM = DistanceM(from, to)};
    const Bounds middle = MiddleBounds(from, to);
    const bool atStreet = MiddleOnLand(around.mStreetReach.Near(middle), from, to);
    if (atStreet) {
        side.mStreet = streets.StreetOfSide(from, to);
    }
    const SideFrame frame = FrameOf(from, to);
    std::optional<Look> look;
    if (side.mStreet.has_value()) {
        const std::int64_t depthGu =
            (2 * layout.mStreets[*side.mStreet].mHalfWidthGu) + (2 * kStreetReachGu);
        look = LookAcross(frame, depthGu, around.mStreetReach);
    }

    bool atPark = MiddleOnLand(ParksNear(around.mParks, middle, park), from, to);
    if (!atPark && look.has_value()) {
        const Rings parks = ParksNear(around.mParks, look->mBounds, park);
        if (!parks.empty()) {
            const std::optional<bool> across = MostlyAcross(frame, *look, parks);
            if (!across.has_value()) {
                return std::nullopt;
            }
            atPark = *across;
        }
    }
    if (atPark) {
        side.mFaces = SideFaces::Park;
        return side;
    }
    if (atStreet) {
        side.mFaces = SideFaces::Street;
        // Without a river or a railway, its cut-up land is empty, so nothing lies behind.
        const std::optional<bool> bank = Behind(around.mRiverReach, frame, look);
        const std::optional<bool> railway = Behind(around.mRailwayReach, frame, look);
        if (!bank.has_value() || !railway.has_value()) {
            return std::nullopt;
        }
        side.mBankBehind = *bank;
        side.mRailwayBehind = *railway;
        return side;
    }
    side.mStreet = std::nullopt;
    if (MiddleOnLand(around.mRiverReach.Near(middle), from, to)) {
        side.mFaces = SideFaces::Bank;
    } else if (MiddleOnLand(around.mRailwayReach.Near(middle), from, to)) {
        side.mFaces = SideFaces::Railway;
    }
    return side;
}

// Everything the sides of the Blocks of `layout` are found against; std::nullopt when Clipper2
// fails.
std::optional<Surroundings> SurroundingsOf(const Layout& layout) {
    std::optional<Rings> streetReach = StreetReach(layout);
    if (!streetReach.has_value()) {
        return std::nullopt;
    }
    std::optional<CutArea> streets = CutArea::Cut(std::move(*streetReach));
    std::optional<CutArea> river =
        ReachOf(layout.mRiver.has_value() ? std::span<const Ring>(layout.mRiver->mLand)
                                          : std::span<const Ring>());
    std::optional<CutArea> railway =
        ReachOf(layout.mRailway.has_value() ? std::span<const Ring>(layout.mRailway->mLand)
                                            : std::span<const Ring>());
    if (!streets.has_value() || !river.has_value() || !railway.has_value()) {
        return std::nullopt;
    }
    std::vector<ParkLand> parks;
    for (std::size_t index = 0; index < layout.mBlocks.size(); ++index) {
        const Block& block = layout.mBlocks[index];
        if (block.mAmenity != AmenityKind::Park) {
            continue;
        }
        std::optional<Rings> grown = OffsetRings(block.mArea, kStreetReachGu, OffsetJoin::Mitre);
        if (!grown.has_value()) {
            return std::nullopt;
        }
        const Bounds bounds = BoundsOfRings(*grown);
        parks.push_back({.mPark = block.mPartOf.value_or(static_cast<std::uint32_t>(index)),
                         .mLand = std::move(*grown),
                         .mBounds = bounds});
    }
    return Surroundings{.mStreetReach = std::move(*streets),
                        .mRiverReach = std::move(*river),
                        .mRailwayReach = std::move(*railway),
                        .mParks = std::move(parks)};
}

} // namespace

std::optional<std::vector<SidesOfBlock>> FindBlockSides(const Layout& layout) noexcept {
    const std::optional<Surroundings> around = SurroundingsOf(layout);
    if (!around.has_value()) {
        return std::nullopt;
    }
    const std::optional<StreetIndex> streets = StreetIndex::Of(layout.mStreets);
    if (!streets.has_value()) {
        return std::nullopt;
    }
    std::vector<SidesOfBlock> sides(layout.mBlocks.size());
    for (std::size_t index = 0; index < layout.mBlocks.size(); ++index) {
        const Block& block = layout.mBlocks[index];
        const std::optional<std::uint32_t> park =
            block.mAmenity == AmenityKind::Park
                ? std::optional(block.mPartOf.value_or(static_cast<std::uint32_t>(index)))
                : std::nullopt;
        SidesOfBlock& ofBlock = sides[index];
        for (const Ring& ring : block.mArea) {
            std::vector<BlockSide>& ofRing = ofBlock.mRings.emplace_back();
            for (std::size_t i = 0; i < ring.size(); ++i) {
                const std::optional<BlockSide> side =
                    SideOf(layout, *around, *streets, park, ring[i], ring[(i + 1) % ring.size()]);
                if (!side.has_value()) {
                    return std::nullopt;
                }
                ofBlock.mAtPark = ofBlock.mAtPark || side->mFaces == SideFaces::Park;
                ofRing.push_back(*side);
            }
        }
    }
    return sides;
}

} // namespace CityGrammar::Detail
