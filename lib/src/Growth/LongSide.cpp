#include "Growth/LongSide.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/Directions.hpp"
#include "Growth/PieceStreets.hpp"

#include <cmath>
#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The cosines between two directions above which they count as the same, and below which as at
// right angles, so that BestLongSide tries them once: about 6 degrees.
constexpr double kSameDirectionCosine = 0.995;
constexpr double kRightAngleCosine = 0.1;

// The points of `ring` from `from` to before `to`, counted round it, without those that lie less
// than kCornerToleranceM off the line between the kept ones: Douglas and Peucker's way.
void KeepCorners(std::span<const PointM> ring, std::size_t from, std::size_t to,
                 std::vector<PointM>& kept) {
    const std::size_t count = ring.size();
    const PointM& a = ring[from % count];
    const PointM& b = ring[to % count];
    std::optional<std::size_t> furthest;
    double furthestM = kCornerToleranceM;
    for (std::size_t i = from + 1; i < to; ++i) {
        const PointM& point = ring[i % count];
        const double offM = DistanceBetweenM(point, NearestOnSegment(point, a, b));
        if (offM > furthestM) {
            furthestM = offM;
            furthest = i;
        }
    }
    if (!furthest.has_value()) {
        kept.push_back(a);
        return;
    }
    KeepCorners(ring, from, *furthest, kept);
    KeepCorners(ring, *furthest, to, kept);
}

// How many corners of `block` are sharp, and one more when it has fewer than four.
std::size_t BadCorners(std::span<const PointM> block) {
    std::vector<PointM> corners;
    if (block.size() < 4) {
        corners.assign(block.begin(), block.end());
    } else {
        std::size_t far = 0;
        double farM = 0.0;
        for (std::size_t i = 0; i < block.size(); ++i) {
            const double distanceM = DistanceBetweenM(block[i], block[0]);
            if (distanceM > farM) {
                farM = distanceM;
                far = i;
            }
        }
        KeepCorners(block, 0, far, corners);
        KeepCorners(block, far, block.size(), corners);
    }
    const std::size_t count = corners.size();
    std::size_t bad = count < 4 ? 1U : 0U;
    for (std::size_t i = 0; i < count; ++i) {
        const PointM& corner = corners[i];
        const Direction back = DirectionFrom(corner, corners[(i + count - 1) % count]);
        const Direction on = DirectionFrom(corner, corners[(i + 1) % count]);
        if (Dot(back, on) > kSharpCornerCosine) {
            ++bad;
        }
    }
    return bad;
}

} // namespace

Direction EdgeDirection(const StreetPiece& piece, std::size_t edge) noexcept {
    const Ring& ring = piece.mRing;
    return DirectionFrom(ToMetres(ring[edge]), ToMetres(ring[(edge + 1) % ring.size()]));
}

std::size_t BestLongSide(const StreetPiece& piece, std::size_t firstEdge,
                         std::span<const bool> onMainStreetOfEachEdge,
                         const std::function<PieceStreets(const Direction&)>& layOut) {
    const Ring& ring = piece.mRing;
    CITY_GRAMMAR_ASSERT(firstEdge < ring.size() && onMainStreetOfEachEdge.size() == ring.size(),
                        "BestLongSide needs an edge to start from and one entry for each edge");
    std::vector<std::size_t> edges = {firstEdge};
    for (std::size_t edge = 0; edge < ring.size(); ++edge) {
        if (edge == firstEdge ||
            !(DistanceM(ring[edge], ring[(edge + 1) % ring.size()]) > kLongSideEdgeM)) {
            continue;
        }
        bool tried = false;
        for (const std::size_t other : edges) {
            const double cosine =
                std::abs(Dot(EdgeDirection(piece, edge), EdgeDirection(piece, other)));
            tried = tried || cosine > kSameDirectionCosine || cosine < kRightAngleCosine;
        }
        if (!tried) {
            edges.push_back(edge);
        }
    }
    if (edges.size() < 2) {
        return firstEdge;
    }
    std::size_t best = firstEdge;
    std::optional<double> bestScore;
    for (const std::size_t edge : edges) {
        const PieceStreets streets = layOut(EdgeDirection(piece, edge));
        std::size_t blocks = 0;
        std::size_t bad = 0;
        for (const std::vector<PointM>& block : streets.mBlocksM) {
            if (block.size() >= 3) {
                ++blocks;
                bad += BadCorners(block);
            }
        }
        if (blocks == 0) {
            continue;
        }
        double score = static_cast<double>(bad) / static_cast<double>(blocks);
        if (edge != firstEdge) {
            score += onMainStreetOfEachEdge[edge] ? kLongSideBetterOnMainStreet : kLongSideBetter;
        }
        if (!bestScore.has_value() || score < *bestScore) {
            bestScore = score;
            best = edge;
        }
    }
    return best;
}

} // namespace CityGrammar::Detail
