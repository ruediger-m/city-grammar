#include "Growth/RiverAndRailway.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Hash.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Growth/Directions.hpp"
#include "Growth/Phases.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Passages.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The values of the land of the lines, in metres: the Bank and how much of it is a street, half the
// railway's land, how much further away the land behind a line counts, and the least distance
// between two bridges or two crossings of the railway.
constexpr double kBankM = 34.0;
constexpr double kBankStreetM = 9.0;
constexpr double kBankInBoroughM = 17.0;
constexpr double kBankStreetInBoroughM = 13.0;
constexpr double kRailwayHalfLandM = 16.0;
constexpr double kRailwayHalfLandInBoroughM = 19.0;
constexpr double kBehindRiverInBoroughM = 260.0;
constexpr double kBridgesApartInBoroughM = 330.0;
constexpr double kBehindRailwayM = 150.0;
constexpr double kRailwayCrossingsApartM = 260.0;

// Outside a Borough, how much further away the land behind the river counts and the least distance
// between bridges follow the width of the water: on straight lines between these widths, and as
// they are beyond them.
struct WidthStep {
    double mWidthM;
    double mBehindRiverM;
    double mBridgesApartM;
};
constexpr std::array<WidthStep, 3> kWidthSteps = {{
    {.mWidthM = 12.0, .mBehindRiverM = 60.0, .mBridgesApartM = 260.0},
    {.mWidthM = 45.0, .mBehindRiverM = 260.0, .mBridgesApartM = 420.0},
    {.mWidthM = 90.0, .mBehindRiverM = 380.0, .mBridgesApartM = 800.0},
}};

Unexpected Mistake(std::string message) {
    return Unexpected(Error{.mCode = ErrorCode::OutOfRange, .mMessage = std::move(message)});
}

// The direction of a side of the Centre.
Direction DirectionOf(CompassSide side) noexcept {
    switch (side) {
    case CompassSide::North:
        return {.mEast = 0.0, .mNorth = 1.0};
    case CompassSide::East:
        return {.mEast = 1.0, .mNorth = 0.0};
    case CompassSide::South:
        return {.mEast = 0.0, .mNorth = -1.0};
    case CompassSide::West:
        return {.mEast = -1.0, .mNorth = 0.0};
    }
    return {};
}

// A random value in [0, 1) of `line` for `roll` and `point` (ADR 0001).
double Roll(std::uint64_t seed, LineKind line, LineRoll roll, std::int64_t point = 0) noexcept {
    return ToUnitDouble(Hash(seed, StreamId::RiverAndRailway, static_cast<std::uint32_t>(line),
                             static_cast<std::uint32_t>(roll), point));
}

// The turn `step` steps of 7.5 degrees counter-clockwise, clockwise for a negative `step`, from
// square roots alone (ADR 0001): an even step is one of the table round the circle, an odd one
// halves the angle between its two neighbours.
Direction TurnOfStep(int step) noexcept {
    const auto steps = static_cast<std::size_t>(std::abs(step));
    Direction turn = DirectionRoundCircle(steps / 2);
    if (steps % 2 == 1) {
        const Direction next = DirectionRoundCircle((steps / 2) + 1);
        turn = Normalised(turn.mEast + next.mEast, turn.mNorth + next.mNorth);
    }
    if (step < 0) {
        turn.mNorth = -turn.mNorth;
    }
    return turn;
}

// How well the railway lies in `direction` between `mainStreets`: the sine of the angle to the
// nearest one, up to kRailwayClearSine.
double ClearOfMainStreets(const Direction& direction,
                          std::span<const Direction> mainStreets) noexcept {
    double clear = kRailwayClearSine;
    for (const Direction& street : mainStreets) {
        // At 30 degrees or more it is clear: there the cosine is at most that of 30 degrees.
        const double dot = Dot(direction, street);
        if (dot * dot <= 1.0 - (kRailwayClearSine * kRailwayClearSine) || dot <= 0.0) {
            continue;
        }
        clear = std::min(clear, std::abs(Cross(direction, street)));
    }
    return clear;
}

// The railway's directions, the best turn of `side` between the Main Streets first, the clockwise
// one first of two as good.
std::vector<Direction> RailwayDirections(const Direction& side,
                                         std::span<const Direction> mainStreets) {
    constexpr int kHalf = kRailwayTurns / 2;
    std::vector<std::pair<double, Direction>> turns;
    for (int step = -kHalf; step <= kHalf; ++step) {
        const Direction turned = Rotate(side, TurnOfStep(step));
        turns.emplace_back(ClearOfMainStreets(turned, mainStreets) -
                               (static_cast<double>(std::abs(step)) * kRailwayTurnStepCost),
                           turned);
    }
    std::ranges::stable_sort(turns, [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<Direction> directions;
    for (const auto& [value, direction] : turns) {
        directions.push_back(direction);
    }
    return directions;
}

// How far the first Phase reaches from `centre` in `direction`, in metres, or nothing without one.
std::optional<double> ReachOf(std::span<const Ring> outline, const PointM& centre,
                              const Direction& direction) noexcept {
    std::optional<double> reachM;
    for (const Ring& ring : outline) {
        for (const GridPoint& point : ring) {
            const PointM metres = ToMetres(point);
            const double alongM = ((metres.mEastM - centre.mEastM) * direction.mEast) +
                                  ((metres.mNorthM - centre.mNorthM) * direction.mNorth);
            reachM = std::max(reachM.value_or(alongM), alongM);
        }
    }
    return reachM;
}

// How far each point of a line is moved towards the Centre or away from it, from the first to the
// last, in metres: the middle one not at all.
std::vector<double> Bends(std::uint64_t seed, LineKind line, std::int64_t half, double bendM) {
    std::vector<double> bendsM;
    for (std::int64_t i = -half; i <= half; ++i) {
        bendsM.push_back(i == 0 ? 0.0 : (Roll(seed, line, LineRoll::Bend, i) - 0.5) * 2.0 * bendM);
    }
    return bendsM;
}

// The points of a line `distanceM` from `centre` in `side`, each `apartM` from the next.
std::vector<PointM> LinePoints(const PointM& centre, const Direction& side, double distanceM,
                               double apartM, std::span<const double> bendsM) {
    const Direction along = LeftOf(side);
    const auto half = static_cast<std::int64_t>(bendsM.size() / 2);
    std::vector<PointM> points;
    for (std::int64_t i = -half; i <= half; ++i) {
        const PointM foot = Moved(centre, along, static_cast<double>(i) * apartM);
        points.push_back(Moved(foot, side, distanceM + bendsM[static_cast<std::size_t>(i + half)]));
    }
    // Along the left of `side`, so that the Centre, opposite `side`, lies on the left.
    return points;
}

PointM Between(const PointM& a, const PointM& b, double share) noexcept {
    return {.mEastM = a.mEastM + ((b.mEastM - a.mEastM) * share),
            .mNorthM = a.mNorthM + ((b.mNorthM - a.mNorthM) * share)};
}

// `points` with each corner cut off kLineSmoothings times, at a quarter of both sides. The ends
// stay.
std::vector<PointM> Smoothed(std::vector<PointM> points) {
    for (int round = 0; round < kLineSmoothings; ++round) {
        std::vector<PointM> cut{points.front()};
        for (std::size_t i = 0; i + 1 < points.size(); ++i) {
            cut.push_back(Between(points[i], points[i + 1], 0.25));
            cut.push_back(Between(points[i], points[i + 1], 0.75));
        }
        cut.push_back(points.back());
        points = std::move(cut);
    }
    return points;
}

} // namespace

// Douglas and Peucker.
std::vector<PointM> Thinned(std::span<const PointM> points, double toleranceM) {
    std::vector<std::uint8_t> kept(points.size(), 0);
    kept.front() = 1;
    kept.back() = 1;
    std::vector<std::pair<std::size_t, std::size_t>> stretches{{0, points.size() - 1}};
    while (!stretches.empty()) {
        const auto [from, to] = stretches.back();
        stretches.pop_back();
        std::optional<std::size_t> farthest;
        double farthestM = toleranceM;
        for (std::size_t i = from + 1; i < to; ++i) {
            const double distanceM =
                DistanceBetweenM(points[i], NearestOnSegment(points[i], points[from], points[to]));
            if (distanceM > farthestM) {
                farthestM = distanceM;
                farthest = i;
            }
        }
        if (farthest.has_value()) {
            kept[*farthest] = 1;
            stretches.emplace_back(from, *farthest);
            stretches.emplace_back(*farthest, to);
        }
    }
    std::vector<PointM> thinned;
    for (std::size_t i = 0; i < points.size(); ++i) {
        if (kept[i] != 0) {
            thinned.push_back(points[i]);
        }
    }
    return thinned;
}

namespace {

// `points` on the grid, without two the same one after the other.
Path OnGrid(std::span<const PointM> points) {
    Path path;
    for (const PointM& point : points) {
        const GridPoint onGrid = ToGrid(point);
        if (path.empty() || path.back() != onGrid) {
            path.push_back(onGrid);
        }
    }
    return path;
}

// Whether the Centre lies on the left of `line`, by its segment nearest the Centre.
bool CentreOnLeft(const Path& line, const GridPoint& centre) noexcept {
    std::size_t nearest = 0;
    SquaredDistance nearestDistance = SquaredDistanceToSegment(centre, line[0], line[1]);
    for (std::size_t i = 1; i + 1 < line.size(); ++i) {
        const SquaredDistance distance = SquaredDistanceToSegment(centre, line[i], line[i + 1]);
        if (distance < nearestDistance) {
            nearestDistance = distance;
            nearest = i;
        }
    }
    return Orientation(line[nearest], line[nearest + 1], centre) > 0;
}

// What a line is made from, apart from its distance.
struct LineSketch {
    LineKind mKind = LineKind::River;
    Direction mSide = {};
    double mApartM = 0.0;
    std::vector<double> mBendsM = {};
    double mLandThinM = 0.0;
    double mWidthM = 0.0;
    LineValues mValues = {};
};

// The line of `sketch` at `distanceM` from `centre`, or nothing when Clipper2 fails.
std::optional<Line> MakeLine(const LineSketch& sketch, const GridPoint& centre, double distanceM) {
    const std::vector<PointM> fine =
        Thinned(Smoothed(LinePoints(ToMetres(centre), sketch.mSide, distanceM, sketch.mApartM,
                                    sketch.mBendsM)),
                kCentreLineThinM);
    Line line{.mKind = sketch.mKind,
              .mSide = sketch.mSide,
              .mDistanceM = distanceM,
              .mCentreLine = OnGrid(fine),
              .mLandLine = OnGrid(Thinned(fine, sketch.mLandThinM)),
              .mWidthM = sketch.mWidthM,
              .mValues = sketch.mValues};
    const std::optional<Rings> land =
        WidenPaths(std::span<const Path>(&line.mLandLine, 1), MetresToGu(sketch.mValues.mHalfLandM),
                   OffsetJoin::Mitre, PathCap::Butt);
    if (!land.has_value()) {
        return std::nullopt;
    }
    line.mLand = *land;
    if (sketch.mKind == LineKind::River) {
        const std::optional<Rings> water = WidenPaths(std::span<const Path>(&line.mCentreLine, 1),
                                                      MetresToGu(sketch.mValues.mWaterWidthM / 2.0),
                                                      OffsetJoin::Mitre, PathCap::Butt);
        if (!water.has_value()) {
            return std::nullopt;
        }
        line.mWater = *water;
    }
    line.mCentreOnLeft = CentreOnLeft(line.mCentreLine, centre);
    return line;
}

} // namespace

std::optional<bool> LandTouches(std::span<const Ring> land, std::span<const Ring> keepOut) {
    const std::optional<Rings> overlap = Boolean(BooleanOperation::Intersection, land, keepOut);
    if (!overlap.has_value()) {
        return std::nullopt;
    }
    if (!overlap->empty()) {
        return true;
    }
    // Clipper2 leaves out an intersection without area, so edges that only meet are found here.
    for (const Ring& a : land) {
        const Bounds aBounds = BoundsOf(a);
        for (const Ring& b : keepOut) {
            if (!Touch(aBounds, BoundsOf(b))) {
                continue;
            }
            for (std::size_t i = 0; i < a.size(); ++i) {
                const GridPoint& p = a[i];
                const GridPoint& q = a[(i + 1) % a.size()];
                const Bounds pq = BoundsOf(std::array{p, q});
                for (std::size_t j = 0; j < b.size(); ++j) {
                    const GridPoint& r = b[j];
                    const GridPoint& s = b[(j + 1) % b.size()];
                    if (Touch(pq, BoundsOf(std::array{r, s})) &&
                        IntersectSegments(p, q, r, s).mContact != SegmentContact::None) {
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

namespace {

// The line of `sketch`, moved outwards from `distanceM` until its land doesn't touch `keepOut`.
Result<Line> PlaceLine(const LineSketch& sketch, const GridPoint& centre, double distanceM,
                       std::span<const Ring> keepOut) {
    for (int step = 0; static_cast<double>(step) * kMoveOutStepM <= kMostMovedOutM; ++step) {
        const double movedM = static_cast<double>(step) * kMoveOutStepM;
        std::optional<Line> line = MakeLine(sketch, centre, distanceM + movedM);
        if (!line.has_value()) {
            return Mistake("Clipper2 failed to lay out the river or the railway.");
        }
        if (keepOut.empty()) {
            return std::move(*line);
        }
        const std::optional<bool> touch = LandTouches(line->mLand, keepOut);
        if (!touch.has_value()) {
            return Mistake("Clipper2 failed to lay out the river or the railway.");
        }
        if (!*touch) {
            line->mMovedOutM = movedM;
            return std::move(*line);
        }
    }
    return Mistake("The land to keep out of reaches too far for the river or the railway.");
}

// The points where the centre lines `a` and `b` cross or touch, in order along `a`.
std::vector<GridPoint> Crossings(const Path& a, const Path& b) {
    std::vector<GridPoint> crossings;
    for (std::size_t i = 0; i + 1 < a.size(); ++i) {
        std::vector<GridPoint> onSegment;
        for (std::size_t j = 0; j + 1 < b.size(); ++j) {
            const SegmentIntersection meet = IntersectSegments(a[i], a[i + 1], b[j], b[j + 1]);
            if (meet.mContact != SegmentContact::None) {
                onSegment.push_back(meet.mPoint);
            }
        }
        // In order along the segment, by the distance from its start, ties in grid order.
        std::ranges::sort(onSegment, [&](const GridPoint& p, const GridPoint& q) {
            const std::uint64_t toP = SquaredLength(a[i], p);
            const std::uint64_t toQ = SquaredLength(a[i], q);
            return toP != toQ ? toP < toQ : p < q;
        });
        for (const GridPoint& point : onSegment) {
            if (crossings.empty() || crossings.back() != point) {
                crossings.push_back(point);
            }
        }
    }
    return crossings;
}

// How many points a line has on each side of its middle one, `apartM` apart, to reach kLineReachM.
std::int64_t PointsOnEachSide(double apartM) noexcept {
    return static_cast<std::int64_t>(std::ceil(kLineReachM / apartM));
}

// The river of `input`, as `wish` gives it.
Result<Line> LayRiver(const LinesInput& input, const RiverSettings& wish) {
    const Direction side = wish.mSide.has_value()
                               ? DirectionOf(*wish.mSide)
                               : PickDirection(Roll(input.mSeed, LineKind::River, LineRoll::Side),
                                               kDirectionsRoundCircle);
    const double turn = (Roll(input.mSeed, LineKind::River, LineRoll::Turn) - 0.5) * 2.0;
    const double widthM =
        wish.mWidthM.value_or(input.mBorough ? kWaterWidthInBoroughM : kWaterWidthM);
    const LineSketch sketch{.mKind = LineKind::River,
                            .mSide = Turn(side, turn * kRiverTurnTangent),
                            .mApartM = kRiverPointsApartM,
                            .mBendsM = Bends(input.mSeed, LineKind::River,
                                             PointsOnEachSide(kRiverPointsApartM), kRiverBendM),
                            .mLandThinM = kRiverLandThinM,
                            .mWidthM = widthM,
                            .mValues = RiverValues(input.mBorough, widthM)};
    double distanceM = kRiverDistanceWithoutPhaseM;
    if (wish.mDistanceM.has_value()) {
        distanceM = *wish.mDistanceM;
    } else if (input.mBorough) {
        distanceM = kRiverDistanceInBoroughM;
    } else if (const std::optional<double> reachM =
                   ReachOf(input.mFirstPhase, ToMetres(input.mCentre), sketch.mSide);
               reachM.has_value()) {
        distanceM = (*reachM * kRiverLandStartShare) + sketch.mValues.mHalfLandM;
    }
    return PlaceLine(sketch, input.mCentre, distanceM, input.mKeepOut);
}

// The railway of `input`, as `wish` gives it, beside `river` if there is one.
Result<Line> LayRailway(const LinesInput& input, const RailwaySettings& wish,
                        const std::optional<Line>& river) {
    Direction side;
    if (wish.mSide.has_value()) {
        side = DirectionOf(*wish.mSide);
    } else if (river.has_value()) {
        side = Opposite(river->mSide);
    } else {
        side = PickDirection(Roll(input.mSeed, LineKind::Railway, LineRoll::Side),
                             kDirectionsRoundCircle);
    }
    const LineValues values = RailwayValues(input.mBorough);
    const double distanceM =
        wish.mDistanceM.value_or(input.mBorough ? kRailwayDistanceInBoroughM : kRailwayDistanceM);
    const std::vector<double> bendsM = Bends(input.mSeed, LineKind::Railway,
                                             PointsOnEachSide(kRailwayPointsApartM), kRailwayBendM);
    const auto lay = [&](const Direction& direction) {
        return PlaceLine({.mKind = LineKind::Railway,
                          .mSide = direction,
                          .mApartM = kRailwayPointsApartM,
                          .mBendsM = bendsM,
                          .mLandThinM = kRailwayLandThinM,
                          .mWidthM = 2.0 * values.mHalfLandM,
                          .mValues = values},
                         input.mCentre, distanceM, input.mKeepOut);
    };
    // Nearly along the river, the bends would let it cross the river more than once.
    const auto crossesOnce = [&](const Line& railway) {
        return !river.has_value() || Crossings(river->mCentreLine, railway.mCentreLine).size() <= 1;
    };
    const std::vector<Direction> directions = RailwayDirections(side, input.mMainStreets);
    Result<Line> best = lay(directions.front());
    if (!best.has_value() || crossesOnce(*best)) {
        return best;
    }
    for (std::size_t i = 1; i < directions.size(); ++i) {
        Result<Line> railway = lay(directions[i]);
        if (!railway.has_value() || crossesOnce(*railway)) {
            return railway;
        }
    }
    // Every turn crosses the river more than once: the best one is taken.
    return best;
}

} // namespace

Ring LandBehind(const Line& line) {
    Ring behind = line.mLandLine;
    const PointM last = ToMetres(behind.back());
    const PointM first = ToMetres(behind.front());
    behind.push_back(ToGrid(Moved(last, line.mSide, kBehindReachM)));
    behind.push_back(ToGrid(Moved(first, line.mSide, kBehindReachM)));
    return behind;
}

LineValues RiverValues(bool borough, double waterWidthM) noexcept {
    if (borough) {
        return {.mWaterWidthM = waterWidthM,
                .mBankM = kBankInBoroughM,
                .mBankStreetM = kBankStreetInBoroughM,
                .mHalfLandM = (waterWidthM / 2.0) + kBankInBoroughM,
                .mFurtherBehindM = kBehindRiverInBoroughM,
                .mLeastBetweenCrossingsM = kBridgesApartInBoroughM};
    }
    WidthStep step = kWidthSteps.front();
    if (waterWidthM >= kWidthSteps.back().mWidthM) {
        step = kWidthSteps.back();
    } else if (waterWidthM > kWidthSteps.front().mWidthM) {
        for (std::size_t i = 0; i + 1 < kWidthSteps.size(); ++i) {
            const WidthStep& low = kWidthSteps[i];
            const WidthStep& high = kWidthSteps[i + 1];
            if (waterWidthM <= high.mWidthM) {
                const double share = (waterWidthM - low.mWidthM) / (high.mWidthM - low.mWidthM);
                step = {.mWidthM = waterWidthM,
                        .mBehindRiverM =
                            low.mBehindRiverM + ((high.mBehindRiverM - low.mBehindRiverM) * share),
                        .mBridgesApartM = low.mBridgesApartM +
                                          ((high.mBridgesApartM - low.mBridgesApartM) * share)};
                break;
            }
        }
    }
    return {.mWaterWidthM = waterWidthM,
            .mBankM = kBankM,
            .mBankStreetM = kBankStreetM,
            .mHalfLandM = (waterWidthM / 2.0) + kBankM,
            .mFurtherBehindM = step.mBehindRiverM,
            .mLeastBetweenCrossingsM = step.mBridgesApartM};
}

LineValues RailwayValues(bool borough) noexcept {
    return {.mHalfLandM = borough ? kRailwayHalfLandInBoroughM : kRailwayHalfLandM,
            .mFurtherBehindM = kBehindRailwayM,
            .mLeastBetweenCrossingsM = kRailwayCrossingsApartM};
}

Result<void> CheckLineSettings(const std::optional<RiverSettings>& river,
                               const std::optional<RailwaySettings>& railway) {
    // Written so that a value that isn't a number is out of range too.
    const auto check = [](const std::optional<double>& value, double least, double most,
                          std::string_view keyPath, std::string_view what) -> Result<void> {
        if (!value.has_value() || (*value >= least && *value <= most)) {
            return {};
        }
        return Unexpected(Error{.mCode = ErrorCode::OutOfRange,
                                .mMessage = std::format("{} must be from {} to {} m, not {}", what,
                                                        least, most, *value),
                                .mKeyPath = std::string(keyPath)});
    };
    if (river.has_value()) {
        if (Result<void> checked = check(river->mDistanceM, kLeastLineDistanceM, kMostLineDistanceM,
                                         "river.distance", "The distance of the river");
            !checked.has_value()) {
            return checked;
        }
        if (Result<void> checked = check(river->mWidthM, kLeastWaterWidthM, kMostWaterWidthM,
                                         "river.width", "The width of the river's water");
            !checked.has_value()) {
            return checked;
        }
    }
    if (railway.has_value()) {
        return check(railway->mDistanceM, kLeastLineDistanceM, kMostLineDistanceM,
                     "railway.distance", "The distance of the railway");
    }
    return {};
}

Result<void> CheckLinesToMake(const SettlementSettings& settings,
                              std::span<const ResolvedPhase> phases) {
    if (Result<void> checked = CheckLineSettings(settings.mRiver, settings.mRailway);
        !checked.has_value()) {
        return checked;
    }
    const auto notYet = [](std::string message, std::string_view keyPath) -> Result<void> {
        return Unexpected(Error{.mCode = ErrorCode::OutOfRange,
                                .mMessage = std::move(message),
                                .mKeyPath = std::string(keyPath)});
    };
    if (settings.mRiver.has_value()) {
        // As long as MakeSettlement makes only one Phase, it says so before it comes here. Once it
        // makes several, this keeps a river out of the later ones until Growth can lay them out.
        if (phases.size() > 1) {
            return notYet(std::format("The settings have a river and {} Phases, but a Settlement "
                                      "with a river can be made yet only of one Phase of the Era "
                                      "{}",
                                      phases.size(), kPreIndustrial),
                          "river");
        }
        if (!phases.empty() && phases.front().mEra != kPreIndustrial) {
            return notYet(std::format("The settings have a river, but a Settlement with a river "
                                      "can be made yet only of one Phase of the Era {}, not of the "
                                      "Era {}",
                                      kPreIndustrial, phases.front().mEra),
                          "river");
        }
    }
    if (settings.mRailway.has_value()) {
        return notYet("The settings have a railway, but a Settlement with a railway can't be made "
                      "yet",
                      "railway");
    }
    return {};
}

Result<RiverAndRailway> LayRiverAndRailway(const LinesInput& input) noexcept {
    if (Result<void> checked = CheckLineSettings(input.mRiver, input.mRailway);
        !checked.has_value()) {
        return Unexpected(std::move(checked).error());
    }
    RiverAndRailway lines{.mBorough = input.mBorough};
    if (input.mRiver.has_value()) {
        Result<Line> river = LayRiver(input, *input.mRiver);
        if (!river.has_value()) {
            return Unexpected(std::move(river).error());
        }
        lines.mRiver = std::move(river).value();
    }
    if (input.mRailway.has_value()) {
        Result<Line> railway = LayRailway(input, *input.mRailway, lines.mRiver);
        if (!railway.has_value()) {
            return Unexpected(std::move(railway).error());
        }
        lines.mRailway = std::move(railway).value();
    }
    if (lines.mRiver.has_value() && lines.mRailway.has_value()) {
        lines.mCrossings = Crossings(lines.mRiver->mCentreLine, lines.mRailway->mCentreLine);
    }
    return lines;
}

bool TakeOverLines(Layout& layout, const RiverAndRailway& lines) noexcept {
    if (lines.mRiver.has_value()) {
        River river{.mCentreLine = lines.mRiver->mCentreLine,
                    .mWaterWidthGu = MetresToGu(lines.mRiver->mWidthM),
                    .mWater = lines.mRiver->mWater,
                    .mLand = lines.mRiver->mLand};
        CITY_GRAMMAR_ASSERT(!layout.mRiver.has_value() || *layout.mRiver == river,
                            "A river that the Layout has stays as it is");
        layout.mRiver = std::move(river);
    }
    if (lines.mRailway.has_value()) {
        Railway railway{.mCentreLine = lines.mRailway->mCentreLine, .mLand = lines.mRailway->mLand};
        CITY_GRAMMAR_ASSERT(!layout.mRailway.has_value() || *layout.mRailway == railway,
                            "A railway that the Layout has stays as it is");
        layout.mRailway = std::move(railway);
    }
    layout.mLinesInBorough = lines.mBorough;
    const std::optional<std::vector<Passage>> passages = FindPassages(layout);
    if (!passages.has_value()) {
        return false;
    }
    for (const Passage& passage : *passages) {
        if (std::ranges::find(layout.mPassages, passage) == layout.mPassages.end()) {
            layout.mPassages.push_back(passage);
        }
    }
    return true;
}

std::optional<std::vector<PartBehind>> CutByLines(const RiverAndRailway& lines,
                                                  std::span<const Ring> area) noexcept {
    // Each zone is one or more parts, until BooleanAreas splits them at the end.
    std::vector<PartBehind> zones{{.mArea = Rings(area.begin(), area.end())}};
    for (const std::optional<Line>* line : {&lines.mRiver, &lines.mRailway}) {
        if (!line->has_value()) {
            continue;
        }
        const Line& one = **line;
        const Ring behind = LandBehind(one);
        const std::span<const Ring> behindRings(&behind, 1);
        std::vector<PartBehind> split;
        for (const PartBehind& zone : zones) {
            const std::optional<Rings> front =
                Boolean(BooleanOperation::Difference, zone.mArea, behindRings);
            const std::optional<Rings> back =
                Boolean(BooleanOperation::Intersection, zone.mArea, behindRings);
            if (!front.has_value() || !back.has_value()) {
                return std::nullopt;
            }
            for (const bool isBehind : {false, true}) {
                const std::optional<Rings> rest =
                    Boolean(BooleanOperation::Difference, isBehind ? *back : *front, one.mLand);
                if (!rest.has_value()) {
                    return std::nullopt;
                }
                PartBehind part = zone;
                part.mArea = *rest;
                if (isBehind) {
                    (one.mKind == LineKind::River ? part.mBehindRiver : part.mBehindRailway) = true;
                    part.mFurtherM += one.mValues.mFurtherBehindM;
                }
                split.push_back(std::move(part));
            }
        }
        zones = std::move(split);
    }
    // In front of both first, then behind the river, the railway and both.
    std::ranges::stable_sort(zones, [](const PartBehind& a, const PartBehind& b) {
        const auto key = [](const PartBehind& zone) {
            return (zone.mBehindRailway ? 2 : 0) + (zone.mBehindRiver ? 1 : 0);
        };
        return key(a) < key(b);
    });
    std::vector<PartBehind> parts;
    for (const PartBehind& zone : zones) {
        const std::optional<std::vector<Rings>> pieces =
            BooleanAreas(BooleanOperation::Union, zone.mArea, {});
        if (!pieces.has_value()) {
            return std::nullopt;
        }
        for (const Rings& piece : *pieces) {
            if (TwiceAreaToSquareMetres(TwiceSignedArea(std::span<const Ring>(piece))) <
                kLeastPartBehindSquareM) {
                continue;
            }
            parts.push_back({.mArea = piece,
                             .mBehindRiver = zone.mBehindRiver,
                             .mBehindRailway = zone.mBehindRailway,
                             .mFurtherM = zone.mFurtherM});
        }
    }
    return parts;
}

} // namespace CityGrammar::Detail
