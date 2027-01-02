#include "Growth/SeparateAreas.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/Rounding.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Splits `ring` where it passes a point twice, as Clipper2 leaves two parts that touch at a point,
// and where rounding to the grid makes it meet itself, into simple rings, and adds those of at
// least kLeastDistrictPartSquareM to `out`: a smaller one is a sliver that rounding left.
void SplitRing(const Ring& ring, std::vector<Ring>& out) {
    for (std::size_t i = 0; i < ring.size(); ++i) {
        for (std::size_t j = i + 1; j < ring.size(); ++j) {
            if (ring[i] != ring[j]) {
                continue;
            }
            const Ring loop(ring.begin() + static_cast<std::ptrdiff_t>(i),
                            ring.begin() + static_cast<std::ptrdiff_t>(j));
            Ring rest(ring.begin(), ring.begin() + static_cast<std::ptrdiff_t>(i));
            rest.insert(rest.end(), ring.begin() + static_cast<std::ptrdiff_t>(j), ring.end());
            SplitRing(loop, out);
            SplitRing(rest, out);
            return;
        }
    }
    if (ring.size() < 3) {
        return;
    }
    // Rounding to the grid can also leave a corner on another edge, or two edges just across each
    // other. The functions for that take a ring counter-clockwise, and a hole runs clockwise.
    const bool isHole = TwiceSignedArea(ring) < Int128{0};
    Ring simple = ring;
    if (isHole) {
        std::ranges::reverse(simple);
    }
    CutRoundingLoops(simple);
    for (Ring& part : PartsWhereItMeetsItself(simple)) {
        if (TwiceAreaToSquareMetres(TwiceSignedArea(part)) < kLeastDistrictPartSquareM) {
            continue;
        }
        if (isHole) {
            std::ranges::reverse(part);
        }
        out.push_back(std::move(part));
    }
}

// Cuts off the hairs of `ring`: a corner whose neighbours lie no more than kRoundingGu apart on
// each axis is the tip of a spike that rounding to the grid left, as where the land of a piece
// runs out to a point and back, and goes with the second neighbour.
void CutHairs(Ring& ring) {
    for (std::size_t i = 0; ring.size() > 3 && i < ring.size();) {
        const std::size_t before = (i + ring.size() - 1) % ring.size();
        const std::size_t after = (i + 1) % ring.size();
        if (!WithinRounding(ring[before], ring[after])) {
            ++i;
            continue;
        }
        // The tip and the second neighbour go, the later index first.
        const std::size_t first = std::min(i, after);
        const std::size_t second = std::max(i, after);
        ring.erase(ring.begin() + static_cast<std::ptrdiff_t>(second));
        ring.erase(ring.begin() + static_cast<std::ptrdiff_t>(first));
        i = first > 0 ? first - 1 : 0;
    }
}

} // namespace

std::vector<Rings> SeparateAreas(const Rings& area) {
    std::vector<Ring> rings;
    for (Ring ring : area) {
        CutHairs(ring);
        SplitRing(ring, rings);
    }
    std::vector<Rings> areas;
    std::vector<Ring> holes;
    for (Ring& ring : rings) {
        if (TwiceSignedArea(ring) > Int128{0}) {
            areas.push_back({std::move(ring)});
        } else {
            holes.push_back(std::move(ring));
        }
    }
    // Each hole goes to the outer ring that holds the most of its points inside, the first of
    // those: where a hole touches its outer ring, rounding to the grid can leave a corner just
    // outside it. A hole with no point inside any outer ring goes to the first that holds all its
    // points on its edges, as one whose corners all touch its outer ring (#365).
    for (Ring& hole : holes) {
        Rings* best = nullptr;
        std::ptrdiff_t bestInside = 0;
        Rings* onEdges = nullptr;
        for (Rings& outer : areas) {
            std::ptrdiff_t inside = 0;
            std::ptrdiff_t onEdge = 0;
            for (const GridPoint& point : hole) {
                const RingSide side = Locate(outer.front(), point);
                inside += side == RingSide::Inside ? 1 : 0;
                onEdge += side == RingSide::OnEdge ? 1 : 0;
            }
            if (inside > bestInside) {
                best = &outer;
                bestInside = inside;
            }
            if (onEdges == nullptr && onEdge == std::ssize(hole)) {
                onEdges = &outer;
            }
        }
        if (best == nullptr) {
            best = onEdges;
        }
        if (best != nullptr) {
            best->push_back(std::move(hole));
        }
    }
    for (Rings& outer : areas) {
        MakeCanonicalArea(outer);
    }
    return areas;
}

} // namespace CityGrammar::Detail
