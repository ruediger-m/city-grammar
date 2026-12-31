#include "Growth/RiverBank.hpp"

#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/CentreLand.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The points where the segment from `from` to `to` meets the edges of `area`, strictly between its
// ends, in order along it, ties in grid order.
std::vector<GridPoint> MeetingPoints(const GridPoint& from, const GridPoint& to,
                                     std::span<const Ring> area,
                                     std::span<const Bounds> ringBounds) {
    const Bounds segment = BoundsOf(std::array{from, to});
    const std::uint64_t lengthSquared = SquaredLength(from, to);
    std::vector<GridPoint> points;
    const auto add = [&](const GridPoint& point) {
        // A rounded crossing may lie a grid unit beyond an end; the ends are there already.
        const std::uint64_t along = SquaredLength(from, point);
        if (along > 0 && along < lengthSquared && point != to) {
            points.push_back(point);
        }
    };
    for (std::size_t r = 0; r < area.size(); ++r) {
        if (!Touch(segment, ringBounds[r])) {
            continue;
        }
        const Ring& ring = area[r];
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const GridPoint& p = ring[i];
            const GridPoint& q = ring[(i + 1) % ring.size()];
            if (!Touch(segment, BoundsOf(std::array{p, q}))) {
                continue;
            }
            const SegmentIntersection meet = IntersectSegments(from, to, p, q);
            if (meet.mContact == SegmentContact::None) {
                continue;
            }
            add(meet.mPoint);
            if (meet.mContact == SegmentContact::Overlapping) {
                add(meet.mOverlapEnd);
            }
        }
    }
    std::ranges::sort(points, [&](const GridPoint& p, const GridPoint& q) {
        const std::uint64_t toP = SquaredLength(from, p);
        const std::uint64_t toQ = SquaredLength(from, q);
        return toP != toQ ? toP < toQ : p < q;
    });
    const auto [first, last] = std::ranges::unique(points);
    points.erase(first, last);
    return points;
}

// The length of `path`, in metres.
double LengthM(const Path& path) {
    double lengthM = 0.0;
    for (std::size_t i = 0; i + 1 < path.size(); ++i) {
        lengthM += DistanceM(path[i], path[i + 1]);
    }
    return lengthM;
}

// Whether `point` lies inside `area`, an area of outer rings and holes, not on an edge.
bool Inside(std::span<const Ring> area, const GridPoint& point) {
    return MiddleInsideLand(area, point, point);
}

// Of `pieces`, the one that holds `centre`, or else the largest; empty for none.
Rings PieceWithCentre(std::vector<Rings> pieces, const GridPoint& centre) {
    for (Rings& piece : pieces) {
        if (Inside(piece, centre)) {
            TidyArea(piece);
            return std::move(piece);
        }
    }
    return Largest(std::move(pieces)).value_or(Rings{});
}

// What `given`, the land that the river takes and that lies behind it, leaves of `outline`, as
// CutAtRiver says; std::nullopt when Clipper2 failed.
std::optional<Rings> OutlineLeft(const Rings& given, const Rings& outline,
                                 const GridPoint& centre) {
    const std::optional<std::vector<Rings>> rest =
        BooleanAreas(BooleanOperation::Difference, outline, given);
    if (!rest.has_value()) {
        return std::nullopt;
    }
    Rings cut = PieceWithCentre(*rest, centre);
    if (cut.empty()) {
        return cut;
    }
    // An opening: shrunk and grown back by as much, which leaves out the needles and slivers.
    // Subtracting it from `cut` would leave spikes of no width where their edges nearly meet.
    const std::optional<Rings> shrunk =
        OffsetRings(cut, -MetresToGu(kBankSliverM), OffsetJoin::Mitre);
    if (!shrunk.has_value()) {
        return std::nullopt;
    }
    const std::optional<Rings> grown =
        OffsetRings(*shrunk, MetresToGu(kBankSliverM), OffsetJoin::Mitre);
    if (!grown.has_value()) {
        return std::nullopt;
    }
    const std::optional<std::vector<Rings>> opened =
        BooleanAreas(BooleanOperation::Union, *grown, {});
    if (!opened.has_value()) {
        return std::nullopt;
    }
    return PieceWithCentre(*opened, centre);
}

// One piece of a street that a cut leaves.
struct StreetPiece {
    Street mStreet;
    bool mWhole = false;
};

// The pieces of `streets` outside `given` grown by each street's half width and
// kStreetClearOfBankM, as CutAtRiver says, in order; std::nullopt when Clipper2 failed.
std::optional<std::vector<StreetPiece>> StreetPieces(std::span<const Street> streets,
                                                     const Rings& given) {
    std::map<std::int64_t, Rings> keepOutOfWidth;
    std::vector<StreetPiece> pieces;
    for (const Street& street : streets) {
        auto keepOut = keepOutOfWidth.find(street.mHalfWidthGu);
        if (keepOut == keepOutOfWidth.end()) {
            std::optional<Rings> grown = OffsetRings(
                given, street.mHalfWidthGu + MetresToGu(kStreetClearOfBankM), OffsetJoin::Mitre);
            if (!grown.has_value()) {
                return std::nullopt;
            }
            keepOut = keepOutOfWidth.emplace(street.mHalfWidthGu, std::move(*grown)).first;
        }
        for (Path& piece : PathPieces(street.mCentreLine, keepOut->second, false)) {
            if (LengthM(piece) < kLeastStreetPieceM) {
                continue;
            }
            const bool whole = piece == street.mCentreLine;
            pieces.push_back({.mStreet = {.mCentreLine = std::move(piece),
                                          .mHalfWidthGu = street.mHalfWidthGu,
                                          .mIsMainStreet = street.mIsMainStreet},
                              .mWhole = whole});
        }
    }
    return pieces;
}

// Which of `streets` are joined to the one nearest `centre`, through points they share.
std::vector<std::uint8_t> JoinedToCentre(std::span<const Street> streets, const GridPoint& centre) {
    std::vector<std::uint8_t> joined(streets.size(), 0);
    const std::optional<std::size_t> nearest = NearestStreet(streets, centre);
    if (!nearest.has_value()) {
        return joined;
    }
    std::map<GridPoint, std::vector<std::size_t>> streetsAt;
    for (std::size_t i = 0; i < streets.size(); ++i) {
        for (const GridPoint& point : streets[i].mCentreLine) {
            std::vector<std::size_t>& at = streetsAt[point];
            if (at.empty() || at.back() != i) {
                at.push_back(i);
            }
        }
    }
    std::vector<std::size_t> open{*nearest};
    joined[*nearest] = 1;
    while (!open.empty()) {
        const std::size_t street = open.back();
        open.pop_back();
        for (const GridPoint& point : streets[street].mCentreLine) {
            for (const std::size_t other : streetsAt[point]) {
                if (joined[other] == 0) {
                    joined[other] = 1;
                    open.push_back(other);
                }
            }
        }
    }
    return joined;
}

} // namespace

std::vector<Path> PathPieces(const Path& path, std::span<const Ring> area, bool inside) {
    std::vector<Bounds> ringBounds;
    ringBounds.reserve(area.size());
    for (const Ring& ring : area) {
        ringBounds.push_back(BoundsOf(ring));
    }
    std::vector<Path> pieces;
    Path current;
    const auto finish = [&] {
        if (current.size() >= 2) {
            pieces.push_back(std::move(current));
        }
        current.clear();
    };
    for (std::size_t i = 0; i + 1 < path.size(); ++i) {
        std::vector<GridPoint> points{path[i]};
        const std::vector<GridPoint> meeting =
            MeetingPoints(path[i], path[i + 1], area, ringBounds);
        points.insert(points.end(), meeting.begin(), meeting.end());
        points.push_back(path[i + 1]);
        for (std::size_t j = 0; j + 1 < points.size(); ++j) {
            const GridPoint& from = points[j];
            const GridPoint& to = points[j + 1];
            if (from == to) {
                continue;
            }
            const bool keep =
                inside ? MiddleInsideLand(area, from, to) : !MiddleOnLand(area, from, to);
            if (!keep) {
                finish();
                continue;
            }
            if (current.empty()) {
                current.push_back(from);
            }
            current.push_back(to);
        }
    }
    finish();
    return pieces;
}

std::optional<double> DistrictFrontM(std::span<const Street> streets, const Rings& outline,
                                     const Rings& amenities) {
    if (streets.empty()) {
        return 0.0;
    }
    std::optional<Rings> land = StreetLand(streets);
    if (!land.has_value()) {
        return std::nullopt;
    }
    const std::optional<Rings> reach = OffsetRings(*land, kStreetReachGu, OffsetJoin::Mitre);
    if (!reach.has_value()) {
        return std::nullopt;
    }
    land->insert(land->end(), amenities.begin(), amenities.end());
    const std::optional<Rings> taken = Boolean(BooleanOperation::Union, *land, {});
    if (!taken.has_value()) {
        return std::nullopt;
    }
    const std::optional<Rings> blocks = Boolean(BooleanOperation::Difference, outline, *taken);
    if (!blocks.has_value()) {
        return std::nullopt;
    }
    return StreetFrontM(*blocks, *reach);
}

std::optional<BesideRiver> CutAtRiver(const Line& river, const Rings& outline,
                                      std::span<const Street> streets, const GridPoint& centre) {
    const Ring behind = LandBehind(river);
    const std::optional<Rings> given =
        Boolean(BooleanOperation::Union, river.mLand, std::span<const Ring>(&behind, 1));
    if (!given.has_value()) {
        return std::nullopt;
    }
    BesideRiver left{.mOutline = outline};
    // The District stops short of where the streets end, so that each street that the cut ends
    // still runs across its edge and keeps the land on its two sides apart.
    std::int64_t widestGu = 0;
    for (const Street& street : streets) {
        widestGu = std::max(widestGu, street.mHalfWidthGu);
    }
    const std::optional<Rings> givenUp = OffsetRings(
        *given, widestGu + MetresToGu(kStreetClearOfBankM + kDistrictShortOfStreetEndsM),
        OffsetJoin::Mitre);
    if (!givenUp.has_value()) {
        return std::nullopt;
    }
    const std::optional<bool> touchesOutline = LandTouches(outline, *givenUp);
    if (!touchesOutline.has_value()) {
        return std::nullopt;
    }
    if (*touchesOutline) {
        std::optional<Rings> cut = OutlineLeft(*givenUp, outline, centre);
        if (!cut.has_value()) {
            return std::nullopt;
        }
        left.mChanged = *cut != outline;
        left.mOutline = std::move(*cut);
    }
    const std::optional<std::vector<StreetPiece>> pieces = StreetPieces(streets, *given);
    if (!pieces.has_value()) {
        return std::nullopt;
    }
    std::vector<Street> cutStreets;
    bool streetsChanged = pieces->size() != streets.size();
    for (const StreetPiece& piece : *pieces) {
        cutStreets.push_back(piece.mStreet);
        streetsChanged = streetsChanged || !piece.mWhole;
    }
    if (!streetsChanged) {
        left.mStreets.assign(streets.begin(), streets.end());
        return left;
    }
    left.mChanged = true;
    const std::vector<std::uint8_t> joined = JoinedToCentre(cutStreets, centre);
    for (std::size_t i = 0; i < cutStreets.size(); ++i) {
        if (joined[i] != 0) {
            left.mStreets.push_back(std::move(cutStreets[i]));
        }
    }
    return left;
}

} // namespace CityGrammar::Detail
