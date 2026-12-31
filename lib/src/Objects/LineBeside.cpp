#include "Objects/LineBeside.hpp"

#include "Geometry/Grid.hpp"
#include "Objects/CutSheet.hpp"

#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// A point or a direction on the ground, in metres east and north.
struct Flat {
    double mEast = 0.0;
    double mNorth = 0.0;
};

// An edge of a line: its start and its end moved to the right, and its direction of unit length.
struct MovedEdge {
    Flat mFrom;
    Flat mTo;
    Flat mAlong;
    bool mLeftOut = false;
};

// Where the moved edges `before` and `after` meet: where their lines cross, at most twice the
// distance `awayM` from `corner`, the point between them on the line itself, or between their ends
// when they run almost the same way or back.
Flat MeetingOf(const MovedEdge& before, const MovedEdge& after, const Flat& corner,
               double awayM) noexcept {
    const Flat middle{.mEast = (before.mTo.mEast + after.mFrom.mEast) / 2.0,
                      .mNorth = (before.mTo.mNorth + after.mFrom.mNorth) / 2.0};
    const double sine =
        (before.mAlong.mEast * after.mAlong.mNorth) - (before.mAlong.mNorth * after.mAlong.mEast);
    if (std::abs(sine) < kLeastTurn) {
        return middle;
    }
    const double east = after.mFrom.mEast - before.mTo.mEast;
    const double north = after.mFrom.mNorth - before.mTo.mNorth;
    const double alongM = ((east * after.mAlong.mNorth) - (north * after.mAlong.mEast)) / sine;
    const Flat crossing{.mEast = before.mTo.mEast + (before.mAlong.mEast * alongM),
                        .mNorth = before.mTo.mNorth + (before.mAlong.mNorth * alongM)};
    const double fromEast = crossing.mEast - corner.mEast;
    const double fromNorth = crossing.mNorth - corner.mNorth;
    const double farM = std::sqrt((fromEast * fromEast) + (fromNorth * fromNorth));
    const double mostM = 2.0 * std::abs(awayM);
    if (farM <= mostM) {
        return crossing;
    }
    return {.mEast = corner.mEast + (fromEast * (mostM / farM)),
            .mNorth = corner.mNorth + (fromNorth * (mostM / farM))};
}

} // namespace

Path LineBeside(std::span<const GridPoint> line, LineEnds ends, double awayM) {
    const bool loop = ends == LineEnds::Loop;
    const std::size_t pointCount = line.size();
    const std::size_t edgeCount = loop ? pointCount : pointCount - 1;
    // In metres from the first point, which keeps the numbers small.
    const GridPoint& zero = line.front();
    std::vector<Flat> points;
    points.reserve(pointCount);
    for (const GridPoint& point : line) {
        points.push_back({.mEast = GuToMetres(point.mEast - zero.mEast),
                          .mNorth = GuToMetres(point.mNorth - zero.mNorth)});
    }
    std::vector<MovedEdge> edges(edgeCount);
    for (std::size_t i = 0; i < edgeCount; ++i) {
        const Flat& from = points[i];
        const Flat& to = points[(i + 1) % pointCount];
        const double east = to.mEast - from.mEast;
        const double north = to.mNorth - from.mNorth;
        const double lengthM = std::sqrt((east * east) + (north * north));
        if (lengthM < kShortEdgeM) {
            edges[i].mLeftOut = true;
            continue;
        }
        const Flat along{.mEast = east / lengthM, .mNorth = north / lengthM};
        const Flat moved{.mEast = along.mNorth * awayM, .mNorth = -along.mEast * awayM};
        edges[i] = {
            .mFrom = {.mEast = from.mEast + moved.mEast, .mNorth = from.mNorth + moved.mNorth},
            .mTo = {.mEast = to.mEast + moved.mEast, .mNorth = to.mNorth + moved.mNorth},
            .mAlong = along};
    }

    std::vector<Flat> beside(pointCount);
    while (true) {
        std::vector<std::size_t> left;
        for (std::size_t i = 0; i < edgeCount; ++i) {
            if (!edges[i].mLeftOut) {
                left.push_back(i);
            }
        }
        if (left.empty()) {
            return Path(line.begin(), line.end());
        }
        // Each point between two edges that are left goes where those meet, together with the
        // points of the edges left out between them.
        if (!loop) {
            for (std::size_t point = 0; point <= left.front(); ++point) {
                beside[point] = edges[left.front()].mFrom;
            }
            for (std::size_t point = left.back() + 1; point < pointCount; ++point) {
                beside[point] = edges[left.back()].mTo;
            }
        }
        for (std::size_t i = loop ? 0 : 1; i < left.size(); ++i) {
            const std::size_t before = left[(i + left.size() - 1) % left.size()];
            const std::size_t after = left[i];
            const std::size_t first = (before + 1) % pointCount;
            const Flat corner{.mEast = (points[first].mEast + points[after].mEast) / 2.0,
                              .mNorth = (points[first].mNorth + points[after].mNorth) / 2.0};
            const Flat meeting = MeetingOf(edges[before], edges[after], corner, awayM);
            for (std::size_t point = first; point != after; point = (point + 1) % pointCount) {
                beside[point] = meeting;
            }
            beside[after] = meeting;
        }
        // Leave out the edge that turned round the furthest, and look again.
        std::optional<std::size_t> worst;
        double leastM = kOnCutM;
        for (const std::size_t i : left) {
            const Flat& from = beside[i];
            const Flat& to = beside[(i + 1) % pointCount];
            const double lengthM = ((to.mEast - from.mEast) * edges[i].mAlong.mEast) +
                                   ((to.mNorth - from.mNorth) * edges[i].mAlong.mNorth);
            if (lengthM < leastM) {
                leastM = lengthM;
                worst = i;
            }
        }
        if (!worst.has_value() || left.size() <= 3) {
            break;
        }
        edges[*worst].mLeftOut = true;
    }

    Path result;
    result.reserve(pointCount);
    for (const Flat& point : beside) {
        result.push_back({.mEast = zero.mEast + MetresToGu(point.mEast),
                          .mNorth = zero.mNorth + MetresToGu(point.mNorth)});
    }
    return result;
}

} // namespace CityGrammar::Detail
