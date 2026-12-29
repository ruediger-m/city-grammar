#include "Blocks/Blocks.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Logging.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"

#include <CityGrammar/Log.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The District's Blocks, or std::nullopt when Clipper2 fails.
std::optional<std::vector<Rings>> FindBlocks(const Layout& layout, std::uint32_t districtIndex) {
    const District& district = layout.mDistricts[districtIndex];
    std::optional<Rings> land = StreetLand(layout.mStreets);
    if (!land) {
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
    if (!taken.empty()) {
        land = Boolean(BooleanOperation::Union, *land, taken);
        if (!land) {
            return std::nullopt;
        }
    }
    std::optional<std::vector<Rings>> pieces =
        BooleanAreas(BooleanOperation::Difference, district.mOutline, *land);
    if (!pieces) {
        return std::nullopt;
    }
    const std::int64_t shrinkGu = MetresToGu(kThinPieceShrinkM);
    std::vector<Rings> blocks;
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
        blocks.push_back(std::move(piece));
    }
    // BooleanAreas sorted the pieces by their outer rings, and dropping straight points can move
    // where an outer ring starts, so they are sorted again on the rings the Blocks keep.
    std::ranges::sort(blocks, [](const Rings& a, const Rings& b) {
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
