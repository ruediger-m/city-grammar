#include "Layout/Rounding.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/LayoutCheck.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

constexpr std::size_t kLeastCorners = 3;

// Cuts off the loops of `ring` that rounding explains, where it passes the same point twice.
void CutLoopsAtRepeatedPoints(Ring& ring) {
    const auto magnitude = [](const Int128& value) {
        return value.Sign() < 0 ? -value : value;
    };
    bool cut = true;
    while (cut && ring.size() > kLeastCorners) {
        cut = false;
        for (std::size_t first = 0; first < ring.size() && !cut; ++first) {
            for (std::size_t second = first + 1; second < ring.size() && !cut; ++second) {
                if (ring[first] != ring[second]) {
                    continue;
                }
                Ring inner(ring.begin() + static_cast<std::ptrdiff_t>(first),
                           ring.begin() + static_cast<std::ptrdiff_t>(second));
                Ring outer(ring.begin(), ring.begin() + static_cast<std::ptrdiff_t>(first));
                outer.insert(outer.end(), ring.begin() + static_cast<std::ptrdiff_t>(second),
                             ring.end());
                if (magnitude(TwiceSignedArea(inner)) > magnitude(TwiceSignedArea(outer))) {
                    std::swap(inner, outer);
                }
                // OffsetRings, under IsRounding, wants an outer ring counter-clockwise, and a loop
                // that is twisted against the ring runs clockwise.
                if (TwiceSignedArea(inner).Sign() < 0) {
                    std::ranges::reverse(inner);
                }
                if (inner.size() >= kLeastCorners && !IsRounding(Rings{inner})) {
                    return;
                }
                ring = std::move(outer);
                cut = true;
            }
        }
    }
}

// Drops corners of `ring` until it is simple, each time one at an end of the two edges that
// FindDefect names: the one that spans the smallest triangle with its neighbours, the first of them
// when two are as small. Returns false when a triangle would be more than rounding, or when fewer
// than kLeastCorners corners would stay.
bool DropCornersAtDefects(Ring& ring) {
    while (const std::optional<RingDefect> defect = FindDefect(ring)) {
        const std::size_t count = ring.size();
        if (count <= kLeastCorners) {
            return false;
        }
        const auto triangle = [&ring, count](std::size_t corner) {
            return Ring{ring[(corner + count - 1) % count], ring[corner],
                        ring[(corner + 1) % count]};
        };
        const auto twiceArea = [&triangle](std::size_t corner) {
            const Ring corners = triangle(corner);
            return std::abs(TwiceSignedArea(corners[0], corners[1], corners[2]));
        };
        std::array<std::size_t, 4> corners = {defect->mFirst, (defect->mFirst + 1) % count,
                                              defect->mSecond, (defect->mSecond + 1) % count};
        std::ranges::sort(corners);
        const std::size_t corner = *std::ranges::min_element(corners, {}, twiceArea);
        Ring dropped = triangle(corner);
        if (TwiceSignedArea(dropped).Sign() < 0) {
            std::ranges::reverse(dropped);
        }
        if (twiceArea(corner) != 0 && !IsRounding(Rings{dropped})) {
            return false;
        }
        ring.erase(ring.begin() + static_cast<std::ptrdiff_t>(corner));
    }
    return true;
}

} // namespace

bool WithinRounding(const GridPoint& a, const GridPoint& b) noexcept {
    return std::abs(a.mEast - b.mEast) <= kRoundingGu &&
           std::abs(a.mNorth - b.mNorth) <= kRoundingGu;
}

bool IsRounding(const Rings& area) noexcept {
    if (area.empty()) {
        return true;
    }
    const std::optional<Rings> shrunk = OffsetRings(area, -kRoundingGu, OffsetJoin::Mitre);
    return shrunk.has_value() && shrunk->empty();
}

void CutRoundingLoops(Ring& ring) {
    CutLoopsAtRepeatedPoints(ring);
    if (ring.size() < kLeastCorners || !FindDefect(ring).has_value()) {
        return;
    }
    // Rounding can also twist the ring where no point repeats: a corner moves across an edge near
    // it, or onto it. A union takes the ring apart there. When Clipper2 fails, which on the grid is
    // our bug, the ring stays as it is.
    std::optional<std::vector<Rings>> areas =
        BooleanAreas(BooleanOperation::Union, std::span(&ring, 1), {});
    if (!areas.has_value() || areas->empty()) {
        return;
    }
    const auto largest = std::ranges::max_element(
        *areas, {}, [](const Rings& area) { return TwiceSignedArea(area.front()); });
    Ring kept = std::move(largest->front());
    // Holes and other areas are loops too.
    largest->erase(largest->begin());
    for (Rings& area : *areas) {
        for (Ring& loop : area) {
            if (TwiceSignedArea(loop).Sign() < 0) {
                std::ranges::reverse(loop);
            }
            if (!IsRounding(Rings{loop})) {
                return;
            }
        }
    }
    // The points where the union took the ring apart are rounded too, and can repeat one.
    CutLoopsAtRepeatedPoints(kept);
    // The union leaves a corner that only touches another edge as it is, and a point it rounds can
    // land beyond an edge again.
    Ring simple = kept;
    if (DropCornersAtDefects(simple)) {
        kept = std::move(simple);
    }
    ring = std::move(kept);
}

std::vector<Ring> PartsWhereItMeetsItself(const Ring& ring) {
    std::vector<Ring> parts;
    std::vector<Ring> open = {ring};
    // Each cut makes two loops of one ring, so a ring needs fewer cuts than it has points.
    std::size_t cutsLeft = ring.size();
    while (!open.empty()) {
        Ring loop = std::move(open.back());
        open.pop_back();
        const auto repeats = std::ranges::unique(loop);
        loop.erase(repeats.begin(), repeats.end());
        while (loop.size() > 1 && loop.front() == loop.back()) {
            loop.pop_back();
        }
        if (loop.size() < kLeastCorners) {
            continue;
        }
        const std::optional<RingDefect> defect = FindDefect(loop);
        if (!defect.has_value() || cutsLeft == 0) {
            if (TwiceSignedArea(loop).Sign() > 0) {
                parts.push_back(std::move(loop));
            }
            continue;
        }
        --cutsLeft;
        // No point repeats the next, so two edges meet: the ring runs from their common point to it
        // twice.
        const std::size_t count = loop.size();
        const std::size_t first = defect->mFirst;
        const std::size_t second = defect->mSecond;
        const GridPoint meet = IntersectSegments(loop[first], loop[(first + 1) % count],
                                                 loop[second], loop[(second + 1) % count])
                                   .mPoint;
        const auto at = [&loop](std::size_t index) {
            return loop.begin() + static_cast<std::ptrdiff_t>(index);
        };
        Ring inner = {meet};
        inner.insert(inner.end(), at(first + 1), at(second + 1));
        Ring outer = {meet};
        outer.insert(outer.end(), at(second + 1), loop.end());
        outer.insert(outer.end(), loop.begin(), at(first + 1));
        open.push_back(std::move(inner));
        open.push_back(std::move(outer));
    }
    return parts;
}

} // namespace CityGrammar::Detail
