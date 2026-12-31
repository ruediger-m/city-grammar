#include "Growth/CentreForms.hpp"

#include "Basics/Hash.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Growth/Directions.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The numbers of the prototype. Each step of a Main Street turns by a part that keeps some of the
// last turn and adds a roll, and is pulled back towards the Main Street's own direction.
constexpr double kTurnKept = 0.55;
constexpr double kTurnRolled = 0.5;
constexpr double kPullBack = 0.25;
// The road bends less than the other forms.
constexpr double kRoadBend = 0.8;
// The roads that leave the green bend much less, so that the buildings of their Lots, which are
// rectangles, fit them as they fit the Lots along the green.
constexpr double kGreenRoadBend = 0.2;
// How far a Main Street of the form `crossing` turns from an even spread, at most, as a part of
// its left-hand direction: about 24 degrees.
constexpr double kCrossingTurn = 0.45;
// How much of its reach a Main Street of the form `crossing` builds, and how that varies.
constexpr double kCrossingBuilt = 0.85;
constexpr double kCrossingBuiltLeast = 0.85;
constexpr double kCrossingBuiltSpread = 0.3;
// How far a Main Street that others branch off is built beyond the branch, at least, in metres.
constexpr double kBranchBeyondM = 10.0;
// How much of the way to the branch a Main Street that branches off builds less.
constexpr double kBranchShorter = 0.7;
// The green: the points of each side, how far it bows at most as a share of its length, where it
// is widest, from the middle of its length, how its sides swell, and how much they vary.
constexpr std::size_t kGreenPoints = 12;
constexpr double kGreenBow = 0.22;
constexpr double kGreenWidestLeast = 0.42;
constexpr double kGreenWidestSpread = 0.16;
constexpr double kGreenSwellRoot = 0.62;
constexpr double kGreenSwellLinear = 0.38;
constexpr double kGreenSideSpread = 0.12;
// The turns of the directions in which the churchyard is looked for, away from the middle of a gap
// between Main Streets.
constexpr std::array<double, 5> kChurchTurns = {0.0, 0.25, -0.25, 0.55, -0.55};
// The market square: its corners from its middle, as shares of its length and width, before each
// is moved by up to half of kMarketCornerSpreadM along each axis, as in the prototype.
constexpr std::array<std::array<double, 2>, 4> kMarketCorners = {
    {{-0.45, -0.5}, {0.55, -0.5}, {0.55, 0.5}, {-0.45, 0.5}}};
constexpr double kMarketCornerSpreadM = 5.0;
// How far a Main Street that leaves the market square turns from the direction of the middle of
// its side, at most, as a part of its left-hand direction.
constexpr double kMarketStreetTurn = 0.15;
// The turns of the directions, across the market square, in which the churchyard is looked for,
// and how far beyond the square's edge, in metres.
constexpr std::array<double, 7> kMarketChurchTurns = {0.0, 0.2, -0.2, 0.35, -0.35, 0.7, -0.7};
constexpr double kMarketChurchBeyondM = 30.0;

// A Main Street's points in metres from `start` towards `direction`: `builtM` built, then
// kFieldRoadM through the fields, each piece about kStreetStepM long.
struct Wandered {
    std::vector<PointM> mPoints = {};
    std::size_t mBuiltPoints = 1;
};

Wandered Wander(const SketchSize& size, std::size_t street, const PointM& start,
                const Direction& direction, double builtM, double bend) {
    const auto stepsOf = [](double lengthM) {
        return std::max<std::size_t>(1,
                                     static_cast<std::size_t>(std::round(lengthM / kStreetStepM)));
    };
    const std::size_t builtSteps = builtM > 0.0 ? stepsOf(builtM) : 0;
    const std::size_t fieldSteps = stepsOf(kFieldRoadM);
    Wandered wandered{.mPoints = {start}, .mBuiltPoints = builtSteps + 1};
    double turn = 0.0;
    Direction heading = direction;
    for (std::size_t step = 0; step < builtSteps + fieldSteps; ++step) {
        const double roll = RollOf(size.mSeed, size.mPhase, GrowthRoll::StreetBend, street, step);
        turn = (turn * kTurnKept) + ((roll - 0.5) * kTurnRolled * bend);
        const Direction turned = Turn(heading, turn);
        heading = Normalised(turned.mEast + (kPullBack * direction.mEast),
                             turned.mNorth + (kPullBack * direction.mNorth));
        const double lengthM = step < builtSteps ? builtM / static_cast<double>(builtSteps)
                                                 : kFieldRoadM / static_cast<double>(fieldSteps);
        wandered.mPoints.push_back(Moved(wandered.mPoints.back(), heading, lengthM));
    }
    return wandered;
}

// Adds `points` to the end of `street`, on the grid, without a point twice in a row. The first
// `builtPoints` of them are built.
void Append(SketchedStreet& street, std::span<const PointM> points, std::size_t builtPoints) {
    for (std::size_t i = 0; i < points.size(); ++i) {
        const GridPoint point = ToGrid(points[i]);
        if (street.mCentreLine.empty() || street.mCentreLine.back() != point) {
            street.mCentreLine.push_back(point);
        }
        if (i + 1 == builtPoints) {
            street.mBuiltPoints = street.mCentreLine.size();
        }
    }
}

SketchedStreet StreetOf(const Wandered& wandered) {
    SketchedStreet street;
    Append(street, wandered.mPoints, wandered.mBuiltPoints);
    return street;
}

// The point `alongM` along the centre line of `street`, which it then holds: a new point when it
// falls between two.
GridPoint HoldPointAlong(SketchedStreet& street, double alongM) {
    Path& line = street.mCentreLine;
    double soFarM = 0.0;
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        const PointM from = ToMetres(line[i]);
        const PointM to = ToMetres(line[i + 1]);
        const double lengthM = DistanceBetweenM(from, to);
        if (soFarM + lengthM < alongM && i + 2 < line.size()) {
            soFarM += lengthM;
            continue;
        }
        const double share = std::clamp((alongM - soFarM) / lengthM, 0.0, 1.0);
        const GridPoint point =
            ToGrid({.mEastM = from.mEastM + ((to.mEastM - from.mEastM) * share),
                    .mNorthM = from.mNorthM + ((to.mNorthM - from.mNorthM) * share)});
        if (point != line[i] && point != line[i + 1]) {
            line.insert(line.begin() + static_cast<std::ptrdiff_t>(i + 1), point);
            if (i + 1 < street.mBuiltPoints) {
                ++street.mBuiltPoints;
            }
        }
        return point;
    }
    return line.back();
}

CentreSketch SketchRoad(const SketchSize& size) {
    const Direction direction =
        PickDirection(RollOf(size.mSeed, size.mPhase, GrowthRoll::FormDirection), 12);
    const double halfM = kRoadLengthM * size.mFactor / 2.0;
    CentreSketch sketch{.mForm = CentreForm::Road};
    sketch.mStreets.push_back(StreetOf(Wander(size, 0, {}, direction, halfM, kRoadBend)));
    sketch.mStreets.push_back(StreetOf(Wander(size, 1, {}, Opposite(direction), halfM, kRoadBend)));
    if (size.mSideRoadBuiltM > 0.0) {
        // Half way along each half, away from the church at the Centre.
        for (std::size_t street = 0; street < 2; ++street) {
            const PointM start = ToMetres(HoldPointAlong(sketch.mStreets[street], halfM / 2.0));
            const Direction out = street == 0 ? LeftOf(direction) : Opposite(LeftOf(direction));
            sketch.mStreets.push_back(
                StreetOf(Wander(size, 2 + street, start, out, size.mSideRoadBuiltM, kRoadBend)));
        }
    }
    // The church stands beside the road at the Centre.
    const bool left = RollOf(size.mSeed, size.mPhase, GrowthRoll::ChurchSide) < 0.5;
    sketch.mChurchDirections.push_back(left ? LeftOf(direction) : Opposite(LeftOf(direction)));
    return sketch;
}

// The directions between `directions` in which to look for the churchyard: the middle of each gap
// between two neighbours round the circle, the widest gap first, and each turned a little.
std::vector<Direction> DirectionsBetween(std::vector<Direction> directions) {
    const Direction east{};
    std::ranges::stable_sort(directions, [&](const Direction& a, const Direction& b) {
        return TurnCounterClockwise(east, a) < TurnCounterClockwise(east, b);
    });
    std::vector<std::pair<double, Direction>> gaps;
    for (std::size_t i = 0; i < directions.size(); ++i) {
        const Direction& from = directions[i];
        const Direction& to = directions[(i + 1) % directions.size()];
        const double gap = TurnCounterClockwise(from, to);
        Direction middle = Normalised(from.mEast + to.mEast, from.mNorth + to.mNorth);
        // Half way round, the sum is no direction; beyond, it points into the other gap.
        if (gap == 2.0) {
            middle = LeftOf(from);
        } else if (gap > 2.0) {
            middle = Opposite(middle);
        }
        gaps.emplace_back(gap, middle);
    }
    std::ranges::stable_sort(gaps, [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<Direction> between;
    for (const auto& gap : gaps) {
        for (const double turn : kChurchTurns) {
            between.push_back(Turn(gap.second, turn));
        }
    }
    return between;
}

CentreSketch SketchCrossing(const SketchSize& size) {
    const Direction first =
        PickDirection(RollOf(size.mSeed, size.mPhase, GrowthRoll::FormDirection), 24);
    const double reachM = size.mCrossingReachM * size.mFactor * kCrossingBuilt;
    const std::size_t streets = size.mCrossingStreets;
    // The Main Street that the rolls are asked about: a later drawing counts on from the last.
    const auto rolled = [&](std::size_t street) {
        return (size.mCrossingDrawing * streets) + street;
    };
    CentreSketch sketch{.mForm = CentreForm::Crossing};
    std::vector<Direction> directions;
    for (std::size_t street = 0; street < streets; ++street) {
        const double turn =
            (RollOf(size.mSeed, size.mPhase, GrowthRoll::StreetDirection, rolled(street)) - 0.5) *
            2.0 * kCrossingTurn;
        directions.push_back(Turn(
            Rotate(first, DirectionRoundCircle(street * kDirectionsRoundCircle / streets)), turn));
    }
    for (std::size_t street = 0; street < streets; ++street) {
        const Direction& direction = directions[street];
        double builtM =
            reachM * (kCrossingBuiltLeast +
                      (kCrossingBuiltSpread *
                       RollOf(size.mSeed, size.mPhase, GrowthRoll::StreetBuilt, rolled(street))));
        PointM start{};
        if (street < 2) {
            // The others branch off these two, on their built part.
            builtM = std::max(builtM, kBranchOffM + kBranchBeyondM);
        } else {
            const std::size_t from =
                Dot(directions[0], direction) >= Dot(directions[1], direction) ? 0 : 1;
            start = ToMetres(HoldPointAlong(sketch.mStreets[from], kBranchOffM));
            builtM = std::max(kStreetStepM, builtM - (kBranchOffM * kBranchShorter));
        }
        sketch.mStreets.push_back(
            StreetOf(Wander(size, rolled(street), start, direction, builtM, 1.0)));
    }
    sketch.mChurchDirections = DirectionsBetween(directions);
    return sketch;
}

// Twice the signed area of a ring of points in metres.
double TwiceAreaSquareM(std::span<const PointM> ring) {
    double twice = 0.0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const PointM& a = ring[i];
        const PointM& b = ring[(i + 1) % ring.size()];
        twice += (a.mEastM * b.mNorthM) - (b.mEastM * a.mNorthM);
    }
    return twice;
}

CentreSketch SketchMarket(const SketchSize& size) {
    const Direction along =
        PickDirection(RollOf(size.mSeed, size.mPhase, GrowthRoll::FormDirection), 24);
    const Direction across = LeftOf(along);
    // The square in its own frame, along and across, crooked, then scaled to its area.
    std::array<PointM, 4> square{};
    for (std::size_t corner = 0; corner < square.size(); ++corner) {
        const auto shift = [&](std::size_t axis) {
            return (RollOf(size.mSeed, size.mPhase, GrowthRoll::MarketCorner, corner, axis) - 0.5) *
                   kMarketCornerSpreadM;
        };
        square.at(corner) = {
            .mEastM = (kMarketCorners.at(corner)[0] * size.mSquare.mLengthM) + shift(0),
            .mNorthM = (kMarketCorners.at(corner)[1] * size.mSquare.mWidthM) + shift(1)};
    }
    const double scale = std::sqrt(2.0 * size.mSquare.mAreaSquareM / TwiceAreaSquareM(square));
    const double halfWidthM = size.mStreetWidthM / 2.0;
    PointM middle{};
    std::array<PointM, 4> ring{};
    for (std::size_t corner = 0; corner < square.size(); ++corner) {
        const PointM& local = square.at(corner);
        const double east = local.mEastM * scale;
        const double north = local.mNorthM * scale;
        middle = Moved(Moved(middle, along, east / 4.0), across, north / 4.0);
        // The centre line runs half a street width beyond the square's edge.
        const double outEast = kMarketCorners.at(corner)[0] < 0.0 ? -halfWidthM : halfWidthM;
        const double outNorth = kMarketCorners.at(corner)[1] < 0.0 ? -halfWidthM : halfWidthM;
        ring.at(corner) = Moved(Moved({}, along, east + outEast), across, north + outNorth);
    }

    CentreSketch sketch{.mForm = CentreForm::Market, .mCentre = ToGrid(middle)};
    std::array<PointM, 4> starts{};
    for (std::size_t side = 0; side < ring.size(); ++side) {
        const PointM& from = ring.at(side);
        const PointM& to = ring.at((side + 1) % ring.size());
        const GridPoint start = ToGrid({.mEastM = (from.mEastM + to.mEastM) / 2.0,
                                        .mNorthM = (from.mNorthM + to.mNorthM) / 2.0});
        starts.at(side) = ToMetres(start);
        SketchedStreet street{.mFrontSides = 1};
        street.mCentreLine = {ToGrid(from), start, ToGrid(to)};
        street.mBuiltPoints = street.mCentreLine.size();
        sketch.mStreets.push_back(std::move(street));
        sketch.mMarketRing.push_back(ToGrid(from));
        sketch.mMarketRing.push_back(start);
    }
    const PointM centre = ToMetres(sketch.mCentre);
    for (std::size_t street = 0; street < kMarketStreets; ++street) {
        const double turn =
            (RollOf(size.mSeed, size.mPhase, GrowthRoll::StreetDirection, street) - 0.5) * 2.0 *
            kMarketStreetTurn;
        const PointM& start = starts.at(street);
        sketch.mStreets.push_back(
            StreetOf(Wander(size, street, start, Turn(DirectionFrom(centre, start), turn),
                            kMarketStreetBuiltM * size.mFactor, 1.0)));
    }
    // The churchyard is looked for across the square, on a side picked by chance first.
    const Direction side =
        RollOf(size.mSeed, size.mPhase, GrowthRoll::ChurchSide) < 0.5 ? across : Opposite(across);
    for (const double turn : kMarketChurchTurns) {
        sketch.mChurchDirections.push_back(Turn(side, turn));
        sketch.mChurchDirections.push_back(Turn(Opposite(side), turn));
    }
    sketch.mMarketAlong = along;
    sketch.mChurchFromM = (size.mSquare.mWidthM * scale / 2.0) + kMarketChurchBeyondM;
    return sketch;
}

CentreSketch SketchGreen(const SketchSize& size) {
    const Direction along =
        PickDirection(RollOf(size.mSeed, size.mPhase, GrowthRoll::FormDirection), 12);
    const Direction across = LeftOf(along);
    const double lengthM = kGreenLengthM * size.mFactor;
    const double bowM =
        (RollOf(size.mSeed, size.mPhase, GrowthRoll::GreenBow) - 0.5) * lengthM * kGreenBow;
    const double widest =
        kGreenWidestLeast +
        (kGreenWidestSpread * RollOf(size.mSeed, size.mPhase, GrowthRoll::GreenWidest));
    const double halfM = (kGreenWidthM + size.mStreetWidthM) / 2.0;

    GreenSketch green;
    std::array<std::vector<PointM>, 2> sides;
    for (std::size_t i = 0; i <= kGreenPoints; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(kGreenPoints);
        const double fromMiddle = t - 0.5;
        const PointM middle = Moved(Moved({}, along, fromMiddle * lengthM), across,
                                    bowM * (1.0 - (4.0 * fromMiddle * fromMiddle)));
        green.mMiddle.push_back(middle);
        const double x = t < widest ? t / widest : (1.0 - t) / (1.0 - widest);
        const double swell =
            (std::sqrt(std::max(0.0, x)) * kGreenSwellRoot) + (x * kGreenSwellLinear);
        for (std::size_t side = 0; side < 2; ++side) {
            const double roll = RollOf(size.mSeed, size.mPhase, GrowthRoll::GreenSide, side, i);
            const double offsetM = swell * halfM * (1.0 + ((roll - 0.5) * kGreenSideSpread));
            sides[side].push_back(Moved(middle, across, side == 0 ? offsetM : -offsetM));
        }
    }
    green.mCentre =
        static_cast<std::size_t>(std::round(static_cast<double>(kGreenPoints) * widest));

    const std::vector<PointM>& middle = green.mMiddle;
    const Wandered first = Wander(size, 0, middle.front(), DirectionFrom(middle[1], middle.front()),
                                  size.mRoadBuiltM, kGreenRoadBend);
    const Wandered second =
        Wander(size, 1, middle.back(), DirectionFrom(middle[kGreenPoints - 1], middle.back()),
               size.mRoadBuiltM, kGreenRoadBend);

    CentreSketch sketch{.mForm = CentreForm::Green, .mCentre = ToGrid(middle[green.mCentre])};
    // One Main Street runs along the left side from the far end to the near one, and on into the
    // fields; the other along the right side the other way. So each one ends in the fields.
    SketchedStreet left;
    std::vector<PointM> leftSide(sides[0].rbegin(), sides[0].rend());
    Append(left, leftSide, leftSide.size());
    left.mGreenPoints = left.mCentreLine.size();
    Append(left, first.mPoints, first.mBuiltPoints);
    SketchedStreet right;
    Append(right, sides[1], sides[1].size());
    right.mGreenPoints = right.mCentreLine.size();
    Append(right, second.mPoints, second.mBuiltPoints);
    sketch.mStreets.push_back(std::move(left));
    sketch.mStreets.push_back(std::move(right));
    if (size.mSideRoadBuiltM > 0.0) {
        // They start at a point that the street along their side holds, so they meet it there.
        for (std::size_t side = 0; side < 2; ++side) {
            const PointM start = ToMetres(ToGrid(sides[side][green.mCentre]));
            sketch.mStreets.push_back(
                StreetOf(Wander(size, 2 + side, start, side == 0 ? across : Opposite(across),
                                size.mSideRoadBuiltM, kGreenRoadBend)));
        }
    }

    for (const PointM& point : sides[0]) {
        green.mBetweenStreets.push_back(ToGrid(point));
    }
    for (std::size_t i = kGreenPoints - 1; i > 0; --i) {
        green.mBetweenStreets.push_back(ToGrid(sides[1][i]));
    }
    sketch.mGreen = std::move(green);
    return sketch;
}

} // namespace

std::optional<CentreForm> FindCentreForm(std::string_view word) noexcept {
    if (word == "green") {
        return CentreForm::Green;
    }
    if (word == "road") {
        return CentreForm::Road;
    }
    if (word == "crossing") {
        return CentreForm::Crossing;
    }
    if (word == "market") {
        return CentreForm::Market;
    }
    return std::nullopt;
}

double RollOf(std::uint64_t seed, std::size_t phase, GrowthRoll roll, std::size_t first,
              std::size_t second) noexcept {
    return ToUnitDouble(
        Hash(seed, StreamId::Growth, phase, static_cast<std::uint64_t>(roll), first, second));
}

double LaneRollOf(std::uint64_t seed, std::size_t phase, GrowthRoll roll,
                  const LaneKey& key) noexcept {
    return ToUnitDouble(Hash(seed, StreamId::Growth, phase, static_cast<std::uint64_t>(roll),
                             key[0], key[1], key[2], key[3]));
}

CentreSketch SketchCentre(CentreForm form, const SketchSize& size) {
    switch (form) {
    case CentreForm::Green:
        return SketchGreen(size);
    case CentreForm::Road:
        return SketchRoad(size);
    case CentreForm::Crossing:
        return SketchCrossing(size);
    case CentreForm::Market:
        return SketchMarket(size);
    }
    return SketchRoad(size);
}

double StreetFrontM(const CentreSketch& sketch) noexcept {
    double frontM = 0.0;
    for (const SketchedStreet& street : sketch.mStreets) {
        for (std::size_t i = 1; i < street.mBuiltPoints; ++i) {
            const double sides =
                i < street.mGreenPoints ? 1.0 : static_cast<double>(street.mFrontSides);
            frontM += DistanceM(street.mCentreLine[i - 1], street.mCentreLine[i]) * sides;
        }
    }
    return frontM;
}

bool MeetOnlyAtSharedPoints(std::span<const SketchedStreet> streets) noexcept {
    for (std::size_t a = 0; a < streets.size(); ++a) {
        const Path& first = streets[a].mCentreLine;
        for (std::size_t b = a; b < streets.size(); ++b) {
            const Path& second = streets[b].mCentreLine;
            for (std::size_t i = 0; i + 1 < first.size(); ++i) {
                // Neighbouring pieces of one street share their common point.
                for (std::size_t j = a == b ? i + 2 : 0; j + 1 < second.size(); ++j) {
                    const SegmentIntersection meet =
                        IntersectSegments(first[i], first[i + 1], second[j], second[j + 1]);
                    if (meet.mContact == SegmentContact::None) {
                        continue;
                    }
                    const bool atEndOfFirst =
                        meet.mPoint == first[i] || meet.mPoint == first[i + 1];
                    const bool atEndOfSecond =
                        meet.mPoint == second[j] || meet.mPoint == second[j + 1];
                    if (a == b || meet.mContact != SegmentContact::Touching || !atEndOfFirst ||
                        !atEndOfSecond) {
                        return false;
                    }
                }
            }
        }
    }
    return true;
}

} // namespace CityGrammar::Detail
