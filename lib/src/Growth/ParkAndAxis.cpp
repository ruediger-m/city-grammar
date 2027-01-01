#include "Growth/ParkAndAxis.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/CutInTwo.hpp"
#include "Growth/Directions.hpp"
#include "Growth/LongSide.hpp"
#include "Growth/PieceStreets.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The centre line of edge `edge` of `piece`, along it from its first point.
SketchLine EdgeLine(const StreetPiece& piece, std::size_t edge) {
    return {.mThrough = ToMetres(piece.mRing[edge]), .mAlong = EdgeDirection(piece, edge)};
}

// Half the width of the street of edge `edge` of `piece`, in metres: 0 where none runs.
double EdgeHalfWidthM(const StreetPiece& piece, std::size_t edge) {
    const std::optional<std::int64_t>& halfWidthGu = piece.mHalfWidthGuOfEachEdge[edge];
    return halfWidthGu.has_value() ? GuToMetres(*halfWidthGu) : 0.0;
}

// The centre line of the street along the park on edge `edge` of `piece`.
SketchLine ParkStreetLine(const StreetPiece& piece, std::size_t edge, double parkWidthM) {
    const SketchLine edgeLine = EdgeLine(piece, edge);
    const double awayM = EdgeHalfWidthM(piece, edge) + parkWidthM + (kParkStreetM / 2.0);
    return {.mThrough = Moved(edgeLine.mThrough, LeftOf(edgeLine.mAlong), awayM),
            .mAlong = edgeLine.mAlong};
}

// Whether the land of `piece` beyond the park on edge `edge` and its street is large and deep
// enough for a Block.
bool LeavesABlock(const StreetPiece& piece, std::size_t edge, double parkWidthM) {
    const SketchLine edgeLine = EdgeLine(piece, edge);
    const double awayM = EdgeHalfWidthM(piece, edge) + parkWidthM + kParkStreetM;
    const SketchRegion rest =
        KeepLeft(PieceSketch(piece).PieceLand(), edgeLine, awayM, EdgeOwner{});
    if (rest.mPoints.empty() || !(AreaSquareM(rest.mPoints) >= kLeastBlockSquareM)) {
        return false;
    }
    const Extent across = ExtentAlong(rest.mPoints, LeftOf(edgeLine.mAlong));
    return across.mLargestM - across.mLeastM >= kLeastBlockDepthM;
}

// The rest of a piece beyond its park, as a piece, with the edge of the piece that each of its
// edges lies on, std::nullopt for the centre line of the street along the park, which is edge
// mParkEdge.
struct Rest {
    StreetPiece mPiece = {};
    std::vector<std::optional<std::size_t>> mPieceEdgeOfEachEdge = {};
    std::size_t mParkEdge = 0;
};

// The rest of `piece` left of `parkLine`, the centre line of the street along the park.
Rest RestOf(const StreetPiece& piece, const SketchLine& parkLine) {
    const EdgeOwner parkOwner{.mIsPieceEdge = false, .mIndex = 0};
    const SketchRegion region =
        KeepLeft(PieceSketch(piece).PieceRegion(), parkLine, 0.0, parkOwner);
    Ring ring;
    std::vector<EdgeOwner> owners;
    for (std::size_t i = 0; i < region.mPoints.size(); ++i) {
        ring.push_back(ToGrid(region.mPoints[i]));
        owners.push_back(region.mOwners[i]);
    }
    // Rounding to the grid may put a point where the park's street crosses an edge onto the
    // corner next to it, or on the line through its neighbours: it goes, and the longer of its two
    // edges keeps its owner.
    for (bool dropped = true; dropped && ring.size() >= 3;) {
        dropped = false;
        const std::size_t count = ring.size();
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t before = (i + count - 1) % count;
            const GridPoint& a = ring[before];
            const GridPoint& b = ring[i];
            const GridPoint& c = ring[(i + 1) % count];
            if (Orientation(a, b, c) > 0) {
                continue;
            }
            if (SquaredLength(b, c) > SquaredLength(a, b)) {
                owners[before] = owners[i];
            }
            ring.erase(ring.begin() + static_cast<std::ptrdiff_t>(i));
            owners.erase(owners.begin() + static_cast<std::ptrdiff_t>(i));
            dropped = true;
            break;
        }
    }
    CITY_GRAMMAR_ASSERT(ring.size() >= 3, "the rest of a piece with a park leaves a Block");
    Rest rest;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        if (owners[i].mIsPieceEdge) {
            rest.mPiece.mHalfWidthGuOfEachEdge.push_back(
                piece.mHalfWidthGuOfEachEdge[owners[i].mIndex]);
            rest.mPieceEdgeOfEachEdge.emplace_back(owners[i].mIndex);
        } else {
            rest.mPiece.mHalfWidthGuOfEachEdge.emplace_back(MetresToGu(kParkStreetM / 2.0));
            rest.mPieceEdgeOfEachEdge.emplace_back();
            rest.mParkEdge = i;
        }
    }
    rest.mPiece.mRing = std::move(ring);
    // An older street that ends in the park's part of the piece, or on the land of its street,
    // ends there and doesn't go on.
    for (const OlderStreetEnd& older : piece.mOlderStreets) {
        if (SideOf(parkLine, ToMetres(older.mPoint)) > kParkStreetM / 2.0) {
            rest.mPiece.mOlderStreets.push_back(older);
        }
    }
    return rest;
}

// How far an older street runs outside the piece beyond the land of the street of its edge, in
// metres, for the land that borders the park: only its end at the edge counts.
constexpr double kOlderOutsideM = 1.0;

// The streets round the park's part of `piece`, as a Layout has them: the street of each edge,
// holding the points where the street along the park, `parkStreets`, and the older streets end on
// it, and turning at a corner next to an edge without a street to run out of the piece, as new
// streets do (PieceSketch::AddStreet); the older streets; and the street along the park.
std::vector<Street> BorderingStreets(const StreetPiece& piece, const PieceStreets& parkStreets) {
    std::vector<Street> streets;
    const Ring& ring = piece.mRing;
    const std::size_t count = ring.size();
    for (std::size_t edge = 0; edge < count; ++edge) {
        const std::optional<std::int64_t>& halfWidthGu = piece.mHalfWidthGuOfEachEdge[edge];
        if (!halfWidthGu.has_value()) {
            continue;
        }
        const GridPoint& from = ring[edge];
        const GridPoint& to = ring[(edge + 1) % count];
        std::vector<GridPoint> held;
        for (const EdgePoint& point : parkStreets.mEdgePoints) {
            if (point.mEdge == edge) {
                held.push_back(point.mPoint);
            }
        }
        for (const OlderStreetEnd& older : piece.mOlderStreets) {
            if (PointNearerSegment(older.mPoint, from, to, kRoundingGu)) {
                held.push_back(older.mPoint);
            }
        }
        std::ranges::sort(held, [&from](const GridPoint& a, const GridPoint& b) {
            const std::uint64_t fromA = SquaredLength(from, a);
            const std::uint64_t fromB = SquaredLength(from, b);
            return fromA != fromB ? fromA < fromB
                                  : std::pair(a.mEast, a.mNorth) < std::pair(b.mEast, b.mNorth);
        });
        const auto out = [&](std::size_t without, const GridPoint& corner) {
            const Direction outwards = Opposite(LeftOf(EdgeDirection(piece, without)));
            return ToGrid(Moved(ToMetres(corner), outwards, GuToMetres(*halfWidthGu) + 1.0));
        };
        Path line;
        if (!piece.mHalfWidthGuOfEachEdge[(edge + count - 1) % count].has_value()) {
            line.push_back(out((edge + count - 1) % count, from));
        }
        line.push_back(from);
        for (const GridPoint& point : held) {
            if (!(point == line.back()) && !(point == to)) {
                line.push_back(point);
            }
        }
        line.push_back(to);
        if (!piece.mHalfWidthGuOfEachEdge[(edge + 1) % count].has_value()) {
            line.push_back(out((edge + 1) % count, to));
        }
        streets.push_back({.mCentreLine = std::move(line), .mHalfWidthGu = *halfWidthGu});
    }
    for (const OlderStreetEnd& older : piece.mOlderStreets) {
        const PointM at = ToMetres(older.mPoint);
        double edgeHalfWidthM = 0.0;
        for (std::size_t edge = 0; edge < count; ++edge) {
            if (PointNearerSegment(older.mPoint, ring[edge], ring[(edge + 1) % count],
                                   kRoundingGu)) {
                edgeHalfWidthM = std::max(edgeHalfWidthM, EdgeHalfWidthM(piece, edge));
            }
        }
        const double outsideM = edgeHalfWidthM + (older.mWidthM / 2.0) + kOlderOutsideM;
        streets.push_back(
            {.mCentreLine = {ToGrid(Moved(at, older.mArriving, -outsideM)), older.mPoint},
             .mHalfWidthGu = MetresToGu(older.mWidthM / 2.0)});
    }
    streets.push_back(parkStreets.mStreets.front());
    return streets;
}

// The park: the part of `piece` between its edge and the centre line `parkLine` of the street
// along it, without the land of the streets round it (BorderingStreets).
Rings ParkArea(const StreetPiece& piece, const SketchLine& parkLine,
               const PieceStreets& parkStreets) {
    const SketchLine back{.mThrough = parkLine.mThrough, .mAlong = Opposite(parkLine.mAlong)};
    const SketchRegion strip = KeepLeft(PieceSketch(piece).PieceRegion(), back, 0.0, EdgeOwner{});
    CITY_GRAMMAR_ASSERT(!strip.mPoints.empty(), "a park lies along an edge with a Block beyond");
    Ring ring;
    for (const PointM& point : strip.mPoints) {
        ring.push_back(ToGrid(point));
    }
    const std::vector<Street> streets = BorderingStreets(piece, parkStreets);
    const std::optional<Rings> streetLand = StreetLand(streets);
    if (!streetLand.has_value()) {
        return {};
    }
    const std::optional<std::vector<Rings>> areas =
        BooleanAreas(BooleanOperation::Difference, std::span(&ring, 1), *streetLand);
    if (!areas.has_value() || areas->empty()) {
        return {};
    }
    // Where streets meet at a corner, a sliver of land may be left between them: the park is the
    // largest piece, the first of them when two are as large.
    const Rings* largest = &areas->front();
    for (const Rings& area : *areas) {
        if (TwiceSignedArea(std::span<const Ring>(area)) >
            TwiceSignedArea(std::span<const Ring>(*largest))) {
            largest = &area;
        }
    }
    Rings park = *largest;
    TidyArea(park);
    return park;
}

// Puts `point` into the centre line `line`, which runs along `along`, after the points that lie
// less far along it, unless it holds it already.
void Hold(Path& line, const Direction& along, const GridPoint& point) {
    if (std::ranges::find(line, point) != line.end()) {
        return;
    }
    const double atM = Along(ToMetres(point), along);
    auto at = line.begin() + 1;
    while (at + 1 != line.end() && Along(ToMetres(*at), along) < atM) {
        ++at;
    }
    line.insert(at, point);
}

} // namespace

std::optional<ParkSide> ParkSideOf(std::span<const DistrictPiece> pieces, double parkWidthM) {
    for (const BeyondEdge wanted : {BeyondEdge::OlderDistrict, BeyondEdge::OuterEdge}) {
        std::optional<ParkSide> best;
        double bestM = kParkEdgeM;
        for (std::size_t index = 0; index < pieces.size(); ++index) {
            const DistrictPiece& piece = pieces[index];
            const Ring& ring = piece.mPiece.mRing;
            CITY_GRAMMAR_ASSERT(piece.mSideOfEachEdge.size() == ring.size(),
                                "each edge of a piece of a District has a side");
            for (std::size_t edge = 0; edge < ring.size(); ++edge) {
                const double lengthM = DistanceM(ring[edge], ring[(edge + 1) % ring.size()]);
                // Only a longer edge counts, so of two that are as long the first stays.
                if (piece.mSideOfEachEdge[edge] == wanted && lengthM > bestM &&
                    LeavesABlock(piece.mPiece, edge, parkWidthM)) {
                    best = ParkSide{.mPiece = index, .mEdge = edge};
                    bestM = lengthM;
                }
            }
        }
        if (best.has_value()) {
            return best;
        }
    }
    return std::nullopt;
}

std::optional<Park> ParkAndAxis(std::span<const DistrictPiece> pieces, double parkWidthM,
                                const CutValues& values) {
    const std::optional<ParkSide> side = ParkSideOf(pieces, parkWidthM);
    if (!side.has_value()) {
        return std::nullopt;
    }
    const DistrictPiece& district = pieces[side->mPiece];
    const StreetPiece& piece = district.mPiece;
    const SketchLine parkLine = ParkStreetLine(piece, side->mEdge, parkWidthM);

    // Without the older streets, so that the street along the park doesn't end on one near it and
    // turn off the line that keeps the park as wide everywhere.
    StreetPiece withoutOlder = piece;
    withoutOlder.mOlderStreets.clear();
    PieceSketch sketch(withoutOlder);
    const std::optional<std::size_t> added =
        sketch.AddStreet(sketch.PieceRegion(), parkLine, kParkStreetM);
    CITY_GRAMMAR_ASSERT(added.has_value(), "the street along a park crosses its piece");
    PieceStreets streets = sketch.Finish();

    Rest rest = RestOf(piece, parkLine);
    const SketchRegion restLand = PieceSketch(rest.mPiece).PieceLand();
    const bool greenAxis =
        !restLand.mPoints.empty() && AreaSquareM(restLand.mPoints) > kGreenAxisSquareM;
    const PieceStreets restStreets =
        CutInTwo(rest.mPiece, parkLine.mAlong, values, greenAxis, district.mKey, rest.mParkEdge);

    Path& parkStreet = streets.mStreets.front().mCentreLine;
    for (const EdgePoint& point : restStreets.mEdgePoints) {
        const std::optional<std::size_t>& edge = rest.mPieceEdgeOfEachEdge[point.mEdge];
        if (edge.has_value()) {
            streets.mEdgePoints.push_back({.mEdge = *edge, .mPoint = point.mPoint});
        } else {
            Hold(parkStreet, parkLine.mAlong, point.mPoint);
        }
    }
    const Ring& ring = piece.mRing;
    std::ranges::sort(streets.mEdgePoints, [&ring](const EdgePoint& a, const EdgePoint& b) {
        if (a.mEdge != b.mEdge) {
            return a.mEdge < b.mEdge;
        }
        const std::uint64_t fromA = SquaredLength(ring[a.mEdge], a.mPoint);
        const std::uint64_t fromB = SquaredLength(ring[b.mEdge], b.mPoint);
        return fromA != fromB ? fromA < fromB
                              : std::pair(a.mPoint.mEast, a.mPoint.mNorth) <
                                    std::pair(b.mPoint.mEast, b.mPoint.mNorth);
    });
    const auto repeated = std::ranges::unique(streets.mEdgePoints);
    streets.mEdgePoints.erase(repeated.begin(), repeated.end());

    streets.mStreets.insert(streets.mStreets.end(), restStreets.mStreets.begin(),
                            restStreets.mStreets.end());
    if (restStreets.mGreenAxis.has_value()) {
        streets.mGreenAxis = *restStreets.mGreenAxis + 1;
    }
    streets.mBlocksM = restStreets.mBlocksM;

    Park park{.mSide = *side,
              .mArea = ParkArea(piece, parkLine, streets),
              .mRest = std::move(rest.mPiece),
              .mParkStreetEdge = rest.mParkEdge,
              .mStreets = std::move(streets)};
    return park;
}

} // namespace CityGrammar::Detail
