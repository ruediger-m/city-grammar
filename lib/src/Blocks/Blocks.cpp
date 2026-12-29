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
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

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

// The connected pieces of `outline` without `land`, except those too thin to use, tidied;
// std::nullopt when Clipper2 fails.
std::optional<std::vector<Rings>> PiecesBetween(const Rings& outline, const Rings& land) {
    std::optional<std::vector<Rings>> pieces =
        BooleanAreas(BooleanOperation::Difference, outline, land);
    if (!pieces) {
        return std::nullopt;
    }
    const std::int64_t shrinkGu = MetresToGu(kThinPieceShrinkM);
    std::vector<Rings> kept;
    for (Rings& piece : *pieces) {
        const std::optional<Rings> shrunk = OffsetRings(piece, -shrinkGu, OffsetJoin::Mitre);
        if (!shrunk) {
            return std::nullopt;
        }
        if (shrunk->empty()) {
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
    std::optional<Rings> land = streets;
    if (!taken.empty()) {
        land = Boolean(BooleanOperation::Union, *streets, taken);
        if (!land) {
            return std::nullopt;
        }
    }
    std::optional<std::vector<Rings>> blocks = PiecesBetween(district.mOutline, *land);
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
            land = JoinedWithoutHairs(*streets, taken);
            if (!land) {
                return std::nullopt;
            }
            blocks = PiecesBetween(district.mOutline, *land);
            if (!blocks) {
                return std::nullopt;
            }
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
