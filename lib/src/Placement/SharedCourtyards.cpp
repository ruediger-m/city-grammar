#include "Placement/SharedCourtyards.hpp"

#include "Basics/Hash.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/Layout.hpp"
#include "Placement/LotFrame.hpp"
#include "Placement/Placement.hpp"
#include "Rules/RuleFile.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// More than half the diagonal of a playground, in metres: 6.25^2 + 6^2 = 75.0625 < 8.67^2.
constexpr double kPlaygroundHalfDiagonalM = 8.67;

// A building with the rectangle around it, so that most buildings are left out of a question by
// their rectangles alone.
struct BoundedBuilding {
    const Ring* mOutline = nullptr;
    Bounds mBounds = {};
};

// The playground that was placed: its ring, and its middle and half sides in the frame, in metres.
struct Playground {
    Ring mRing = {};
    double mAcrossM = 0.0;
    double mBackM = 0.0;
    double mHalfAcrossM = 0.0;
    double mHalfBackM = 0.0;
};

// The playground at the place (`across`, `back`) of the grid of `frame`, as PlaygroundAt says.
Playground PlaygroundOf(const LotFrame& frame, std::int64_t across, std::int64_t back, bool along) {
    Playground playground{.mAcrossM = kPlaygroundGridM * static_cast<double>(across),
                          .mBackM = kPlaygroundGridM * static_cast<double>(back),
                          .mHalfAcrossM = (along ? kPlaygroundLongM : kPlaygroundShortM) / 2.0,
                          .mHalfBackM = (along ? kPlaygroundShortM : kPlaygroundLongM) / 2.0};
    const double acrossM = playground.mAcrossM;
    const double backM = playground.mBackM;
    const double halfAcrossM = playground.mHalfAcrossM;
    const double halfBackM = playground.mHalfBackM;
    // `across` and `back` turn as east and north do, so the ring runs counter-clockwise.
    Rings rings = {{frame.ToGrid(acrossM - halfAcrossM, backM - halfBackM),
                    frame.ToGrid(acrossM + halfAcrossM, backM - halfBackM),
                    frame.ToGrid(acrossM + halfAcrossM, backM + halfBackM),
                    frame.ToGrid(acrossM - halfAcrossM, backM + halfBackM)}};
    MakeCanonical(rings);
    if (!rings.empty()) {
        playground.mRing = std::move(rings.front());
    }
    return playground;
}

// A footpath that counts, with what decides which are taken.
struct FootpathCandidate {
    GridPoint mStart = {};
    GridPoint mEnd = {};
    double mRoomM = 0.0;
    std::uint64_t mSquaredLengthGu = 0;
};

// The buildings of `placement` with their rectangles.
std::vector<BoundedBuilding> BuildingsOf(const LotPlacement& placement) {
    std::vector<BoundedBuilding> buildings;
    buildings.reserve(placement.mFootprints.size());
    for (const Footprint& footprint : placement.mFootprints) {
        buildings.push_back(BoundedBuilding{.mOutline = &footprint.mOutline,
                                            .mBounds = BoundsOf(footprint.mOutline)});
    }
    return buildings;
}

// Whether `point` lies inside the area `rings`, an outer ring and its holes: inside the outer ring
// and outside every hole, on no edge.
bool InsideArea(std::span<const Ring> rings, const GridPoint& point) noexcept {
    if (rings.empty() || Locate(rings.front(), point) != RingSide::Inside) {
        return false;
    }
    return std::ranges::all_of(rings.subspan(1), [&point](const Ring& hole) {
        return Locate(hole, point) == RingSide::Outside;
    });
}

// Whether the segment from `from` to `to` comes nearer than `distanceGu` to any edge of `rings`.
bool SegmentNearerEdges(const GridPoint& from, const GridPoint& to, std::span<const Ring> rings,
                        std::int64_t distanceGu) noexcept {
    for (const Ring& ring : rings) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            if (SegmentsNearer(from, to, ring[i], ring[(i + 1) % ring.size()], distanceGu)) {
                return true;
            }
        }
    }
    return false;
}

// Whether the segment from `from` to `to` comes nearer than `distanceGu` to the region of `ring`,
// which counts as 0 away from a segment that starts inside it.
bool SegmentNearerRegion(const GridPoint& from, const GridPoint& to, const Ring& ring,
                         std::int64_t distanceGu) noexcept {
    return (Locate(ring, from) != RingSide::Outside && distanceGu > 0) ||
           SegmentNearerEdges(from, to, std::span(&ring, 1), distanceGu);
}

// Whether `point` comes nearer than `distanceGu` to the region of `ring`.
bool PointNearerRegion(const GridPoint& point, const Ring& ring, std::int64_t distanceGu) noexcept {
    return SegmentNearerRegion(point, point, ring, distanceGu);
}

// Whether the segment from `from` to `to` comes nearer than `distanceGu` to any of `buildings`.
// Only those whose rectangles, grown by the distance, touch the segment's are asked exactly.
bool SegmentNearerBuildings(const GridPoint& from, const GridPoint& to,
                            std::span<const BoundedBuilding> buildings,
                            std::int64_t distanceGu) noexcept {
    const std::array ends = {from, to};
    const Bounds bounds = Grown(BoundsOf(ends), distanceGu);
    return std::ranges::any_of(buildings, [&](const BoundedBuilding& building) {
        return Touch(bounds, building.mBounds) &&
               SegmentNearerRegion(from, to, *building.mOutline, distanceGu);
    });
}

// The distance from `point` to the segment from `from` to `to`, in metres, with `+ - * /` and
// `sqrt` alone, so the same on every system (ADR 0001).
double PointToSegmentM(const GridPoint& point, const GridPoint& from,
                       const GridPoint& to) noexcept {
    const double alongEast = GuToMetres(to.mEast - from.mEast);
    const double alongNorth = GuToMetres(to.mNorth - from.mNorth);
    const double pointEast = GuToMetres(point.mEast - from.mEast);
    const double pointNorth = GuToMetres(point.mNorth - from.mNorth);
    const double squaredLength = (alongEast * alongEast) + (alongNorth * alongNorth);
    double share = 0.0;
    if (squaredLength > 0.0) {
        share = std::clamp(((pointEast * alongEast) + (pointNorth * alongNorth)) / squaredLength,
                           0.0, 1.0);
    }
    const double east = pointEast - (share * alongEast);
    const double north = pointNorth - (share * alongNorth);
    return std::sqrt((east * east) + (north * north));
}

// The distance between two segments that don't meet, in metres: the least from an end of one to
// the other.
double SegmentToSegmentM(const GridPoint& p, const GridPoint& q, const GridPoint& r,
                         const GridPoint& s) noexcept {
    return std::min({PointToSegmentM(p, r, s), PointToSegmentM(q, r, s), PointToSegmentM(r, p, q),
                     PointToSegmentM(s, p, q)});
}

// The least distance from the segment from `from` to `to` to the edges of `buildings`, in metres,
// infinite when there are none. Precondition: the segment meets no building.
double RoomM(const GridPoint& from, const GridPoint& to,
             std::span<const BoundedBuilding> buildings) {
    double roomM = std::numeric_limits<double>::infinity();
    for (const BoundedBuilding& building : buildings) {
        const Ring& ring = *building.mOutline;
        for (std::size_t i = 0; i < ring.size(); ++i) {
            roomM =
                std::min(roomM, SegmentToSegmentM(from, to, ring[i], ring[(i + 1) % ring.size()]));
        }
    }
    return roomM;
}

// The green land of `placement`, each an area of an outer ring and its holes.
std::vector<const Rings*> GreenOf(const LotPlacement& placement) {
    std::vector<const Rings*> green;
    for (const OpenLand& land : placement.mOpenLand) {
        if (land.mKind == OpenLandKind::Green && !land.mArea.empty()) {
            green.push_back(&land.mArea);
        }
    }
    return green;
}

// Whether the playground `ring` fits on `area`, among `buildings`, on `green`, as
// AddSharedCourtyard says: the cheap questions first, Clipper2 last. `middle` is its middle,
// rounded to the grid.
bool PlaygroundFits(const Ring& ring, const GridPoint& middle, std::span<const Ring> area,
                    std::span<const BoundedBuilding> buildings,
                    std::span<const Rings* const> green) {
    if (!std::ranges::all_of(ring,
                             [&](const GridPoint& corner) { return InsideArea(area, corner); })) {
        return false;
    }
    // A hole of the Lot that lies wholly inside the playground.
    if (std::ranges::any_of(area.subspan(1), [&ring](const Ring& hole) {
            return Locate(ring, hole.front()) != RingSide::Outside;
        })) {
        return false;
    }
    // The distance from the middle to an edge settles most edges at once, decided exactly. The
    // playground holds the circle of half its short side around its middle and lies within half
    // its diagonal of it, each up to the rounding of its corners and middle to the grid, a few grid
    // units, far within kSureM, so neither shortcut can change the answer. Only an edge in between
    // is asked about every side of the playground.
    constexpr double kSureM = 0.01;
    const auto middleNearer = [&middle](const Ring& edges, std::int64_t distanceGu) {
        for (std::size_t e = 0; e < edges.size(); ++e) {
            if (PointNearerSegment(middle, edges[e], edges[(e + 1) % edges.size()], distanceGu)) {
                return true;
            }
        }
        return false;
    };
    const std::int64_t edgeGu = MetresToGu(kPlaygroundFromEdgeM);
    const std::int64_t nearerEdgeGu =
        MetresToGu(kPlaygroundFromEdgeM + (kPlaygroundShortM / 2.0) - kSureM);
    const std::int64_t fartherEdgeGu =
        MetresToGu(kPlaygroundFromEdgeM + kPlaygroundHalfDiagonalM + kSureM);
    for (const Ring& edges : area) {
        for (std::size_t e = 0; e < edges.size(); ++e) {
            const GridPoint& from = edges[e];
            const GridPoint& to = edges[(e + 1) % edges.size()];
            if (PointNearerSegment(middle, from, to, nearerEdgeGu)) {
                return false;
            }
            if (!PointNearerSegment(middle, from, to, fartherEdgeGu)) {
                continue;
            }
            for (std::size_t i = 0; i < ring.size(); ++i) {
                if (SegmentsNearer(ring[i], ring[(i + 1) % ring.size()], from, to, edgeGu)) {
                    return false;
                }
            }
        }
    }
    const std::int64_t buildingGu = MetresToGu(kPlaygroundFromBuildingM);
    const std::int64_t nearerBuildingGu =
        MetresToGu(kPlaygroundFromBuildingM + (kPlaygroundShortM / 2.0) - kSureM);
    const std::int64_t fartherBuildingGu =
        MetresToGu(kPlaygroundFromBuildingM + kPlaygroundHalfDiagonalM + kSureM);
    const Bounds bounds = BoundsOf(ring);
    const Bounds grown = Grown(bounds, buildingGu);
    // As for the edges, the distance from the middle settles most buildings at once, unless the
    // middle lies inside one.
    for (const BoundedBuilding& building : buildings) {
        if (!Touch(grown, building.mBounds)) {
            continue;
        }
        const Ring& outline = *building.mOutline;
        if (Locate(outline, middle) != RingSide::Outside ||
            middleNearer(outline, nearerBuildingGu)) {
            return false;
        }
        if (middleNearer(outline, fartherBuildingGu) && RingsNearer(ring, outline, buildingGu)) {
            return false;
        }
    }
    // Wholly on the green land: the green land within the playground is all of it.
    Rings near;
    for (const Rings* land : green) {
        if (Touch(bounds, BoundsOf(land->front()))) {
            near.insert(near.end(), land->begin(), land->end());
        }
    }
    if (near.empty()) {
        return false;
    }
    const std::optional<Rings> common =
        Boolean(BooleanOperation::Intersection, std::span(&ring, 1), near);
    // When Clipper2 fails, which on the grid is our bug, the place counts as taken.
    return common.has_value() && TwiceSignedArea(*common) == TwiceSignedArea(ring);
}

// The first place of the grid of `frame` where a playground fits, as AddSharedCourtyard says, or
// none.
std::optional<Playground> FindPlayground(const LotFrame& frame, std::span<const Ring> area,
                                         std::span<const BoundedBuilding> buildings,
                                         std::span<const Rings* const> green) {
    const std::optional<GridPoint> centroid = Centroid(area);
    if (!centroid.has_value()) {
        return std::nullopt;
    }
    // A middle nearer the frame's extent than this has no room, so only those beyond it are tried.
    constexpr double kLeastFromExtentM = kPlaygroundFromEdgeM + (kPlaygroundShortM / 2.0);
    const auto first = [](double fromM) {
        return static_cast<std::int64_t>(std::ceil((fromM + kLeastFromExtentM) / kPlaygroundGridM));
    };
    const auto last = [](double toM) {
        return static_cast<std::int64_t>(std::floor((toM - kLeastFromExtentM) / kPlaygroundGridM));
    };
    const auto middleAt = [&frame](std::int64_t across, std::int64_t back) {
        return frame.ToGrid(kPlaygroundGridM * static_cast<double>(across),
                            kPlaygroundGridM * static_cast<double>(back));
    };
    // Each place by its squared distance from the centroid, the way round, `back` and `across`.
    std::vector<std::tuple<std::uint64_t, int, std::int64_t, std::int64_t>> places;
    for (std::int64_t back = first(frame.mFrontM); back <= last(frame.mBackM); ++back) {
        for (std::int64_t across = first(frame.mLeftM); across <= last(frame.mRightM); ++across) {
            const std::uint64_t squaredGu = SquaredLength(middleAt(across, back), *centroid);
            places.emplace_back(squaredGu, 0, back, across);
            places.emplace_back(squaredGu, 1, back, across);
        }
    }
    std::ranges::sort(places);
    for (const auto& [squaredGu, way, back, across] : places) {
        Playground playground = PlaygroundOf(frame, across, back, way == 0);
        if (PlaygroundFits(playground.mRing, middleAt(across, back), area, buildings, green)) {
            return playground;
        }
    }
    return std::nullopt;
}

// `placement`'s open land with `playground` cut out of its green land and added after the green
// land and the courtyards, or none when Clipper2 fails, which on the grid is our bug.
std::optional<std::vector<OpenLand>> CutPlayground(const LotPlacement& placement,
                                                   const Ring& playground,
                                                   const SharedCourtyardSite& site) {
    const Bounds bounds = BoundsOf(playground);
    std::vector<OpenLand> open;
    std::size_t after = 0;
    for (const OpenLand& land : placement.mOpenLand) {
        if (land.mKind != OpenLandKind::Green || land.mArea.empty() ||
            !Touch(bounds, BoundsOf(land.mArea.front()))) {
            open.push_back(land);
        } else {
            const std::optional<std::vector<Rings>> pieces =
                BooleanAreas(BooleanOperation::Difference, land.mArea, std::span(&playground, 1));
            if (!pieces.has_value()) {
                return std::nullopt;
            }
            for (const Rings& piece : *pieces) {
                open.push_back(OpenLand{
                    .mKind = land.mKind, .mBlock = land.mBlock, .mLot = land.mLot, .mArea = piece});
            }
        }
        if (land.mKind == OpenLandKind::Green || land.mKind == OpenLandKind::Courtyard ||
            land.mKind == OpenLandKind::Playground) {
            after = open.size();
        }
    }
    open.insert(open.begin() + static_cast<std::ptrdiff_t>(after),
                OpenLand{.mKind = OpenLandKind::Playground,
                         .mBlock = site.mBlock,
                         .mLot = site.mLot,
                         .mArea = {playground}});
    return open;
}

// The footpaths from the edges of `site` at a street to `playground`, as AddSharedCourtyard says.
std::vector<Footpath> FindFootpaths(const LotFrame& frame, const SharedCourtyardSite& site,
                                    const Playground& playground,
                                    std::span<const BoundedBuilding> buildings,
                                    std::span<const OpenLand> openLand) {
    const Ring& outline = site.mArea.front();
    const std::int64_t buildingGu = MetresToGu(kFootpathFromBuildingM);
    const std::int64_t halfWidthGu = MetresToGu(kFootpathWidthM / 2.0);
    // The open land a footpath keeps off, so that it lies on the green land: all but the green
    // land and the playground it leads to.
    std::vector<std::pair<const Rings*, Bounds>> notGreen;
    for (const OpenLand& land : openLand) {
        const bool ours =
            land.mKind == OpenLandKind::Playground && land.mArea == Rings{playground.mRing};
        if (land.mKind != OpenLandKind::Green && !ours && !land.mArea.empty()) {
            notGreen.emplace_back(&land.mArea, BoundsOf(land.mArea.front()));
        }
    }
    const auto offGreen = [&](const GridPoint& start, const GridPoint& end) {
        const std::array ends = {start, end};
        const Bounds bounds = Grown(BoundsOf(ends), halfWidthGu);
        return std::ranges::any_of(notGreen, [&](const auto& land) {
            return Touch(bounds, land.second) &&
                   (InsideArea(*land.first, start) ||
                    SegmentNearerEdges(start, end, *land.first, halfWidthGu));
        });
    };
    // Whether the line from `start`, on edge `edge` of the outline, comes nearer than half its
    // width to any other edge of the Lot, as it does when it leaves the Lot at an inward corner or
    // runs across a hole: a line that starts outwards meets another edge on its way back in.
    const auto leavesLot = [&](const GridPoint& start, const GridPoint& end, std::size_t edge) {
        for (std::size_t i = 0; i < outline.size(); ++i) {
            if (i != edge && SegmentsNearer(start, end, outline[i],
                                            outline[(i + 1) % outline.size()], halfWidthGu)) {
                return true;
            }
        }
        return SegmentNearerEdges(start, end, site.mArea.subspan(1), halfWidthGu);
    };
    std::vector<FootpathCandidate> candidates;
    for (const std::size_t edge : site.mStreetEdges) {
        const GridPoint& from = outline[edge];
        const GridPoint& to = outline[(edge + 1) % outline.size()];
        const double lengthM = DistanceM(from, to);
        // Counted in steps, so that no sum of `double`s piles up.
        for (std::size_t step = 0;; ++step) {
            const double atM = kFootpathFromCornerM + (kFootpathStepM * static_cast<double>(step));
            if (atM > lengthM - kFootpathFromCornerM) {
                break;
            }
            const double share = atM / lengthM;
            const GridPoint start{
                .mEast = from.mEast + MetresToGu(GuToMetres(to.mEast - from.mEast) * share),
                .mNorth = from.mNorth + MetresToGu(GuToMetres(to.mNorth - from.mNorth) * share)};
            // Where the line towards the middle enters the playground: the later of where it
            // enters the band of each pair of its sides.
            const double acrossM = frame.AcrossOf(start) - playground.mAcrossM;
            const double backM = frame.BackOf(start) - playground.mBackM;
            const auto entering = [](double offsetM, double halfM) {
                const double distanceM = std::abs(offsetM);
                return distanceM > halfM ? (distanceM - halfM) / distanceM : 0.0;
            };
            const double reach = std::max(entering(acrossM, playground.mHalfAcrossM),
                                          entering(backM, playground.mHalfBackM));
            const GridPoint end = frame.ToGrid(playground.mAcrossM + (acrossM * (1.0 - reach)),
                                               playground.mBackM + (backM * (1.0 - reach)));
            if (end == start || SegmentNearerBuildings(start, end, buildings, buildingGu) ||
                leavesLot(start, end, edge) || offGreen(start, end)) {
                continue;
            }
            candidates.push_back(FootpathCandidate{.mStart = start,
                                                   .mEnd = end,
                                                   .mRoomM = RoomM(start, end, buildings),
                                                   .mSquaredLengthGu = SquaredLength(start, end)});
        }
    }
    // The most room first, of equal ones the shortest, then the first.
    std::ranges::stable_sort(candidates,
                             [](const FootpathCandidate& a, const FootpathCandidate& b) {
                                 if (a.mRoomM != b.mRoomM) {
                                     return a.mRoomM > b.mRoomM;
                                 }
                                 return a.mSquaredLengthGu < b.mSquaredLengthGu;
                             });
    const std::int64_t apartGu = MetresToGu(kFootpathApartM);
    const auto squaredApartGu = static_cast<std::uint64_t>(apartGu * apartGu);
    std::vector<Footpath> taken;
    for (const FootpathCandidate& candidate : candidates) {
        if (taken.size() == kMostFootpaths) {
            break;
        }
        if (std::ranges::all_of(taken, [&](const Footpath& footpath) {
                return SquaredLength(footpath.mCentreLine.front(), candidate.mStart) >=
                       squaredApartGu;
            })) {
            taken.push_back(Footpath{.mCentreLine = {candidate.mStart, candidate.mEnd},
                                     .mHalfWidthGu = halfWidthGu});
        }
    }
    return taken;
}

// The trees of `site`, as AddSharedCourtyard says.
std::vector<Tree> FindTrees(const LotFrame& frame, const SharedCourtyardSite& site,
                            const LotPlacement& placement,
                            std::span<const BoundedBuilding> buildings,
                            const std::optional<Playground>& playground) {
    const Int128 twiceSquareGuPerTree = Int128(2) * Int128(MetresToGu(1.0) * MetresToGu(1.0)) *
                                        Int128(static_cast<std::int64_t>(kSquareMPerTree));
    const Int128 twiceAreaSquareGu = TwiceSignedArea(site.mArea);
    if (twiceAreaSquareGu.Sign() <= 0) {
        return {};
    }
    const auto wanted =
        static_cast<std::size_t>(RoundedQuotient(twiceAreaSquareGu, twiceSquareGuPerTree));
    const std::vector<const Rings*> green = GreenOf(placement);
    const std::int64_t edgeGu = MetresToGu(kTreeFromEdgeM);
    const std::int64_t buildingGu = MetresToGu(kTreeFromBuildingM);
    const std::int64_t playgroundGu = MetresToGu(kTreeFromPlaygroundM);
    const std::int64_t footpathGu = MetresToGu(kTreeFromFootpathM);
    const std::int64_t treeGu = MetresToGu(kTreeFromTreeM);
    const auto squaredTreeGu = static_cast<std::uint64_t>(treeGu * treeGu);
    const HashPrefix hash(site.mSeed, StreamId::SharedCourtyard, site.mBlock);
    const auto draw = [&hash](std::size_t tree, std::size_t attempt, SharedCourtyardRoll roll) {
        return ToUnitDouble(hash.Hash(tree, attempt, static_cast<std::uint32_t>(roll)));
    };
    std::vector<Tree> trees;
    for (std::size_t tree = 0; tree < wanted; ++tree) {
        for (std::size_t attempt = 0; attempt < kTriesPerTree; ++attempt) {
            const GridPoint place = frame.ToGrid(
                frame.mLeftM + (draw(tree, attempt, SharedCourtyardRoll::Across) * frame.WidthM()),
                frame.mFrontM + (draw(tree, attempt, SharedCourtyardRoll::Back) *
                                 (frame.mBackM - frame.mFrontM)));
            // The cheapest questions first.
            const bool stands =
                std::ranges::all_of(trees,
                                    [&](const Tree& other) {
                                        return SquaredLength(other.mPlace, place) >= squaredTreeGu;
                                    }) &&
                std::ranges::none_of(placement.mFootpaths,
                                     [&](const Footpath& footpath) {
                                         return PointNearerSegment(
                                             place, footpath.mCentreLine.front(),
                                             footpath.mCentreLine.back(), footpathGu);
                                     }) &&
                !(playground.has_value() &&
                  PointNearerRegion(place, playground->mRing, playgroundGu)) &&
                !SegmentNearerBuildings(place, place, buildings, buildingGu) &&
                !SegmentNearerEdges(place, place, site.mArea, edgeGu) &&
                std::ranges::any_of(
                    green, [&place](const Rings* land) { return InsideArea(*land, place); });
            if (!stands) {
                continue;
            }
            const double radiusM = kSharedCourtyardCrownMinM +
                                   (draw(tree, attempt, SharedCourtyardRoll::CrownRadius) *
                                    (kSharedCourtyardCrownMaxM - kSharedCourtyardCrownMinM));
            trees.push_back(Tree{.mPlace = place,
                                 .mCrownRadiusGu = MetresToGu(radiusM),
                                 .mModel = draw(tree, attempt, SharedCourtyardRoll::Model) < 0.5
                                               ? TreeModel::Light
                                               : TreeModel::Dark});
            break;
        }
    }
    return trees;
}

} // namespace

bool CutsWholeBlocks(const DistrictKind& kind) noexcept {
    return PlainWord(CasesOf(kind.mLots, "technique")) == "whole_block";
}

LotFrame SharedCourtyardFrame(const Ring& outline) noexcept {
    return FrameOfEdge(outline, LongestEdge(outline));
}

Ring PlaygroundAt(const LotFrame& frame, std::int64_t across, std::int64_t back, bool along) {
    return PlaygroundOf(frame, across, back, along).mRing;
}

void AddSharedCourtyard(LotPlacement& placement, const SharedCourtyardSite& site) {
    if (site.mArea.empty() || site.mArea.front().size() < 3) {
        return;
    }
    const LotFrame frame = SharedCourtyardFrame(site.mArea.front());
    const std::vector<BoundedBuilding> buildings = BuildingsOf(placement);
    std::optional<Playground> playground;
    {
        const std::vector<const Rings*> green = GreenOf(placement);
        playground = FindPlayground(frame, site.mArea, buildings, green);
    }
    if (playground.has_value()) {
        std::optional<std::vector<OpenLand>> open =
            CutPlayground(placement, playground->mRing, site);
        if (open.has_value()) {
            placement.mOpenLand = std::move(*open);
            placement.mFootpaths =
                FindFootpaths(frame, site, *playground, buildings, placement.mOpenLand);
        } else {
            playground.reset();
        }
    }
    placement.mTrees = FindTrees(frame, site, placement, buildings, playground);
}

} // namespace CityGrammar::Detail
