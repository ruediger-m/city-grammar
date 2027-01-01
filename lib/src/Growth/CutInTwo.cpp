#include "Growth/CutInTwo.hpp"

#include "Geometry/Grid.hpp"
#include "Growth/Directions.hpp"
#include "Growth/PieceStreets.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// A part of the piece while it is cut: its land, the region between the centre lines round it,
// its number in the tree of cuts, the root 1 and the parts of part p 2p and 2p + 1, and its round.
struct CutPart {
    SketchRegion mLand = {};
    SketchRegion mRegion = {};
    std::uint64_t mNumber = 1;
    std::size_t mRound = 0;
};

class Cutter {
public:
    Cutter(const StreetPiece& piece, const Direction& longSide, const CutValues& values,
           bool greenAxis, const PieceKey& key, std::optional<std::size_t> axisEdge)
        : mPiece(piece), mSketch(piece), mLong(longSide), mValues(values), mGreenAxis(greenAxis),
          mKey(key), mAxisEdge(axisEdge), mOlderUsed(piece.mOlderStreets.size(), false) {}

    PieceStreets Run() {
        SketchRegion land = mSketch.PieceLand();
        if (!land.mPoints.empty()) {
            Cut({.mLand = std::move(land), .mRegion = mSketch.PieceRegion()});
        }
        PieceStreets streets = mSketch.Finish();
        streets.mGreenAxis = mAxis;
        streets.mBlocksM = std::move(mBlocks);
        return streets;
    }

private:
    // The two parts that a cut along `line`, `widthM` wide, leaves of `land`, or none when one of
    // them is below kLeastCutPartSquareM.
    static std::optional<std::pair<SketchRegion, SketchRegion>>
    Parts(const SketchRegion& land, const SketchLine& line, double widthM) {
        const SketchLine back{.mThrough = line.mThrough, .mAlong = Opposite(line.mAlong)};
        // Nothing reads who owns the edges of land, only those of regions.
        const EdgeOwner landOwner{};
        SketchRegion left = KeepLeft(land, line, widthM / 2.0, landOwner);
        SketchRegion right = KeepLeft(land, back, widthM / 2.0, landOwner);
        if (left.mPoints.empty() || right.mPoints.empty() ||
            !(AreaSquareM(left.mPoints) >= kLeastCutPartSquareM) ||
            !(AreaSquareM(right.mPoints) >= kLeastCutPartSquareM)) {
            return std::nullopt;
        }
        return std::pair(std::move(left), std::move(right));
    }

    // The edge of `region` that is edge mAxisEdge of the piece, as its two points, if it has one.
    [[nodiscard]] std::optional<std::pair<PointM, PointM>>
    AxisEdgeOf(const SketchRegion& region) const {
        const std::size_t count = region.mPoints.size();
        for (std::size_t i = 0; i < count; ++i) {
            const EdgeOwner& owner = region.mOwners[i];
            if (mAxisEdge.has_value() && owner.mIsPieceEdge && owner.mIndex == *mAxisEdge) {
                return std::pair(region.mPoints[i], region.mPoints[(i + 1) % count]);
            }
        }
        return std::nullopt;
    }

    // The point of the edge from `from` to `to` at the distance `atM` along `normal`, kept
    // CutValues::mGreenAxisM from its ends, or its middle when it is too short for that.
    [[nodiscard]] PointM OnAxisEdge(const PointM& from, const PointM& to, const Direction& normal,
                                    double atM) const {
        const double fromM = Along(from, normal);
        const double toM = Along(to, normal);
        const double lengthM = DistanceBetweenM(from, to);
        double share = fromM != toM ? (atM - fromM) / (toM - fromM) : 0.5;
        const double keepShare = lengthM > 0.0 ? mValues.mGreenAxisM / lengthM : 0.5;
        share = keepShare >= 0.5 ? 0.5 : std::clamp(share, keepShare, 1.0 - keepShare);
        return Between(from, to, share);
    }

    void Cut(CutPart part) {
        const Direction across = LeftOf(mLong);
        const Extent alongLong = ExtentAlong(part.mLand.mPoints, mLong);
        const Extent acrossLong = ExtentAlong(part.mLand.mPoints, across);
        const double lengthM = alongLong.mLargestM - alongLong.mLeastM;
        const double depthM = acrossLong.mLargestM - acrossLong.mLeastM;
        const std::size_t lengths = BlocksAlong(lengthM, mValues.mBlockLengthM, mValues.mStreetM);
        const std::size_t depths = BlocksAlong(depthM, mValues.mBlockDepthM, mValues.mStreetM);
        if (lengths < 2 && depths < 2) {
            mBlocks.push_back(part.mLand.mPoints);
            return;
        }
        const bool axis = mGreenAxis && part.mRound == 0 && lengths >= 2;
        const bool cutsLength =
            axis || (lengths > 1 && (depths < 2 || lengthM / mValues.mBlockLengthM >=
                                                       depthM / mValues.mBlockDepthM));
        const std::size_t blocks = cutsLength ? lengths : depths;
        const std::size_t otherBlocks = cutsLength ? depths : lengths;
        const Extent extent = cutsLength ? alongLong : acrossLong;
        const Direction normal = cutsLength ? mLong : across;
        const std::uint64_t number = part.mNumber;

        // Blocks is at least 2 here, so each side gets at least one, the green axis's too.
        std::size_t before = blocks / 2;
        if (blocks % 2 == 1 && PieceRandom(mKey, PieceRoll::CutOdd, number) >= 0.5) {
            before = (blocks + 1) / 2;
        }
        const double stepM = (extent.mLargestM - extent.mLeastM) / static_cast<double>(blocks);
        const double atRoll = PieceRandom(mKey, PieceRoll::CutAt, number);
        double offM = (atRoll - 0.5) * 2.0 * kCutOffShare * stepM;
        if (part.mRound >= 2 && blocks == 2 && otherBlocks < 2) {
            const double side = number % 2 == 0 ? 1.0 : -1.0;
            offM = side * (kTeeOffShare + (kTeeOffSpreadShare * atRoll)) * stepM;
        }
        const double atM = extent.mLeastM + (stepM * static_cast<double>(before)) + offM;

        const bool leaning = mValues.mAxisLeanPercent > 0.0;
        const double leanRoll = PieceRandom(mKey, PieceRoll::CutLean, number);
        double lean = (leanRoll - 0.5) * 2.0 * (leaning ? kCutLeanBesideAxis : kCutLean);
        if (axis) {
            const double side = PieceRandom(mKey, PieceRoll::CutSide, number) < 0.5 ? -1.0 : 1.0;
            lean = side * mValues.mAxisLeanPercent / 100.0 *
                   (1.0 + ((leanRoll - 0.5) * 2.0 * kAxisLeanSpreadShare));
        }
        const Direction leant = Turn(normal, lean);
        // Along this direction, the larger distances along the normal lie to the left.
        const Direction along = Opposite(LeftOf(leant));
        const double widthM = axis                                 ? mValues.mGreenAxisM
                              : part.mRound < mValues.mFirstRounds ? mValues.mFirstStreetsM
                                                                   : mValues.mStreetM;

        const PointM centroid = CentroidOf(part.mLand.mPoints);
        PointM placed = Moved(centroid, normal, atM - Along(centroid, normal));
        const std::optional<std::pair<PointM, PointM>> axisEdge =
            axis ? AxisEdgeOf(part.mRegion) : std::nullopt;
        if (axisEdge.has_value()) {
            placed = OnAxisEdge(axisEdge->first, axisEdge->second, normal, atM);
        }
        std::optional<std::size_t> older;
        double nearestM = kCutGoesOnShare * stepM;
        for (std::size_t i = 0; i < mPiece.mOlderStreets.size(); ++i) {
            const OlderStreetEnd& end = mPiece.mOlderStreets[i];
            const PointM point = ToMetres(end.mPoint);
            const double offOlderM = std::abs(Along(point, normal) - atM);
            if (!mOlderUsed[i] && std::abs(Dot(end.mArriving, normal)) < kGoesOnDot &&
                offOlderM < nearestM && OnPieceEdge(part.mRegion, point)) {
                nearestM = offOlderM;
                older = i;
            }
        }
        SketchLine line{.mThrough = placed, .mAlong = along};
        std::optional<std::pair<SketchRegion, SketchRegion>> parts;
        if (older.has_value()) {
            line.mThrough = ToMetres(mPiece.mOlderStreets[*older].mPoint);
            const bool crossesAxisEdge =
                !axisEdge.has_value() ||
                ((SideOf(line, axisEdge->first) > 0.0) != (SideOf(line, axisEdge->second) > 0.0));
            parts = crossesAxisEdge ? Parts(part.mLand, line, widthM) : std::nullopt;
            if (parts.has_value()) {
                mOlderUsed[*older] = true;
            } else {
                line.mThrough = placed;
            }
        }
        if (!parts.has_value()) {
            parts = Parts(part.mLand, line, widthM);
        }
        if (!parts.has_value() && axisEdge.has_value()) {
            // Near an end of its edge, the lean may lead the axis into the side there. A line
            // through the centroid has at least four ninths of convex land on either side.
            const Direction through = DirectionFrom(centroid, placed);
            line.mAlong = Dot(through, LeftOf(normal)) < 0.0 ? through : Opposite(through);
            parts = Parts(part.mLand, line, widthM);
        }
        const std::optional<std::size_t> street =
            parts.has_value() ? mSketch.AddStreet(part.mRegion, line, widthM) : std::nullopt;
        if (!street.has_value()) {
            mBlocks.push_back(part.mLand.mPoints);
            return;
        }
        if (axis) {
            mAxis = street;
        }
        const EdgeOwner owner{.mIsPieceEdge = false, .mIndex = *street};
        const SketchLine back{.mThrough = line.mThrough, .mAlong = Opposite(line.mAlong)};
        // The part with the smaller distances along the normal first.
        CutPart first{.mLand = std::move(parts->second),
                      .mRegion = KeepLeft(part.mRegion, back, 0.0, owner),
                      .mNumber = 2 * number,
                      .mRound = part.mRound + 1};
        CutPart second{.mLand = std::move(parts->first),
                       .mRegion = KeepLeft(part.mRegion, line, 0.0, owner),
                       .mNumber = (2 * number) + 1,
                       .mRound = part.mRound + 1};
        Cut(std::move(first));
        Cut(std::move(second));
    }

    const StreetPiece& mPiece;
    PieceSketch mSketch;
    Direction mLong;
    CutValues mValues;
    bool mGreenAxis;
    PieceKey mKey;
    std::optional<std::size_t> mAxisEdge;
    std::vector<bool> mOlderUsed;
    std::optional<std::size_t> mAxis;
    std::vector<std::vector<PointM>> mBlocks;
};

} // namespace

PieceStreets CutInTwo(const StreetPiece& piece, const Direction& longSide, const CutValues& values,
                      bool greenAxis, const PieceKey& key, std::optional<std::size_t> axisEdge) {
    return Cutter(piece, longSide, values, greenAxis, key, axisEdge).Run();
}

} // namespace CityGrammar::Detail
