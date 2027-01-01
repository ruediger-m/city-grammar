#include "Growth/RoadThroughCentre.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/CentreForms.hpp"
#include "Growth/ConvexPieces.hpp"
#include "Growth/Directions.hpp"
#include "Growth/MainStreets.hpp"
#include "Growth/PhaseOutline.hpp"
#include "Layout/Layout.hpp"

#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <optional>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The first Phase, whose Centre this is.
constexpr std::size_t kFirstPhase = 0;

Unexpected Mistake(std::string message) {
    return Unexpected(Error{.mCode = ErrorCode::OutOfRange, .mMessage = std::move(message)});
}

// Twice the signed area of the ring through `points`, in square metres.
double TwiceSquareM(const std::vector<PointM>& points) {
    double twice = 0.0;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const PointM& a = points[i];
        const PointM& b = points[(i + 1) % points.size()];
        twice += (a.mEastM * b.mNorthM) - (b.mEastM * a.mNorthM);
    }
    return twice;
}

// Whether `point` lies left of the line from `from` to `to`, strictly.
bool IsLeftOf(const PointM& from, const PointM& to, const PointM& point) {
    return ((to.mEastM - from.mEastM) * (point.mNorthM - from.mNorthM)) -
               ((to.mNorthM - from.mNorthM) * (point.mEastM - from.mEastM)) >
           0.0;
}

// `points`, counter-clockwise round a point inside them, without those that lie on or inside the
// line through their neighbours, the first such first, until none does: their convex hull.
std::vector<PointM> WithoutDents(std::vector<PointM> points) {
    bool left = true;
    while (left && points.size() > 3) {
        left = false;
        for (std::size_t i = 0; i < points.size(); ++i) {
            const PointM& before = points[(i + points.size() - 1) % points.size()];
            const PointM& after = points[(i + 1) % points.size()];
            if (!IsLeftOf(before, points[i], after)) {
                points.erase(points.begin() + static_cast<std::ptrdiff_t>(i));
                left = true;
                break;
            }
        }
    }
    return points;
}

// Where the arm from `centre` to `far` crosses `ring`, which holds `centre` inside: the edge it
// crosses, and the point, rounded to the grid.
struct Tip {
    std::size_t mEdge = 0;
    GridPoint mPoint = {};
};

std::optional<Tip> TipOf(const Ring& ring, const GridPoint& centre, const GridPoint& far) {
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const SegmentIntersection meets =
            IntersectSegments(centre, far, ring[i], ring[(i + 1) % ring.size()]);
        if (meets.mContact == SegmentContact::Crossing ||
            meets.mContact == SegmentContact::Touching) {
            return Tip{.mEdge = i, .mPoint = meets.mPoint};
        }
    }
    return std::nullopt;
}

// `ring` with the points of `tips` put in on their edges, where they aren't corners already, and
// the index of each in the ring that comes out.
std::pair<Ring, std::array<std::size_t, 2>> WithTips(const Ring& ring,
                                                     const std::array<Tip, 2>& tips) {
    Ring with;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        with.push_back(ring[i]);
        const GridPoint& next = ring[(i + 1) % ring.size()];
        std::vector<GridPoint> onEdge;
        for (const Tip& tip : tips) {
            if (tip.mEdge == i && tip.mPoint != ring[i] && tip.mPoint != next) {
                onEdge.push_back(tip.mPoint);
            }
        }
        // Two tips on one edge: the nearer its start first.
        std::ranges::sort(onEdge, [&](const GridPoint& a, const GridPoint& b) {
            return SquaredLength(ring[i], a) < SquaredLength(ring[i], b);
        });
        with.insert(with.end(), onEdge.begin(), onEdge.end());
    }
    std::array<std::size_t, 2> at = {};
    for (std::size_t t = 0; t < 2; ++t) {
        at[t] = static_cast<std::size_t>(std::ranges::find(with, tips[t].mPoint) - with.begin());
    }
    return {std::move(with), at};
}

// The land of one side: from the Centre out to the tip at `from` in `outline`, round the outline
// counter-clockwise to the tip at `to`, and back to the Centre.
NewLand SideOf(const Ring& outline, std::size_t from, std::size_t to, const GridPoint& centre,
               std::int64_t halfWidthGu) {
    NewLand land;
    land.mRing.push_back(centre);
    land.mEdges.push_back({.mHalfWidthGu = halfWidthGu, .mIsMainStreet = true});
    for (std::size_t i = from; i != to; i = (i + 1) % outline.size()) {
        land.mRing.push_back(outline[i]);
        land.mEdges.push_back({});
    }
    land.mRing.push_back(outline[to]);
    land.mEdges.push_back({.mHalfWidthGu = halfWidthGu, .mIsMainStreet = true});
    return land;
}

} // namespace

RoadSketch SketchRoad(std::uint64_t seed) {
    const Direction first =
        PickDirection(RollOf(seed, kFirstPhase, GrowthRoll::RoadDirection), kDirectionsRoundCircle);
    // tan 15 degrees.
    const double mostBend = 2.0 - std::sqrt(3.0);
    const double bend = (2.0 * RollOf(seed, kFirstPhase, GrowthRoll::RoadBend)) - 1.0;
    const Direction second = Turn(Opposite(first), bend * mostBend);
    RoadSketch sketch;
    sketch.mAlong = Normalised(first.mEast - second.mEast, first.mNorth - second.mNorth);
    const Direction across = LeftOf(sketch.mAlong);
    const Direction east{};
    sketch.mArms = TurnCounterClockwise(east, first) <= TurnCounterClockwise(east, second)
                       ? std::array<Direction, 2>{first, second}
                       : std::array<Direction, 2>{second, first};
    std::vector<PointM> points;
    for (std::size_t k = 0; k < kRoadOutlinePoints; ++k) {
        const Direction onCircle = DirectionRoundCircle((2 * k) + 1);
        const double moved =
            1.0 + (kEdgeMoves * ((2.0 * RollOf(seed, kFirstPhase, GrowthRoll::RoadEdge, k)) - 1.0));
        const double alongM = kRoadOutlineLong * onCircle.mEast * moved;
        const double acrossM = onCircle.mNorth * moved;
        points.push_back({.mEastM = (alongM * sketch.mAlong.mEast) + (acrossM * across.mEast),
                          .mNorthM = (alongM * sketch.mAlong.mNorth) + (acrossM * across.mNorth)});
    }
    points = WithoutDents(std::move(points));
    const double scale = 1.0 / std::sqrt(TwiceSquareM(points) / 2.0);
    for (PointM& point : points) {
        point = {.mEastM = point.mEastM * scale, .mNorthM = point.mNorthM * scale};
    }
    sketch.mUnitOutline = std::move(points);
    return sketch;
}

LaterMainStreets RoadMainStreets(const RoadSketch& road, const GridPoint& centre, double widthM) {
    LaterMainStreets streets{.mCentre = centre, .mWidthM = widthM};
    const PointM middle = ToMetres(centre);
    for (const Direction& arm : road.mArms) {
        streets.mStreets.push_back({.mStart = MainStreetStart::NewRoad,
                                    .mWay = {centre, ToGrid(Moved(middle, arm, kRoadWayM))},
                                    .mAtReach = arm});
    }
    return streets;
}

Result<PhaseOutline> OutlineAlongRoad(const RoadSketch& road, const LaterMainStreets& mainStreets,
                                      const OutlineRequest& request) noexcept {
    CITY_GRAMMAR_ASSERT(request.mLandSquareM > 0.0, "the Phase asks for land");
    CITY_GRAMMAR_ASSERT(mainStreets.mStreets.size() == 2, "the road has two arms");
    const double scale = std::sqrt(request.mLandSquareM);
    double furthestM = 0.0;
    for (const PointM& point : road.mUnitOutline) {
        furthestM = std::max(
            furthestM,
            std::sqrt((point.mEastM * point.mEastM) + (point.mNorthM * point.mNorthM)) * scale);
    }
    if (!(furthestM + kFieldRoadM < kRoadWayM)) {
        return Mistake("The land that the first Phase asks for reaches too far along its road");
    }
    const GridPoint& centre = mainStreets.mCentre;
    const PointM middle = ToMetres(centre);
    Ring ring;
    for (const PointM& point : road.mUnitOutline) {
        const GridPoint corner = ToGrid({.mEastM = middle.mEastM + (point.mEastM * scale),
                                         .mNorthM = middle.mNorthM + (point.mNorthM * scale)});
        if (ring.empty() || corner != ring.back()) {
            ring.push_back(corner);
        }
    }
    std::array<Tip, 2> tips = {};
    for (std::size_t arm = 0; arm < 2; ++arm) {
        const std::optional<Tip> tip = TipOf(ring, centre, mainStreets.mStreets[arm].mWay.back());
        if (!tip.has_value()) {
            // The Centre lies inside the outline, and the way reaches beyond it.
            return Mistake("The road of the first Phase doesn't leave its outline");
        }
        tips[arm] = *tip;
    }
    const auto [outline, at] = WithTips(ring, tips);
    const std::int64_t halfWidthGu = MetresToGu(mainStreets.mWidthM / 2.0);
    PhaseOutline phase{.mSides = {0, 1}, .mIsFullRing = true};
    for (std::size_t side = 0; side < 2; ++side) {
        NewLand land = SideOf(outline, at[side], at[1 - side], centre, halfWidthGu);
        const double squareM = TwiceAreaToSquareMetres(TwiceSignedArea(land.mRing));
        phase.mLands.push_back({.mSide = side, .mLand = std::move(land), .mSquareM = squareM});
        phase.mLandSquareM += squareM;
    }
    for (std::size_t arm = 0; arm < 2; ++arm) {
        phase.mStreets.push_back({.mCentreLine = {centre, outline[at[arm]]},
                                  .mHalfWidthGu = halfWidthGu,
                                  .mIsMainStreet = true});
        phase.mStreetOf.emplace_back(arm);
    }
    Rings rings{outline};
    MakeCanonical(rings);
    phase.mOutline = {std::move(rings)};
    phase.mReachM = std::sqrt(phase.mLandSquareM / std::numbers::pi);
    phase.mDepthM = phase.mReachM;
    return phase;
}

} // namespace CityGrammar::Detail
