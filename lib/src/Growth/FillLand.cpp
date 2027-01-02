#include "Growth/FillLand.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Hash.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/ConvexPieces.hpp"
#include "Growth/CutInTwo.hpp"
#include "Growth/Directions.hpp"
#include "Growth/GridStreets.hpp"
#include "Growth/LongSide.hpp"
#include "Growth/ParkAndAxis.hpp"
#include "Growth/PieceStreets.hpp"
#include "Growth/PlainRows.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// How much of a cut two parts have to share to be neighbours, in metres.
constexpr double kNeighboursM = 1.0;

// How many halvings find where a line across a piece leaves a share of its area on one side.
constexpr int kShareSteps = 50;

// A stretch of the real ring of a part, between two of its points, and who owns it.
struct SubEdge {
    GridPoint mFrom = {};
    GridPoint mTo = {};
    PartOwner mOwner = {};
};

// A convex part of the land as a piece for the street techniques, and how its edges lie on the
// real ring.
struct PartPiece {
    StreetPiece mPiece = {};
    // For each edge of the piece, the stretches of the real ring it stands for.
    std::vector<std::vector<SubEdge>> mSubEdgesOfEachEdge = {};
    std::vector<bool> mOnMainStreetOfEachEdge = {};
    std::vector<bool> mOnBorderOfEachEdge = {};
    // For each older street that arrives at the piece, its point in the piece and its real point.
    std::vector<std::pair<GridPoint, GridPoint>> mOlderPoints = {};
};

// The convex `part` as a piece: its corners, and for each edge the widest street of the stretches
// it stands for.
PartPiece PieceOfPart(const LandSketch& sketch, const LandPart& part) {
    const Ring& ring = part.mRing;
    const std::vector<std::size_t> corners = sketch.Corners(part);
    const std::size_t count = corners.size();
    PartPiece made;
    for (std::size_t at = 0; at < count; ++at) {
        const std::size_t from = corners[at];
        const std::size_t to = corners[(at + 1) % count];
        std::vector<SubEdge> subEdges;
        std::optional<std::int64_t> halfWidthGu;
        bool onMainStreet = false;
        bool onBorder = false;
        for (std::size_t k = from; k != to; k = (k + 1) % ring.size()) {
            const PartOwner& owner = part.mOwners[k];
            subEdges.push_back(
                {.mFrom = ring[k], .mTo = ring[(k + 1) % ring.size()], .mOwner = owner});
            const std::optional<std::int64_t> ownHalfWidthGu = sketch.HalfWidthGuOf(owner);
            if (ownHalfWidthGu.has_value() &&
                (!halfWidthGu.has_value() || *ownHalfWidthGu > *halfWidthGu)) {
                halfWidthGu = ownHalfWidthGu;
            }
            onMainStreet = onMainStreet || sketch.IsMainStreet(owner);
            onBorder = onBorder || sketch.IsBorder(owner);
        }
        made.mPiece.mRing.push_back(ring[from]);
        made.mPiece.mHalfWidthGuOfEachEdge.push_back(halfWidthGu);
        made.mSubEdgesOfEachEdge.push_back(std::move(subEdges));
        made.mOnMainStreetOfEachEdge.push_back(onMainStreet);
        made.mOnBorderOfEachEdge.push_back(onBorder);
    }
    for (const OlderStreetEnd& older : sketch.Land().mOlderStreets) {
        for (std::size_t edge = 0; edge < count; ++edge) {
            const std::vector<SubEdge>& subEdges = made.mSubEdgesOfEachEdge[edge];
            const bool arrives = std::ranges::any_of(subEdges, [&older](const SubEdge& subEdge) {
                return subEdge.mOwner.mIsLandEdge &&
                       PointNearerSegment(older.mPoint, subEdge.mFrom, subEdge.mTo, kRoundingGu);
            });
            if (!arrives) {
                continue;
            }
            GridPoint point = older.mPoint;
            if (subEdges.size() > 1) {
                // Onto the straight line that the piece has for slight corners.
                point = ToGrid(NearestOnSegment(ToMetres(older.mPoint),
                                                ToMetres(made.mPiece.mRing[edge]),
                                                ToMetres(made.mPiece.mRing[(edge + 1) % count])));
            }
            made.mPiece.mOlderStreets.push_back(
                {.mPoint = point, .mArriving = older.mArriving, .mWidthM = older.mWidthM});
            made.mOlderPoints.emplace_back(point, older.mPoint);
            break;
        }
    }
    return made;
}

// Whether the land of `piece` without its streets is too small, or shallower on average than
// `leastDepthM`, for streets.
bool IsTooSmall(const StreetPiece& piece, double leastDepthM) {
    const PieceSketch sketch(piece);
    const SketchRegion land = sketch.PieceLand();
    if (land.mPoints.size() < 3) {
        return true;
    }
    const double areaSquareM = AreaSquareM(land.mPoints);
    if (!(areaSquareM >= kLeastPieceSquareM)) {
        return true;
    }
    const Extent extent = ExtentAlong(land.mPoints, EdgeDirection(piece, LongestEdge(piece.mRing)));
    const double lengthM = extent.mLargestM - extent.mLeastM;
    return !(lengthM > 0.0) || !(areaSquareM / lengthM >= leastDepthM);
}

// The area of the convex `points` whose distance along `along` is at most `atM`.
double AreaUpTo(std::span<const PointM> points, const Direction& along, double atM) {
    SketchRegion region;
    for (const PointM& point : points) {
        region.mPoints.push_back(point);
        region.mOwners.push_back({});
    }
    const SketchLine line{.mThrough = Moved({}, along, atM), .mAlong = LeftOf(along)};
    const SketchRegion kept = KeepLeft(region, line, 0.0, {});
    return kept.mPoints.empty() ? 0.0 : AreaSquareM(kept.mPoints);
}

// The distance along `along` up to which the convex `points` hold `share` of their area.
double AtShare(std::span<const PointM> points, const Direction& along, double share) {
    const Extent extent = ExtentAlong(points, along);
    const double wantedSquareM = AreaSquareM(points) * share;
    double least = extent.mLeastM;
    double largest = extent.mLargestM;
    for (int step = 0; step < kShareSteps; ++step) {
        const double middle = (least + largest) / 2.0;
        if (AreaUpTo(points, along, middle) < wantedSquareM) {
            least = middle;
        } else {
            largest = middle;
        }
    }
    return (least + largest) / 2.0;
}

// Where a street of a piece that ends at `end` on edge `edge` of `piece`, coming from `inner`,
// ends on the real ring, which then holds that point.
GridPoint EndOnRing(LandSketch& sketch, const PartPiece& piece, std::size_t edge,
                    const GridPoint& inner, const GridPoint& end) {
    const std::vector<SubEdge>& subEdges = piece.mSubEdgesOfEachEdge[edge];
    for (const auto& [inPiece, real] : piece.mOlderPoints) {
        if (inPiece == end) {
            for (const SubEdge& subEdge : subEdges) {
                if (subEdge.mOwner.mIsLandEdge &&
                    PointNearerSegment(real, subEdge.mFrom, subEdge.mTo, kRoundingGu)) {
                    sketch.Hold(subEdge.mOwner, real);
                    return real;
                }
            }
        }
    }
    if (subEdges.size() == 1) {
        sketch.Hold(subEdges.front().mOwner, end);
        return end;
    }
    // Where the last stretch of the street crosses the real ring, nearest its end.
    const PointM from = ToMetres(inner);
    const PointM to = ToMetres(end);
    const double alongEast = to.mEastM - from.mEastM;
    const double alongNorth = to.mNorthM - from.mNorthM;
    std::optional<std::size_t> best;
    double bestOffM = 0.0;
    PointM bestPoint = {};
    for (std::size_t i = 0; i < subEdges.size(); ++i) {
        const PointM a = ToMetres(subEdges[i].mFrom);
        const PointM b = ToMetres(subEdges[i].mTo);
        const double edgeEast = b.mEastM - a.mEastM;
        const double edgeNorth = b.mNorthM - a.mNorthM;
        const double across = (alongEast * edgeNorth) - (alongNorth * edgeEast);
        if (across == 0.0) {
            continue;
        }
        const double toEast = a.mEastM - from.mEastM;
        const double toNorth = a.mNorthM - from.mNorthM;
        const double share = ((toEast * alongNorth) - (toNorth * alongEast)) / across;
        const double at = ((toEast * edgeNorth) - (toNorth * edgeEast)) / across;
        if (share < 0.0 || share > 1.0) {
            continue;
        }
        const double offM = std::abs(at - 1.0);
        if (!best.has_value() || offM < bestOffM) {
            best = i;
            bestOffM = offM;
            bestPoint = {.mEastM = from.mEastM + (alongEast * at),
                         .mNorthM = from.mNorthM + (alongNorth * at)};
        }
    }
    if (!best.has_value()) {
        // The nearest point of the real ring.
        double nearestM = 0.0;
        for (std::size_t i = 0; i < subEdges.size(); ++i) {
            const PointM onIt =
                NearestOnSegment(to, ToMetres(subEdges[i].mFrom), ToMetres(subEdges[i].mTo));
            const double distanceM = DistanceBetweenM(onIt, to);
            if (!best.has_value() || distanceM < nearestM) {
                best = i;
                nearestM = distanceM;
                bestPoint = onIt;
            }
        }
    }
    const SubEdge& subEdge = subEdges[best.value_or(0)];
    GridPoint point = ToGrid(bestPoint);
    // Within rounding of a point of the real ring, the street ends there, decided exactly.
    constexpr auto kRoundingSquareGu = static_cast<std::uint64_t>(kRoundingGu * kRoundingGu);
    if (SquaredLength(point, subEdge.mFrom) < kRoundingSquareGu) {
        point = subEdge.mFrom;
    } else if (SquaredLength(point, subEdge.mTo) < kRoundingSquareGu) {
        point = subEdge.mTo;
    }
    sketch.Hold(subEdge.mOwner, point);
    return point;
}

// The streets that `laidOut` gives in `piece`, each end on an edge moved onto the real ring there
// and held by its owner.
std::vector<Street> StreetsOnRing(LandSketch& sketch, const PartPiece& piece,
                                  const PieceStreets& laidOut) {
    const auto edgeOf = [&laidOut](const GridPoint& point) -> std::optional<std::size_t> {
        for (const EdgePoint& edgePoint : laidOut.mEdgePoints) {
            if (edgePoint.mPoint == point) {
                return edgePoint.mEdge;
            }
        }
        return std::nullopt;
    };
    std::vector<Street> streets = laidOut.mStreets;
    for (Street& street : streets) {
        Path& line = street.mCentreLine;
        const std::size_t count = line.size();
        // An end, or the point after a stretch that runs out of the piece.
        std::optional<std::size_t> first;
        std::optional<std::size_t> last;
        if (edgeOf(line[0]).has_value()) {
            first = 0;
        } else if (count > 2 && edgeOf(line[1]).has_value()) {
            first = 1;
        }
        if (edgeOf(line[count - 1]).has_value()) {
            last = count - 1;
        } else if (count > 2 && edgeOf(line[count - 2]).has_value()) {
            last = count - 2;
        }
        if (first.has_value() && last.has_value() && *first >= *last) {
            last.reset();
        }
        if (first.has_value()) {
            const std::size_t at = *first;
            line[at] =
                EndOnRing(sketch, piece, edgeOf(line[at]).value_or(0), line[at + 1], line[at]);
        }
        if (last.has_value()) {
            const std::size_t at = *last;
            line[at] =
                EndOnRing(sketch, piece, edgeOf(line[at]).value_or(0), line[at - 1], line[at]);
        }
        const auto repeated = std::ranges::unique(line);
        line.erase(repeated.begin(), repeated.end());
    }
    return streets;
}

// Whether parts `a` and `b` share more than kNeighboursM of a cut between them.
bool AreNeighbours(const LandPart& a, const LandPart& b) {
    for (std::size_t i = 0; i < a.mRing.size(); ++i) {
        const PartOwner& owner = a.mOwners[i];
        if (owner.mIsLandEdge) {
            continue;
        }
        const PointM fromA = ToMetres(a.mRing[i]);
        const PointM toA = ToMetres(a.mRing[(i + 1) % a.mRing.size()]);
        const Direction along = DirectionFrom(fromA, toA);
        const double startA = std::min(Along(fromA, along), Along(toA, along));
        const double endA = std::max(Along(fromA, along), Along(toA, along));
        for (std::size_t j = 0; j < b.mRing.size(); ++j) {
            if (!(b.mOwners[j] == owner)) {
                continue;
            }
            const double atFrom = Along(ToMetres(b.mRing[j]), along);
            const double atTo = Along(ToMetres(b.mRing[(j + 1) % b.mRing.size()]), along);
            if (std::min(endA, std::max(atFrom, atTo)) - std::max(startA, std::min(atFrom, atTo)) >
                kNeighboursM) {
                return true;
            }
        }
    }
    return false;
}

// Whether `parts` hang together, but for part `without`: whether each reaches each over
// neighbours.
bool HangTogether(std::span<const LandPart> parts, std::size_t without) {
    std::vector<std::size_t> reached;
    for (std::size_t i = 0; i < parts.size() && reached.empty(); ++i) {
        if (i != without) {
            reached.push_back(i);
        }
    }
    for (std::size_t at = 0; at < reached.size(); ++at) {
        for (std::size_t i = 0; i < parts.size(); ++i) {
            if (i != without && std::ranges::find(reached, i) == reached.end() &&
                AreNeighbours(parts[reached[at]], parts[i])) {
                reached.push_back(i);
            }
        }
    }
    return reached.size() + 1 >= parts.size();
}

// Takes the next part of the walk out of `todo`: of those that touch the parts that `shared`
// gives kind `kind`, else of those that touch any part it gives, else of all, one that leaves the
// rest of `todo` hanging together, if there is one, the first by `roundOf`.
template <typename RoundOf>
LandPart TakeNext(std::vector<LandPart>& todo,
                  std::span<const std::pair<LandPart, std::size_t>> shared, std::size_t kind,
                  const RoundOf& roundOf) {
    std::vector<std::size_t> touchingKind;
    std::vector<std::size_t> touchingAny;
    for (std::size_t i = 0; i < todo.size(); ++i) {
        bool kindTouches = false;
        bool anyTouches = false;
        for (const auto& [given, givenKind] : shared) {
            if (AreNeighbours(given, todo[i])) {
                anyTouches = true;
                kindTouches = kindTouches || givenKind == kind;
            }
        }
        if (kindTouches) {
            touchingKind.push_back(i);
        }
        if (anyTouches) {
            touchingAny.push_back(i);
        }
    }
    std::vector<std::size_t> candidates = !touchingKind.empty()  ? touchingKind
                                          : !touchingAny.empty() ? touchingAny
                                                                 : std::vector<std::size_t>{};
    if (candidates.empty()) {
        for (std::size_t i = 0; i < todo.size(); ++i) {
            candidates.push_back(i);
        }
    }
    std::vector<std::size_t> keeping;
    for (const std::size_t i : candidates) {
        if (HangTogether(todo, i)) {
            keeping.push_back(i);
        }
    }
    if (!keeping.empty()) {
        candidates = std::move(keeping);
    }
    std::size_t best = candidates.front();
    double bestRound = roundOf(todo[best]);
    for (const std::size_t i : candidates) {
        const double round = roundOf(todo[i]);
        if (round < bestRound) {
            best = i;
            bestRound = round;
        }
    }
    LandPart taken = std::move(todo[best]);
    todo.erase(todo.begin() + static_cast<std::ptrdiff_t>(best));
    return taken;
}

// The longest edge of `ring` for which `counts` holds, the first of them when two are as long, or
// none when it holds for none.
template <typename Counts>
std::optional<std::size_t> LongestEdgeWhere(const Ring& ring, const Counts& counts) {
    std::optional<std::size_t> longest;
    std::uint64_t longestGu = 0;
    for (std::size_t edge = 0; edge < ring.size(); ++edge) {
        if (!counts(edge)) {
            continue;
        }
        const std::uint64_t squaredGu = SquaredLength(ring[edge], ring[(edge + 1) % ring.size()]);
        if (!longest.has_value() || squaredGu > longestGu) {
            longest = edge;
            longestGu = squaredGu;
        }
    }
    return longest;
}

// `bools` side by side, which std::vector<bool> doesn't keep, so that a span can hold them.
std::unique_ptr<bool[]> SideBySide(const std::vector<bool>& bools) {
    std::unique_ptr<bool[]> made = std::make_unique<bool[]>(bools.size());
    for (std::size_t i = 0; i < bools.size(); ++i) {
        made[i] = bools[i];
    }
    return made;
}

// The streets of `technique` in `piece`, along the edge that BestLongSide picks, or, for
// `plain_rows`, PlainRowsEdge.
PieceStreets FillPiece(const PartPiece& piece, const PieceTechnique& technique,
                       const PieceKey& key) {
    const StreetPiece& streetPiece = piece.mPiece;
    const Ring& ring = streetPiece.mRing;
    const std::size_t count = ring.size();
    const std::unique_ptr<bool[]> onMainStreet = SideBySide(piece.mOnMainStreetOfEachEdge);
    if (const auto* plain = std::get_if<PlainRowsValues>(&technique)) {
        const std::unique_ptr<bool[]> onBorder = SideBySide(piece.mOnBorderOfEachEdge);
        const std::size_t edge =
            PlainRowsEdge(streetPiece, std::span<const bool>(onBorder.get(), count),
                          std::span<const bool>(onMainStreet.get(), count));
        return PlainRows(streetPiece, EdgeDirection(streetPiece, edge), *plain, key);
    }
    const std::size_t firstEdge = LongestEdgeWhere(ring, [&](std::size_t edge) {
                                      return piece.mOnMainStreetOfEachEdge[edge];
                                  }).value_or(LongestEdgeWhere(ring, [&](std::size_t edge) {
                                                  return piece.mOnBorderOfEachEdge[edge];
                                              }).value_or(LongestEdge(ring)));
    const auto layOut = [&](const Direction& along) {
        if (const auto* grid = std::get_if<GridValues>(&technique)) {
            return GridStreets(streetPiece, along, *grid, key);
        }
        const auto* cut = std::get_if<CutValues>(&technique);
        CITY_GRAMMAR_ASSERT(cut != nullptr, "a piece technique is a grid or a cut in two");
        return cut != nullptr ? CutInTwo(streetPiece, along, *cut, false, key) : PieceStreets{};
    };
    const std::size_t best = BestLongSide(streetPiece, firstEdge,
                                          std::span<const bool>(onMainStreet.get(), count), layOut);
    return layOut(EdgeDirection(streetPiece, best));
}

} // namespace

double StreetWidthM(const PieceTechnique& technique) noexcept {
    if (const auto* grid = std::get_if<GridValues>(&technique)) {
        return grid->mSideStreetM;
    }
    if (const auto* plain = std::get_if<PlainRowsValues>(&technique)) {
        return plain->mStreetM;
    }
    const auto* cut = std::get_if<CutValues>(&technique);
    return cut != nullptr ? cut->mStreetM : 0.0;
}

std::size_t PlainRowsEdge(const StreetPiece& piece, std::span<const bool> onBorder,
                          std::span<const bool> onMainStreet) {
    const Ring& ring = piece.mRing;
    const std::size_t count = ring.size();
    CITY_GRAMMAR_ASSERT(onBorder.size() == count && onMainStreet.size() == count,
                        "each edge says whether it is on the border and on a Main Street");
    const std::vector<PointM> points = InMetres(ring);
    bool isThin = false;
    for (std::size_t edge = 0; edge < count && !isThin; ++edge) {
        const Extent across = ExtentAlong(points, LeftOf(EdgeDirection(piece, edge)));
        isThin = across.mLargestM - across.mLeastM < kThinPlainPieceM;
    }
    if (isThin) {
        return LongestEdge(ring);
    }
    for (const std::optional<std::size_t> edge :
         {LongestEdgeWhere(ring, [&](std::size_t e) { return onBorder[e]; }),
          LongestEdgeWhere(ring, [&](std::size_t e) { return onMainStreet[e]; }),
          LongestEdgeWhere(
              ring, [&](std::size_t e) { return piece.mHalfWidthGuOfEachEdge[e].has_value(); })}) {
        if (edge.has_value()) {
            return *edge;
        }
    }
    return LongestEdge(ring);
}

SharedLand::SharedLand(const NewLand& land, std::span<const LandKind> kinds, const LandKey& key,
                       const PieceLimits& pieceLimits)
    : mSketch(land), mKinds(kinds.begin(), kinds.end()), mKey(key) {
    CITY_GRAMMAR_ASSERT(!kinds.empty(), "new land needs a District Kind");
    LandSketch& sketch = mSketch;
    FilledLand& filled = mFilled;
    const double cornerCutM = StreetWidthM(kinds.front().mTechnique);

    // The pieces of a part: convex, not too small and not too long.
    const auto settle = [&](const LandPart& start) {
        std::vector<LandPart> pieces;
        std::vector<LandPart> todo = {start};
        while (!todo.empty()) {
            const LandPart next = std::move(todo.back());
            todo.pop_back();
            ConvexParts parts = sketch.MakeConvex(next, cornerCutM);
            for (const LandPart& left : parts.mLeft) {
                filled.mGreen.push_back(left.mRing);
            }
            std::vector<LandPart> halves;
            for (LandPart& part : parts.mConvex) {
                const PartPiece piece = PieceOfPart(sketch, part);
                if (IsTooSmall(piece.mPiece, pieceLimits.mLeastDepthM)) {
                    filled.mGreen.push_back(piece.mPiece.mRing);
                    continue;
                }
                const std::vector<PointM> points = InMetres(piece.mPiece.mRing);
                const Direction along =
                    EdgeDirection(piece.mPiece, LongestEdge(piece.mPiece.mRing));
                const Extent lengthwise = ExtentAlong(points, along);
                const Extent across = ExtentAlong(points, LeftOf(along));
                const double lengthM = lengthwise.mLargestM - lengthwise.mLeastM;
                const double widthM = across.mLargestM - across.mLeastM;
                if (std::max(lengthM, widthM) > pieceLimits.mLongestM) {
                    const Direction normal = lengthM >= widthM ? along : LeftOf(along);
                    const SketchLine line{.mThrough =
                                              Moved({}, normal, AtShare(points, normal, 0.5)),
                                          .mAlong = LeftOf(normal)};
                    std::optional<std::array<LandPart, 2>> cut =
                        sketch.CutAcross(part, line, pieceLimits.mCutM);
                    if (cut.has_value()) {
                        halves.push_back(std::move((*cut)[0]));
                        halves.push_back(std::move((*cut)[1]));
                        continue;
                    }
                }
                pieces.push_back(std::move(part));
            }
            for (auto half = halves.rbegin(); half != halves.rend(); ++half) {
                todo.push_back(std::move(*half));
            }
        }
        return pieces;
    };
    const std::vector<LandPart> pieces = settle(sketch.Whole());

    // Round the Centre: from the widest gap between the directions of the pieces, one way or the
    // other by the seed.
    const PointM centre = ToMetres(key.mCentre);
    const auto directionOf = [&](const LandPart& part) {
        return DirectionFrom(centre, CentroidOf(InMetres(PieceOfPart(sketch, part).mPiece.mRing)));
    };
    const bool counterClockwise =
        ToUnitDouble(Hash(key.mSeed, StreamId::LandShares, key.mPhase, key.mFirstPiece)) < 0.5;
    // The direction in the middle of the widest gap between the directions of the pieces.
    std::vector<Direction> directions;
    for (const LandPart& part : pieces) {
        directions.push_back(directionOf(part));
    }
    std::ranges::sort(directions, [](const Direction& a, const Direction& b) {
        return TurnCounterClockwise({}, a) < TurnCounterClockwise({}, b);
    });
    Direction start = {};
    double widestTurn = 0.0;
    for (std::size_t i = 0; i < directions.size(); ++i) {
        const Direction& from = directions[i];
        const Direction& to = directions[(i + 1) % directions.size()];
        const double turn = directions.size() == 1 ? 4.0 : TurnCounterClockwise(from, to);
        if (i == 0 || turn > widestTurn) {
            widestTurn = turn;
            const Direction sum = Normalised(from.mEast + to.mEast, from.mNorth + to.mNorth);
            // Past a half turn, or at one, the sum points away from the gap.
            start = Cross(from, to) > 0.0                          ? sum
                    : Cross(from, to) < 0.0 || Dot(from, to) > 0.0 ? Opposite(sum)
                                                                   : LeftOf(from);
        }
    }
    // How far round the Centre a part lies from there, the way the walk goes.
    const auto roundOf = [&](const LandPart& part) {
        const Direction direction = directionOf(part);
        return counterClockwise ? TurnCounterClockwise(start, direction)
                                : TurnCounterClockwise(direction, start);
    };
    std::vector<LandPart> todo = pieces;
    double totalSquareM = 0.0;
    for (const LandPart& part : todo) {
        totalSquareM +=
            TwiceAreaToSquareMetres(TwiceSignedArea(PieceOfPart(sketch, part).mPiece.mRing));
    }
    double shareCutM = 0.0;
    for (const LandKind& kind : kinds) {
        shareCutM = std::max(shareCutM, StreetWidthM(kind.mTechnique) + kShareCutWiderM);
    }
    std::vector<std::pair<LandPart, std::size_t>> shared;
    std::size_t kind = 0;
    double needSquareM = kinds.front().mShare * totalSquareM;
    const std::size_t lastKind = kinds.size() - 1;
    // The piece the next kind starts with, when what was left of a share wasn't worth a cut.
    std::optional<LandPart> carried;
    while (!todo.empty() || carried.has_value()) {
        LandPart part =
            carried.has_value() ? std::move(*carried) : TakeNext(todo, shared, kind, roundOf);
        carried.reset();
        const Ring pieceRing = PieceOfPart(sketch, part).mPiece.mRing;
        const std::vector<PointM> points = InMetres(pieceRing);
        const double areaSquareM = TwiceAreaToSquareMetres(TwiceSignedArea(pieceRing));
        const auto giveWhole = [&] {
            shared.emplace_back(std::move(part), kind);
            needSquareM -= areaSquareM;
            if (needSquareM < kLeastShareRestSquareM && kind < lastKind) {
                ++kind;
                needSquareM += kinds[kind].mShare * totalSquareM;
            }
        };
        if (kind == lastKind || areaSquareM <= needSquareM + kLeastShareRestSquareM) {
            giveWhole();
            continue;
        }
        if (needSquareM > kLeastShareRestSquareM) {
            // A street away from the Centre, which leaves the share on the side the walk comes
            // from; where that leaves a part too small for streets, as in a piece much deeper than
            // wide, one across, which leaves it on the side of the Centre. Each is tried on a copy
            // of the sketch.
            const Direction away = DirectionFrom(centre, CentroidOf(points));
            const std::array<Direction, 2> normals = {
                counterClockwise ? LeftOf(away) : Opposite(LeftOf(away)), away};
            bool done = false;
            for (const Direction& normal : normals) {
                const SketchLine line{
                    .mThrough =
                        Moved({}, normal, AtShare(points, normal, needSquareM / areaSquareM)),
                    .mAlong = LeftOf(normal)};
                LandSketch tried = sketch;
                std::optional<std::array<LandPart, 2>> cut = tried.CutAcross(part, line, shareCutM);
                const auto tooSmall = [&tried, &pieceLimits](const LandPart& half) {
                    return tried.IsConvex(half) &&
                           IsTooSmall(PieceOfPart(tried, half).mPiece, pieceLimits.mLeastDepthM);
                };
                if (!cut.has_value()) {
                    continue;
                }
                if (tooSmall((*cut)[0]) || tooSmall((*cut)[1])) {
                    continue;
                }
                sketch = std::move(tried);
                for (LandPart& piece : settle((*cut)[0])) {
                    shared.emplace_back(std::move(piece), kind);
                }
                for (LandPart& piece : settle((*cut)[1])) {
                    todo.push_back(std::move(piece));
                }
                ++kind;
                needSquareM = kinds[kind].mShare * totalSquareM;
                done = true;
                break;
            }
            if (done) {
                continue;
            }
            // Whole to the kind whose part would have been the larger.
            if (needSquareM >= areaSquareM - needSquareM) {
                giveWhole();
                continue;
            }
        }
        ++kind;
        needSquareM += kinds[kind].mShare * totalSquareM;
        carried = std::move(part);
    }
    mShared = std::move(shared);
}

DistrictPiece SharedLand::DistrictPieceOf(std::size_t piece) const {
    CITY_GRAMMAR_ASSERT(piece < mShared.size(), "the piece exists");
    const PartPiece made = PieceOfPart(mSketch, mShared[piece].first);
    DistrictPiece district{
        .mPiece = made.mPiece,
        .mBeyondEachEdge = {},
        .mKey = {.mSeed = mKey.mSeed, .mPhase = mKey.mPhase, .mPiece = mKey.mFirstPiece + piece}};
    for (std::size_t edge = 0; edge < made.mSubEdgesOfEachEdge.size(); ++edge) {
        const bool outer =
            std::ranges::all_of(made.mSubEdgesOfEachEdge[edge], [this](const SubEdge& subEdge) {
                return subEdge.mOwner.mIsLandEdge &&
                       !mSketch.HalfWidthGuOf(subEdge.mOwner).has_value();
            });
        district.mBeyondEachEdge.push_back(
            made.mOnMainStreetOfEachEdge[edge] ? BeyondEdge::MainStreet
            : made.mOnBorderOfEachEdge[edge]   ? BeyondEdge::OlderDistrict
            : outer                            ? BeyondEdge::OuterEdge
                                               : BeyondEdge::Other);
    }
    return district;
}

FilledLand SharedLand::Fill(const std::optional<PieceFill>& laidOutPiece) {
    LandSketch& sketch = mSketch;
    const std::vector<std::pair<LandPart, std::size_t>>& shared = mShared;
    const std::span<const LandKind> kinds = mKinds;
    const LandKey& key = mKey;
    FilledLand filled = std::move(mFilled);
    mFilled = {};

    // Each piece by itself, so that the values of one District Kind move no street of another.
    std::vector<Street> pieceStreets;
    for (std::size_t i = 0; i < shared.size(); ++i) {
        const PartPiece piece = PieceOfPart(sketch, shared[i].first);
        const std::size_t number = key.mFirstPiece + i;
        const bool given = laidOutPiece.has_value() && laidOutPiece->mPiece == i;
        const PieceStreets laidOut =
            given ? laidOutPiece->mStreets
                  : FillPiece(piece, kinds[shared[i].second].mTechnique,
                              {.mSeed = key.mSeed, .mPhase = key.mPhase, .mPiece = number});
        const std::size_t firstStreet = pieceStreets.size();
        for (Street& street : StreetsOnRing(sketch, piece, laidOut)) {
            pieceStreets.push_back(std::move(street));
        }
        filled.mPieces.push_back({.mRing = piece.mPiece.mRing,
                                  .mKind = shared[i].second,
                                  .mNumber = number,
                                  .mFirstStreet = firstStreet,
                                  .mStreetCount = pieceStreets.size() - firstStreet});
    }
    filled.mStreets = sketch.Streets();
    filled.mLandCuts = filled.mStreets.size();
    for (FilledPiece& piece : filled.mPieces) {
        piece.mFirstStreet += filled.mLandCuts;
    }
    filled.mStreets.insert(filled.mStreets.end(), pieceStreets.begin(), pieceStreets.end());
    filled.mEdgePoints = sketch.EdgePoints();
    return filled;
}

FilledLand FillLand(const NewLand& land, std::span<const LandKind> kinds, const LandKey& key,
                    const PieceLimits& pieceLimits) {
    SharedLand shared(land, kinds, key, pieceLimits);
    return shared.Fill(std::nullopt);
}

} // namespace CityGrammar::Detail
