#include "Growth/GridStreets.hpp"

#include "Growth/Directions.hpp"
#include "Growth/PieceStreets.hpp"
#include "Layout/LayoutCheck.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// How near two new streets of a grid may come, as a share of the Block: of two nearer ones, one
// is dropped.
constexpr double kKeepApartShare = 0.4;

// The roll below which a cross street is left out, when the one before it isn't: never two next
// to each other, so that kLeftOutShare of all are.
constexpr double kLeaveOutRoll = kLeftOutShare / (1.0 - kLeftOutShare);

// The largest Block a row may get from leaving out and shifting its cross streets, in square
// metres: a little below the limit, which the Block's land rounded to the grid must keep to.
constexpr double kLargestShiftedBlockSquareM = 0.98 * static_cast<double>(kMaxBlockSquareM);

// A street of a grid while it is planned: where it lies across its normal, and how wide it is.
struct PlannedLine {
    double mAtM = 0.0;
    double mWidthM = 0.0;
    // Whether it goes on from an older street.
    bool mGoesOn = false;
};

PointM PointAt(const Direction& normal, double atM) noexcept {
    return {.mEastM = normal.mEast * atM, .mNorthM = normal.mNorth * atM};
}

// The streets that divide `extent` across `normal` into Blocks of `sizeM`, each off its place and
// wide by chance with `atRoll` and `wideRoll`, and moved onto older streets that they go on from.
std::vector<PlannedLine> PlanLines(const Extent& extent, const Direction& normal, double sizeM,
                                   const GridValues& values, const StreetPiece& piece,
                                   const PieceKey& key, PieceRoll atRoll, PieceRoll wideRoll) {
    const double lengthM = extent.mLargestM - extent.mLeastM;
    const std::size_t blocks = BlocksAlong(lengthM, sizeM, values.mSideStreetM);
    const double stepM = lengthM / static_cast<double>(blocks);
    std::vector<PlannedLine> lines;
    for (std::size_t i = 0; i + 1 < blocks; ++i) {
        const double offM = (PieceRandom(key, atRoll, i) - 0.5) * 2.0 * kGridOffShare * stepM;
        const bool wide = PieceRandom(key, wideRoll, i) < kWideStreetShare;
        const double plannedAtM = extent.mLeastM + (stepM * static_cast<double>(i + 1)) + offM;
        PlannedLine line{.mAtM = plannedAtM,
                         .mWidthM = wide ? values.mWideStreetM : values.mSideStreetM};
        std::optional<double> nearestM;
        for (const OlderStreetEnd& older : piece.mOlderStreets) {
            if (!(std::abs(Dot(older.mArriving, normal)) < kGoesOnDot)) {
                continue;
            }
            const double olderAtM = Along(ToMetres(older.mPoint), normal);
            // From the planned place, not from an older street that the line has moved onto
            // already.
            const double offOlderM = std::abs(olderAtM - plannedAtM);
            if (offOlderM < kGridGoesOnShare * sizeM &&
                (!nearestM.has_value() || offOlderM < *nearestM)) {
                nearestM = offOlderM;
                line.mAtM = olderAtM;
                line.mWidthM = std::max(wide ? values.mWideStreetM : values.mSideStreetM,
                                        std::min(values.mWideStreetM, older.mWidthM));
                line.mGoesOn = true;
            }
        }
        lines.push_back(line);
    }
    std::ranges::stable_sort(lines, {}, &PlannedLine::mAtM);
    std::vector<PlannedLine> apart;
    for (const PlannedLine& line : lines) {
        if (apart.empty() || line.mAtM - apart.back().mAtM > kKeepApartShare * sizeM) {
            apart.push_back(line);
        } else if (line.mGoesOn && !apart.back().mGoesOn) {
            apart.back() = line;
        }
    }
    return apart;
}

// A part of the land between two streets of a grid, or a street and the edge of the piece, with
// the region between their centre lines, and its number: that of the planned line it ends at, or
// the number of lines for the last part. Leaving out a line merges two parts under the number of
// the later one, so that every other part keeps its number and its rolls.
struct GridPart {
    SketchRegion mLand = {};
    SketchRegion mRegion = {};
    std::size_t mNumber = 0;
};

// Divides `whole` by `lines`, which run along `along` and lie at their distances along its left,
// from the least, into parts, and adds a street for each line that leaves both sides large enough
// (IsBlockLargeEnough). Returns the parts.
std::vector<GridPart> Divide(GridPart whole, const std::vector<PlannedLine>& lines,
                             const Direction& along, PieceSketch& sketch) {
    const Direction normal = LeftOf(along);
    const Direction back = Opposite(along);
    std::vector<GridPart> parts;
    for (std::size_t number = 0; number < lines.size(); ++number) {
        const PlannedLine& line = lines[number];
        const SketchLine centre{.mThrough = PointAt(normal, line.mAtM), .mAlong = along};
        const SketchLine reversed{.mThrough = centre.mThrough, .mAlong = back};
        // Nothing reads who owns the edges of land, only those of regions.
        const EdgeOwner landOwner{};
        SketchRegion before = KeepLeft(whole.mLand, reversed, line.mWidthM / 2.0, landOwner);
        SketchRegion after = KeepLeft(whole.mLand, centre, line.mWidthM / 2.0, landOwner);
        if (!IsBlockLargeEnough(before.mPoints, along) ||
            !IsBlockLargeEnough(after.mPoints, along)) {
            continue;
        }
        const std::optional<std::size_t> street =
            sketch.AddStreet(whole.mRegion, centre, line.mWidthM);
        if (!street.has_value()) {
            continue;
        }
        const EdgeOwner owner{.mIsPieceEdge = false, .mIndex = *street};
        parts.push_back({.mLand = std::move(before),
                         .mRegion = KeepLeft(whole.mRegion, reversed, 0.0, owner),
                         .mNumber = number});
        whole = {.mLand = std::move(after), .mRegion = KeepLeft(whole.mRegion, centre, 0.0, owner)};
    }
    whole.mNumber = lines.size();
    parts.push_back(std::move(whole));
    return parts;
}

// Whether `lines`, which run along `along` and lie at their distances along its left, would leave
// a Block of `row` above kLargestShiftedBlockSquareM: each Block's area is bounded by its length
// between the lines times the row's extent along `along`.
bool LeavesBlocksTooLarge(const SketchRegion& row, const std::vector<PlannedLine>& lines,
                          const Direction& along) {
    const Direction normal = LeftOf(along);
    const Extent across = ExtentAlong(row.mPoints, along);
    const Extent alongRow = ExtentAlong(row.mPoints, normal);
    const double depthM = across.mLargestM - across.mLeastM;
    double fromM = alongRow.mLeastM;
    for (const PlannedLine& line : lines) {
        if ((line.mAtM - fromM) * depthM > kLargestShiftedBlockSquareM) {
            return true;
        }
        fromM = std::max(fromM, line.mAtM);
    }
    return (alongRow.mLargestM - fromM) * depthM > kLargestShiftedBlockSquareM;
}

} // namespace

PieceStreets GridStreets(const StreetPiece& piece, const Direction& longSide,
                         const GridValues& values, const PieceKey& key) {
    PieceSketch sketch(piece);
    SketchRegion land = sketch.PieceLand();
    if (land.mPoints.empty()) {
        return sketch.Finish();
    }
    const Direction across = LeftOf(longSide);
    const std::vector<PlannedLine> crossLines =
        PlanLines(ExtentAlong(land.mPoints, longSide), longSide, values.mBlockLengthM, values,
                  piece, key, PieceRoll::CrossAt, PieceRoll::CrossWide);
    const std::vector<PlannedLine> rowLines =
        PlanLines(ExtentAlong(land.mPoints, across), across, values.mBlockDepthM, values, piece,
                  key, PieceRoll::RowAt, PieceRoll::RowWide);
    const std::vector<GridPart> rows = Divide(
        {.mLand = std::move(land), .mRegion = sketch.PieceRegion()}, rowLines, longSide, sketch);

    std::vector<GridRow> rowsLaidOut;
    std::vector<std::vector<PointM>> blocks;
    for (const GridPart& rowPart : rows) {
        // Rolled by the row's number, so that leaving out a row street never rolls another row
        // again.
        const std::size_t row = rowPart.mNumber;
        GridRow laidOut{.mLeftOut = std::vector<bool>(crossLines.size(), false),
                        .mShifted =
                            PieceRandom(key, PieceRoll::RowShifted, row) < kShiftedRowsShare};
        std::vector<PlannedLine> mine;
        bool leftOutBefore = false;
        for (std::size_t k = 0; k < crossLines.size(); ++k) {
            const PlannedLine& line = crossLines[k];
            // Rolled for every cross street, so that leaving out one never rolls another again.
            const bool rolled = PieceRandom(key, PieceRoll::LeaveOut, row, k) < kLeaveOutRoll;
            const double shiftRoll = PieceRandom(key, PieceRoll::ShiftBy, row, k);
            const bool leftOut = crossLines.size() >= kLeastCrossStreetsToLeaveOut &&
                                 !line.mGoesOn && !leftOutBefore && rolled;
            laidOut.mLeftOut[k] = leftOut;
            leftOutBefore = leftOut;
            if (leftOut) {
                continue;
            }
            PlannedLine shifted = line;
            if (laidOut.mShifted && !line.mGoesOn) {
                shifted.mAtM += (shiftRoll - 0.5) * 2.0 * kShiftShare * values.mBlockLengthM;
            }
            mine.push_back(shifted);
        }
        std::ranges::stable_sort(mine, {}, &PlannedLine::mAtM);
        // The cross streets lie across the long side; seen along their direction backwards, their
        // distances along the long side grow to the left, as Divide wants them.
        const Direction crossAlong = Opposite(across);
        if (LeavesBlocksTooLarge(rowPart.mLand, mine, crossAlong)) {
            mine = crossLines;
            laidOut.mLeftOut.assign(crossLines.size(), false);
            laidOut.mShifted = false;
        }
        const std::vector<GridPart> parts = Divide(rowPart, mine, crossAlong, sketch);
        for (const GridPart& part : parts) {
            blocks.push_back(part.mLand.mPoints);
        }
        rowsLaidOut.push_back(std::move(laidOut));
    }
    PieceStreets streets = sketch.Finish();
    streets.mRows = std::move(rowsLaidOut);
    streets.mBlocksM = std::move(blocks);
    return streets;
}

} // namespace CityGrammar::Detail
