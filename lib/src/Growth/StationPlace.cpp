#include "Growth/StationPlace.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/Directions.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"

#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Where a place lies: a point of the edge of the railway's land, and the direction of that edge
// there, the way the railway's centre line runs.
struct OnEdge {
    PointM mPoint = {};
    Direction mAlong = {};
};

// A place that is looked at: its step from the place nearest the Centre, and how far away it
// counts, in metres.
struct Candidate {
    int mStep = 0;
    double mCostM = 0.0;
    OnEdge mAt = {};
};

// A point in the frame of a place, in metres from its middle.
struct InFrame {
    double mAlongM = 0.0;
    double mAwayM = 0.0;
};

// The frame of a place: along the railway and away from it, from its middle.
struct Frame {
    PointM mOrigin = {};
    Direction mAlong = {};
    Direction mAway = {};

    [[nodiscard]] PointM At(double alongM, double awayM) const noexcept {
        return Moved(Moved(mOrigin, mAlong, alongM), mAway, awayM);
    }

    [[nodiscard]] InFrame Local(const PointM& point) const noexcept {
        const double eastM = point.mEastM - mOrigin.mEastM;
        const double northM = point.mNorthM - mOrigin.mNorthM;
        return {.mAlongM = (eastM * mAlong.mEast) + (northM * mAlong.mNorth),
                .mAwayM = (eastM * mAway.mEast) + (northM * mAway.mNorth)};
    }
};

Unexpected ClipperFailed() {
    return Unexpected(Error{.mCode = ErrorCode::OutOfRange,
                            .mMessage = "Clipper2 failed to lay out the place of the station."});
}

// The edge of the railway's land on the Centre's side, in metres: the line that the edge follows,
// moved out by half the land with mitred corners, as WidenPaths widens it. Where WidenPaths squares
// a corner off at kMitreLimit, the point reaches only as far as that limit.
std::vector<PointM> EdgeOfLand(const Line& railway) {
    const std::vector<PointM> line = InMetres(railway.mLandLine);
    const double halfM =
        railway.mCentreOnLeft ? railway.mValues.mHalfLandM : -railway.mValues.mHalfLandM;
    std::vector<PointM> edge;
    edge.reserve(line.size());
    for (std::size_t i = 0; i < line.size(); ++i) {
        const Direction before =
            i > 0 ? DirectionFrom(line[i - 1], line[i]) : DirectionFrom(line[0], line[1]);
        const Direction after = i + 1 < line.size() ? DirectionFrom(line[i], line[i + 1]) : before;
        const Direction leftBefore = LeftOf(before);
        const Direction leftAfter = LeftOf(after);
        const Direction mitre =
            Normalised(leftBefore.mEast + leftAfter.mEast, leftBefore.mNorth + leftAfter.mNorth);
        edge.push_back(
            Moved(line[i], mitre, halfM / std::max(1.0 / kMitreLimit, Dot(mitre, leftBefore))));
    }
    return edge;
}

// The point of `edge` nearest `point`, the first of them when two are as near.
OnEdge NearestOnEdge(std::span<const PointM> edge, const PointM& point) noexcept {
    OnEdge nearest;
    double nearestM = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i + 1 < edge.size(); ++i) {
        const PointM onSegment = NearestOnSegment(point, edge[i], edge[i + 1]);
        const double distanceM = DistanceBetweenM(point, onSegment);
        if (distanceM < nearestM) {
            nearestM = distanceM;
            nearest = {.mPoint = onSegment, .mAlong = DirectionFrom(edge[i], edge[i + 1])};
        }
    }
    return nearest;
}

// How far from the middle of a place the edge of the railway's land comes at most, between `fromM`
// and `toM` along the railway, in the place's frame: the edge is `edge` in that frame. Nothing when
// the edge doesn't reach there.
std::optional<double> HighestOnEdgeM(std::span<const InFrame> edge, double fromM,
                                     double toM) noexcept {
    std::optional<double> highestM;
    const auto take = [&](double awayM) {
        highestM = std::max(highestM.value_or(awayM), awayM);
    };
    for (std::size_t i = 0; i + 1 < edge.size(); ++i) {
        const InFrame& a = edge[i];
        const InFrame& b = edge[i + 1];
        const double lowM = std::max(fromM, std::min(a.mAlongM, b.mAlongM));
        const double highM = std::min(toM, std::max(a.mAlongM, b.mAlongM));
        if (lowM > highM) {
            continue;
        }
        if (a.mAlongM == b.mAlongM) {
            take(a.mAwayM);
            take(b.mAwayM);
            continue;
        }
        for (const double alongM : {lowM, highM}) {
            const double share = (alongM - a.mAlongM) / (b.mAlongM - a.mAlongM);
            take(a.mAwayM + ((b.mAwayM - a.mAwayM) * share));
        }
    }
    return highestM;
}

// The distance from `point` to the land `land`, in metres: 0 within it.
double DistanceToLandM(const PointM& point, std::span<const Ring> land) noexcept {
    const GridPoint onGrid = ToGrid(point);
    int winding = 0;
    double nearestM = std::numeric_limits<double>::infinity();
    for (const Ring& ring : land) {
        if (Locate(ring, onGrid) != RingSide::Outside) {
            winding += TwiceSignedArea(ring) > Int128{0} ? 1 : -1;
        }
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const PointM a = ToMetres(ring[i]);
            const PointM b = ToMetres(ring[(i + 1) % ring.size()]);
            nearestM = std::min(nearestM, DistanceBetweenM(point, NearestOnSegment(point, a, b)));
        }
    }
    return winding > 0 ? 0.0 : nearestM;
}

// The middle of a Passage, and how far it lies from a place, in metres.
struct PassageNear {
    PointM mMiddle = {};
    double mDistanceM = 0.0;
};

// The Passage of `passages` nearest `point`, the first of them when two are as near.
std::optional<PassageNear> NearestPassage(std::span<const GridPoint> passages,
                                          const PointM& point) noexcept {
    std::optional<PassageNear> nearest;
    for (const GridPoint& passage : passages) {
        const PointM middle = ToMetres(passage);
        const double distanceM = DistanceBetweenM(point, middle);
        if (!nearest.has_value() || distanceM < nearest->mDistanceM) {
            nearest = PassageNear{.mMiddle = middle, .mDistanceM = distanceM};
        }
    }
    return nearest;
}

// How far away the place at `at` counts, in metres.
double CostM(const OnEdge& at, const RiverAndRailway& lines, const StationInput& input) noexcept {
    double costM = DistanceBetweenM(at.mPoint, ToMetres(input.mCentre));
    if (const std::optional<PassageNear> passage = NearestPassage(input.mPassages, at.mPoint);
        passage.has_value() && passage->mDistanceM < kStationNearPassageM) {
        costM += kStationNearPassageCostM + (kStationNearPassageM - passage->mDistanceM);
    }
    if (lines.mRiver.has_value() &&
        DistanceToLandM(at.mPoint, lines.mRiver->mLand) < kStationNearRiverM) {
        costM += kStationNearRiverCostM;
    }
    return costM;
}

// Whether the street at the place `at` turns round the corner of the square in the direction of
// the railway: away from the nearest Passage, else by chance (ADR 0001).
bool TurnsAlong(const OnEdge& at, const StationInput& input) noexcept {
    if (const std::optional<PassageNear> passage = NearestPassage(input.mPassages, at.mPoint);
        passage.has_value()) {
        const PointM& middle = passage->mMiddle;
        const double alongM = ((middle.mEastM - at.mPoint.mEastM) * at.mAlong.mEast) +
                              ((middle.mNorthM - at.mPoint.mNorthM) * at.mAlong.mNorth);
        return alongM <= 0.0;
    }
    return RollOfLine(input.mSeed, LineKind::Railway, LineRoll::StationTurn) < 0.5;
}

// Whether `land` touches the land to keep out of or the river's land, or nothing when Clipper2
// fails.
std::optional<bool> TouchesOther(std::span<const Ring> land, const RiverAndRailway& lines,
                                 const StationInput& input) {
    if (!input.mKeepOut.empty()) {
        const std::optional<bool> touch = LandTouches(land, input.mKeepOut);
        if (!touch.has_value() || *touch) {
            return touch;
        }
    }
    if (lines.mRiver.has_value()) {
        return LandTouches(land, lines.mRiver->mLand);
    }
    return false;
}

// Whether the whole segment from `from` to `to` lies inside `land` and meets none of its edges,
// exactly.
bool LiesInside(std::span<const Ring> land, const GridPoint& from, const GridPoint& to) noexcept {
    for (const Ring& ring : land) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            if (SegmentsNearer(from, to, ring[i], ring[(i + 1) % ring.size()], 1)) {
                return false;
            }
        }
    }
    return MiddleInsideLand(land, from, to);
}

// The station at the place `at`, or nothing when the place doesn't count.
Result<std::optional<StationPlace>> TryPlace(const OnEdge& at, std::span<const PointM> edge,
                                             const Line& railway, const RiverAndRailway& lines,
                                             const StationInput& input) {
    const Direction left = LeftOf(at.mAlong);
    const Frame frame{.mOrigin = at.mPoint,
                      .mAlong = at.mAlong,
                      .mAway = railway.mCentreOnLeft ? left : Opposite(left)};
    const bool large = input.mSquare == StationSquare::Large;
    const double halfLengthM =
        (large ? kLargeStationSquareLengthM : kSmallStationSquareLengthM) / 2.0;
    const double depthM = large ? kLargeStationSquareDepthM : kSmallStationSquareDepthM;
    const double halfStreetM = input.mMainStreetWidthM / 2.0;
    // The square reaches back into the railway's land, so that cutting that land off leaves its
    // back edge on the edge of the land, with no gap, where the railway bends away.
    const double behindM = railway.mValues.mHalfLandM;

    std::vector<InFrame> local;
    local.reserve(edge.size());
    for (const PointM& point : edge) {
        local.push_back(frame.Local(point));
    }

    const Ring box{ToGrid(frame.At(-halfLengthM, -behindM)),
                   ToGrid(frame.At(halfLengthM, -behindM)), ToGrid(frame.At(halfLengthM, depthM)),
                   ToGrid(frame.At(-halfLengthM, depthM))};
    // Where the land bends away further than that, the back of the square would end in the open.
    if (!LiesInside(railway.mLand, box[0], box[1])) {
        return std::optional<StationPlace>{};
    }
    const std::optional<std::vector<Rings>> pieces =
        BooleanAreas(BooleanOperation::Difference, std::span<const Ring>(&box, 1), railway.mLand);
    if (!pieces.has_value()) {
        return ClipperFailed();
    }
    // The railway's land would cut the square in two or leave a hole: only where it bends far
    // more than it does.
    if (pieces->size() != 1 || pieces->front().size() != 1) {
        return std::optional<StationPlace>{};
    }

    // The building moves away from the railway by as much as the land comes nearer behind it.
    const double halfBuildingM = kStationBuildingLengthM / 2.0;
    const std::optional<double> behindBuildingM =
        HighestOnEdgeM(local, -halfBuildingM, halfBuildingM);
    const double shiftM = std::max(0.0, behindBuildingM.value_or(0.0));
    const double backM = kStationBuildingBackM + shiftM;
    const double frontM = kStationBuildingFrontM + shiftM;
    if (frontM > depthM) {
        return std::optional<StationPlace>{};
    }

    const bool turnsAlong = TurnsAlong(at, input);
    const double sideM = turnsAlong ? 1.0 : -1.0;
    const double cornerM = sideM * (halfLengthM + halfStreetM);
    const std::optional<double> besideM = HighestOnEdgeM(
        local, std::min(sideM * halfLengthM, sideM * (halfLengthM + 2.0 * halfStreetM)),
        std::max(sideM * halfLengthM, sideM * (halfLengthM + 2.0 * halfStreetM)));
    if (!besideM.has_value() || *besideM >= depthM) {
        return std::optional<StationPlace>{};
    }
    const std::array<GridPoint, 3> street = {ToGrid(frame.At(0.0, depthM + halfStreetM)),
                                             ToGrid(frame.At(cornerM, depthM + halfStreetM)),
                                             ToGrid(frame.At(cornerM, *besideM + halfStreetM))};
    const Path streetLine(street.begin(), street.end());
    const std::optional<Rings> streetLand =
        WidenPaths(std::span<const Path>(&streetLine, 1), MetresToGu(halfStreetM),
                   OffsetJoin::Mitre, PathCap::Butt);
    if (!streetLand.has_value()) {
        return ClipperFailed();
    }

    for (const std::span<const Ring> land :
         {std::span<const Ring>(pieces->front()), std::span<const Ring>(*streetLand)}) {
        const std::optional<bool> touch = TouchesOther(land, lines, input);
        if (!touch.has_value()) {
            return ClipperFailed();
        }
        if (*touch) {
            return std::optional<StationPlace>{};
        }
    }

    const GridPoint backRight = ToGrid(frame.At(halfBuildingM, backM));
    const GridPoint backLeft = ToGrid(frame.At(-halfBuildingM, backM));
    const GridPoint frontRight = ToGrid(frame.At(halfBuildingM, frontM));
    const GridPoint frontLeft = ToGrid(frame.At(-halfBuildingM, frontM));
    StationPlace place{.mMiddle = ToGrid(at.mPoint),
                       .mAlong = frame.mAlong,
                       .mAway = frame.mAway,
                       .mSquare = pieces->front(),
                       .mStreet = street,
                       .mStreetTurnsAlong = turnsAlong};
    // Counter-clockwise: away from the railway lies on the left of the railway's direction when
    // the Centre does.
    if (railway.mCentreOnLeft) {
        place.mBuilding = {backLeft, backRight, frontRight, frontLeft};
        place.mFront = {frontRight, frontLeft};
    } else {
        place.mBuilding = {backLeft, frontLeft, frontRight, backRight};
        place.mFront = {frontLeft, frontRight};
    }
    return std::optional<StationPlace>(std::move(place));
}

} // namespace

Result<std::optional<StationPlace>> PlaceStation(const RiverAndRailway& lines,
                                                 const StationInput& input) noexcept {
    CITY_GRAMMAR_ASSERT(lines.mRailway.has_value(), "PlaceStation needs a railway");
    CITY_GRAMMAR_ASSERT(input.mMainStreetWidthM > 0.0, "a Main Street has a width above 0");
    const Line& railway = *lines.mRailway;
    const std::vector<PointM> edge = EdgeOfLand(railway);
    const OnEdge nearest = NearestOnEdge(edge, ToMetres(input.mCentre));

    const int steps = static_cast<int>(kStationPlacesReachM / kStationPlacesApartM);
    std::vector<Candidate> candidates;
    for (int step = -steps; step <= steps; ++step) {
        const OnEdge at =
            NearestOnEdge(edge, Moved(nearest.mPoint, nearest.mAlong,
                                      static_cast<double>(step) * kStationPlacesApartM));
        candidates.push_back({.mStep = step, .mCostM = CostM(at, lines, input), .mAt = at});
    }
    // The nearest first; of two as near, the one nearer the middle, then the one further along.
    std::ranges::sort(candidates, [](const Candidate& a, const Candidate& b) {
        if (a.mCostM != b.mCostM) {
            return a.mCostM < b.mCostM;
        }
        if (std::abs(a.mStep) != std::abs(b.mStep)) {
            return std::abs(a.mStep) < std::abs(b.mStep);
        }
        return a.mStep > b.mStep;
    });
    for (const Candidate& candidate : candidates) {
        Result<std::optional<StationPlace>> place =
            TryPlace(candidate.mAt, edge, railway, lines, input);
        if (!place.has_value() || place->has_value()) {
            return place;
        }
    }
    return std::optional<StationPlace>{};
}

} // namespace CityGrammar::Detail
