#include "Growth/LanesPhase.hpp"

#include "Basics/Logging.hpp"
#include "Basics/Stop.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/CentreForms.hpp"
#include "Growth/CentreLand.hpp"
#include "Growth/Directions.hpp"
#include "Growth/GrownLanes.hpp"
#include "Growth/Growth.hpp"
#include "Growth/StreetNet.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"

#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// How far the lanes of a village reach from the Centre, as shares of the reach of its Main
// Streets: the least and how much more, per direction round the circle, as in the prototype.
constexpr double kLaneReachLeast = 0.88;
constexpr double kLaneReachSpread = 0.24;
// How much a street front may fall short of the target and still be taken.
constexpr double kFrontShortShare = 0.02;
// How far lanes keep out of a churchyard beyond half their widest width, in metres.
constexpr double kKeepOutBeyondM = 1.5;
// The churchyard in a town: how its direction leans from east towards the square's, as in the
// prototype, and how far its oval keeps from the streets beyond their land and its lane, in metres.
constexpr double kTownChurchyardEastNorth = 0.1;
constexpr double kTownChurchyardAlongSquare = 0.4;
constexpr double kTownChurchyardClearM = 3.0;
// How much larger than its first ring the churchyard's lane is looked for room with.
constexpr double kTownChurchyardRoomScale = 1.15;
// The lane round the town: its points, how far its middle lies from the Centre at most, as a share
// of its distance, and how far each point lies from the middle, the least and how much more.
constexpr std::size_t kTownLanePoints = kDirectionsRoundCircle;
constexpr double kTownLaneMiddleShift = 0.2;
constexpr double kTownLaneLeast = 0.93;
constexpr double kTownLaneSpread = 0.14;
// How far apart the points of the streets inside lie that the lane round the town makes room for,
// in metres, and within which angle of a point of the lane they push it out, as a cosine.
constexpr double kTownLaneSampleM = 5.0;
constexpr double kTownLaneBendCosine = 0.5;
// How often the ends of an edge of the lane round the town move out, and how far beyond what was
// missing, in metres.
constexpr std::size_t kTownLaneRounds = 8;
constexpr double kTownLaneStepOutM = 2.0;

Unexpected Mistake(std::string message) {
    return Unexpected(Error{.mCode = ErrorCode::OutOfRange, .mMessage = std::move(message)});
}

// The distance between two segments that don't cross, in metres: that of the nearest ends.
double SegmentsApartM(const PointM& a, const PointM& b, const PointM& c, const PointM& d) {
    return std::min({DistanceBetweenM(NearestOnSegment(a, c, d), a),
                     DistanceBetweenM(NearestOnSegment(b, c, d), b),
                     DistanceBetweenM(NearestOnSegment(c, a, b), c),
                     DistanceBetweenM(NearestOnSegment(d, a, b), d)});
}

// The net of the Main Streets of `sketch`, each `halfWidthGu` wide.
StreetNet NetOf(const CentreSketch& sketch, std::int64_t halfWidthGu) {
    StreetNet net;
    for (const SketchedStreet& street : sketch.mStreets) {
        Way way = PlainWay(street.mCentreLine, halfWidthGu, street.mFrontSides, true);
        way.mBuiltSegments = street.mBuiltPoints - 1;
        way.mGrowsLanes = street.mFrontSides == 2 && street.mBuiltPoints >= 2;
        net.AddChecked(std::move(way));
    }
    return net;
}

// A closed ring as two Ways that meet at its first point and at the one half way round.
std::array<Path, 2> Halves(const Ring& ring) {
    const std::size_t half = ring.size() / 2;
    Path first(ring.begin(), ring.begin() + static_cast<std::ptrdiff_t>(half + 1));
    Path second(ring.begin() + static_cast<std::ptrdiff_t>(half), ring.end());
    second.push_back(ring.front());
    return {std::move(first), std::move(second)};
}

// Whether the ring `ring` keeps clear of every street of `net` by `clearM` beyond the street's
// half width, and has none of their points inside it.
bool RoomFor(std::span<const PointM> ring, const StreetNet& net, double clearM) {
    for (const Way& way : net.Ways()) {
        const std::vector<PointM> line = InMetres(way.mLine);
        for (std::size_t i = 0; i + 1 < line.size(); ++i) {
            const double apartM = GuToMetres(way.mHalfWidthGuOfEachSegment[i]) + clearM;
            for (std::size_t j = 0; j < ring.size(); ++j) {
                const PointM& a = ring[j];
                const PointM& b = ring[(j + 1) % ring.size()];
                if (SegmentsApartM(line[i], line[i + 1], a, b) < apartM) {
                    return false;
                }
            }
        }
        for (const GridPoint& point : way.mLine) {
            Ring onGrid;
            for (const PointM& corner : ring) {
                onGrid.push_back(ToGrid(corner));
            }
            if (Locate(onGrid, point) != RingSide::Outside) {
                return false;
            }
        }
    }
    return true;
}

// For each edge of `ring`, how much nearer than kTownLaneClearM it comes to a point of a street of
// `net` that grows no lanes, in metres, or 0; kTownLaneClearM for every edge when such a point
// lies outside the ring.
std::vector<double> TooNear(const Ring& ring, const StreetNet& net) {
    const std::vector<PointM> inMetres = InMetres(ring);
    std::vector<double> shortM(ring.size(), 0.0);
    for (const Way& way : net.Ways()) {
        if (way.mGrowsLanes) {
            continue;
        }
        for (const GridPoint& point : way.mLine) {
            if (Locate(ring, point) != RingSide::Inside) {
                std::ranges::fill(shortM, kTownLaneClearM);
                return shortM;
            }
            const PointM at = ToMetres(point);
            for (std::size_t i = 0; i < inMetres.size(); ++i) {
                const double apartM = DistanceBetweenM(
                    NearestOnSegment(at, inMetres[i], inMetres[(i + 1) % inMetres.size()]), at);
                shortM[i] = std::max(shortM[i], kTownLaneClearM - apartM);
            }
        }
    }
    return shortM;
}

// One size laid out: the net and what lies besides it.
struct Attempt {
    StreetNet mNet = {};
    GridPoint mCentre = {};
    Ring mMarketRing = {};
    Rings mChurchyard = {};
    Ring mChurchyardLane = {};
    Ring mTownLane = {};
    std::size_t mLanes = 0;
};

class LanesGrower {
public:
    LanesGrower(const LanesValues& values, std::uint64_t seed, std::size_t phase)
        : mValues(values), mSeed(seed), mPhase(phase),
          mHalfWidthGu(MetresToGu(values.mStreetWidthM / 2.0)) {}

    // The Attempt at `factor`, with the Main Streets of drawing `drawing`, or none when it doesn't
    // fit. Sets mClipperFailed when Clipper2 failed.
    std::optional<Attempt> TrySize(double factor, std::size_t drawing) {
        SketchSize size{.mSeed = mSeed,
                        .mPhase = mPhase,
                        .mFactor = factor,
                        .mStreetWidthM = mValues.mStreetWidthM,
                        .mCrossingStreets = kLanesCrossingStreets,
                        .mCrossingReachM = kLanesCrossingReachM,
                        .mCrossingDrawing = drawing,
                        .mSquare = mValues.mSquare};
        const CentreSketch sketch = SketchCentre(mValues.mForm, size);
        if (!MeetOnlyAtSharedPoints(sketch.mStreets)) {
            return std::nullopt;
        }
        Attempt attempt{.mNet = NetOf(sketch, mHalfWidthGu), .mCentre = sketch.mCentre};
        if (mValues.mForm == CentreForm::Market) {
            return TryTown(sketch, factor, std::move(attempt));
        }
        return TryVillage(sketch, factor, std::move(attempt));
    }

    [[nodiscard]] bool ClipperFailed() const noexcept { return mClipperFailed; }

    // What `attempt` lays out besides its streets, at `factor`; none when Clipper2 failed.
    std::optional<LanesLand> Land(const Attempt& attempt, double factor) {
        LanesLand land{.mCentre = attempt.mCentre,
                       .mStreets = attempt.mNet.Streets(),
                       .mFactor = factor,
                       .mStreetFrontM = attempt.mNet.FrontM(),
                       .mLanes = attempt.mLanes};
        const std::optional<Rings> streetLand = StreetLand(land.mStreets);
        if (!streetLand) {
            return std::nullopt;
        }
        const auto between = [&](const Ring& ring) {
            return Largest(BooleanAreas(BooleanOperation::Difference,
                                        std::span<const Ring>(&ring, 1), *streetLand));
        };
        if (!attempt.mMarketRing.empty()) {
            std::optional<Rings> square = between(attempt.mMarketRing);
            if (!square) {
                return std::nullopt;
            }
            land.mMarketSquare = std::move(*square);
        }
        if (!attempt.mChurchyardLane.empty()) {
            std::optional<Rings> churchyard = between(attempt.mChurchyardLane);
            if (!churchyard) {
                return std::nullopt;
            }
            land.mChurchyard = std::move(*churchyard);
        } else {
            land.mChurchyard = attempt.mChurchyard;
        }
        if (!attempt.mTownLane.empty()) {
            land.mOutline = {attempt.mTownLane};
            MakeCanonicalArea(land.mOutline);
            return land;
        }
        std::optional<Rings> outline = VillageOutline(attempt.mNet, land.mChurchyard);
        if (!outline) {
            return std::nullopt;
        }
        land.mOutline = std::move(*outline);
        return land;
    }

private:
    [[nodiscard]] LaneSettings Lanes() const { return mValues.mLanes; }

    std::optional<Attempt> TryVillage(const CentreSketch& sketch, double factor, Attempt attempt) {
        if (mValues.mChurchyardSquareM.has_value()) {
            const std::optional<Rings> streetLand = StreetLand(attempt.mNet.Streets());
            if (!streetLand) {
                mClipperFailed = true;
                return std::nullopt;
            }
            const Churchyard churchyard(mSeed, mPhase, *mValues.mChurchyardSquareM,
                                        kChurchyardLongBeside);
            std::optional<Rings> beside =
                ChurchyardBeside(sketch, churchyard, *streetLand, mSeed, mPhase);
            if (!beside) {
                mClipperFailed = true;
                return std::nullopt;
            }
            attempt.mChurchyard = std::move(*beside);
        }
        const double reachM = kLanesCrossingReachM * factor;
        const PointM centre = ToMetres(sketch.mCentre);
        // How far the lanes reach in each direction round the circle, in metres.
        std::array<Direction, kDirectionsRoundCircle> directions{};
        std::array<double, kDirectionsRoundCircle> reachesM{};
        for (std::size_t sector = 0; sector < kDirectionsRoundCircle; ++sector) {
            directions.at(sector) = DirectionRoundCircle(sector);
            const double share =
                kLaneReachLeast +
                (kLaneReachSpread * RollOf(mSeed, mPhase, GrowthRoll::LaneReach, sector));
            reachesM.at(sector) = reachM * share;
        }
        LaneArea area{.mCentre = centre,
                      .mInside =
                          [centre, directions, reachesM](const PointM& point) {
                              const Direction out = DirectionFrom(centre, point);
                              std::size_t sector = 0;
                              double nearest = Dot(directions.front(), out);
                              for (std::size_t step = 1; step < kDirectionsRoundCircle; ++step) {
                                  const double cosine = Dot(directions.at(step), out);
                                  if (cosine > nearest) {
                                      sector = step;
                                      nearest = cosine;
                                  }
                              }
                              return DistanceBetweenM(centre, point) < reachesM.at(sector);
                          },
                      .mKeepOutM = (mValues.mLanes.mWidthM * (1.0 + kLaneWidthChange) / 2.0) +
                                   kKeepOutBeyondM};
        if (!attempt.mChurchyard.empty()) {
            area.mKeepOut.push_back(InMetres(attempt.mChurchyard.front()));
        }
        attempt.mLanes = GrowLanes(attempt.mNet, Lanes(), area, mSeed, mPhase);
        return attempt;
    }

    // Places the churchyard of a town across the square, with its lane and the lane that links it
    // to the nearest street. False when it found no place.
    bool PlaceTownChurchyard(const CentreSketch& sketch, double areaSquareM, Attempt& attempt) {
        const Churchyard churchyard(mSeed, mPhase, areaSquareM, kChurchyardLongInTown);
        const Direction& square = sketch.mMarketAlong;
        const Direction along =
            Normalised(1.0 + (kTownChurchyardAlongSquare * square.mEast),
                       kTownChurchyardEastNorth + (kTownChurchyardAlongSquare * square.mNorth));
        const PointM from = ToMetres(sketch.mCentre);
        const std::int64_t narrowGu = MetresToGu(kNarrowLaneM / 2.0);
        for (std::size_t step = 0; step < kChurchyardSteps; ++step) {
            for (const Direction& direction : sketch.mChurchDirections) {
                const PointM centre =
                    Moved(from, direction,
                          sketch.mChurchFromM + (static_cast<double>(step) * kChurchyardStepM));
                const Ring room = churchyard.RingAt(centre, along, kTownChurchyardRoomScale);
                if (!RoomFor(InMetres(room), attempt.mNet,
                             (kNarrowLaneM / 2.0) + kTownChurchyardClearM)) {
                    continue;
                }
                // The churchyard is what its lane leaves inside the lane's centre line.
                double scale = 1.0;
                const std::optional<Rings> fitted = churchyard.Fit(
                    centre, along,
                    [&](const Ring& ring) -> std::optional<Rings> {
                        std::vector<Street> lane;
                        for (Path& half : Halves(ring)) {
                            lane.push_back(
                                {.mCentreLine = std::move(half), .mHalfWidthGu = narrowGu});
                        }
                        const std::optional<Rings> laneLand = StreetLand(lane);
                        if (!laneLand) {
                            return std::nullopt;
                        }
                        return Largest(BooleanAreas(BooleanOperation::Difference,
                                                    std::span<const Ring>(&ring, 1), *laneLand));
                    },
                    &scale);
                if (!fitted) {
                    mClipperFailed = true;
                    return false;
                }
                if (fitted->empty()) {
                    continue;
                }
                const Ring ring = churchyard.RingAt(centre, along, scale);
                StreetNet net = attempt.mNet;
                if (!AddChurchyardLane(net, ring, narrowGu)) {
                    continue;
                }
                attempt.mNet = std::move(net);
                attempt.mChurchyard = *fitted;
                attempt.mChurchyardLane = ring;
                return true;
            }
        }
        return false;
    }

    // Adds the lane round the churchyard, along `ring`, and the lane that links it to the nearest
    // street of the square or one leaving it. False when they meet a street.
    bool AddChurchyardLane(StreetNet& net, const Ring& ring, std::int64_t narrowGu) const {
        const std::size_t first = net.Ways().size();
        for (Path& half : Halves(ring)) {
            if (!net.TryAdd(PlainWay(std::move(half), narrowGu, 1, false), {})) {
                return false;
            }
        }
        // The corners of the lane, nearest a street first, each with the nearest point of that
        // street's built part.
        struct Link {
            double mDistanceM = 0.0;
            std::size_t mCorner = 0;
            PointM mTo = {};
            std::size_t mWay = 0;
            std::size_t mSegment = 0;
        };
        std::vector<Link> links;
        for (std::size_t corner = 0; corner < ring.size(); ++corner) {
            const PointM point = ToMetres(ring[corner]);
            std::optional<Link> nearest;
            for (std::size_t way = 0; way < first; ++way) {
                const Way& street = net.Ways()[way];
                for (std::size_t i = 0; i < street.mBuiltSegments; ++i) {
                    const PointM to = NearestOnSegment(point, ToMetres(street.mLine[i]),
                                                       ToMetres(street.mLine[i + 1]));
                    const double distanceM = DistanceBetweenM(point, to);
                    if (!nearest.has_value() || distanceM < nearest->mDistanceM) {
                        nearest = Link{.mDistanceM = distanceM,
                                       .mCorner = corner,
                                       .mTo = to,
                                       .mWay = way,
                                       .mSegment = i};
                    }
                }
            }
            if (nearest.has_value()) {
                links.push_back(*nearest);
            }
        }
        std::ranges::stable_sort(
            links, [](const Link& a, const Link& b) { return a.mDistanceM < b.mDistanceM; });
        const std::size_t half = ring.size() / 2;
        const std::int64_t laneGu = MetresToGu(mValues.mLanes.mWidthM / 2.0);
        for (const Link& link : links) {
            const GridPoint to = ToGrid(link.mTo);
            if (to == ring[link.mCorner]) {
                continue;
            }
            // The corner as a point of one of the halves.
            const std::size_t way = link.mCorner <= half ? first : first + 1;
            const std::size_t inHalf = link.mCorner <= half ? link.mCorner : link.mCorner - half;
            const std::size_t segment = inHalf == 0 ? 0 : inHalf - 1;
            Way lane = PlainWay({ring[link.mCorner], to}, laneGu, 2, false);
            lane.mDepth = 1;
            const std::array<Joint, 2> joints = {
                Joint{.mWay = way, .mSegment = segment, .mPoint = ring[link.mCorner]},
                Joint{.mWay = link.mWay, .mSegment = link.mSegment, .mPoint = to}};
            if (net.TryAdd(std::move(lane), joints)) {
                return true;
            }
        }
        return false;
    }

    // Lays the lane round the town into `attempt`, crossing each Main Street that leaves the
    // square once. False when it doesn't fit.
    bool AddTownLane(const CentreSketch& sketch, double factor, Attempt& attempt) {
        const double radiusM = kTownLaneM * factor;
        const Direction axis =
            PickDirection(RollOf(mSeed, mPhase, GrowthRoll::TownLaneShape, 0), 12);
        const Direction across = LeftOf(axis);
        const auto shift = [&](std::size_t which) {
            return (RollOf(mSeed, mPhase, GrowthRoll::TownLaneShape, which) - 0.5) *
                   kTownLaneMiddleShift * radiusM;
        };
        const PointM middle =
            Moved(Moved(ToMetres(sketch.mCentre), axis, shift(1)), across, shift(2));
        // The points of the streets round the square and the churchyard, every few metres, in
        // the frame of the town, its width stretched to its length.
        std::vector<PointM> inner;
        for (const Way& way : attempt.mNet.Ways()) {
            if (way.mGrowsLanes) {
                continue;
            }
            for (std::size_t i = 0; i + 1 < way.mLine.size(); ++i) {
                const PointM from = ToMetres(way.mLine[i]);
                const PointM to = ToMetres(way.mLine[i + 1]);
                const auto pieces = static_cast<std::size_t>(
                    std::ceil(DistanceBetweenM(from, to) / kTownLaneSampleM));
                for (std::size_t piece = 0; piece <= pieces; ++piece) {
                    const double share = static_cast<double>(piece) /
                                         static_cast<double>(std::max<std::size_t>(pieces, 1));
                    const double east =
                        from.mEastM + ((to.mEastM - from.mEastM) * share) - middle.mEastM;
                    const double north =
                        from.mNorthM + ((to.mNorthM - from.mNorthM) * share) - middle.mNorthM;
                    inner.push_back({.mEastM = (east * axis.mEast) + (north * axis.mNorth),
                                     .mNorthM = ((north * axis.mEast) - (east * axis.mNorth)) *
                                                kTownLongForWide});
                }
            }
        }
        std::vector<double> distancesM;
        for (std::size_t point = 0; point < kTownLanePoints; ++point) {
            // The mean of the rolls of the point and its two neighbours, so that the lane bends
            // gently.
            const std::array<std::size_t, 3> nearPoints = {point + kTownLanePoints - 1, point,
                                                           point + 1};
            double rolls = 0.0;
            for (const std::size_t near : nearPoints) {
                rolls += RollOf(mSeed, mPhase, GrowthRoll::TownLanePoint, near % kTownLanePoints);
            }
            double distanceM =
                radiusM * (kTownLaneLeast +
                           (kTownLaneSpread * rolls / static_cast<double>(nearPoints.size())));
            // It bends outwards where the streets inside need room, as in the prototype.
            const Direction round = DirectionRoundCircle(point);
            for (const PointM& at : inner) {
                const Direction towards = Normalised(at.mEastM, at.mNorthM);
                if (Dot(towards, round) > kTownLaneBendCosine) {
                    distanceM = std::max(distanceM, (at.mEastM * round.mEast) +
                                                        (at.mNorthM * round.mNorth) +
                                                        (kTownLaneClearM * kTownLongForWide));
                }
            }
            distancesM.push_back(distanceM);
        }
        // Where an edge still comes too near a street inside, its ends move out, a few times.
        Ring ring;
        for (std::size_t round = 0; round <= kTownLaneRounds; ++round) {
            ring.clear();
            for (std::size_t point = 0; point < kTownLanePoints; ++point) {
                const Direction direction = DirectionRoundCircle(point);
                ring.push_back(
                    ToGrid(Moved(Moved(middle, axis, direction.mEast * distancesM[point]), across,
                                 direction.mNorth * distancesM[point] / kTownLongForWide)));
            }
            const std::vector<double> shortM = TooNear(ring, attempt.mNet);
            if (std::ranges::all_of(shortM, [](double m) { return !(m > 0.0); })) {
                break;
            }
            if (round == kTownLaneRounds) {
                return false;
            }
            for (std::size_t edge = 0; edge < shortM.size(); ++edge) {
                if (shortM[edge] > 0.0) {
                    for (const std::size_t point : {edge, (edge + 1) % kTownLanePoints}) {
                        distancesM[point] += shortM[edge] + kTownLaneStepOutM;
                    }
                }
            }
        }
        if (FindDefect(ring).has_value()) {
            return false;
        }
        // Where it crosses each Main Street that leaves the square: once each.
        struct Crossing {
            std::size_t mEdge = 0;
            std::size_t mWay = 0;
            std::size_t mSegment = 0;
            GridPoint mPoint = {};
        };
        std::vector<Crossing> crossings;
        const std::vector<Way>& ways = attempt.mNet.Ways();
        for (std::size_t way = 0; way < ways.size(); ++way) {
            if (!ways[way].mGrowsLanes) {
                continue;
            }
            std::size_t count = 0;
            const Path& line = ways[way].mLine;
            for (std::size_t segment = 0; segment + 1 < line.size(); ++segment) {
                for (std::size_t edge = 0; edge < ring.size(); ++edge) {
                    const SegmentIntersection meet =
                        IntersectSegments(line[segment], line[segment + 1], ring[edge],
                                          ring[(edge + 1) % ring.size()]);
                    if (meet.mContact == SegmentContact::None) {
                        continue;
                    }
                    if (meet.mContact != SegmentContact::Crossing) {
                        return false;
                    }
                    crossings.push_back(
                        {.mEdge = edge, .mWay = way, .mSegment = segment, .mPoint = meet.mPoint});
                    ++count;
                }
            }
            if (count != 1) {
                return false;
            }
        }
        // The crossing points go into the Main Streets, whose built parts end there, and into
        // the ring, the later edges first.
        for (const Crossing& crossing : crossings) {
            const Path& line = attempt.mNet.Ways()[crossing.mWay].mLine;
            std::size_t built = crossing.mSegment + 1;
            if (crossing.mPoint == line[crossing.mSegment]) {
                built = crossing.mSegment;
            }
            attempt.mNet.Hold(crossing.mWay, crossing.mSegment, crossing.mPoint);
            attempt.mNet.SetBuiltSegments(crossing.mWay, std::max<std::size_t>(built, 1));
        }
        // Along one edge, the crossing further from its start goes in first, so that they end up
        // in the order of the edge.
        std::ranges::sort(crossings, [&](const Crossing& a, const Crossing& b) {
            if (a.mEdge != b.mEdge) {
                return a.mEdge > b.mEdge;
            }
            const GridPoint& from = ring[a.mEdge];
            return SquaredLength(from, a.mPoint) > SquaredLength(from, b.mPoint);
        });
        std::vector<GridPoint> splits;
        for (const Crossing& crossing : crossings) {
            const GridPoint& from = ring[crossing.mEdge];
            const GridPoint& to = ring[(crossing.mEdge + 1) % ring.size()];
            splits.push_back(crossing.mPoint);
            if (crossing.mPoint == from || crossing.mPoint == to) {
                continue;
            }
            ring.insert(ring.begin() + static_cast<std::ptrdiff_t>(crossing.mEdge + 1),
                        crossing.mPoint);
        }
        if (FindDefect(ring).has_value()) {
            return false;
        }
        // One narrow lane from each crossing to the next.
        const auto firstSplit = std::ranges::find_if(ring, [&](const GridPoint& point) {
            return std::ranges::find(splits, point) != splits.end();
        });
        if (firstSplit == ring.end()) {
            return false;
        }
        std::ranges::rotate(ring, firstSplit);
        const std::int64_t narrowGu = MetresToGu(kNarrowLaneM / 2.0);
        Path piece = {ring.front()};
        for (std::size_t i = 1; i <= ring.size(); ++i) {
            const GridPoint& point = ring[i % ring.size()];
            piece.push_back(point);
            if (std::ranges::find(splits, point) != splits.end()) {
                if (!attempt.mNet.TryAdd(PlainWay(piece, narrowGu, 1, false), {})) {
                    return false;
                }
                piece = {point};
            }
        }
        attempt.mTownLane = std::move(ring);
        return true;
    }

    std::optional<Attempt> TryTown(const CentreSketch& sketch, double factor, Attempt attempt) {
        attempt.mMarketRing = sketch.mMarketRing;
        if (mValues.mChurchyardSquareM.has_value() &&
            !PlaceTownChurchyard(sketch, *mValues.mChurchyardSquareM, attempt)) {
            return std::nullopt;
        }
        if (!AddTownLane(sketch, factor, attempt)) {
            return std::nullopt;
        }
        const Ring outline = attempt.mTownLane;
        LaneArea area{.mCentre = ToMetres(sketch.mCentre),
                      .mInside =
                          [outline](const PointM& point) {
                              return Locate(outline, ToGrid(point)) == RingSide::Inside;
                          },
                      .mKeepOutM = kKeepOutBeyondM};
        area.mKeepOut.push_back(InMetres(attempt.mMarketRing));
        if (!attempt.mChurchyardLane.empty()) {
            area.mKeepOut.push_back(InMetres(attempt.mChurchyardLane));
        }
        attempt.mLanes = GrowLanes(attempt.mNet, Lanes(), area, mSeed, mPhase);
        return attempt;
    }

    // The outline of a village with lanes, as GrowWithLanes says; none when Clipper2 failed.
    [[nodiscard]] std::optional<Rings> VillageOutline(const StreetNet& net,
                                                      const Rings& churchyard) const {
        const std::int64_t depthGu = MetresToGu(kLanesOutlineDepthM);
        std::vector<Path> mainStreets;
        std::vector<Path> lanes;
        for (const Way& way : net.Ways()) {
            if (way.mBuiltSegments == 0) {
                continue;
            }
            Path built(way.mLine.begin(),
                       way.mLine.begin() + static_cast<std::ptrdiff_t>(way.mBuiltSegments + 1));
            (way.mIsMainStreet ? mainStreets : lanes).push_back(std::move(built));
        }
        std::optional<Rings> covered =
            WidenPaths(mainStreets, mHalfWidthGu + depthGu, OffsetJoin::Mitre, PathCap::Square);
        if (!covered) {
            return std::nullopt;
        }
        if (!lanes.empty()) {
            const std::optional<Rings> lanesLand =
                WidenPaths(lanes, MetresToGu(mValues.mLanes.mWidthM / 2.0) + depthGu,
                           OffsetJoin::Mitre, PathCap::Square);
            if (!lanesLand) {
                return std::nullopt;
            }
            covered = Boolean(BooleanOperation::Union, *covered, *lanesLand);
            if (!covered) {
                return std::nullopt;
            }
        }
        if (!churchyard.empty()) {
            const std::optional<Rings> beyond =
                OffsetRings(churchyard, MetresToGu(kOutlineBeyondChurchyardM), OffsetJoin::Mitre);
            if (!beyond) {
                return std::nullopt;
            }
            covered = Boolean(BooleanOperation::Union, *covered, *beyond);
            if (!covered) {
                return std::nullopt;
            }
        }
        return CloseOutline(*covered);
    }

    const LanesValues& mValues;
    std::uint64_t mSeed;
    std::size_t mPhase;
    std::int64_t mHalfWidthGu;
    bool mClipperFailed = false;
};

// A size that was tried, and how far its street front lies from the target, in metres.
struct TriedSize {
    Attempt mAttempt = {};
    double mFactor = 1.0;
    double mOffM = 0.0;
};

// The sizes that were tried and may still be taken. Whether the Blocks of one fit is worked out
// only when it would be taken: most sizes are too small, and a later one comes closer.
class TriedSizes {
public:
    explicit TriedSizes(LanesGrower& grower) noexcept : mGrower(grower) {}

    void Add(TriedSize size) {
        const auto after = std::ranges::upper_bound(mClosestFirst, size.mOffM, {},
                                                    [](const TriedSize& s) { return s.mOffM; });
        mClosestFirst.insert(after, std::move(size));
    }

    // What the size that comes closest to the target lays out, the first of them when two are as
    // close, of those at most `mostOffM` from it whose Blocks fit. None when there is none, or when
    // Clipper2 failed, as ClipperFailed then says. Forgets the sizes that don't fit.
    std::optional<LanesLand> Closest(double mostOffM = std::numeric_limits<double>::max()) {
        while (!mClosestFirst.empty() && mClosestFirst.front().mOffM <= mostOffM) {
            const TriedSize& size = mClosestFirst.front();
            std::optional<LanesLand> land = mGrower.Land(size.mAttempt, size.mFactor);
            if (!land.has_value()) {
                mClipperFailed = true;
                return std::nullopt;
            }
            const std::array<const Rings*, 2> amenities = {&land->mMarketSquare,
                                                           &land->mChurchyard};
            const std::optional<bool> blocksFit =
                BlocksFit(land->mStreets, land->mOutline, amenities);
            if (!blocksFit.has_value()) {
                mClipperFailed = true;
                return std::nullopt;
            }
            if (*blocksFit && !land->mOutline.empty()) {
                return land;
            }
            mClosestFirst.erase(mClosestFirst.begin());
        }
        return std::nullopt;
    }

    [[nodiscard]] bool ClipperFailed() const noexcept { return mClipperFailed; }

private:
    LanesGrower& mGrower;
    std::vector<TriedSize> mClosestFirst;
    bool mClipperFailed = false;
};

} // namespace

Result<LanesLand> GrowWithLanes(const LanesValues& values, std::uint64_t seed, std::size_t phase,
                                LogSink* logSink, const std::atomic<bool>* stop) {
    LanesGrower grower(values, seed, phase);
    const double targetM = values.mLanes.mTargetFrontM;
    const auto sizes = static_cast<std::size_t>(
        std::round((kLanesLargestSize - kLanesSmallestSize) / kLanesSizeStep));
    TriedSizes tried(grower);
    std::optional<LanesLand> best;
    // Every size of the first drawing, then of the next one when none of them is taken.
    const std::size_t drawings = values.mForm == CentreForm::Crossing ? kCrossingDrawings : 1;
    for (std::size_t round = 0; round < drawings * (sizes + 1); ++round) {
        if (IsStopped(stop)) {
            best = tried.Closest();
            if (best.has_value() || tried.ClipperFailed()) {
                break;
            }
        }
        const std::size_t drawing = round / (sizes + 1);
        const std::size_t size = round % (sizes + 1);
        const double factor = kLanesSmallestSize + (static_cast<double>(size) * kLanesSizeStep);
        std::optional<Attempt> attempt = grower.TrySize(factor, drawing);
        if (grower.ClipperFailed()) {
            break;
        }
        if (!attempt.has_value()) {
            continue;
        }
        const double frontM = attempt->mNet.FrontM();
        const double offM = std::abs(frontM - targetM);
        tried.Add({.mAttempt = std::move(*attempt), .mFactor = factor, .mOffM = offM});
        if (frontM >= targetM * (1.0 - kFrontShortShare)) {
            best = tried.Closest(offM);
            if (best.has_value() || tried.ClipperFailed()) {
                break;
            }
        }
    }
    const auto clipperFailed = [&] {
        return grower.ClipperFailed() || tried.ClipperFailed();
    };
    if (!best.has_value() && !clipperFailed()) {
        best = tried.Closest();
    }
    if (clipperFailed()) {
        Log(logSink, LogLevel::Error, LogSource::Settlement,
            "The land of the first Phase could not be worked out, so Growth made nothing.");
        return Mistake("Growth could not work out the land of the first Phase");
    }
    if (!best.has_value()) {
        return Mistake("Growth found no size whose streets and Blocks fit together");
    }
    return std::move(*best);
}

} // namespace CityGrammar::Detail
