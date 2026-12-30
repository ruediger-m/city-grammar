#include "Growth/PlainRows.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/Directions.hpp"
#include "Growth/PieceStreets.hpp"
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

// How much longer than its least length a Block beside a new street is sketched, in metres, so
// that rounding its streets to the grid still leaves it as long.
constexpr double kRoundingM = 0.5;

// How deep a row may be on average, in metres.
struct RowDepths {
    double mLeastM = kLeastRowDepthM;
    double mMostM = kMostRowDepthM;
};

constexpr RowDepths kFullRow{.mLeastM = kLeastRowDepthM, .mMostM = kMostRowDepthM};
constexpr RowDepths kFieldRow{.mLeastM = kLeastFieldRowDepthM, .mMostM = kMostFieldRowDepthM};

// How the rows of a piece lie: the direction of its first edge along them and of the edge
// opposite, and which of the two sides is a field side.
struct Frame {
    Direction mBottom = {};
    Direction mTop = {};
    bool mFieldBelow = false;
    bool mFieldAbove = false;
};

// How far `point` lies left of `line`, in metres.
double LeftOfLine(const SketchLine& line, const PointM& point) noexcept {
    return (line.mAlong.mEast * (point.mNorthM - line.mThrough.mNorthM)) -
           (line.mAlong.mNorth * (point.mEastM - line.mThrough.mEastM));
}

SketchLine Reversed(const SketchLine& line) noexcept {
    return {.mThrough = line.mThrough, .mAlong = Opposite(line.mAlong)};
}

Direction Between(const Direction& a, const Direction& b, double share) noexcept {
    return Normalised(a.mEast + ((b.mEast - a.mEast) * share),
                      a.mNorth + ((b.mNorth - a.mNorth) * share));
}

// How long `points` are along `along`, in metres.
double LengthAlong(std::span<const PointM> points, const Direction& along) noexcept {
    const Extent extent = ExtentAlong(points, along);
    return extent.mLargestM - extent.mLeastM;
}

// How long the convex ring `points` is along `along` halfway across it, in metres: 0 when it has
// no area there.
double LengthHalfwayM(std::span<const PointM> points, const Direction& along) noexcept {
    const Direction across = LeftOf(along);
    const Extent extent = ExtentAlong(points, across);
    const double halfwayM = (extent.mLeastM + extent.mLargestM) / 2.0;
    std::optional<double> leastM;
    std::optional<double> largestM;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const PointM& a = points[i];
        const PointM& b = points[(i + 1) % points.size()];
        const double sideA = Along(a, across) - halfwayM;
        const double sideB = Along(b, across) - halfwayM;
        if ((sideA > 0.0) == (sideB > 0.0) || sideA == sideB) {
            continue;
        }
        const double share = sideA / (sideA - sideB);
        const double atM = Along(a, along) + ((Along(b, along) - Along(a, along)) * share);
        leastM = leastM.has_value() ? std::min(*leastM, atM) : atM;
        largestM = largestM.has_value() ? std::max(*largestM, atM) : atM;
    }
    return leastM.has_value() && largestM.has_value() ? *largestM - *leastM : 0.0;
}

// How deep `points`, a convex ring, are on average across `along`: their area divided by their
// length along it halfway across, so that a slanted end counts as deep as the rest. 0 for no land.
double MeanDepthM(std::span<const PointM> points, const Direction& along) noexcept {
    if (points.size() < 3) {
        return 0.0;
    }
    const double lengthM = LengthHalfwayM(points, along);
    return lengthM > 0.0 ? AreaSquareM(points) / lengthM : 0.0;
}

// Whether `points` are long enough along `along` for a Block, with a little more for rounding,
// and at least as deep on average as a row of `depths` may be.
bool Fits(std::span<const PointM> points, const Direction& along, const RowDepths& depths) {
    return points.size() >= 3 &&
           LengthAlong(points, along) >= kLeastPlainBlockLengthM + kRoundingM &&
           MeanDepthM(points, along) >= depths.mLeastM;
}

// Whether `points` keep to the depths of a row of `depths` on average across `along`.
bool KeepsDepths(std::span<const PointM> points, const Direction& along, const RowDepths& depths) {
    return Fits(points, along, depths) && MeanDepthM(points, along) <= depths.mMostM;
}

// Whether the first and the last Block of a row `points` along `along`, each as long as the row
// divided evenly by `blockLengthM` with streets of `streetM` gives, are as deep on average as a row
// of `depths` may be. A row of one Block has no ends of its own.
bool EndBlocksFitAlong(std::span<const PointM> points, const Direction& along,
                       const RowDepths& depths, double blockLengthM, double streetM) {
    const Extent extent = ExtentAlong(points, along);
    const double lengthM = extent.mLargestM - extent.mLeastM;
    const std::size_t blocks = BlocksAlong(lengthM, blockLengthM, streetM);
    if (blocks < 2) {
        return true;
    }
    const double eachM = ((lengthM + streetM) / static_cast<double>(blocks)) - streetM;
    const SketchRegion row{.mPoints = {points.begin(), points.end()},
                           .mOwners = std::vector<EdgeOwner>(points.size())};
    const Direction across = LeftOf(along);
    const SketchLine first{.mThrough = Moved({}, along, extent.mLeastM + eachM), .mAlong = across};
    const SketchLine last{.mThrough = Moved({}, along, extent.mLargestM - eachM),
                          .mAlong = Opposite(across)};
    // Nothing reads who owns the edges.
    const SketchRegion firstBlock = KeepLeft(row, first, 0.0, {});
    const SketchRegion lastBlock = KeepLeft(row, last, 0.0, {});
    return MeanDepthM(firstBlock.mPoints, along) >= depths.mLeastM &&
           MeanDepthM(lastBlock.mPoints, along) >= depths.mLeastM;
}

Frame FrameOf(const StreetPiece& piece, const Direction& longSide, const SketchRegion& land) {
    Frame frame{.mBottom = longSide, .mTop = longSide};
    const Ring& ring = piece.mRing;
    const std::size_t count = ring.size();
    double longestM = 0.0;
    for (std::size_t edge = 0; edge < count; ++edge) {
        const PointM from = ToMetres(ring[edge]);
        const PointM to = ToMetres(ring[(edge + 1) % count]);
        const Direction against = Opposite(DirectionFrom(from, to));
        const double lengthM = DistanceBetweenM(from, to);
        if (Dot(against, longSide) >= kLeastOppositeDot && lengthM > longestM) {
            longestM = lengthM;
            frame.mTop = against;
        }
    }
    const double alongM = LengthAlong(land.mPoints, longSide);
    for (std::size_t edge = 0; edge < count; ++edge) {
        if (piece.mHalfWidthGuOfEachEdge[edge].has_value()) {
            continue;
        }
        const PointM from = ToMetres(ring[edge]);
        const PointM to = ToMetres(ring[(edge + 1) % count]);
        const Direction direction = DirectionFrom(from, to);
        const double reachM = DistanceBetweenM(from, to) * std::abs(Dot(direction, longSide));
        if (!(reachM >= kFieldSideShare * alongM)) {
            continue;
        }
        // Compared as GridStreets compares an older street with a new one (kGoesOnDot).
        if (Dot(direction, frame.mBottom) > 0.0 &&
            std::abs(Cross(direction, frame.mBottom)) < kGoesOnDot) {
            frame.mFieldBelow = true;
        }
        if (Dot(direction, frame.mTop) < 0.0 &&
            std::abs(Cross(direction, frame.mTop)) < kGoesOnDot) {
            frame.mFieldAbove = true;
        }
    }
    return frame;
}

// How deep each of `rows` rows is where the rows are measured, in metres, so that they share
// `depthM` with streets of `streetM` between them: a field row half as deep as the others, but
// from kLeastFieldRowDepthM to kMostFieldRowDepthM. None when a row would leave its depths.
std::optional<std::vector<double>> RowDepthsAcross(double depthM, std::size_t rows,
                                                   const Frame& frame, double streetM) {
    const std::size_t fields = (frame.mFieldBelow ? 1U : 0U) + (frame.mFieldAbove ? 1U : 0U);
    const double landM = depthM - (static_cast<double>(rows - 1) * streetM);
    const auto count = static_cast<double>(rows);
    const auto fieldCount = static_cast<double>(fields);
    double fullM = 0.0;
    double fieldM = 0.0;
    if (fields == rows) {
        fieldM = landM / count;
    } else {
        fullM = landM / (count - (fieldCount / 2.0));
        fieldM = fullM / 2.0;
        if (fields > 0 && (fieldM < kLeastFieldRowDepthM || fieldM > kMostFieldRowDepthM)) {
            fieldM = std::clamp(fieldM, kLeastFieldRowDepthM, kMostFieldRowDepthM);
            fullM = (landM - (fieldCount * fieldM)) / (count - fieldCount);
        }
        if (!(fullM >= kLeastRowDepthM && fullM <= kMostRowDepthM)) {
            return std::nullopt;
        }
    }
    if (fields > 0 && !(fieldM >= kLeastFieldRowDepthM && fieldM <= kMostFieldRowDepthM)) {
        return std::nullopt;
    }
    std::vector<double> depths(rows, fullM);
    if (frame.mFieldBelow) {
        depths.front() = fieldM;
    }
    if (frame.mFieldAbove) {
        depths.back() = fieldM;
    }
    return depths;
}

// A row of the piece once its row streets are laid out: its land, the region between the centre
// lines round it, the directions of the lines below and above it, whether it is a field row, and
// its number: that of the planned row street it ends at, or the number of planned row streets for
// the last. Leaving out a row street merges two rows under the number of the later one, so that
// every other row keeps its number and its rolls.
struct Row {
    SketchRegion mLand = {};
    SketchRegion mRegion = {};
    Direction mBelow = {};
    Direction mAbove = {};
    bool mIsField = false;
    std::size_t mNumber = 0;
};

// The planned streets that a layer leaves out because they would reach no street round the
// piece: row streets by their number, cross streets by the number of their row and their own.
struct LeftOut {
    std::vector<std::size_t> mRowStreets = {};
    std::vector<std::pair<std::size_t, std::size_t>> mCrossStreets = {};

    [[nodiscard]] bool Empty() const noexcept {
        return mRowStreets.empty() && mCrossStreets.empty();
    }
};

// Who owns the edges of `region` where `line` enters and leaves it, as PieceSketch::AddStreet
// finds them.
std::vector<EdgeOwner> EndOwners(const SketchRegion& region, const SketchLine& line) {
    std::vector<EdgeOwner> owners;
    const std::size_t count = region.mPoints.size();
    for (std::size_t i = 0; i < count; ++i) {
        const bool aLeft = LeftOfLine(line, region.mPoints[i]) > 0.0;
        const bool bLeft = LeftOfLine(line, region.mPoints[(i + 1) % count]) > 0.0;
        if (aLeft != bLeft) {
            owners.push_back(region.mOwners[i]);
        }
    }
    return owners;
}

class RowsLayer {
public:
    RowsLayer(const StreetPiece& piece, const Direction& longSide, const PlainRowsValues& values,
              const PieceKey& key, const LeftOut& leftOut)
        : mPiece(piece), mSketch(piece), mLong(longSide), mValues(values), mKey(key),
          mLeftOut(leftOut), mOlderUsed(piece.mOlderStreets.size(), false) {}

    // The planned streets that reach no street round the piece, neither themselves nor through
    // other new streets: an end on an edge with a street, or on an older street, reaches it.
    [[nodiscard]] LeftOut Unreached() const {
        std::vector<bool> reached(mAdded.size(), false);
        for (std::size_t i = 0; i < mAdded.size(); ++i) {
            reached[i] = mAdded[i].mGoesOn ||
                         std::ranges::any_of(mAdded[i].mEnds, [this](const EdgeOwner& end) {
                             return end.mIsPieceEdge &&
                                    mPiece.mHalfWidthGuOfEachEdge[end.mIndex].has_value();
                         });
        }
        for (bool more = true; more;) {
            more = false;
            for (std::size_t i = 0; i < mAdded.size(); ++i) {
                for (const EdgeOwner& end : mAdded[i].mEnds) {
                    if (end.mIsPieceEdge || reached[i] == reached[end.mIndex]) {
                        continue;
                    }
                    // A street reaches the network through the street it ends on, and that
                    // street through it.
                    reached[i] = true;
                    reached[end.mIndex] = true;
                    more = true;
                }
            }
        }
        LeftOut unreached;
        for (std::size_t i = 0; i < mAdded.size(); ++i) {
            if (reached[i]) {
                continue;
            }
            if (mAdded[i].mIsRowStreet) {
                unreached.mRowStreets.push_back(mAdded[i].mRow);
            } else {
                unreached.mCrossStreets.emplace_back(mAdded[i].mRow, mAdded[i].mCross);
            }
        }
        return unreached;
    }

    PieceStreets Run() {
        SketchRegion land = mSketch.PieceLand();
        if (land.mPoints.empty()) {
            return mSketch.Finish();
        }
        const Frame frame = FrameOf(mPiece, mLong, land);
        const std::vector<Row> rows = LayOutRows(std::move(land), frame);
        std::vector<PlainRow> laidOut;
        for (std::size_t row = 0; row < rows.size(); ++row) {
            LayOutCrossStreets(rows[row], row);
            laidOut.push_back({.mLandM = rows[row].mLand.mPoints,
                               .mAlong = Between(rows[row].mBelow, rows[row].mAbove, 0.5),
                               .mIsField = rows[row].mIsField});
        }
        PieceStreets streets = mSketch.Finish();
        JoinNearEnds(streets);
        streets.mPlainRows = std::move(laidOut);
        streets.mBlocksM = std::move(mBlocks);
        return streets;
    }

private:
    // A street as added, by its index: who owns the edges where it ends, whether it goes on from
    // an older street, and which planned street it is.
    struct Added {
        std::vector<EdgeOwner> mEnds = {};
        bool mGoesOn = false;
        bool mIsRowStreet = false;
        std::size_t mRow = 0;
        std::size_t mCross = 0;
    };

    // A cross street as added: its index, and its row in the order laid out.
    struct CrossStreet {
        std::size_t mStreet = 0;
        std::size_t mRow = 0;
    };

    // The planned row streets, from the first edge along the rows. They lie across the land along
    // the line across the rows through its centroid, each at the place that gives each row its
    // depth there, turned between the bottom and the top of the frame by how far across it is.
    // Of the numbers of rows whose rows all keep to their depths (KeepsDepths) and whose Blocks at
    // both ends of each row are as deep as the row may be (EndBlocksFitAlong), the one whose rows
    // come nearest to kPlainBlockDepthM; where no number does, the nearest of those whose rows
    // keep to their depths; none when no number above 1 does. In a wedge, the rows nearest to
    // kPlainBlockDepthM where they are measured can be so shallow at its narrow end that no cross
    // street there would leave a Block as deep as the row may be.
    [[nodiscard]] std::vector<SketchLine> PlanRowStreets(const SketchRegion& land,
                                                         const Frame& frame) const {
        const Direction normal = LeftOf(frame.mBottom);
        const PointM centroid = CentroidOf(land.mPoints);
        // Where the line across through the centroid enters and leaves the land.
        std::optional<double> enterM;
        std::optional<double> leaveM;
        const std::size_t count = land.mPoints.size();
        for (std::size_t i = 0; i < count; ++i) {
            const PointM& a = land.mPoints[i];
            const PointM& b = land.mPoints[(i + 1) % count];
            const SketchLine across{.mThrough = centroid, .mAlong = normal};
            const double sideA = LeftOfLine(across, a);
            const double sideB = LeftOfLine(across, b);
            if ((sideA > 0.0) == (sideB > 0.0) || sideA == sideB) {
                continue;
            }
            const double share = sideA / (sideA - sideB);
            const PointM crossing{.mEastM = a.mEastM + ((b.mEastM - a.mEastM) * share),
                                  .mNorthM = a.mNorthM + ((b.mNorthM - a.mNorthM) * share)};
            const double atM = Along(crossing, normal) - Along(centroid, normal);
            enterM = enterM.has_value() ? std::min(*enterM, atM) : atM;
            leaveM = leaveM.has_value() ? std::max(*leaveM, atM) : atM;
        }
        if (!enterM.has_value() || !leaveM.has_value() || !(*leaveM > *enterM)) {
            return {};
        }
        const PointM bottom = Moved(centroid, normal, *enterM);
        const double depthM = *leaveM - *enterM;
        const bool field = frame.mFieldBelow || frame.mFieldAbove;
        if (!(depthM >= (field ? kLeastTwoRowsBesideFieldM : kLeastTwoRowsDepthM))) {
            return {};
        }
        const double halfM = mValues.mStreetM / 2.0;
        const EdgeOwner landOwner{};
        // The best whose Blocks at the ends are deep enough too, and the best of all.
        std::vector<SketchLine> best;
        std::optional<double> bestOffM;
        std::vector<SketchLine> fallback;
        std::optional<double> fallbackOffM;
        const auto rowsLimit = static_cast<std::size_t>(depthM / kLeastFieldRowDepthM) + 1;
        for (std::size_t rows = 2; rows <= rowsLimit; ++rows) {
            const std::optional<std::vector<double>> depths =
                RowDepthsAcross(depthM, rows, frame, mValues.mStreetM);
            if (!depths.has_value()) {
                continue;
            }
            const std::size_t full = frame.mFieldBelow ? 1U : 0U;
            const double offM = std::abs((*depths)[std::min(full, rows - 1)] - kPlainBlockDepthM);
            std::vector<SketchLine> lines;
            double atM = 0.0;
            for (std::size_t row = 0; row + 1 < rows; ++row) {
                atM += (*depths)[row] + (row > 0 ? mValues.mStreetM : 0.0);
                const double centreM = atM + halfM;
                lines.push_back({.mThrough = Moved(bottom, normal, centreM),
                                 .mAlong = Between(frame.mBottom, frame.mTop, centreM / depthM)});
            }
            // Every row, cut from the land, keeps to its depths, and whether its Blocks at both
            // ends are deep enough too.
            bool keeps = true;
            bool endsKeep = true;
            SketchRegion rest = land;
            Direction below = frame.mBottom;
            for (std::size_t row = 0; row < rows && keeps; ++row) {
                const bool last = row + 1 == rows;
                const SketchRegion under =
                    last ? rest : KeepLeft(rest, Reversed(lines[row]), halfM, landOwner);
                const Direction above = last ? frame.mTop : lines[row].mAlong;
                const bool isField = (row == 0 && frame.mFieldBelow) || (last && frame.mFieldAbove);
                const Direction rowAlong = Between(below, above, 0.5);
                const RowDepths rowDepths = isField ? kFieldRow : kFullRow;
                keeps = KeepsDepths(under.mPoints, rowAlong, rowDepths);
                endsKeep = endsKeep && keeps && EndBlocksFit(under.mPoints, rowAlong, rowDepths);
                if (!last) {
                    rest = KeepLeft(rest, lines[row], halfM, landOwner);
                    below = above;
                }
            }
            if (keeps && endsKeep && (!bestOffM.has_value() || offM < *bestOffM)) {
                best = lines;
                bestOffM = offM;
            }
            if (keeps && (!fallbackOffM.has_value() || offM < *fallbackOffM)) {
                fallback = std::move(lines);
                fallbackOffM = offM;
            }
        }
        return bestOffM.has_value() ? best : fallback;
    }

    [[nodiscard]] bool EndBlocksFit(std::span<const PointM> points, const Direction& along,
                                    const RowDepths& depths) const {
        return EndBlocksFitAlong(points, along, depths, mValues.mBlockLengthM, mValues.mStreetM);
    }

    // The nearest older street, not used yet, that `line` may go on from: within `reachM` of it,
    // arriving with a dot product below kGoesOnDot with its normal, and, if `region` is given, on
    // an edge of the piece round it.
    std::optional<std::size_t> NearestOlder(const SketchLine& line, double reachM,
                                            const SketchRegion* region) const {
        const Direction normal = LeftOf(line.mAlong);
        std::optional<std::size_t> nearest;
        double nearestM = reachM;
        for (std::size_t i = 0; i < mPiece.mOlderStreets.size(); ++i) {
            const OlderStreetEnd& older = mPiece.mOlderStreets[i];
            const PointM point = ToMetres(older.mPoint);
            const double offM = std::abs(LeftOfLine(line, point));
            if (!mOlderUsed[i] && std::abs(Dot(older.mArriving, normal)) < kGoesOnDot &&
                offM < nearestM && (region == nullptr || OnPieceEdge(*region, point))) {
                nearestM = offM;
                nearest = i;
            }
        }
        return nearest;
    }

    std::vector<Row> LayOutRows(SketchRegion land, const Frame& frame) {
        const std::vector<SketchLine> planned = PlanRowStreets(land, frame);
        const double halfM = mValues.mStreetM / 2.0;
        // Nothing reads who owns the edges of land, only those of regions.
        const EdgeOwner landOwner{};
        const auto depthsOf = [&](bool first, bool last) {
            return (first && frame.mFieldBelow) || (last && frame.mFieldAbove) ? kFieldRow
                                                                               : kFullRow;
        };
        std::vector<Row> rows;
        SketchRegion rest = std::move(land);
        SketchRegion restRegion = mSketch.PieceRegion();
        Direction below = frame.mBottom;
        for (std::size_t number = 0; number < planned.size(); ++number) {
            const bool first = rows.empty();
            const bool nextIsLast = number + 1 == planned.size();
            const auto split = [&](const SketchLine& line) {
                return std::pair(KeepLeft(rest, Reversed(line), halfM, landOwner),
                                 KeepLeft(rest, line, halfM, landOwner));
            };
            const auto rowAlong = [&](const SketchLine& line) {
                return Between(below, line.mAlong, 0.5);
            };
            SketchLine line = planned[number];
            std::optional<std::size_t> older =
                NearestOlder(line, kGridGoesOnShare * kPlainBlockDepthM, nullptr);
            if (older.has_value()) {
                const SketchLine moved{.mThrough = ToMetres(mPiece.mOlderStreets[*older].mPoint),
                                       .mAlong = line.mAlong};
                const auto [under, over] = split(moved);
                // The row above it reaches up to the next planned row street.
                const SketchRegion next =
                    nextIsLast ? over
                               : KeepLeft(over, Reversed(planned[number + 1]), halfM, landOwner);
                const Direction nextAlong =
                    nextIsLast ? Between(moved.mAlong, frame.mTop, 0.5)
                               : Between(moved.mAlong, planned[number + 1].mAlong, 0.5);
                if (KeepsDepths(under.mPoints, rowAlong(moved), depthsOf(first, false)) &&
                    KeepsDepths(next.mPoints, nextAlong, depthsOf(false, nextIsLast))) {
                    line = moved;
                } else {
                    older.reset();
                }
            }
            auto [under, over] = split(line);
            if (std::ranges::find(mLeftOut.mRowStreets, number) != mLeftOut.mRowStreets.end() ||
                !Fits(under.mPoints, rowAlong(line), depthsOf(first, false)) ||
                !Fits(over.mPoints, Between(line.mAlong, frame.mTop, 0.5),
                      depthsOf(false, nextIsLast))) {
                continue;
            }
            std::vector<EdgeOwner> ends = EndOwners(restRegion, line);
            const std::optional<std::size_t> street =
                mSketch.AddStreet(restRegion, line, mValues.mStreetM);
            if (!street.has_value()) {
                continue;
            }
            if (older.has_value()) {
                mOlderUsed[*older] = true;
            }
            mAdded.push_back({.mEnds = std::move(ends),
                              .mGoesOn = older.has_value(),
                              .mIsRowStreet = true,
                              .mRow = number});
            const EdgeOwner owner{.mIsPieceEdge = false, .mIndex = *street};
            rows.push_back({.mLand = std::move(under),
                            .mRegion = KeepLeft(restRegion, Reversed(line), 0.0, owner),
                            .mBelow = below,
                            .mAbove = line.mAlong,
                            .mIsField = first && frame.mFieldBelow,
                            .mNumber = number});
            mRowStreets.push_back(*street);
            rest = std::move(over);
            restRegion = KeepLeft(restRegion, line, 0.0, owner);
            below = line.mAlong;
        }
        const bool alone = rows.empty();
        rows.push_back({.mLand = std::move(rest),
                        .mRegion = std::move(restRegion),
                        .mBelow = below,
                        .mAbove = frame.mTop,
                        .mIsField = frame.mFieldAbove || (alone && frame.mFieldBelow),
                        .mNumber = planned.size()});
        return rows;
    }

    void LayOutCrossStreets(const Row& row, std::size_t order) {
        const Direction along = Between(row.mBelow, row.mAbove, 0.5);
        const RowDepths depths = row.mIsField ? kFieldRow : kFullRow;
        const Extent extent = ExtentAlong(row.mLand.mPoints, along);
        const double lengthM = extent.mLargestM - extent.mLeastM;
        const std::size_t blocks = BlocksAlong(lengthM, mValues.mBlockLengthM, mValues.mStreetM);
        const double evenM = (lengthM + mValues.mStreetM) / static_cast<double>(blocks);
        // The cross streets run across the row; seen along this direction, the distances along
        // the row grow to the left, as KeepLeft keeps them.
        const Direction crossAlong = Opposite(LeftOf(along));
        struct Planned {
            SketchLine mLine = {};
            double mAtM = 0.0;
            std::optional<std::size_t> mOlder = std::nullopt;
            std::size_t mNumber = 0;
        };
        std::vector<Planned> lines;
        for (std::size_t k = 1; k < blocks; ++k) {
            const double offM = (PieceRandom(mKey, PieceRoll::PlainCrossAt, row.mNumber, k) - 0.5) *
                                2.0 * kPlainOffShare * evenM;
            const double atM =
                extent.mLeastM + (evenM * static_cast<double>(k)) - (mValues.mStreetM / 2.0) + offM;
            const SketchLine line{
                .mThrough = {.mEastM = along.mEast * atM, .mNorthM = along.mNorth * atM},
                .mAlong = crossAlong};
            if (std::ranges::find(mLeftOut.mCrossStreets, std::pair(row.mNumber, k)) !=
                mLeftOut.mCrossStreets.end()) {
                continue;
            }
            lines.push_back({.mLine = line,
                             .mAtM = atM,
                             .mOlder = NearestOlder(line, kGridGoesOnShare * mValues.mBlockLengthM,
                                                    &row.mRegion),
                             .mNumber = k});
        }
        // Two lines never go on from the same older street: the nearer one does.
        for (std::size_t a = 0; a < lines.size(); ++a) {
            for (std::size_t b = 0; b < lines.size(); ++b) {
                const std::optional<std::size_t> older = lines[a].mOlder;
                if (a == b || !older.has_value() || older != lines[b].mOlder) {
                    continue;
                }
                const PointM point = ToMetres(mPiece.mOlderStreets[*older].mPoint);
                const double offA = std::abs(Along(point, along) - lines[a].mAtM);
                const double offB = std::abs(Along(point, along) - lines[b].mAtM);
                if (offB < offA || (offB == offA && b < a)) {
                    lines[a].mOlder.reset();
                }
            }
        }
        const double halfM = mValues.mStreetM / 2.0;
        const EdgeOwner landOwner{};
        SketchRegion rest = row.mLand;
        SketchRegion restRegion = row.mRegion;
        for (const Planned& planned : lines) {
            std::vector<std::pair<SketchLine, std::optional<std::size_t>>> tries;
            if (planned.mOlder.has_value()) {
                tries.emplace_back(
                    SketchLine{.mThrough = ToMetres(mPiece.mOlderStreets[*planned.mOlder].mPoint),
                               .mAlong = crossAlong},
                    planned.mOlder);
            }
            tries.emplace_back(planned.mLine, std::nullopt);
            for (const auto& [line, older] : tries) {
                SketchRegion before = KeepLeft(rest, Reversed(line), halfM, landOwner);
                SketchRegion after = KeepLeft(rest, line, halfM, landOwner);
                if (!Fits(before.mPoints, along, depths) || !Fits(after.mPoints, along, depths)) {
                    continue;
                }
                std::vector<EdgeOwner> ends = EndOwners(restRegion, line);
                const std::optional<std::size_t> street =
                    mSketch.AddStreet(restRegion, line, mValues.mStreetM);
                if (!street.has_value()) {
                    continue;
                }
                if (older.has_value()) {
                    mOlderUsed[*older] = true;
                }
                mAdded.push_back({.mEnds = std::move(ends),
                                  .mGoesOn = older.has_value(),
                                  .mIsRowStreet = false,
                                  .mRow = row.mNumber,
                                  .mCross = planned.mNumber});
                const EdgeOwner owner{.mIsPieceEdge = false, .mIndex = *street};
                mBlocks.push_back(std::move(before.mPoints));
                rest = std::move(after);
                restRegion = KeepLeft(restRegion, line, 0.0, owner);
                mCrossStreets.push_back({.mStreet = *street, .mRow = order});
                break;
            }
        }
        mBlocks.push_back(std::move(rest.mPoints));
    }

    // Makes two cross streets of neighbouring rows that end on the street between them less than
    // kJoinEndsM apart end at the point of the first, and drops the other point from that street.
    // Decided on the grid, so that it is exact.
    void JoinNearEnds(PieceStreets& streets) const {
        const std::int64_t joinGu = MetresToGu(kJoinEndsM);
        const auto squared = static_cast<std::uint64_t>(joinGu * joinGu);
        for (const CrossStreet& lower : mCrossStreets) {
            for (const CrossStreet& upper : mCrossStreets) {
                if (upper.mRow != lower.mRow + 1 || lower.mRow >= mRowStreets.size()) {
                    continue;
                }
                // A cross street runs from its row's top down to its bottom.
                const GridPoint& top = streets.mStreets[lower.mStreet].mCentreLine.front();
                Path& upperLine = streets.mStreets[upper.mStreet].mCentreLine;
                const GridPoint bottom = upperLine.back();
                Path& between = streets.mStreets[mRowStreets[lower.mRow]].mCentreLine;
                const auto inside = [&between](const GridPoint& point) {
                    return std::find(between.begin() + 1, between.end() - 1, point) !=
                           between.end() - 1;
                };
                const auto endsThere = [&](std::size_t index) {
                    const Path& line = streets.mStreets[index].mCentreLine;
                    return index != upper.mStreet &&
                           (line.front() == bottom || line.back() == bottom);
                };
                bool shared = false;
                for (std::size_t index = 0; index < streets.mStreets.size(); ++index) {
                    shared = shared || endsThere(index);
                }
                if (top == bottom || shared || !inside(top) || !inside(bottom) ||
                    !(SquaredLength(top, bottom) < squared)) {
                    continue;
                }
                upperLine.back() = top;
                if (upperLine.size() > 2 && upperLine[upperLine.size() - 2] == top) {
                    upperLine.pop_back();
                }
                between.erase(std::find(between.begin() + 1, between.end() - 1, bottom));
            }
        }
    }

    const StreetPiece& mPiece;
    PieceSketch mSketch;
    Direction mLong;
    PlainRowsValues mValues;
    PieceKey mKey;
    LeftOut mLeftOut;
    std::vector<bool> mOlderUsed;
    std::vector<Added> mAdded;
    // The index of each row street, from the first edge along the rows.
    std::vector<std::size_t> mRowStreets;
    std::vector<CrossStreet> mCrossStreets;
    std::vector<std::vector<PointM>> mBlocks;
};

} // namespace

PieceStreets PlainRows(const StreetPiece& piece, const Direction& longSide,
                       const PlainRowsValues& values, const PieceKey& key) {
    // Each round leaves out at least one more planned street, so the rounds end.
    LeftOut leftOut;
    for (;;) {
        RowsLayer layer(piece, longSide, values, key, leftOut);
        PieceStreets streets = layer.Run();
        const LeftOut unreached = layer.Unreached();
        if (unreached.Empty()) {
            return streets;
        }
        leftOut.mRowStreets.insert(leftOut.mRowStreets.end(), unreached.mRowStreets.begin(),
                                   unreached.mRowStreets.end());
        leftOut.mCrossStreets.insert(leftOut.mCrossStreets.end(), unreached.mCrossStreets.begin(),
                                     unreached.mCrossStreets.end());
    }
}

} // namespace CityGrammar::Detail
