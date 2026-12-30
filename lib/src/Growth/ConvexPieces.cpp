#include "Growth/ConvexPieces.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Growth/Directions.hpp"
#include "Growth/PieceStreets.hpp"
#include "Layout/Layout.hpp"

#include <algorithm>
#include <array>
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

// How far a cut has to run from its corner before it may end on an edge, in metres.
constexpr double kLeastCutM = 0.5;

// How near the end of a cut has to come to a point of the ring, in metres, to end there instead:
// for a cut at an inward corner, and for one across a convex part.
constexpr double kEndAtPointM = 1.0;
constexpr double kAcrossEndAtPointM = 0.5;

// How far beyond an edge without a street a cut runs past half its width, in metres, as the
// streets in a piece do (PieceSketch::AddStreet).
constexpr double kBeyondEdgeM = 1.0;

// The least cosine between a cut and the outward normal of an edge without a street for the cut
// to run straight on out of the land, instead of turning square to the edge: about 25 degrees.
constexpr double kStraightOutCosine = 0.9;

// How far `point` lies left of the line from `a` to `b`, in metres. Precondition: a != b.
double LeftOfLineM(const PointM& a, const PointM& b, const PointM& point) noexcept {
    const Direction along = DirectionFrom(a, b);
    return (along.mEast * (point.mNorthM - a.mNorthM)) - (along.mNorth * (point.mEastM - a.mEastM));
}

// Whether `along` points into the land at a corner reached along `in` and left along `out`, with
// the land on the left: into the wedge from `out` counter-clockwise to the opposite of `in`.
bool PointsInto(const Direction& along, const Direction& in, const Direction& out) noexcept {
    const Direction back = Opposite(in);
    if (Cross(in, out) > 0.0) {
        return Cross(out, along) > 0.0 && Cross(along, back) > 0.0;
    }
    if (Cross(in, out) < 0.0) {
        return !(Cross(back, along) >= 0.0 && Cross(along, out) >= 0.0);
    }
    return Cross(out, along) > 0.0;
}

// How good a corner of a part is that it leaves along `next` and reaches from the opposite of
// `previous`, the land counter-clockwise from `next` to `previous`: the sine of its angle below 90
// degrees, and 1 from there on. Only dot and cross products, no angle (ADR 0001).
double CornerQuality(const Direction& next, const Direction& previous) noexcept {
    const double sine = Cross(next, previous);
    if (sine > 0.0 && Dot(next, previous) > 0.0) {
        return sine;
    }
    return 1.0;
}

// How deep `part` is on average, in metres: `areaSquareM` divided by its length along its longest
// edge.
double MeanDepthM(const LandPart& part, double areaSquareM) {
    const Ring& ring = part.mRing;
    const std::size_t longest = LongestEdge(ring);
    const Direction along =
        DirectionFrom(ToMetres(ring[longest]), ToMetres(ring[(longest + 1) % ring.size()]));
    std::vector<PointM> points;
    points.reserve(ring.size());
    for (const GridPoint& point : ring) {
        points.push_back(ToMetres(point));
    }
    const Extent extent = ExtentAlong(points, along);
    const double lengthM = extent.mLargestM - extent.mLeastM;
    return lengthM > 0.0 ? areaSquareM / lengthM : 0.0;
}

// Whether the ring of `part` is a simple polygon, counter-clockwise.
bool IsSimplePart(const LandPart& part) {
    return part.mRing.size() >= 3 && !FindDefect(part.mRing).has_value() &&
           RingSquareM(part.mRing) > 0.0;
}

// `point` on edge `edge` of `ring`, or on the point at either end of it when it lies within
// `withinM` of that point.
RingPoint OnEdge(const Ring& ring, std::size_t edge, const GridPoint& point, double withinM) {
    const std::size_t next = (edge + 1) % ring.size();
    if (DistanceM(point, ring[edge]) < withinM) {
        return {.mEdge = edge, .mPoint = ring[edge]};
    }
    if (DistanceM(point, ring[next]) < withinM) {
        return {.mEdge = next, .mPoint = ring[next]};
    }
    return {.mEdge = edge, .mPoint = point};
}

} // namespace

double RingSquareM(std::span<const GridPoint> points) noexcept {
    if (points.size() < 3) {
        return 0.0;
    }
    // Taken from the first point, so that the products stay small.
    const PointM origin = ToMetres(points.front());
    double twiceSquareM = 0.0;
    for (std::size_t i = 1; i + 1 < points.size(); ++i) {
        const PointM a = ToMetres(points[i]);
        const PointM b = ToMetres(points[i + 1]);
        twiceSquareM += ((a.mEastM - origin.mEastM) * (b.mNorthM - origin.mNorthM)) -
                        ((a.mNorthM - origin.mNorthM) * (b.mEastM - origin.mEastM));
    }
    return twiceSquareM / 2.0;
}

std::optional<std::array<LandPart, 2>> SplitPart(const LandPart& part, const RingPoint& from,
                                                 const RingPoint& to, const PartOwner& owner) {
    const Ring& ring = part.mRing;
    const std::size_t count = ring.size();
    const auto normal = [&ring, count](RingPoint point) {
        if (point.mPoint == ring[(point.mEdge + 1) % count]) {
            point.mEdge = (point.mEdge + 1) % count;
        }
        return point;
    };
    const RingPoint start = normal(from);
    const RingPoint end = normal(to);
    if (start.mEdge == end.mEdge) {
        return std::nullopt;
    }
    const auto walk = [&](const RingPoint& a, const RingPoint& b) {
        LandPart walked;
        walked.mRing.push_back(a.mPoint);
        walked.mOwners.push_back(part.mOwners[a.mEdge]);
        const std::size_t steps = (b.mEdge + count - a.mEdge) % count;
        for (std::size_t step = 1; step <= steps; ++step) {
            const std::size_t k = (a.mEdge + step) % count;
            if (!(ring[k] == walked.mRing.back())) {
                walked.mRing.push_back(ring[k]);
                walked.mOwners.push_back(part.mOwners[k]);
            }
        }
        if (b.mPoint == walked.mRing.back()) {
            walked.mOwners.back() = owner;
        } else {
            walked.mRing.push_back(b.mPoint);
            walked.mOwners.push_back(owner);
        }
        if (walked.mRing.back() == walked.mRing.front()) {
            walked.mRing.pop_back();
            walked.mOwners.pop_back();
        }
        return walked;
    };
    std::array<LandPart, 2> parts = {walk(start, end), walk(end, start)};
    if (parts[0].mRing.size() < 3 || parts[1].mRing.size() < 3) {
        return std::nullopt;
    }
    return parts;
}

struct LandSketch::Candidate {
    RingPoint mTo = {};
    std::optional<OutEnd> mOutFrom = std::nullopt;
    std::optional<OutEnd> mOutTo = std::nullopt;
    // What the cut should avoid, in this order, then how good its sharpest corner is.
    bool mOnePart = true;
    bool mUnconnected = true;
    bool mSmallPart = true;
    bool mShallowPart = true;
    double mQuality = 0.0;

    [[nodiscard]] bool IsBetterThan(const Candidate& other) const noexcept {
        return std::tuple(!mOnePart, !mUnconnected, !mSmallPart, !mShallowPart, mQuality) >
               std::tuple(!other.mOnePart, !other.mUnconnected, !other.mSmallPart,
                          !other.mShallowPart, other.mQuality);
    }
};

LandSketch::LandSketch(const NewLand& land) : mLand(&land) {
    CITY_GRAMMAR_ASSERT(land.mRing.size() >= 3 && land.mEdges.size() == land.mRing.size(),
                        "new land needs a ring and a LandEdge for each edge");
}

LandPart LandSketch::Whole() const {
    LandPart whole{.mRing = mLand->mRing, .mOwners = {}};
    for (std::size_t edge = 0; edge < whole.mRing.size(); ++edge) {
        whole.mOwners.push_back({.mIsLandEdge = true, .mIndex = edge});
    }
    return whole;
}

std::vector<std::size_t> LandSketch::Corners(const LandPart& part) const {
    const Ring& ring = part.mRing;
    std::vector<std::size_t> kept(ring.size());
    for (std::size_t i = 0; i < ring.size(); ++i) {
        kept[i] = i;
    }
    while (kept.size() > 3) {
        std::optional<std::size_t> slightest;
        double slightestM = 0.0;
        for (std::size_t at = 0; at < kept.size(); ++at) {
            const GridPoint& before = ring[kept[(at + kept.size() - 1) % kept.size()]];
            const GridPoint& point = ring[kept[at]];
            const GridPoint& after = ring[kept[(at + 1) % kept.size()]];
            const int turn = Orientation(before, point, after);
            if (turn > 0 || before == after) {
                continue;
            }
            const double insideM =
                std::abs(LeftOfLineM(ToMetres(before), ToMetres(after), ToMetres(point)));
            if ((turn == 0 || insideM < kSlightCornerM) &&
                (!slightest.has_value() || insideM < slightestM)) {
                slightest = at;
                slightestM = insideM;
            }
        }
        if (!slightest.has_value()) {
            break;
        }
        kept.erase(kept.begin() + static_cast<std::ptrdiff_t>(*slightest));
    }
    return kept;
}

bool LandSketch::IsConvex(const LandPart& part) const {
    const std::vector<std::size_t> corners = Corners(part);
    const Ring& ring = part.mRing;
    for (std::size_t at = 0; at < corners.size(); ++at) {
        if (Orientation(ring[corners[(at + corners.size() - 1) % corners.size()]],
                        ring[corners[at]], ring[corners[(at + 1) % corners.size()]]) <= 0) {
            return false;
        }
    }
    return corners.size() >= 3;
}

ConvexParts LandSketch::MakeConvex(const LandPart& part, double widthM) {
    ConvexParts made;
    struct Todo {
        LandPart mPart;
        std::size_t mDepth = 0;
    };
    std::vector<Todo> todo = {{.mPart = part, .mDepth = 0}};
    while (!todo.empty()) {
        Todo next = std::move(todo.back());
        todo.pop_back();
        if (IsConvex(next.mPart)) {
            made.mConvex.push_back(std::move(next.mPart));
            continue;
        }
        std::optional<std::array<LandPart, 2>> parts;
        if (next.mDepth < kMostCutDepth) {
            parts = CutAtCorner(next.mPart, widthM);
        }
        if (!parts.has_value()) {
            made.mLeft.push_back(std::move(next.mPart));
            continue;
        }
        // The first part next, so that the parts come in the order of the cuts.
        todo.push_back({.mPart = std::move((*parts)[1]), .mDepth = next.mDepth + 1});
        todo.push_back({.mPart = std::move((*parts)[0]), .mDepth = next.mDepth + 1});
    }
    return made;
}

std::optional<std::array<LandPart, 2>> LandSketch::CutAtCorner(const LandPart& part,
                                                               double widthM) {
    const Ring& ring = part.mRing;
    const std::vector<std::size_t> corners = Corners(part);
    const std::size_t count = corners.size();
    // The inward corners, the sharpest first: the one that turns furthest clockwise.
    std::vector<std::pair<double, std::size_t>> inward;
    for (std::size_t at = 0; at < count; ++at) {
        const PointM before = ToMetres(ring[corners[(at + count - 1) % count]]);
        const PointM point = ToMetres(ring[corners[at]]);
        const PointM after = ToMetres(ring[corners[(at + 1) % count]]);
        if (Orientation(ring[corners[(at + count - 1) % count]], ring[corners[at]],
                        ring[corners[(at + 1) % count]]) < 0) {
            inward.emplace_back(
                TurnCounterClockwise(DirectionFrom(point, after), DirectionFrom(before, point)),
                at);
        }
    }
    std::ranges::stable_sort(inward,
                             [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& [turn, at] : inward) {
        const std::optional<Candidate> best = BestCut(part, corners, at, widthM);
        if (best.has_value() && !best->mOnePart) {
            return AddCut(part, {.mEdge = corners[at], .mPoint = ring[corners[at]]}, best->mTo,
                          best->mOutFrom, best->mOutTo, widthM);
        }
    }
    return std::nullopt;
}

std::optional<LandSketch::Candidate> LandSketch::BestCut(const LandPart& part,
                                                         std::span<const std::size_t> corners,
                                                         std::size_t at, double widthM) const {
    const Ring& ring = part.mRing;
    const std::size_t count = ring.size();
    const std::size_t index = corners[at];
    const PointM corner = ToMetres(ring[index]);
    const Direction in =
        DirectionFrom(ToMetres(ring[corners[(at + corners.size() - 1) % corners.size()]]), corner);
    const Direction out = DirectionFrom(corner, ToMetres(ring[corners[(at + 1) % corners.size()]]));
    const Direction realIn = DirectionFrom(ToMetres(ring[(index + count - 1) % count]), corner);
    const Direction realOut = DirectionFrom(corner, ToMetres(ring[(index + 1) % count]));

    // The directions to try: the middle between the two edges, each edge carried on, at a right
    // angle to each longer edge, and on from each older street that arrives near the corner.
    std::vector<std::pair<Direction, bool>> tries = {
        {Normalised(in.mEast - out.mEast, in.mNorth - out.mNorth), false},
        {in, false},
        {Opposite(out), false}};
    for (std::size_t k = 0; k < corners.size(); ++k) {
        const std::size_t next = (k + 1) % corners.size();
        if (k == at || next == at) {
            continue;
        }
        const PointM a = ToMetres(ring[corners[k]]);
        const PointM b = ToMetres(ring[corners[next]]);
        if (DistanceBetweenM(a, b) > kRightAngleEdgeM) {
            tries.emplace_back(Opposite(LeftOf(DirectionFrom(a, b))), false);
        }
    }
    for (const OlderStreetEnd& older : mLand->mOlderStreets) {
        if (DistanceBetweenM(ToMetres(older.mPoint), corner) < kOlderNearCornerM) {
            tries.emplace_back(older.mArriving, true);
        }
    }

    std::optional<Candidate> best;
    const PartOwner cutOwner{.mIsLandEdge = false, .mIndex = mCuts.size()};
    for (const auto& [along, goesOn] : tries) {
        if (!PointsInto(along, in, out) || !PointsInto(along, realIn, realOut)) {
            continue;
        }
        // The first edge the cut reaches, but the two at the corner.
        std::optional<std::size_t> hitEdge;
        double hitM = 0.0;
        for (std::size_t edge = 0; edge < count; ++edge) {
            if (edge == index || (edge + 1) % count == index) {
                continue;
            }
            const PointM a = ToMetres(ring[edge]);
            const PointM b = ToMetres(ring[(edge + 1) % count]);
            const double edgeEast = b.mEastM - a.mEastM;
            const double edgeNorth = b.mNorthM - a.mNorthM;
            const double across = (along.mEast * edgeNorth) - (along.mNorth * edgeEast);
            if (across == 0.0) {
                continue;
            }
            const double toEast = a.mEastM - corner.mEastM;
            const double toNorth = a.mNorthM - corner.mNorthM;
            const double atM = ((toEast * edgeNorth) - (toNorth * edgeEast)) / across;
            const double share = ((toEast * along.mNorth) - (toNorth * along.mEast)) / across;
            if (share >= 0.0 && share <= 1.0 && atM > kLeastCutM &&
                (!hitEdge.has_value() || atM < hitM)) {
                hitEdge = edge;
                hitM = atM;
            }
        }
        if (!hitEdge.has_value()) {
            continue;
        }
        const RingPoint to =
            OnEdge(ring, *hitEdge, ToGrid(Moved(corner, along, hitM)), kEndAtPointM);
        if (to.mPoint == ring[index]) {
            continue;
        }
        const std::optional<std::array<LandPart, 2>> parts =
            SplitPart(part, {.mEdge = index, .mPoint = ring[index]}, to, cutOwner);
        if (!parts.has_value() || !IsSimplePart((*parts)[0]) || !IsSimplePart((*parts)[1])) {
            continue;
        }
        const PointM end = ToMetres(to.mPoint);
        const Direction cut = DirectionFrom(corner, end);
        const double streetSquareM = DistanceBetweenM(corner, end) * widthM / 2.0;
        const std::size_t before = (index + count - 1) % count;
        const bool cornerWithoutStreet =
            HasNoStreet(part.mOwners[before]) && HasNoStreet(part.mOwners[index]);
        Candidate tried{
            .mTo = to, .mOutFrom = std::nullopt, .mOutTo = OutAt(part, to, cut, widthM)};
        if (cornerWithoutStreet) {
            // Out of the land between its two edges.
            tried.mOutFrom =
                OutEnd{.mPoint = ToGrid(
                           Moved(corner, Normalised(out.mEast - in.mEast, out.mNorth - in.mNorth),
                                 (widthM / 2.0) + kBeyondEdgeM)),
                       .mStraight = false};
        }
        double leastSquareM = 0.0;
        bool shallow = false;
        for (std::size_t which = 0; which < 2; ++which) {
            const double areaSquareM = RingSquareM((*parts)[which].mRing) - streetSquareM;
            leastSquareM = which == 0 ? areaSquareM : std::min(leastSquareM, areaSquareM);
            shallow = shallow || MeanDepthM((*parts)[which], areaSquareM) < kLeastPartDepthM;
        }
        tried.mOnePart = !(leastSquareM > 0.0);
        tried.mUnconnected = cornerWithoutStreet && tried.mOutTo.has_value();
        tried.mSmallPart = leastSquareM < kLeastPartSquareM;
        tried.mShallowPart = shallow;
        const std::size_t hit = *hitEdge;
        const Direction edge =
            DirectionFrom(ToMetres(ring[hit]), ToMetres(ring[(hit + 1) % count]));
        const double sharpest = std::min({CornerQuality(out, cut), CornerQuality(cut, Opposite(in)),
                                          CornerQuality(Opposite(cut), Opposite(edge)),
                                          CornerQuality(edge, Opposite(cut))});
        tried.mQuality = sharpest + (goesOn ? kGoesOnCounts : 0.0);
        if (!best.has_value() || tried.IsBetterThan(*best)) {
            best = tried;
        }
    }
    return best;
}

std::array<LandPart, 2> LandSketch::AddCut(const LandPart& part, const RingPoint& from,
                                           const RingPoint& to, std::optional<OutEnd> outFrom,
                                           std::optional<OutEnd> outTo, double widthM) {
    const PartOwner owner{.mIsLandEdge = false, .mIndex = mCuts.size()};
    std::optional<std::array<LandPart, 2>> parts = SplitPart(part, from, to, owner);
    CITY_GRAMMAR_ASSERT(parts.has_value(), "a cut divides its part");
    const std::size_t count = part.mRing.size();
    for (const RingPoint& end : {from, to}) {
        Hold(part.mOwners[end.mEdge], end.mPoint);
        if (end.mPoint == part.mRing[end.mEdge]) {
            Hold(part.mOwners[(end.mEdge + count - 1) % count], end.mPoint);
        } else if (end.mPoint == part.mRing[(end.mEdge + 1) % count]) {
            Hold(part.mOwners[(end.mEdge + 1) % count], end.mPoint);
        }
    }
    mCuts.push_back({.mFrom = from.mPoint,
                     .mTo = to.mPoint,
                     .mHalfWidthGu = MetresToGu(widthM / 2.0),
                     .mOutFrom = outFrom,
                     .mOutTo = outTo,
                     .mHeld = {}});
    return std::move(*parts);
}

std::optional<std::array<LandPart, 2>>
LandSketch::CutAcross(const LandPart& part, const SketchLine& line, double widthM) {
    const Ring& ring = part.mRing;
    const std::size_t count = ring.size();
    const auto side = [&line](const PointM& point) {
        return (line.mAlong.mEast * (point.mNorthM - line.mThrough.mNorthM)) -
               (line.mAlong.mNorth * (point.mEastM - line.mThrough.mEastM));
    };
    // Where the ring goes from the left of the line to the right, and back.
    std::optional<RingPoint> toRight;
    std::optional<RingPoint> toLeft;
    std::size_t crossings = 0;
    for (std::size_t edge = 0; edge < count; ++edge) {
        const PointM a = ToMetres(ring[edge]);
        const PointM b = ToMetres(ring[(edge + 1) % count]);
        const double sideA = side(a);
        const double sideB = side(b);
        if ((sideA > 0.0) == (sideB > 0.0)) {
            continue;
        }
        ++crossings;
        const double share = sideA / (sideA - sideB);
        const PointM crossing{.mEastM = a.mEastM + ((b.mEastM - a.mEastM) * share),
                              .mNorthM = a.mNorthM + ((b.mNorthM - a.mNorthM) * share)};
        const RingPoint point = OnEdge(ring, edge, ToGrid(crossing), kAcrossEndAtPointM);
        (sideA > 0.0 ? toRight : toLeft) = point;
    }
    if (crossings != 2 || !toRight.has_value() || !toLeft.has_value() ||
        toRight->mPoint == toLeft->mPoint) {
        return std::nullopt;
    }
    const PartOwner owner{.mIsLandEdge = false, .mIndex = mCuts.size()};
    const std::optional<std::array<LandPart, 2>> parts = SplitPart(part, *toLeft, *toRight, owner);
    if (!parts.has_value() || !IsSimplePart((*parts)[0]) || !IsSimplePart((*parts)[1])) {
        return std::nullopt;
    }
    const Direction along = DirectionFrom(ToMetres(toLeft->mPoint), ToMetres(toRight->mPoint));
    return AddCut(part, *toLeft, *toRight, OutAt(part, *toLeft, Opposite(along), widthM),
                  OutAt(part, *toRight, along, widthM), widthM);
}

bool LandSketch::HasNoStreet(const PartOwner& owner) const noexcept {
    return owner.mIsLandEdge && !mLand->mEdges[owner.mIndex].mHalfWidthGu.has_value();
}

std::optional<LandSketch::OutEnd> LandSketch::OutAt(const LandPart& part, const RingPoint& end,
                                                    const Direction& along, double widthM) const {
    const Ring& ring = part.mRing;
    const std::size_t count = ring.size();
    const std::size_t before = (end.mEdge + count - 1) % count;
    if (!HasNoStreet(part.mOwners[end.mEdge]) ||
        (end.mPoint == ring[end.mEdge] && !HasNoStreet(part.mOwners[before]))) {
        return std::nullopt;
    }
    const Direction outwards = Opposite(
        LeftOf(DirectionFrom(ToMetres(ring[end.mEdge]), ToMetres(ring[(end.mEdge + 1) % count]))));
    const double cosine = Dot(along, outwards);
    if (cosine >= kStraightOutCosine) {
        // Nearly square to the edge: straight on, until its flat end lies kBeyondEdgeM outside.
        const double sine = std::abs(Cross(along, outwards));
        return OutEnd{.mPoint = ToGrid(Moved(ToMetres(end.mPoint), along,
                                             (kBeyondEdgeM + (widthM / 2.0 * sine)) / cosine)),
                      .mStraight = true};
    }
    return OutEnd{.mPoint =
                      ToGrid(Moved(ToMetres(end.mPoint), outwards, (widthM / 2.0) + kBeyondEdgeM)),
                  .mStraight = false};
}

std::optional<std::int64_t> LandSketch::HalfWidthGuOf(const PartOwner& owner) const noexcept {
    if (owner.mIsLandEdge) {
        return mLand->mEdges[owner.mIndex].mHalfWidthGu;
    }
    return mCuts[owner.mIndex].mHalfWidthGu;
}

bool LandSketch::IsMainStreet(const PartOwner& owner) const noexcept {
    return owner.mIsLandEdge && mLand->mEdges[owner.mIndex].mIsMainStreet;
}

bool LandSketch::IsBorder(const PartOwner& owner) const noexcept {
    return owner.mIsLandEdge && mLand->mEdges[owner.mIndex].mIsBorder;
}

void LandSketch::Hold(const PartOwner& owner, const GridPoint& point) {
    if (owner.mIsLandEdge) {
        mEdgePoints.push_back({.mEdge = owner.mIndex, .mPoint = point});
        return;
    }
    Cut& cut = mCuts[owner.mIndex];
    if (!(point == cut.mFrom) && !(point == cut.mTo)) {
        cut.mHeld.push_back(point);
    }
}

std::vector<Street> LandSketch::Streets() const {
    std::vector<Street> streets;
    for (const Cut& cut : mCuts) {
        const PointM from = ToMetres(cut.mFrom);
        const Direction along = DirectionFrom(from, ToMetres(cut.mTo));
        std::vector<GridPoint> held = cut.mHeld;
        std::ranges::sort(held, [&](const GridPoint& a, const GridPoint& b) {
            const double atA = Along(ToMetres(a), along);
            const double atB = Along(ToMetres(b), along);
            return atA != atB ? atA < atB : a < b;
        });
        const auto repeated = std::ranges::unique(held);
        held.erase(repeated.begin(), repeated.end());
        // A street that runs straight on out of the land needs no point at the edge, which no
        // street holds: one there would put a corner of its land on the edge.
        Path line;
        if (cut.mOutFrom.has_value()) {
            line.push_back(cut.mOutFrom->mPoint);
        }
        if (!cut.mOutFrom.has_value() || !cut.mOutFrom->mStraight) {
            line.push_back(cut.mFrom);
        }
        line.insert(line.end(), held.begin(), held.end());
        if (!cut.mOutTo.has_value() || !cut.mOutTo->mStraight) {
            line.push_back(cut.mTo);
        }
        if (cut.mOutTo.has_value()) {
            line.push_back(cut.mOutTo->mPoint);
        }
        streets.push_back({.mCentreLine = std::move(line),
                           .mHalfWidthGu = cut.mHalfWidthGu,
                           .mIsMainStreet = false});
    }
    return streets;
}

std::vector<LandEdgePoint> LandSketch::EdgePoints() const {
    std::vector<LandEdgePoint> points = mEdgePoints;
    const Ring& ring = mLand->mRing;
    std::ranges::sort(points, [&ring](const LandEdgePoint& a, const LandEdgePoint& b) {
        if (a.mEdge != b.mEdge) {
            return a.mEdge < b.mEdge;
        }
        const std::uint64_t fromA = SquaredLength(ring[a.mEdge], a.mPoint);
        const std::uint64_t fromB = SquaredLength(ring[b.mEdge], b.mPoint);
        return fromA != fromB ? fromA < fromB : a.mPoint < b.mPoint;
    });
    const auto repeated = std::ranges::unique(points);
    points.erase(repeated.begin(), repeated.end());
    return points;
}

} // namespace CityGrammar::Detail
