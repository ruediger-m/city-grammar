#include "Buildings/Gables.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Roofs/StraightSkeleton.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// The bounds of the sums: points lie within S = kBuildingSpanGu of each other on each axis, so
// offsets and edges are at most sqrt(2) S long. A dot or cross product of two of them is at most
// 2 S^2, below 2^43 in magnitude, and so is a rectangle's side times its scale. Its area times the
// square of its scale is at most 4 S^4, and that times another square of a scale 8 S^6, below
// 2^127. A side of the building squared, times 400 and a squared scale, stays below 2^94, and a
// cross product squared below 2^86.

namespace CityGrammar::Detail {

namespace {

std::int64_t Dot(const GridVector& a, const GridVector& b) noexcept {
    return (a.mEast * b.mEast) + (a.mNorth * b.mNorth);
}

std::int64_t Cross(const GridVector& a, const GridVector& b) noexcept {
    return (a.mEast * b.mNorth) - (a.mNorth * b.mEast);
}

std::int64_t SquaredLength(const GridVector& v) noexcept {
    return Dot(v, v);
}

// Whether the edge goes on along the line of the edge before it, as SidesAlongLines says.
bool GoesOn(const Ring& outline, std::size_t edge) {
    const std::size_t count = outline.size();
    const GridVector before = EdgeOf(outline, (edge + count - 1) % count);
    const GridVector after = EdgeOf(outline, edge);
    if (Dot(before, after) <= 0) {
        return false;
    }
    const std::int64_t cross = Cross(before, after);
    if (cross == 0) {
        return true;
    }
    // On short edges a grid unit is a real bend, and many of them could go round a corner.
    constexpr std::int64_t kShortestSquareGu = kShortestRoundedEdgeGu * kShortestRoundedEdgeGu;
    if (SquaredLength(before) < kShortestSquareGu || SquaredLength(after) < kShortestSquareGu) {
        return false;
    }
    // Rounding moves a point by at most sqrt(1/2) grid units, and so the line between its
    // neighbours too. So the point of a straight side lies at most sqrt(2) off that line: its
    // distance is |cross| / |chord|, compared as squares.
    const GridVector chord{.mEast = before.mEast + after.mEast,
                           .mNorth = before.mNorth + after.mNorth};
    return Multiply(cross, cross) <= Multiply(2, SquaredLength(chord));
}

// The sides of the building: runs of edges along one line, as the first edge and the count.
struct Run {
    std::size_t mFirst = 0;
    std::size_t mCount = 0;
};

bool SpansAtMost(const Ring& outline, std::int64_t spanGu) {
    const auto [lowEast, highEast] = std::minmax_element(
        outline.begin(), outline.end(),
        [](const GridPoint& a, const GridPoint& b) { return a.mEast < b.mEast; });
    const auto [lowNorth, highNorth] = std::minmax_element(
        outline.begin(), outline.end(),
        [](const GridPoint& a, const GridPoint& b) { return a.mNorth < b.mNorth; });
    return highEast->mEast - lowEast->mEast <= spanGu &&
           highNorth->mNorth - lowNorth->mNorth <= spanGu;
}

std::vector<Run> RunsOf(const Ring& outline) {
    const std::size_t count = outline.size();
    std::size_t start = 0;
    while (start < count && GoesOn(outline, start)) {
        ++start;
    }
    CITY_GRAMMAR_ASSERT(start < count, "an outline isn't one straight line");
    std::vector<Run> runs;
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t edge = (start + i) % count;
        if (runs.empty() || !GoesOn(outline, edge)) {
            runs.push_back({.mFirst = edge, .mCount = 0});
        }
        ++runs.back().mCount;
    }
    return runs;
}

GridVector RunVector(const Ring& outline, const Run& run) {
    GridVector sum;
    for (std::size_t i = 0; i < run.mCount; ++i) {
        const GridVector edge = EdgeOf(outline, (run.mFirst + i) % outline.size());
        sum.mEast += edge.mEast;
        sum.mNorth += edge.mNorth;
    }
    return sum;
}

} // namespace

GridVector EdgeOf(const Ring& outline, std::size_t edge) {
    const GridPoint& from = outline[edge];
    const GridPoint& to = outline[(edge + 1) % outline.size()];
    return {.mEast = to.mEast - from.mEast, .mNorth = to.mNorth - from.mNorth};
}

std::size_t CornersOf(const Ring& outline) {
    return RunsOf(outline).size();
}

std::vector<EdgeSide> SidesAlongLines(const Ring& outline, std::span<const EdgeSide> sides) {
    CITY_GRAMMAR_ASSERT(sides.size() == outline.size(), "one side per edge");
    std::vector<EdgeSide> result(sides.begin(), sides.end());
    for (const Run& run : RunsOf(outline)) {
        EdgeSide side = EdgeSide::Other;
        for (std::size_t i = 0; i < run.mCount; ++i) {
            const EdgeSide own = sides[(run.mFirst + i) % sides.size()];
            if (own == EdgeSide::SharedWall ||
                (own == EdgeSide::Street && side != EdgeSide::SharedWall)) {
                side = own;
            }
        }
        for (std::size_t i = 0; i < run.mCount; ++i) {
            result[(run.mFirst + i) % sides.size()] = side;
        }
    }
    return result;
}

Ridge RidgeOf(const Ring& outline, std::span<const EdgeSide> sides) {
    CITY_GRAMMAR_ASSERT(sides.size() == outline.size(), "one side per edge");
    CITY_GRAMMAR_ASSERT(!outline.empty() && SpansAtMost(outline, kBuildingSpanGu),
                        "an outline spans at most kBuildingSpanGu");
    const GridPoint& origin = outline.front();
    bool found = false;
    Int128 bestArea;
    std::int64_t bestScaleSquared = 1;
    std::int64_t bestAlong = 0;
    std::int64_t bestAcross = 0;
    GridVector bestEdge;
    for (std::size_t edge = 0; edge < outline.size(); ++edge) {
        const GridVector d = EdgeOf(outline, edge);
        std::int64_t alongLow = 0;
        std::int64_t alongHigh = 0;
        std::int64_t acrossLow = 0;
        std::int64_t acrossHigh = 0;
        for (const GridPoint& point : outline) {
            const GridVector offset{.mEast = point.mEast - origin.mEast,
                                    .mNorth = point.mNorth - origin.mNorth};
            alongLow = std::min(alongLow, Dot(offset, d));
            alongHigh = std::max(alongHigh, Dot(offset, d));
            acrossLow = std::min(acrossLow, Cross(d, offset));
            acrossHigh = std::max(acrossHigh, Cross(d, offset));
        }
        // Both sides are scaled by the edge's length, so the area by its square.
        const std::int64_t along = alongHigh - alongLow;
        const std::int64_t across = acrossHigh - acrossLow;
        const Int128 area = Multiply(along, across);
        const std::int64_t scaleSquared = SquaredLength(d);
        if (!found || area * Int128(bestScaleSquared) < bestArea * Int128(scaleSquared)) {
            found = true;
            bestArea = area;
            bestScaleSquared = scaleSquared;
            bestAlong = along;
            bestAcross = across;
            bestEdge = d;
        }
    }
    GridVector direction = bestEdge;
    if (bestAlong < bestAcross) {
        direction = {.mEast = -bestEdge.mNorth, .mNorth = bestEdge.mEast};
    } else if (bestAlong == bestAcross) {
        const auto street = std::find(sides.begin(), sides.end(), EdgeSide::Street);
        direction = EdgeOf(
            outline, street == sides.end() ? 0 : static_cast<std::size_t>(street - sides.begin()));
    }
    return {.mEast = direction.mEast,
            .mNorth = direction.mNorth,
            .mDepthTimesScaleSquareGu = std::min(bestAlong, bestAcross),
            .mScaleSquaredSquareGu = bestScaleSquared};
}

bool IsDeeperThan(const Ridge& ridge, std::int64_t depthGu) noexcept {
    return Multiply(ridge.mDepthTimesScaleSquareGu, ridge.mDepthTimesScaleSquareGu) >
           Multiply(depthGu, depthGu) * Int128(ridge.mScaleSquaredSquareGu);
}

std::vector<EdgeSpeed> GabledSpeeds(const Ring& outline, std::span<const EdgeSide> sides,
                                    const Ridge& ridge) {
    CITY_GRAMMAR_ASSERT(sides.size() == outline.size(), "one side per edge");
    CITY_GRAMMAR_ASSERT(SpansAtMost(outline, kBuildingSpanGu),
                        "an outline spans at most kBuildingSpanGu");
    const std::vector<Run> runs = RunsOf(outline);
    // |D| >= 0.45 depth, as 400 |D|^2 scale^2 >= 81 (depth scale)^2.
    const Int128 depthSquared =
        Multiply(ridge.mDepthTimesScaleSquareGu, ridge.mDepthTimesScaleSquareGu);
    const auto longEnough = [&](const GridVector& side) {
        return Multiply(400 * SquaredLength(side), ridge.mScaleSquaredSquareGu) >=
               Int128(81) * depthSquared;
    };
    // |cos| < 0.6, as 25 (D.r)^2 < 9 |D|^2 |r|^2.
    const auto across = [](const GridVector& side, const GridVector& direction) {
        const std::int64_t dot = Dot(side, direction);
        return Int128(25) * Multiply(dot, dot) <
               Int128(9) * Multiply(SquaredLength(side), SquaredLength(direction));
    };
    GridVector direction{.mEast = ridge.mEast, .mNorth = ridge.mNorth};
    bool sharedAcross = false;
    bool sharedAlong = false;
    for (const Run& run : runs) {
        const GridVector side = RunVector(outline, run);
        if (sides[run.mFirst] == EdgeSide::SharedWall && longEnough(side)) {
            (across(side, direction) ? sharedAcross : sharedAlong) = true;
        }
    }
    if (sharedAlong && !sharedAcross) {
        direction = {.mEast = -direction.mNorth, .mNorth = direction.mEast};
    }
    const bool onlySharedWalls = sharedAlong && sharedAcross;
    std::vector<EdgeSpeed> speeds(outline.size(), EdgeSpeed::Pitched);
    for (const Run& run : runs) {
        const GridVector side = RunVector(outline, run);
        const bool vertical = sides[run.mFirst] == EdgeSide::SharedWall ||
                              (!onlySharedWalls && longEnough(side) && across(side, direction));
        for (std::size_t i = 0; i < run.mCount; ++i) {
            speeds[(run.mFirst + i) % speeds.size()] =
                vertical ? EdgeSpeed::Vertical : EdgeSpeed::Pitched;
        }
    }
    return speeds;
}

std::vector<EdgeSpeed> HippedSpeeds(std::span<const EdgeSide> sides) {
    std::vector<EdgeSpeed> speeds;
    speeds.reserve(sides.size());
    for (const EdgeSide side : sides) {
        speeds.push_back(side == EdgeSide::SharedWall ? EdgeSpeed::Vertical : EdgeSpeed::Pitched);
    }
    return speeds;
}

} // namespace CityGrammar::Detail
