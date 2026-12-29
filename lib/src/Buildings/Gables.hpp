#pragma once

#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Roofs/StraightSkeleton.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Which way a building's ridge runs, how deep the building is, and which of its edges are gables.
// Every question here has an exact answer from the grid, so a building gets the same gables however
// it is moved, mirrored or turned by a right angle.

namespace CityGrammar::Detail {

/// How far a Building's mOutline may span, east and north: 1.5 * 2^20 grid units, 1536 m, far more
/// than any building. It keeps the sums of Gables.cpp within 128 bits.
inline constexpr std::int64_t kBuildingSpanGu = 3 * (std::int64_t{1} << 19);

/// The shortest edge, in grid units, a quarter of a metre, that can go on along a line it is only
/// rounded off (SidesAlongLines).
inline constexpr std::int64_t kShortestRoundedEdgeGu = 256;

/// A direction or an offset on the grid, in grid units east and north.
struct GridVector {
    std::int64_t mEast = 0;
    std::int64_t mNorth = 0;
};

/// Edge `edge` of an outline, from its point to the next one. Precondition: `edge` is below the
/// outline's size.
[[nodiscard]] GridVector EdgeOf(const Ring& outline, std::size_t edge);

/// The ridge of a building and its depth, from the smallest rectangle around its outline that has
/// a side along one of its edges. The ridge follows the rectangle's longer side, and its shorter
/// side is the depth.
struct Ridge {
    /// The ridge's direction in grid units east and north, of any length but zero.
    std::int64_t mEast = 1;
    std::int64_t mNorth = 0;
    /// The depth in grid units is mDepthTimesScaleSquareGu / sqrt(mScaleSquaredSquareGu), kept
    /// apart so that it is compared exactly. The scale is the length of the edge the rectangle lies
    /// along, in grid units, so both are square grid units.
    std::int64_t mDepthTimesScaleSquareGu = 0;
    std::int64_t mScaleSquaredSquareGu = 1;
};

/// Whether edge `edge` of an outline goes on along the line of the edge before it, so that the
/// point between them is no corner: where they point the same way and the point lies on the line
/// between its neighbours, or at most sqrt(2) grid units off it, rounded to the grid, while both
/// edges are at least kShortestRoundedEdgeGu long. SidesAlongLines, CornersOf and
/// MakeBuildingAdditions ask this.
/// Precondition: `edge` is below the outline's size, and the outline is one MakeStraightSkeleton
/// takes.
[[nodiscard]] bool GoesOnAlongLine(const Ring& outline, std::size_t edge);

/// The sides of an outline's edges for its roof: edges along one straight line form one side of
/// the building and take one side. That is a shared wall if any of them is one, else at the street
/// if any of them is, else other. MakeStraightSkeleton and MakeProfiledRoof ask the same of edges
/// along one line. Two edges also lie along one line where only the rounding to the grid bends
/// them, as on most sides of a turned building that have a point in the middle: where that point
/// lies at most sqrt(2) grid units off the line between its neighbours, and both edges are at least
/// kShortestRoundedEdgeGu long. Otherwise the slope beside a shared wall would cut the wall off at
/// the eaves. Precondition: `sides` has one entry per edge, and the outline is one
/// MakeStraightSkeleton takes.
[[nodiscard]] std::vector<EdgeSide> SidesAlongLines(const Ring& outline,
                                                    std::span<const EdgeSide> sides);

/// How many corners an outline has: its points but those in the middle of a side, where one edge
/// goes on along the line of the one before it, as SidesAlongLines says. Precondition: the outline
/// is one MakeStraightSkeleton takes.
[[nodiscard]] std::size_t CornersOf(const Ring& outline);

/// The ridge of an outline. Of rectangles equally small, the one along the edge that comes first
/// counts. Where that rectangle is a square, the ridge follows the first edge at the street, or the
/// first edge where none is. Preconditions: the outline is one MakeStraightSkeleton takes, it spans
/// at most kBuildingSpanGu east and north, and `sides` has one entry per edge.
[[nodiscard]] Ridge RidgeOf(const Ring& outline, std::span<const EdgeSide> sides);

/// Whether a ridge's building is deeper than `depthGu` grid units, exactly.
[[nodiscard]] bool IsDeeperThan(const Ridge& ridge, std::int64_t depthGu) noexcept;

/// The speeds of a gabled roof's edges: Vertical for a gable or a shared wall, Pitched for one that
/// slopes. An edge runs across the ridge where the dot product of their unit vectors lies strictly
/// between -0.6 and 0.6, and along it otherwise. Only sides of the building at least 0.45 of the
/// depth long count, so small steps don't become gables: edges along one line count as one side.
/// Shared walls are always Vertical. If every long enough shared wall runs along the ridge, the
/// ridge turns by a right angle, as on a pair of houses. If some run along it and some across, as
/// on a corner house, only the shared walls are Vertical. Otherwise every long enough side across
/// the ridge is a gable, and every other edge slopes. Preconditions: as for RidgeOf, with `sides`
/// from SidesAlongLines and `ridge` from RidgeOf.
[[nodiscard]] std::vector<EdgeSpeed>
GabledSpeeds(const Ring& outline, std::span<const EdgeSide> sides, const Ridge& ridge);

/// The speeds of a hipped roof's edges: Vertical for a shared wall, Pitched for every other edge.
[[nodiscard]] std::vector<EdgeSpeed> HippedSpeeds(std::span<const EdgeSide> sides);

} // namespace CityGrammar::Detail
