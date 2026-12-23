#include "Geometry/Clipper.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Rings.hpp"

#include <clipper2/clipper.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <iterator>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Clipper2's default: a miter reaches at most twice the offset before it is squared off.
constexpr double kMiterLimit = 2.0;

template <class RingRange>
Clipper2Lib::Paths64 ToPaths(const RingRange& rings) {
    Clipper2Lib::Paths64 paths;
    paths.reserve(rings.size());
    for (const auto& ring : rings) {
        Clipper2Lib::Path64& path = paths.emplace_back();
        path.reserve(ring.size());
        for (const GridPoint& point : ring) {
            CITY_GRAMMAR_ASSERT(IsWithinGridLimit(point),
                                "Clipper2 takes points within the grid limit");
            path.emplace_back(point.mEast, point.mNorth);
        }
    }
    return paths;
}

// A ring of Clipper2's output, turned counter-clockwise for an outer ring and clockwise for a hole.
Ring ToRing(const Clipper2Lib::PolyPath64& node) {
    Ring ring;
    ring.reserve(node.Polygon().size());
    for (const Clipper2Lib::Point64& point : node.Polygon()) {
        ring.push_back(GridPoint{.mEast = point.x, .mNorth = point.y});
    }
    const bool counterClockwise = TwiceSignedArea(ring).Sign() > 0;
    if (counterClockwise == node.IsHole()) {
        std::ranges::reverse(ring);
    }
    return ring;
}

// Flattens Clipper2's nesting into rings, outer rings counter-clockwise and holes clockwise.
void CollectRings(const Clipper2Lib::PolyPath64& node, Rings& rings) {
    for (const auto& child : node) {
        rings.push_back(ToRing(*child));
        CollectRings(*child, rings);
    }
}

// Splits Clipper2's nesting into pieces: each outer ring below `node`, in canonical form, then its
// holes in canonical form. The islands inside a hole are pieces of their own.
void CollectAreas(const Clipper2Lib::PolyPath64& node, std::vector<Rings>& areas) {
    for (const auto& outer : node) {
        Rings area{ToRing(*outer)};
        MakeCanonical(area);
        Rings holes;
        for (const auto& hole : *outer) {
            holes.push_back(ToRing(*hole));
            CollectAreas(*hole, areas);
        }
        if (area.empty()) {
            continue;
        }
        MakeCanonical(holes);
        area.insert(area.end(), std::make_move_iterator(holes.begin()),
                    std::make_move_iterator(holes.end()));
        areas.push_back(std::move(area));
    }
}

Rings ToCanonicalRings(const Clipper2Lib::PolyTree64& tree) {
    Rings rings;
    CollectRings(tree, rings);
    MakeCanonical(rings);
    return rings;
}

Clipper2Lib::ClipType ToClipType(BooleanOperation operation) noexcept {
    switch (operation) {
    case BooleanOperation::Intersection:
        return Clipper2Lib::ClipType::Intersection;
    case BooleanOperation::Union:
        return Clipper2Lib::ClipType::Union;
    case BooleanOperation::Difference:
        return Clipper2Lib::ClipType::Difference;
    case BooleanOperation::Xor:
        return Clipper2Lib::ClipType::Xor;
    }
    return Clipper2Lib::ClipType::NoClip;
}

// ADR 0001: never JoinType::Round, whose arcs call acos, sin and cos.
Clipper2Lib::JoinType ToJoinType(OffsetJoin join) noexcept {
    switch (join) {
    case OffsetJoin::Miter:
        return Clipper2Lib::JoinType::Miter;
    case OffsetJoin::Square:
        return Clipper2Lib::JoinType::Square;
    case OffsetJoin::Bevel:
        return Clipper2Lib::JoinType::Bevel;
    }
    return Clipper2Lib::JoinType::Miter;
}

Clipper2Lib::EndType ToEndType(PathCap cap) noexcept {
    switch (cap) {
    case PathCap::Butt:
        return Clipper2Lib::EndType::Butt;
    case PathCap::Square:
        return Clipper2Lib::EndType::Square;
    }
    return Clipper2Lib::EndType::Butt;
}

std::optional<Rings> Offset(const Clipper2Lib::Paths64& paths, std::int64_t deltaGu,
                            OffsetJoin join, Clipper2Lib::EndType end) {
    Clipper2Lib::ClipperOffset offset(kMiterLimit);
    offset.AddPaths(paths, ToJoinType(join), end);
    Clipper2Lib::PolyTree64 tree;
    // Exact: offsets on the grid are far below 2^53.
    offset.Execute(static_cast<double>(deltaGu), tree);
    if (offset.ErrorCode() != 0) {
        return std::nullopt;
    }
    return ToCanonicalRings(tree);
}

// Runs `call`, which reaches Clipper2, as CallClipper says.
template <class Result, class Call>
std::optional<Result> Guard(const Call& call) noexcept {
    std::optional<Result> result;
    try {
        result = call();
    } catch (...) {
        // The library calls Clipper2's integer paths only, within the grid limit, so a throw is our
        // bug. The assertion below reports it in Debug; in Release the caller treats it like
        // degenerate geometry.
        result.reset();
    }
    CITY_GRAMMAR_ASSERT(result.has_value(),
                        "Clipper2 threw or failed, which on the grid is our bug");
    return result;
}

// Runs a Boolean operation into Clipper2's nesting, or returns false when Clipper2 fails.
bool Execute(BooleanOperation operation, std::span<const Ring> subjects,
             std::span<const Ring> clips, Clipper2Lib::PolyTree64& tree) {
    Clipper2Lib::Clipper64 clipper;
    clipper.AddSubject(ToPaths(subjects));
    clipper.AddClip(ToPaths(clips));
    Clipper2Lib::Paths64 openPaths;
    return clipper.Execute(ToClipType(operation), Clipper2Lib::FillRule::NonZero, tree, openPaths);
}

} // namespace

std::optional<Rings> CallClipper(const std::function<std::optional<Rings>()>& call) noexcept {
    return Guard<Rings>(call);
}

std::optional<Rings> Boolean(BooleanOperation operation, std::span<const Ring> subjects,
                             std::span<const Ring> clips) noexcept {
    return CallClipper([&]() -> std::optional<Rings> {
        Clipper2Lib::PolyTree64 tree;
        if (!Execute(operation, subjects, clips, tree)) {
            return std::nullopt;
        }
        return ToCanonicalRings(tree);
    });
}

std::optional<std::vector<Rings>> BooleanAreas(BooleanOperation operation,
                                               std::span<const Ring> subjects,
                                               std::span<const Ring> clips) noexcept {
    return Guard<std::vector<Rings>>([&]() -> std::optional<std::vector<Rings>> {
        Clipper2Lib::PolyTree64 tree;
        if (!Execute(operation, subjects, clips, tree)) {
            return std::nullopt;
        }
        std::vector<Rings> areas;
        CollectAreas(tree, areas);
        std::ranges::sort(areas, [](const Rings& a, const Rings& b) {
            return std::ranges::lexicographical_compare(a.front(), b.front());
        });
        return areas;
    });
}

std::optional<Rings> OffsetRings(std::span<const Ring> rings, std::int64_t deltaGu,
                                 OffsetJoin join) noexcept {
    return CallClipper([&]() -> std::optional<Rings> {
        return Offset(ToPaths(rings), deltaGu, join, Clipper2Lib::EndType::Polygon);
    });
}

std::optional<Rings> WidenPaths(std::span<const Path> paths, std::int64_t halfWidthGu,
                                OffsetJoin join, PathCap cap) noexcept {
    CITY_GRAMMAR_ASSERT(halfWidthGu > 0, "WidenPaths takes a positive half width");
    return CallClipper([&]() -> std::optional<Rings> {
        return Offset(ToPaths(paths), halfWidthGu, join, ToEndType(cap));
    });
}

} // namespace CityGrammar::Detail
