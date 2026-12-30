#include "Growth/PieceStreets.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/Directions.hpp"
#include "Layout/Layout.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// How much larger and deeper than its limits a Block beside a new street is sketched, so that
// rounding its streets to the grid, and turning their ends square to an edge, still leave it
// within them.
constexpr double kRoundingSquareM = 50.0;
constexpr double kRoundingDepthM = 0.5;

// How near an end of a new street has to come to where an older street arrives, in metres, to
// become that point.
constexpr double kOlderEndNearM = 1.0;

// The least cosine between a new street and the normal of an edge for the street to turn square
// to the edge at its end.
constexpr double kLeastBendCosine = 0.3;

// How far beyond an edge without a street a new street runs past half its width, in metres.
constexpr double kBeyondEdgeM = 1.0;

// The cross product of the vectors from `from` to `a` and from `from` to `b`.
double Cross(const PointM& from, const PointM& a, const PointM& b) noexcept {
    return ((a.mEastM - from.mEastM) * (b.mNorthM - from.mNorthM)) -
           ((a.mNorthM - from.mNorthM) * (b.mEastM - from.mEastM));
}

// How far `point` lies left of `line`, in metres.
double SideOf(const SketchLine& line, const PointM& point) noexcept {
    return (line.mAlong.mEast * (point.mNorthM - line.mThrough.mNorthM)) -
           (line.mAlong.mNorth * (point.mEastM - line.mThrough.mEastM));
}

PointM Between(const PointM& a, const PointM& b, double share) noexcept {
    return {.mEastM = a.mEastM + ((b.mEastM - a.mEastM) * share),
            .mNorthM = a.mNorthM + ((b.mNorthM - a.mNorthM) * share)};
}

// Where `line` crosses `other`; none when they run parallel.
std::optional<PointM> Crossing(const SketchLine& line, const SketchLine& other) noexcept {
    const double across =
        (line.mAlong.mEast * other.mAlong.mNorth) - (line.mAlong.mNorth * other.mAlong.mEast);
    if (across == 0.0) {
        return std::nullopt;
    }
    const double toEast = other.mThrough.mEastM - line.mThrough.mEastM;
    const double toNorth = other.mThrough.mNorthM - line.mThrough.mNorthM;
    const double share = ((toEast * other.mAlong.mNorth) - (toNorth * other.mAlong.mEast)) / across;
    return Moved(line.mThrough, line.mAlong, share);
}

// Drops the last points of a ring while they are the same as its first.
void DropRepeated(std::vector<PointM>& points, std::vector<EdgeOwner>& owners) {
    while (points.size() > 1 && points.back().mEastM == points.front().mEastM &&
           points.back().mNorthM == points.front().mNorthM) {
        points.pop_back();
        owners.pop_back();
    }
}

} // namespace

SketchRegion KeepLeft(const SketchRegion& region, const SketchLine& line, double offsetM,
                      const EdgeOwner& owner) {
    SketchRegion kept;
    const auto keep = [&kept](const PointM& point, const EdgeOwner& edgeOwner) {
        if (!kept.mPoints.empty() && kept.mPoints.back().mEastM == point.mEastM &&
            kept.mPoints.back().mNorthM == point.mNorthM) {
            // The edge from the point before has no length: the one from here counts.
            kept.mOwners.back() = edgeOwner;
            return;
        }
        kept.mPoints.push_back(point);
        kept.mOwners.push_back(edgeOwner);
    };
    const std::size_t count = region.mPoints.size();
    for (std::size_t i = 0; i < count; ++i) {
        const PointM& a = region.mPoints[i];
        const PointM& b = region.mPoints[(i + 1) % count];
        const double sideA = SideOf(line, a) - offsetM;
        const double sideB = SideOf(line, b) - offsetM;
        if (sideA >= 0.0) {
            // From a point on the line, an edge that leaves the land runs along the line.
            keep(a, sideA == 0.0 && sideB < 0.0 ? owner : region.mOwners[i]);
        }
        if ((sideA > 0.0 && sideB < 0.0) || (sideA < 0.0 && sideB > 0.0)) {
            const PointM crossing = Between(a, b, sideA / (sideA - sideB));
            keep(crossing, sideA > 0.0 ? owner : region.mOwners[i]);
        }
    }
    DropRepeated(kept.mPoints, kept.mOwners);
    if (kept.mPoints.size() < 3 || !(AreaSquareM(kept.mPoints) > 0.0)) {
        return {};
    }
    return kept;
}

bool OnPieceEdge(const SketchRegion& region, const PointM& point) {
    const std::size_t count = region.mPoints.size();
    for (std::size_t i = 0; i < count; ++i) {
        if (region.mOwners[i].mIsPieceEdge &&
            DistanceBetweenM(point, NearestOnSegment(point, region.mPoints[i],
                                                     region.mPoints[(i + 1) % count])) < kOnEdgeM) {
            return true;
        }
    }
    return false;
}

double AreaSquareM(std::span<const PointM> points) noexcept {
    double twiceSquareM = 0.0;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const PointM& a = points[i];
        const PointM& b = points[(i + 1) % points.size()];
        twiceSquareM += (a.mEastM * b.mNorthM) - (b.mEastM * a.mNorthM);
    }
    return twiceSquareM / 2.0;
}

PointM CentroidOf(std::span<const PointM> points) noexcept {
    // Taken from the first point, so that the products stay small.
    const PointM& origin = points.front();
    double twiceAreaSquareM = 0.0;
    double east = 0.0;
    double north = 0.0;
    for (std::size_t i = 1; i + 1 < points.size(); ++i) {
        const double twiceSquareM = Cross(origin, points[i], points[i + 1]);
        twiceAreaSquareM += twiceSquareM;
        east += twiceSquareM * (points[i].mEastM + points[i + 1].mEastM - (2.0 * origin.mEastM));
        north +=
            twiceSquareM * (points[i].mNorthM + points[i + 1].mNorthM - (2.0 * origin.mNorthM));
    }
    CITY_GRAMMAR_ASSERT(twiceAreaSquareM > 0.0, "a centroid needs an area above 0");
    return {.mEastM = origin.mEastM + (east / (3.0 * twiceAreaSquareM)),
            .mNorthM = origin.mNorthM + (north / (3.0 * twiceAreaSquareM))};
}

double Along(const PointM& point, const Direction& along) noexcept {
    return (point.mEastM * along.mEast) + (point.mNorthM * along.mNorth);
}

Extent ExtentAlong(std::span<const PointM> points, const Direction& along) noexcept {
    Extent extent;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const double at = Along(points[i], along);
        extent.mLeastM = i == 0 ? at : std::min(extent.mLeastM, at);
        extent.mLargestM = i == 0 ? at : std::max(extent.mLargestM, at);
    }
    return extent;
}

bool IsBlockLargeEnough(std::span<const PointM> points, const Direction& along) noexcept {
    if (points.size() < 3) {
        return false;
    }
    const double areaSquareM = AreaSquareM(points);
    if (!(areaSquareM >= kLeastBlockSquareM + kRoundingSquareM)) {
        return false;
    }
    for (const Direction& way : {along, LeftOf(along)}) {
        const Extent extent = ExtentAlong(points, way);
        const double lengthM = extent.mLargestM - extent.mLeastM;
        if (!(lengthM >= kLeastBlockDepthM + kRoundingDepthM) ||
            !(areaSquareM / lengthM >= kLeastBlockMeanDepthM + kRoundingDepthM)) {
            return false;
        }
    }
    return true;
}

std::size_t BlocksAlong(double extentM, double sizeM, double streetM) noexcept {
    const double blocks = std::round((extentM + streetM) / (sizeM + streetM));
    return blocks >= 1.0 ? static_cast<std::size_t>(blocks) : 1U;
}

PieceSketch::PieceSketch(const StreetPiece& piece) : mPiece(&piece) {
    CITY_GRAMMAR_ASSERT(piece.mRing.size() >= 3 &&
                            piece.mHalfWidthGuOfEachEdge.size() == piece.mRing.size(),
                        "a piece needs a ring and a half width or none for each edge");
}

SketchRegion PieceSketch::PieceRegion() const {
    SketchRegion region;
    for (std::size_t edge = 0; edge < mPiece->mRing.size(); ++edge) {
        region.mPoints.push_back(ToMetres(mPiece->mRing[edge]));
        region.mOwners.push_back({.mIsPieceEdge = true, .mIndex = edge});
    }
    return region;
}

SketchRegion PieceSketch::PieceLand() const {
    SketchRegion land = PieceRegion();
    for (std::size_t edge = 0; edge < mPiece->mRing.size() && !land.mPoints.empty(); ++edge) {
        const std::optional<std::int64_t>& halfWidthGu = mPiece->mHalfWidthGuOfEachEdge[edge];
        if (halfWidthGu.has_value()) {
            const EdgeOwner owner{.mIsPieceEdge = true, .mIndex = edge};
            land = KeepLeft(land, OwnerLine(owner), GuToMetres(*halfWidthGu), owner);
        }
    }
    return land;
}

SketchLine PieceSketch::OwnerLine(const EdgeOwner& owner) const noexcept {
    if (!owner.mIsPieceEdge) {
        return mStreets[owner.mIndex].mLine;
    }
    const Ring& ring = mPiece->mRing;
    const PointM from = ToMetres(ring[owner.mIndex]);
    return {.mThrough = from,
            .mAlong = DirectionFrom(from, ToMetres(ring[(owner.mIndex + 1) % ring.size()]))};
}

std::optional<std::size_t> PieceSketch::AddStreet(const SketchRegion& region,
                                                  const SketchLine& line, double widthM) {
    struct End {
        double mAtM = 0.0;
        EdgeOwner mOwner = {};
        PointM mPoint = {};
    };
    std::vector<End> ends;
    const std::size_t count = region.mPoints.size();
    for (std::size_t i = 0; i < count; ++i) {
        const PointM& a = region.mPoints[i];
        const PointM& b = region.mPoints[(i + 1) % count];
        const double sideA = SideOf(line, a);
        const double sideB = SideOf(line, b);
        if ((sideA > 0.0) == (sideB > 0.0)) {
            continue;
        }
        // Worked out from the two lines alone, so that every street that ends at the same place on
        // the same street gets the same point.
        const std::optional<PointM> crossing = Crossing(line, OwnerLine(region.mOwners[i]));
        const PointM point =
            crossing.has_value() ? *crossing : Between(a, b, sideA / (sideA - sideB));
        ends.push_back({.mAtM = Along(point, line.mAlong) - Along(line.mThrough, line.mAlong),
                        .mOwner = region.mOwners[i],
                        .mPoint = point});
    }
    if (ends.size() != 2 || !(ends[0].mAtM != ends[1].mAtM)) {
        return std::nullopt;
    }
    if (ends[1].mAtM < ends[0].mAtM) {
        std::swap(ends[0], ends[1]);
    }
    const std::size_t index = mStreets.size();
    SketchStreet street{.mLine = line, .mWidthM = widthM, .mPoints = {}};
    for (std::size_t which = 0; which < ends.size(); ++which) {
        const End& end = ends[which];
        SketchPoint point{.mAt = end.mPoint};
        if (end.mOwner.mIsPieceEdge &&
            !mPiece->mHalfWidthGuOfEachEdge[end.mOwner.mIndex].has_value()) {
            // A flat end on the edge would leave a wedge of land beside it, which would join the
            // Blocks on its two sides: the street turns there and runs straight out of the piece,
            // so that the mitre of the turn fills the wedge, and streets that end near each other
            // on the edge run on side by side.
            const Direction outwards = Opposite(LeftOf(OwnerLine(end.mOwner).mAlong));
            point.mOut = Moved(end.mPoint, outwards, (widthM / 2.0) + kBeyondEdgeM);
        }
        if (end.mOwner.mIsPieceEdge) {
            for (const OlderStreetEnd& older : mPiece->mOlderStreets) {
                if (DistanceBetweenM(ToMetres(older.mPoint), end.mPoint) < kOlderEndNearM) {
                    point.mExact = older.mPoint;
                    // The older street lies outside the piece there: running out would cover it.
                    point.mOut.reset();
                }
            }
            if (!point.mExact.has_value() && !point.mOut.has_value()) {
                const std::optional<PointM> bend =
                    BendToEdge(end.mPoint, line.mAlong, which == 0, widthM, end.mOwner.mIndex);
                if (bend.has_value()) {
                    street.mPoints.push_back({.mAt = *bend});
                    point.mAt =
                        Moved(*bend, Opposite(LeftOf(OwnerLine(end.mOwner).mAlong)), widthM / 2.0);
                }
            }
            mEdgePoints.push_back({.mEdge = end.mOwner.mIndex, .mPoint = point});
        } else {
            mStreets[end.mOwner.mIndex].mPoints.push_back(point);
        }
        street.mPoints.push_back(point);
    }
    mStreets.push_back(std::move(street));
    return index;
}

std::optional<PointM> PieceSketch::BendToEdge(const PointM& end, const Direction& along,
                                              bool isStart, double widthM, std::size_t edge) const {
    const std::optional<std::int64_t>& edgeHalfWidthGu = mPiece->mHalfWidthGuOfEachEdge[edge];
    if (!edgeHalfWidthGu.has_value()) {
        return std::nullopt;
    }
    const double edgeHalfWidthM = GuToMetres(*edgeHalfWidthGu);
    const SketchLine edgeLine = OwnerLine({.mIsPieceEdge = true, .mIndex = edge});
    const Direction outwards = Opposite(LeftOf(edgeLine.mAlong));
    const Direction towardsEdge = isStart ? Opposite(along) : along;
    const double slantCosine = std::abs(Dot(towardsEdge, edgeLine.mAlong));
    const double squareCosine = Dot(towardsEdge, outwards);
    if (!(widthM / 2.0 * slantCosine > edgeHalfWidthM) || !(squareCosine >= kLeastBendCosine)) {
        return std::nullopt;
    }
    // The last widthM / 2 metres run square to the edge.
    const PointM bend = Moved(end, towardsEdge, -(widthM / 2.0) / squareCosine);
    const PointM onEdge = Moved(bend, outwards, widthM / 2.0);
    const double atM = Along(onEdge, edgeLine.mAlong) - Along(edgeLine.mThrough, edgeLine.mAlong);
    const Ring& ring = mPiece->mRing;
    if (!(atM > 0.0) || !(atM < DistanceM(ring[edge], ring[(edge + 1) % ring.size()]))) {
        return std::nullopt;
    }
    return bend;
}

PieceStreets PieceSketch::Finish() const {
    const auto toGrid = [](const SketchPoint& point) {
        return point.mExact.has_value() ? *point.mExact : ToGrid(point.mAt);
    };
    PieceStreets finished;
    for (const SketchStreet& street : mStreets) {
        std::vector<SketchPoint> points = street.mPoints;
        std::ranges::stable_sort(points, {}, [&street](const SketchPoint& point) {
            return Along(point.mAt, street.mLine.mAlong);
        });
        Path line;
        const auto add = [&line](const GridPoint& onGrid) {
            if (line.empty() || !(line.back() == onGrid)) {
                line.push_back(onGrid);
            }
        };
        for (std::size_t i = 0; i < points.size(); ++i) {
            const std::optional<PointM>& out = points[i].mOut;
            if (i == 0 && out.has_value()) {
                add(ToGrid(*out));
            }
            add(toGrid(points[i]));
            if (i > 0 && i + 1 == points.size() && out.has_value()) {
                add(ToGrid(*out));
            }
        }
        CITY_GRAMMAR_ASSERT(line.size() >= 2, "a new street runs between two places");
        finished.mStreets.push_back({.mCentreLine = std::move(line),
                                     .mHalfWidthGu = MetresToGu(street.mWidthM / 2.0),
                                     .mIsMainStreet = false});
    }
    const Ring& ring = mPiece->mRing;
    for (const SketchEdgePoint& edgePoint : mEdgePoints) {
        finished.mEdgePoints.push_back(
            {.mEdge = edgePoint.mEdge, .mPoint = toGrid(edgePoint.mPoint)});
    }
    std::ranges::sort(finished.mEdgePoints, [&ring](const EdgePoint& a, const EdgePoint& b) {
        if (a.mEdge != b.mEdge) {
            return a.mEdge < b.mEdge;
        }
        const std::uint64_t fromA = SquaredLength(ring[a.mEdge], a.mPoint);
        const std::uint64_t fromB = SquaredLength(ring[b.mEdge], b.mPoint);
        return fromA != fromB ? fromA < fromB
                              : std::pair(a.mPoint.mEast, a.mPoint.mNorth) <
                                    std::pair(b.mPoint.mEast, b.mPoint.mNorth);
    });
    const auto repeated = std::ranges::unique(finished.mEdgePoints);
    finished.mEdgePoints.erase(repeated.begin(), repeated.end());
    return finished;
}

} // namespace CityGrammar::Detail
