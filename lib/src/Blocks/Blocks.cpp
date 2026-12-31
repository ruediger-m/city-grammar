#include "Blocks/Blocks.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Logging.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"

#include <CityGrammar/Log.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// How near each other the points of a sliver lie that rounding to the grid leaves on a ring, in
// grid units: each of two points moves, so twice kRoundingGu.
constexpr std::int64_t kSliverGu = 2 * kRoundingGu;

// Whether `piece` holds together only by a hair that rounding to the grid left: it falls apart
// once it is shrunk by kRoundingGu, or a ring of it meets itself. std::nullopt when Clipper2 fails.
std::optional<bool> HangsByAHair(const Rings& piece) {
    if (std::ranges::any_of(piece, [](const Ring& ring) { return FindDefect(ring).has_value(); })) {
        return true;
    }
    const std::optional<Rings> shrunk = OffsetRings(piece, -kRoundingGu, OffsetJoin::Mitre);
    if (!shrunk) {
        return std::nullopt;
    }
    // Outer rings run counter-clockwise, holes clockwise.
    return std::ranges::count_if(
               *shrunk, [](const Ring& ring) { return Int128(0) < TwiceSignedArea(ring); }) > 1;
}

// The land of `streets` and `taken` together, with the hairs that rounding to the grid left between
// the two where they share an edge: what lies within kRoundingGu of both. std::nullopt when
// Clipper2 fails.
std::optional<Rings> JoinedWithoutHairs(const Rings& streets, const std::vector<Ring>& taken) {
    const std::optional<Rings> nearStreets = OffsetRings(streets, kRoundingGu, OffsetJoin::Mitre);
    const std::optional<Rings> nearTaken = OffsetRings(taken, kRoundingGu, OffsetJoin::Mitre);
    if (!nearStreets || !nearTaken) {
        return std::nullopt;
    }
    std::optional<Rings> joined = Boolean(BooleanOperation::Intersection, *nearStreets, *nearTaken);
    if (joined) {
        joined = Boolean(BooleanOperation::Union, *joined, streets);
    }
    if (joined) {
        joined = Boolean(BooleanOperation::Union, *joined, taken);
    }
    return joined;
}

// Whether nothing is left of `piece` after shrinking it by kThinPieceShrinkM; std::nullopt when
// Clipper2 fails.
std::optional<bool> IsTooThin(const Rings& piece) {
    const std::optional<Rings> shrunk =
        OffsetRings(piece, -MetresToGu(kThinPieceShrinkM), OffsetJoin::Mitre);
    if (!shrunk) {
        return std::nullopt;
    }
    return shrunk->empty();
}

// Whether the loop `ring`, which may run either way round, is too thin to use, as IsTooThin says.
std::optional<bool> IsThinLoop(Ring ring) {
    if (ring.size() < 3) {
        return true;
    }
    if (TwiceSignedArea(ring) < Int128(0)) {
        std::ranges::reverse(ring);
    }
    return IsTooThin({std::move(ring)});
}

// Cuts off every loop of `ring` that is too thin to use and joins the rest of it at one point only.
// Returns false when Clipper2 fails.
bool CutOffThinLoops(Ring& ring) {
    std::size_t first = 0;
    std::size_t second = 1;
    while (first + 1 < ring.size()) {
        if (second >= ring.size()) {
            ++first;
            second = first + 1;
            continue;
        }
        if (!(ring[first] == ring[second])) {
            ++second;
            continue;
        }
        // The ring passes this point twice, so it is two loops that meet there.
        const auto from = ring.begin() + static_cast<std::ptrdiff_t>(first);
        const auto to = ring.begin() + static_cast<std::ptrdiff_t>(second);
        Ring loop(from, to);
        Ring rest(ring.begin(), from);
        rest.insert(rest.end(), to, ring.end());
        const std::optional<bool> loopIsThin = IsThinLoop(loop);
        const std::optional<bool> restIsThin = IsThinLoop(rest);
        if (!loopIsThin || !restIsThin) {
            return false;
        }
        if (*loopIsThin == *restIsThin) {
            ++second;
            continue;
        }
        ring = *loopIsThin ? std::move(rest) : std::move(loop);
        first = 0;
        second = 1;
    }
    return true;
}

// `ring` without the points that lie within kSliverGu of the one before them.
Ring WithoutNearPoints(const Ring& ring) {
    constexpr auto kNearSquareGu = static_cast<std::uint64_t>(kSliverGu * kSliverGu);
    Ring kept;
    for (const GridPoint& point : ring) {
        if (kept.empty() || SquaredLength(kept.back(), point) > kNearSquareGu) {
            kept.push_back(point);
        }
    }
    while (kept.size() > 1 && SquaredLength(kept.back(), kept.front()) <= kNearSquareGu) {
        kept.pop_back();
    }
    return kept;
}

// Mends the rings of `area` that aren't simple because rounding to the grid left a sliver on them,
// as it can where the side of a street crosses the District's outline: a loop too thin to use is
// cut off, and a ring that still meets itself loses the points that lie within kSliverGu of their
// neighbours, if that makes it simple. An area of simple rings stays as it is. Returns false when
// Clipper2 fails.
bool MendRings(Rings& area) {
    bool mended = false;
    for (Ring& ring : area) {
        // A sliver has points that near, and few rings do, so FindDefect, whose work grows with the
        // square of the number of points, looks only at those.
        if (WithoutNearPoints(ring).size() == ring.size() || !FindDefect(ring).has_value()) {
            continue;
        }
        mended = true;
        if (!CutOffThinLoops(ring)) {
            return false;
        }
        if (FindDefect(ring).has_value()) {
            Ring without = WithoutNearPoints(ring);
            if (without.size() >= 3 && !FindDefect(without).has_value()) {
                ring = std::move(without);
            }
        }
    }
    if (mended) {
        TidyArea(area);
    }
    return true;
}

// The connected pieces of `outline` without `land`, except those too thin or too small to use,
// tidied;
// std::nullopt when Clipper2 fails.
std::optional<std::vector<Rings>> PiecesBetween(const Rings& outline, const Rings& land) {
    std::optional<std::vector<Rings>> pieces =
        BooleanAreas(BooleanOperation::Difference, outline, land);
    if (!pieces) {
        return std::nullopt;
    }
    std::vector<Rings> kept;
    for (Rings& piece : *pieces) {
        const std::optional<bool> tooThin = IsTooThin(piece);
        if (!tooThin) {
            return std::nullopt;
        }
        // A sliver that is wider than kThinPieceShrinkM in places, as where the border street of
        // a later Phase leaves the old edge, holds no Lot either (#274).
        if (*tooThin || TwiceAreaToSquareMetres(TwiceSignedArea(piece)) < kSmallestBlockSquareM) {
            continue;
        }
        // Where the District's outline and the streets' land met.
        TidyArea(piece);
        kept.push_back(std::move(piece));
    }
    return kept;
}

// The District's Blocks, or std::nullopt when Clipper2 fails.
std::optional<std::vector<Rings>> FindBlocks(const Layout& layout, std::uint32_t districtIndex) {
    const District& district = layout.mDistricts[districtIndex];
    const std::optional<Rings> streets = StreetLand(layout.mStreets);
    if (!streets) {
        return std::nullopt;
    }
    // Blocks never overlap, so the rings of all of them, read with the non-zero fill rule, are
    // their union: a hole's ring takes off only what its own outer ring adds.
    std::vector<Ring> taken;
    for (const Block& block : layout.mBlocks) {
        if (block.mDistrict == districtIndex) {
            taken.insert(taken.end(), block.mArea.begin(), block.mArea.end());
        }
    }
    // The streets first, then the Blocks the District has, rather than the union of the two: where
    // such a Block fills the corner between two streets to within rounding, as a green of a later
    // Phase does, their union can hold the streets' land and the Block as rings of their own that
    // touch along both sides, and Clipper2 then leaves the Block in the difference with them.
    std::optional<Rings> outline = district.mOutline;
    if (!taken.empty()) {
        outline = Boolean(BooleanOperation::Difference, district.mOutline, *streets);
        if (!outline) {
            return std::nullopt;
        }
    }
    std::optional<std::vector<Rings>> blocks =
        PiecesBetween(*outline, taken.empty() ? *streets : Rings(taken));
    if (!blocks) {
        return std::nullopt;
    }
    if (!taken.empty()) {
        bool hair = false;
        for (const Rings& block : *blocks) {
            const std::optional<bool> hangs = HangsByAHair(block);
            if (!hangs) {
                return std::nullopt;
            }
            hair = hair || *hangs;
        }
        // Only then, so that every other Block keeps its corners where they are.
        if (hair) {
            const std::optional<Rings> land = JoinedWithoutHairs(*streets, taken);
            if (!land) {
                return std::nullopt;
            }
            blocks = PiecesBetween(district.mOutline, *land);
            if (!blocks) {
                return std::nullopt;
            }
        }
    }
    for (Rings& block : *blocks) {
        if (!MendRings(block)) {
            return std::nullopt;
        }
    }
    // BooleanAreas sorted the pieces by their outer rings, and dropping straight points can move
    // where an outer ring starts, so they are sorted again on the rings the Blocks keep.
    std::ranges::sort(*blocks, [](const Rings& a, const Rings& b) {
        return std::ranges::lexicographical_compare(a.front(), b.front());
    });
    return blocks;
}

} // namespace

void AddBlocks(Layout& layout, std::uint32_t district, LogSink* logSink) noexcept {
    CITY_GRAMMAR_ASSERT(district < layout.mDistricts.size(), "AddBlocks takes a District's index");
    std::optional<std::vector<Rings>> blocks = FindBlocks(layout, district);
    if (!blocks) {
        Log(logSink, LogLevel::Error, LogSource::Settlement,
            "The Blocks of District {} could not be worked out, so it gets none.", district);
        return;
    }
    for (Rings& area : *blocks) {
        layout.mBlocks.push_back({.mDistrict = district, .mArea = std::move(area)});
    }
}

} // namespace CityGrammar::Detail
