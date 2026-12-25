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
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Drops the points where the piece's rings run straight on, where the District's outline and the
// streets' land met, and puts it back in the form a Layout keeps: the outer ring first, then the
// holes, each canonical by itself.
void Tidy(Rings& piece) {
    for (Ring& ring : piece) {
        DropStraightPoints(ring);
    }
    Rings outer{std::move(piece.front())};
    Rings holes(std::make_move_iterator(std::next(piece.begin())),
                std::make_move_iterator(piece.end()));
    MakeCanonical(outer);
    MakeCanonical(holes);
    piece = std::move(outer);
    piece.insert(piece.end(), std::make_move_iterator(holes.begin()),
                 std::make_move_iterator(holes.end()));
}

// The District's Blocks, or std::nullopt when Clipper2 fails.
std::optional<std::vector<Rings>> FindBlocks(const Layout& layout, const District& district) {
    std::optional<Rings> land = StreetLand(layout.mStreets);
    if (!land) {
        return std::nullopt;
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
        Tidy(piece);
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
    std::optional<std::vector<Rings>> blocks = FindBlocks(layout, layout.mDistricts[district]);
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
