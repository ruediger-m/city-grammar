#include "Layout/Rounding.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/LayoutCheck.hpp"

#include <algorithm>
#include <cstddef>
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

} // namespace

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
    ring = std::move(kept);
}

} // namespace CityGrammar::Detail
