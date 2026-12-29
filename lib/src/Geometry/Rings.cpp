#include "Geometry/Rings.hpp"

#include "Geometry/Predicates.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Drops repeated consecutive points, the last against the first included.
void DropRepeatedPoints(Ring& ring) {
    const auto [repeated, end] = std::ranges::unique(ring);
    ring.erase(repeated, end);
    while (ring.size() > 1 && ring.front() == ring.back()) {
        ring.pop_back();
    }
}

// Whether the ring read from `first` runs lower than read from `second`.
bool RunsLower(const Ring& ring, std::size_t first, std::size_t second) {
    const std::size_t count = ring.size();
    for (std::size_t step = 0; step < count; ++step) {
        const GridPoint& a = ring[(first + step) % count];
        const GridPoint& b = ring[(second + step) % count];
        if (a != b) {
            return a < b;
        }
    }
    return false;
}

// Starts the ring at its lowest point, at the visit whose points then run lowest.
void RotateToLowest(Ring& ring) {
    std::size_t start = 0;
    for (std::size_t i = 1; i < ring.size(); ++i) {
        if (ring[i] < ring[start] || (ring[i] == ring[start] && RunsLower(ring, i, start))) {
            start = i;
        }
    }
    std::ranges::rotate(ring, std::next(ring.begin(), static_cast<std::ptrdiff_t>(start)));
}

} // namespace

Int128 TwiceSignedArea(const Ring& ring) noexcept {
    Int128 twiceAreaSquareGu;
    for (std::size_t i = 2; i < ring.size(); ++i) {
        twiceAreaSquareGu =
            twiceAreaSquareGu + Int128(TwiceSignedArea(ring[0], ring[i - 1], ring[i]));
    }
    return twiceAreaSquareGu;
}

void DropStraightPoints(Ring& ring) {
    for (bool dropped = true; dropped && ring.size() >= 3;) {
        dropped = false;
        for (std::size_t i = 0; i < ring.size() && ring.size() >= 3; ++i) {
            const GridPoint& before = ring[(i + ring.size() - 1) % ring.size()];
            const GridPoint& after = ring[(i + 1) % ring.size()];
            if (TwiceSignedArea(before, ring[i], after) == 0) {
                ring.erase(ring.begin() + static_cast<std::ptrdiff_t>(i));
                dropped = true;
            }
        }
    }
}

void MakeCanonical(Rings& rings) {
    for (Ring& ring : rings) {
        DropRepeatedPoints(ring);
    }
    std::erase_if(rings, [](const Ring& ring) { return ring.size() < 3; });
    for (Ring& ring : rings) {
        RotateToLowest(ring);
    }
    // Lexicographic order on the points: by first points, then by the points that follow.
    std::ranges::sort(rings);
}

void MakeCanonicalArea(Rings& area) {
    if (area.empty()) {
        return;
    }
    Rings outer{std::move(area.front())};
    MakeCanonical(outer);
    if (outer.empty()) {
        area.clear();
        return;
    }
    Rings holes(std::make_move_iterator(std::next(area.begin())),
                std::make_move_iterator(area.end()));
    MakeCanonical(holes);
    area = std::move(outer);
    area.insert(area.end(), std::make_move_iterator(holes.begin()),
                std::make_move_iterator(holes.end()));
}

void TidyArea(Rings& area) {
    for (Ring& ring : area) {
        DropStraightPoints(ring);
    }
    MakeCanonicalArea(area);
}

} // namespace CityGrammar::Detail
