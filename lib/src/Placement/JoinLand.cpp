#include "Placement/JoinLand.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/Rounding.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Whether `point` lies on the edge from `from` to `to`, but at neither end.
bool LiesWithin(const GridPoint& point, const GridPoint& from, const GridPoint& to) noexcept {
    // Along a line, grid order runs in one direction.
    return std::min(from, to) < point && point < std::max(from, to) &&
           Orientation(from, to, point) == 0;
}

// `ring` with a point of its own wherever one of its corners touches one of its edges.
Ring WithTouchingPoints(const Ring& ring) {
    Ring all;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const GridPoint& from = ring[i];
        const GridPoint& to = ring[(i + 1) % ring.size()];
        all.push_back(from);
        Ring touching;
        std::ranges::copy_if(ring, std::back_inserter(touching),
                             [&](const GridPoint& point) { return LiesWithin(point, from, to); });
        std::ranges::sort(touching);
        const auto repeated = std::ranges::unique(touching);
        touching.erase(repeated.begin(), repeated.end());
        if (to < from) {
            std::ranges::reverse(touching);
        }
        all.insert(all.end(), touching.begin(), touching.end());
    }
    return all;
}

// Adds to `loops` the simple rings that `ring` consists of when it is split at every point it
// passes more than once. Each keeps the direction it runs in, so the land stays on its left.
void SplitWhereItTouches(const Ring& ring, Rings& loops) {
    Ring open;
    for (const GridPoint& point : WithTouchingPoints(ring)) {
        const auto before = std::ranges::find(open, point);
        if (before != open.end()) {
            loops.emplace_back(before, open.end());
            open.erase(before, open.end());
        }
        open.push_back(point);
    }
    loops.push_back(std::move(open));
}

// Whether the simple ring `hole` lies in the simple ring `outer`, which it may touch but doesn't
// cross.
bool LiesIn(const Ring& hole, const Ring& outer) noexcept {
    for (std::size_t i = 0; i < hole.size(); ++i) {
        const GridPoint& next = hole[(i + 1) % hole.size()];
        for (const RingSide side : {Locate(outer, hole[i]), LocateMiddle(outer, hole[i], next)}) {
            if (side != RingSide::OnEdge) {
                return side == RingSide::Inside;
            }
        }
    }
    return true;
}

// Cuts off the loops that rounding leaves where `loop` still crosses itself, as at the tip of a
// notch that growing closes, and clears it when it is no more than rounding itself.
void CutRounding(Ring& loop) {
    // CutRoundingLoops and IsRounding take a ring counter-clockwise, and the holes run clockwise.
    const bool isHole = TwiceSignedArea(loop).Sign() < 0;
    if (isHole) {
        std::ranges::reverse(loop);
    }
    CutRoundingLoops(loop);
    if (IsRounding(Rings{loop})) {
        loop.clear();
    }
    if (isHole) {
        std::ranges::reverse(loop);
    }
}

// Turns the rings of `area` into areas of simple rings, and adds them to `areas`.
void AddSimpleAreas(const Rings& area, std::vector<Rings>& areas) {
    Rings loops;
    for (const Ring& ring : area) {
        SplitWhereItTouches(ring, loops);
    }
    const std::size_t first = areas.size();
    Rings holes;
    for (Ring& loop : loops) {
        CutRounding(loop);
        DropStraightPoints(loop);
        if (loop.size() < 3) {
            continue;
        }
        if (TwiceSignedArea(loop).Sign() > 0) {
            areas.push_back(Rings{std::move(loop)});
        } else {
            holes.push_back(std::move(loop));
        }
    }
    for (Ring& hole : holes) {
        // The innermost outer ring around the hole has the smallest area.
        std::optional<std::size_t> around;
        for (std::size_t i = first; i < areas.size(); ++i) {
            if (LiesIn(hole, areas[i].front()) &&
                (!around.has_value() ||
                 TwiceSignedArea(areas[i].front()) < TwiceSignedArea(areas[*around].front()))) {
                around = i;
            }
        }
        if (around.has_value()) {
            areas[*around].push_back(std::move(hole));
        }
    }
}

} // namespace

std::optional<std::vector<Rings>> JoinLand(std::span<const Ring> pieces) noexcept {
    if (pieces.empty()) {
        return std::vector<Rings>{};
    }
    // Growing closes the gaps, and shrinking twice as far opens the thin strips. Areas that only
    // touch at a point then lie apart, which matters: where they touch, Clipper2 can take land for
    // a hole. So they are split here, and each grows back by itself.
    const std::optional<Rings> grown = OffsetRings(pieces, kRoundingGu, OffsetJoin::Mitre);
    const std::optional<Rings> shrunk =
        grown.has_value() ? OffsetRings(*grown, -2 * kRoundingGu, OffsetJoin::Mitre) : std::nullopt;
    const std::optional<std::vector<Rings>> apart =
        shrunk.has_value() ? BooleanAreas(BooleanOperation::Union, *shrunk, {}) : std::nullopt;
    if (!apart.has_value()) {
        return std::nullopt;
    }
    std::vector<Rings> areas;
    for (const Rings& area : *apart) {
        const std::optional<Rings> back = OffsetRings(area, kRoundingGu, OffsetJoin::Mitre);
        if (!back.has_value()) {
            return std::nullopt;
        }
        AddSimpleAreas(*back, areas);
    }
    for (Rings& area : areas) {
        MakeCanonicalArea(area);
    }
    std::ranges::sort(areas);
    return areas;
}

} // namespace CityGrammar::Detail
