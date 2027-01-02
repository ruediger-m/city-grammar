#include "Geometry/Clipper.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Rings.hpp"

#include <clipper2/clipper.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <new>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Rounding moves each side of a ring by about a grid unit at most, so twice the area of a ring that
// it alone made is at most this many grid units times the ring's length. The widest found in more
// than a million trials was 1.7.
constexpr std::int64_t kThinGu = 4;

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

Ring ToRing(const Clipper2Lib::Path64& path) {
    Ring ring;
    ring.reserve(path.size());
    for (const Clipper2Lib::Point64& point : path) {
        ring.push_back(GridPoint{.mEast = point.x, .mNorth = point.y});
    }
    return ring;
}

// Collects the rings below `node` as Clipper2 winds them: outer rings counter-clockwise and holes
// clockwise. Its nesting isn't used, because it is sometimes wrong where rings touch at corners or
// cross by rounding: it then puts a hole beside its outer ring, or land inside its neighbour.
void CollectRings(const Clipper2Lib::PolyPath64& node, Rings& rings) {
    for (const auto& child : node) {
        rings.push_back(ToRing(child->Polygon()));
        CollectRings(*child, rings);
    }
}

// Whether `outer` covers more than half of `hole`. In exact geometry an outer ring covers a hole
// whole or not at all, or it is an island in it, which is smaller. Rounding moves each by less than
// a grid unit along their edges, so the test is by area and not by points, which may all lie there.
// Within the grid limit a ring's twice area is at most 2^63, and the shared pieces lie inside the
// hole, so their sum is too and its double at most 2^64, far within Int128.
bool GoesAround(const Ring& outer, const Ring& hole) {
    const Int128 twiceHoleSquareGu = -TwiceSignedArea(hole);
    if (TwiceSignedArea(outer) <= twiceHoleSquareGu) {
        return false;
    }
    const Clipper2Lib::Paths64 outerPath = ToPaths(std::span(&outer, 1));
    const Clipper2Lib::Paths64 holePath = ToPaths(std::span(&hole, 1));
    if (!Clipper2Lib::GetBounds(outerPath).Intersects(Clipper2Lib::GetBounds(holePath))) {
        return false;
    }
    Int128 twiceSharedSquareGu;
    for (const Clipper2Lib::Path64& shared :
         Clipper2Lib::Intersect(outerPath, holePath, Clipper2Lib::FillRule::NonZero)) {
        twiceSharedSquareGu = twiceSharedSquareGu + TwiceSignedArea(ToRing(shared));
    }
    return twiceSharedSquareGu + twiceSharedSquareGu > twiceHoleSquareGu;
}

// Splits Clipper2's rings into pieces, each in canonical form: an outer ring, then the holes it is
// the smallest ring around. The islands inside a hole are pieces of their own. A ring without an
// area goes, and so does a hole that no ring goes around, a sliver left by rounding.
std::vector<Rings> ToAreas(const Clipper2Lib::PolyPath64& tree) {
    Rings rings;
    CollectRings(tree, rings);
    std::vector<Rings> areas;
    for (const Ring& ring : rings) {
        if (TwiceSignedArea(ring).Sign() > 0) {
            MakeCanonicalArea(areas.emplace_back(Rings{ring}));
        }
    }
    // Smallest first, so the first ring around a hole is its own. Ties go by the points of
    // the canonical rings, so that Clipper2's order never shows (ADR 0001).
    std::ranges::sort(areas, [](const Rings& a, const Rings& b) {
        const Int128 twiceASquareGu = TwiceSignedArea(a.front());
        const Int128 twiceBSquareGu = TwiceSignedArea(b.front());
        if (twiceASquareGu != twiceBSquareGu) {
            return twiceASquareGu < twiceBSquareGu;
        }
        return std::ranges::lexicographical_compare(a.front(), b.front());
    });
    for (const Ring& ring : rings) {
        if (TwiceSignedArea(ring).Sign() >= 0) {
            continue;
        }
        const auto own = std::ranges::find_if(
            areas, [&](const Rings& area) { return GoesAround(area.front(), ring); });
        if (own != areas.end()) {
            own->push_back(ring);
        }
    }
    std::ranges::for_each(areas, MakeCanonicalArea);
    std::erase_if(areas, [](const Rings& area) { return area.empty(); });
    return areas;
}

// Whether `hole` is so thin that rounding alone can have made it. Its length is measured east and
// north, which is never too short: at most 2^31 for each side, so neither the sum nor its product
// with kThinGu comes near its type's limit.
bool IsThin(const Ring& hole) {
    std::int64_t lengthGu = 0;
    for (std::size_t i = 0; i < hole.size(); ++i) {
        const GridPoint& from = hole[i];
        const GridPoint& to = hole[(i + 1) % hole.size()];
        lengthGu += std::abs(to.mEast - from.mEast) + std::abs(to.mNorth - from.mNorth);
    }
    return -TwiceSignedArea(hole) <= Multiply(lengthGu, kThinGu);
}

// The rings of ToAreas in one list, in canonical form. A sliver without land around it must not
// reach a caller: a lone clockwise ring would turn OffsetRings round, which takes the orientation
// of all its rings from the lowest one. Only thin holes are searched for land around them, because
// a street net has thousands of holes, and each search looks at every ring.
Rings ToCanonicalRings(const Clipper2Lib::PolyTree64& tree) {
    Rings all;
    CollectRings(tree, all);
    Rings rings;
    for (const Ring& ring : all) {
        const int direction = TwiceSignedArea(ring).Sign();
        const auto goesAround = [&](const Ring& outer) {
            return GoesAround(outer, ring);
        };
        if (direction > 0 ||
            (direction < 0 && (!IsThin(ring) || std::ranges::any_of(all, goesAround)))) {
            rings.push_back(ring);
        }
    }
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
    case OffsetJoin::Mitre:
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
    Clipper2Lib::ClipperOffset offset(kMitreLimit);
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
std::optional<Result> Guard(const Call& call) {
    std::optional<Result> result;
    try {
        result = call();
    } catch (const std::bad_alloc&) {
        // Memory that runs out is no bug of ours: the callers that make the ground return
        // ErrorCode::NotEnoughMemory for it, and the others end the program, as anywhere else.
        // NOLINTNEXTLINE(custom-no-throw): passes on what Clipper2 or the standard library threw.
        throw;
    } catch (...) {
        // The library calls Clipper2's integer paths only, within the grid limit, so any other
        // throw is our bug. The assertion below reports it in Debug; in Release the caller treats
        // it like degenerate geometry.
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

std::optional<Rings> CallClipper(const std::function<std::optional<Rings>()>& call) {
    return Guard<Rings>(call);
}

std::optional<Rings> Boolean(BooleanOperation operation, std::span<const Ring> subjects,
                             std::span<const Ring> clips) {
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
                                               std::span<const Ring> clips) {
    return Guard<std::vector<Rings>>([&]() -> std::optional<std::vector<Rings>> {
        Clipper2Lib::PolyTree64 tree;
        if (!Execute(operation, subjects, clips, tree)) {
            return std::nullopt;
        }
        std::vector<Rings> areas = ToAreas(tree);
        std::ranges::sort(areas, [](const Rings& a, const Rings& b) {
            return std::ranges::lexicographical_compare(a.front(), b.front());
        });
        return areas;
    });
}

std::optional<Rings> OffsetRings(std::span<const Ring> rings, std::int64_t deltaGu,
                                 OffsetJoin join) {
    return CallClipper([&]() -> std::optional<Rings> {
        return Offset(ToPaths(rings), deltaGu, join, Clipper2Lib::EndType::Polygon);
    });
}

std::optional<Rings> WidenPaths(std::span<const Path> paths, std::int64_t halfWidthGu,
                                OffsetJoin join, PathCap cap) {
    CITY_GRAMMAR_ASSERT(halfWidthGu > 0, "WidenPaths takes a positive half width");
    return CallClipper([&]() -> std::optional<Rings> {
        return Offset(ToPaths(paths), halfWidthGu, join, ToEndType(cap));
    });
}

} // namespace CityGrammar::Detail
