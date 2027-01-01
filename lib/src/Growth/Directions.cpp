#include "Growth/Directions.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Grid.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The cosines of 0, 15, 30, 45, 60, 75 and 90 degrees, from square roots alone (ADR 0001).
std::array<double, 7> QuarterCosines() noexcept {
    const double root2 = std::sqrt(2.0);
    const double root3 = std::sqrt(3.0);
    const double root6 = std::sqrt(6.0);
    return {1.0, (root6 + root2) / 4.0, root3 / 2.0, root2 / 2.0, 0.5, (root6 - root2) / 4.0, 0.0};
}

} // namespace

Direction DirectionRoundCircle(std::size_t step) noexcept {
    static const std::array<double, 7> cosines = QuarterCosines();
    const std::size_t inCircle = step % kDirectionsRoundCircle;
    const std::size_t quarter = inCircle / 6;
    const std::size_t inQuarter = inCircle % 6;
    const Direction first{.mEast = cosines[inQuarter], .mNorth = cosines[6 - inQuarter]};
    Direction turned = first;
    for (std::size_t i = 0; i < quarter; ++i) {
        turned = LeftOf(turned);
    }
    return turned;
}

Direction Normalised(double east, double north) noexcept {
    const double length = std::sqrt((east * east) + (north * north));
    if (!(length > 0.0)) {
        return {};
    }
    return {.mEast = east / length, .mNorth = north / length};
}

Direction LeftOf(const Direction& direction) noexcept {
    return {.mEast = -direction.mNorth, .mNorth = direction.mEast};
}

Direction Opposite(const Direction& direction) noexcept {
    return {.mEast = -direction.mEast, .mNorth = -direction.mNorth};
}

Direction Turn(const Direction& direction, double part) noexcept {
    return Normalised(direction.mEast - (part * direction.mNorth),
                      direction.mNorth + (part * direction.mEast));
}

Direction Rotate(const Direction& direction, const Direction& by) noexcept {
    return Normalised((direction.mEast * by.mEast) - (direction.mNorth * by.mNorth),
                      (direction.mEast * by.mNorth) + (direction.mNorth * by.mEast));
}

double Dot(const Direction& a, const Direction& b) noexcept {
    return (a.mEast * b.mEast) + (a.mNorth * b.mNorth);
}

double Cross(const Direction& a, const Direction& b) noexcept {
    return (a.mEast * b.mNorth) - (a.mNorth * b.mEast);
}

double TurnCounterClockwise(const Direction& from, const Direction& to) noexcept {
    // The diamond angle of `to` in the frame of `from`: it grows with the angle, from 0 to 4.
    const double x = Dot(from, to);
    const double y = Cross(from, to);
    const double sum = std::abs(x) + std::abs(y);
    if (!(sum > 0.0)) {
        return 0.0;
    }
    if (y >= 0.0) {
        return x >= 0.0 ? y / sum : 1.0 - (x / sum);
    }
    return x < 0.0 ? 2.0 - (y / sum) : 3.0 + (x / sum);
}

Direction PickDirection(double roll, std::size_t steps) noexcept {
    CITY_GRAMMAR_ASSERT(steps > 0 && steps <= kDirectionsRoundCircle,
                        "PickDirection takes 1 to 24 steps");
    const double scaled = roll * static_cast<double>(steps);
    std::size_t step = static_cast<std::size_t>(std::floor(scaled));
    if (step >= steps) {
        step = steps - 1;
    }
    // The tangent of 15 degrees, so that the turn stays within the step.
    const double tangent15 = 2.0 - std::sqrt(3.0);
    return Turn(DirectionRoundCircle(step), (scaled - static_cast<double>(step)) * tangent15);
}

PointM Moved(const PointM& point, const Direction& direction, double lengthM) noexcept {
    return {.mEastM = point.mEastM + (direction.mEast * lengthM),
            .mNorthM = point.mNorthM + (direction.mNorth * lengthM)};
}

Direction DirectionFrom(const PointM& from, const PointM& to) noexcept {
    return Normalised(to.mEastM - from.mEastM, to.mNorthM - from.mNorthM);
}

double DistanceBetweenM(const PointM& a, const PointM& b) noexcept {
    const double east = b.mEastM - a.mEastM;
    const double north = b.mNorthM - a.mNorthM;
    return std::sqrt((east * east) + (north * north));
}

PointM Mix(const PointM& a, const PointM& b, double share) noexcept {
    return {.mEastM = a.mEastM + ((b.mEastM - a.mEastM) * share),
            .mNorthM = a.mNorthM + ((b.mNorthM - a.mNorthM) * share)};
}

double LengthM(std::span<const PointM> points) noexcept {
    double lengthM = 0.0;
    for (std::size_t i = 1; i < points.size(); ++i) {
        lengthM += DistanceBetweenM(points[i - 1], points[i]);
    }
    return lengthM;
}

PointM NearestOnSegment(const PointM& point, const PointM& a, const PointM& b) noexcept {
    const double alongEast = b.mEastM - a.mEastM;
    const double alongNorth = b.mNorthM - a.mNorthM;
    const double squared = (alongEast * alongEast) + (alongNorth * alongNorth);
    if (!(squared > 0.0)) {
        return a;
    }
    const double share = std::clamp(
        (((point.mEastM - a.mEastM) * alongEast) + ((point.mNorthM - a.mNorthM) * alongNorth)) /
            squared,
        0.0, 1.0);
    return {.mEastM = a.mEastM + (alongEast * share), .mNorthM = a.mNorthM + (alongNorth * share)};
}

GridPoint ToGrid(const PointM& point) noexcept {
    return {.mEast = MetresToGu(point.mEastM), .mNorth = MetresToGu(point.mNorthM)};
}

PointM ToMetres(const GridPoint& point) noexcept {
    return {.mEastM = GuToMetres(point.mEast), .mNorthM = GuToMetres(point.mNorth)};
}

std::vector<PointM> InMetres(std::span<const GridPoint> points) {
    std::vector<PointM> metres;
    metres.reserve(points.size());
    for (const GridPoint& point : points) {
        metres.push_back(ToMetres(point));
    }
    return metres;
}

} // namespace CityGrammar::Detail
