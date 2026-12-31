#include "Objects/LinesObjects.hpp"

#include "Basics/Assert.hpp"
#include "Basics/RunTasks.hpp"
#include "Basics/Stop.hpp"
#include "Facades/FaceMesh.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Ground/FlatArea.hpp"
#include "Ground/GroundMesh.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Layout/Bank.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Passages.hpp"
#include "Objects/AreaPieces.hpp"
#include "Objects/CutSheet.hpp"
#include "Objects/GroundObjects.hpp"
#include "Rules/Colours.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The index of the colour called `name` in Colours(), which has it.
std::size_t ColourIndex(std::string_view name) noexcept {
    const std::optional<std::size_t> index = FindColour(name);
    CITY_GRAMMAR_ASSERT(index.has_value(), "a colour of the river or the railway is missing");
    return index.value_or(0);
}

// The colours of the river and the railway, as indices in Colours().
struct LinesColours {
    std::size_t mWater = ColourIndex("water");
    std::size_t mPark = ColourIndex("park");
    std::size_t mStreet = ColourIndex("street");
    std::size_t mConcrete = ColourIndex("concrete");
    std::size_t mGravel = ColourIndex("gravel");
    std::size_t mRail = ColourIndex("dark_frame");
};

// ---------- Faces ----------

// What one task makes: faces, and how many pieces it had to leave out.
struct Part {
    std::vector<MeshFace> mFaces;
    std::size_t mLeftOut = 0;
};

std::array<float, 3> PositionOf(const SheetPoint& point) noexcept {
    return {static_cast<float>(point.mEast), static_cast<float>(point.mUp),
            static_cast<float>(-point.mNorth)};
}

// Adds the triangle `a`, `b`, `c`, counter-clockwise as seen from outside, with its normal.
void AddTriangle(std::vector<MeshFace>& faces, std::size_t colour, const SheetPoint& a,
                 const SheetPoint& b, const SheetPoint& c) {
    const std::array<double, 3> ab{b.mEast - a.mEast, b.mUp - a.mUp, a.mNorth - b.mNorth};
    const std::array<double, 3> ac{c.mEast - a.mEast, c.mUp - a.mUp, a.mNorth - c.mNorth};
    const double x = (ab[1] * ac[2]) - (ab[2] * ac[1]);
    const double y = (ab[2] * ac[0]) - (ab[0] * ac[2]);
    const double z = (ab[0] * ac[1]) - (ab[1] * ac[0]);
    const double length = std::sqrt((x * x) + (y * y) + (z * z));
    if (length == 0.0) {
        return;
    }
    faces.push_back({.mColour = colour,
                     .mPositions = {PositionOf(a), PositionOf(b), PositionOf(c)},
                     .mNormal = {static_cast<float>(x / length), static_cast<float>(y / length),
                                 static_cast<float>(z / length)}});
}

// Adds an upright wall that hangs from `from` and `to` down to `bottomM`, or rises from them up to
// it, and looks to the right of the way from `from` to `to`, as seen from above.
void AddWall(std::vector<MeshFace>& faces, std::size_t colour, const SheetPoint& from,
             const SheetPoint& to, double bottomM) {
    SheetPoint fromBottom = from;
    fromBottom.mUp = bottomM;
    SheetPoint toBottom = to;
    toBottom.mUp = bottomM;
    if (from.mUp + to.mUp < 2.0 * bottomM) {
        // It rises: the same wall, with its lower edge given.
        AddTriangle(faces, colour, from, to, toBottom);
        AddTriangle(faces, colour, from, toBottom, fromBottom);
    } else {
        AddTriangle(faces, colour, fromBottom, toBottom, to);
        AddTriangle(faces, colour, fromBottom, to, from);
    }
}

// ---------- Flat pieces ----------

// The heights and the colours of a body with a flat top, upright sides and a flat underside.
struct SlabLook {
    double mTopM = 0.0;
    double mBottomM = 0.0;
    std::size_t mTopColour = 0;
    std::size_t mSideColour = 0;
};

// The triangles of `piece` at 0 as a sheet; nothing when it can't be cut into triangles.
std::optional<Sheet> SheetOf(std::span<const Ring> piece, const GridPoint& zero,
                             std::size_t colour) {
    const std::optional<GroundMesh> mesh = MakeFlatAreaMesh(piece, 0.0, zero);
    if (!mesh.has_value()) {
        return std::nullopt;
    }
    Sheet sheet;
    for (const MeshPoint& point : mesh->mPoints) {
        sheet.mPoints.push_back({.mEast = static_cast<double>(point.mPosition[0]),
                                 .mNorth = -static_cast<double>(point.mPosition[2])});
    }
    for (const std::array<std::uint32_t, 3>& triangle : mesh->mTriangles) {
        sheet.mTriangles.push_back({.mCorners = triangle, .mColour = colour});
    }
    return sheet;
}

SheetPoint AtHeight(SheetPoint point, double upM) noexcept {
    point.mUp = upM;
    return point;
}

// Adds `piece` as a flat face that looks up at `upM`.
void AddFlat(Part& part, std::span<const Ring> piece, const GridPoint& zero, double upM,
             std::size_t colour) {
    const std::optional<Sheet> sheet = SheetOf(piece, zero, colour);
    if (!sheet.has_value()) {
        ++part.mLeftOut;
        return;
    }
    for (const SheetTriangle& triangle : sheet->mTriangles) {
        AddTriangle(part.mFaces, colour, AtHeight(sheet->mPoints[triangle.mCorners[0]], upM),
                    AtHeight(sheet->mPoints[triangle.mCorners[1]], upM),
                    AtHeight(sheet->mPoints[triangle.mCorners[2]], upM));
    }
}

// Adds a closed body over the triangles of `sheet` that are true in `of`: their tops at
// SlabLook::mTopM, each in its own colour, and the sides and the underside in mSideColour.
void AddSlab(std::vector<MeshFace>& faces, const Sheet& sheet, const std::vector<bool>& of,
             const SlabLook& look) {
    const auto at = [&](std::uint32_t corner, double upM) {
        return AtHeight(sheet.mPoints[corner], upM);
    };
    for (std::size_t i = 0; i < sheet.mTriangles.size(); ++i) {
        if (!of[i]) {
            continue;
        }
        const auto& [corners, colour] = sheet.mTriangles[i];
        AddTriangle(faces, colour, at(corners[0], look.mTopM), at(corners[1], look.mTopM),
                    at(corners[2], look.mTopM));
        AddTriangle(faces, look.mSideColour, at(corners[0], look.mBottomM),
                    at(corners[2], look.mBottomM), at(corners[1], look.mBottomM));
    }
    for (const SheetSide& side : SidesOf(sheet, of)) {
        AddWall(faces, look.mSideColour, at(side.mFrom, look.mTopM), at(side.mTo, look.mTopM),
                look.mBottomM);
    }
}

// Adds a closed body over `piece`.
void AddSlab(Part& part, std::span<const Ring> piece, const GridPoint& zero, const SlabLook& look) {
    const std::optional<Sheet> sheet = SheetOf(piece, zero, look.mTopColour);
    if (!sheet.has_value()) {
        ++part.mLeftOut;
        return;
    }
    AddSlab(part.mFaces, *sheet, std::vector<bool>(sheet->mTriangles.size(), true), look);
}

// ---------- Lines beside a line ----------

// A point or a direction on the ground, in metres east and north.
struct Flat {
    double mEast = 0.0;
    double mNorth = 0.0;
};

// An edge of a line: its start and its end moved to the right, and its direction of unit length.
struct MovedEdge {
    Flat mFrom;
    Flat mTo;
    Flat mAlong;
    bool mLeftOut = false;
};

// Where the moved edges `before` and `after` meet: where their lines cross, at most twice the
// distance `awayM` from `corner`, the point between them on the line itself, or between their ends
// when they run almost the same way or back.
Flat MeetingOf(const MovedEdge& before, const MovedEdge& after, const Flat& corner,
               double awayM) noexcept {
    const Flat middle{.mEast = (before.mTo.mEast + after.mFrom.mEast) / 2.0,
                      .mNorth = (before.mTo.mNorth + after.mFrom.mNorth) / 2.0};
    // The sine of the turn, below which the lines count as parallel.
    constexpr double kLeastTurn = 1e-6;
    const double sine =
        (before.mAlong.mEast * after.mAlong.mNorth) - (before.mAlong.mNorth * after.mAlong.mEast);
    if (std::abs(sine) < kLeastTurn) {
        return middle;
    }
    const double east = after.mFrom.mEast - before.mTo.mEast;
    const double north = after.mFrom.mNorth - before.mTo.mNorth;
    const double alongM = ((east * after.mAlong.mNorth) - (north * after.mAlong.mEast)) / sine;
    const Flat crossing{.mEast = before.mTo.mEast + (before.mAlong.mEast * alongM),
                        .mNorth = before.mTo.mNorth + (before.mAlong.mNorth * alongM)};
    const double fromEast = crossing.mEast - corner.mEast;
    const double fromNorth = crossing.mNorth - corner.mNorth;
    const double farM = std::sqrt((fromEast * fromEast) + (fromNorth * fromNorth));
    const double mostM = 2.0 * std::abs(awayM);
    if (farM <= mostM) {
        return crossing;
    }
    return {.mEast = corner.mEast + (fromEast * (mostM / farM)),
            .mNorth = corner.mNorth + (fromNorth * (mostM / farM))};
}

// The line `awayM` to the right of `line`, or to its left when that is negative, one point for each
// point of `line`, on the grid. Its corners are mitred, and an edge of which nothing is left on the
// inside of a turn becomes one point, so several points may be the same. `loop` says whether the
// last point joins the first.
Path LineBeside(std::span<const GridPoint> line, bool loop, double awayM) {
    const std::size_t pointCount = line.size();
    const std::size_t edgeCount = loop ? pointCount : pointCount - 1;
    // In metres from the first point, which keeps the numbers small.
    const GridPoint& zero = line.front();
    std::vector<Flat> points;
    points.reserve(pointCount);
    for (const GridPoint& point : line) {
        points.push_back({.mEast = GuToMetres(point.mEast - zero.mEast),
                          .mNorth = GuToMetres(point.mNorth - zero.mNorth)});
    }
    std::vector<MovedEdge> edges(edgeCount);
    for (std::size_t i = 0; i < edgeCount; ++i) {
        const Flat& from = points[i];
        const Flat& to = points[(i + 1) % pointCount];
        const double east = to.mEast - from.mEast;
        const double north = to.mNorth - from.mNorth;
        const double lengthM = std::sqrt((east * east) + (north * north));
        if (lengthM < kShortEdgeM) {
            edges[i].mLeftOut = true;
            continue;
        }
        const Flat along{.mEast = east / lengthM, .mNorth = north / lengthM};
        const Flat moved{.mEast = along.mNorth * awayM, .mNorth = -along.mEast * awayM};
        edges[i] = {
            .mFrom = {.mEast = from.mEast + moved.mEast, .mNorth = from.mNorth + moved.mNorth},
            .mTo = {.mEast = to.mEast + moved.mEast, .mNorth = to.mNorth + moved.mNorth},
            .mAlong = along};
    }

    std::vector<Flat> beside(pointCount);
    while (true) {
        std::vector<std::size_t> left;
        for (std::size_t i = 0; i < edgeCount; ++i) {
            if (!edges[i].mLeftOut) {
                left.push_back(i);
            }
        }
        if (left.empty()) {
            return Path(line.begin(), line.end());
        }
        // Each point between two edges that are left goes where those meet, together with the
        // points of the edges left out between them.
        if (!loop) {
            for (std::size_t point = 0; point <= left.front(); ++point) {
                beside[point] = edges[left.front()].mFrom;
            }
            for (std::size_t point = left.back() + 1; point < pointCount; ++point) {
                beside[point] = edges[left.back()].mTo;
            }
        }
        for (std::size_t i = loop ? 0 : 1; i < left.size(); ++i) {
            const std::size_t before = left[(i + left.size() - 1) % left.size()];
            const std::size_t after = left[i];
            const std::size_t first = (before + 1) % pointCount;
            const Flat corner{.mEast = (points[first].mEast + points[after].mEast) / 2.0,
                              .mNorth = (points[first].mNorth + points[after].mNorth) / 2.0};
            const Flat meeting = MeetingOf(edges[before], edges[after], corner, awayM);
            for (std::size_t point = first; point != after; point = (point + 1) % pointCount) {
                beside[point] = meeting;
            }
            beside[after] = meeting;
        }
        // Leave out the edge that turned round the furthest, and look again.
        std::optional<std::size_t> worst;
        double leastM = kOnCutM;
        for (const std::size_t i : left) {
            const Flat& from = beside[i];
            const Flat& to = beside[(i + 1) % pointCount];
            const double lengthM = ((to.mEast - from.mEast) * edges[i].mAlong.mEast) +
                                   ((to.mNorth - from.mNorth) * edges[i].mAlong.mNorth);
            if (lengthM < leastM) {
                leastM = lengthM;
                worst = i;
            }
        }
        if (!worst.has_value() || left.size() <= 3) {
            break;
        }
        edges[*worst].mLeftOut = true;
    }

    Path result;
    result.reserve(pointCount);
    for (const Flat& point : beside) {
        result.push_back({.mEast = zero.mEast + MetresToGu(point.mEast),
                          .mNorth = zero.mNorth + MetresToGu(point.mNorth)});
    }
    return result;
}

// A line on the way of a strip: its points and its height.
struct StripLine {
    Path mPoints;
    double mUpM = 0.0;
};

// Builds a sheet of strips. Points at the same place and height are one point, so strips that
// have a line in common meet along whole sides.
class StripBuilder {
public:
    explicit StripBuilder(const GridPoint& zero) : mZero(zero) {}

    // Adds the strip from `left` to `right`, two lines beside the same one, with one point for each
    // of its points, `right` to the right of `left`.
    void Add(const StripLine& left, const StripLine& right, bool loop, std::size_t colour) {
        const std::size_t pointCount = left.mPoints.size();
        for (std::size_t i = 0; i + (loop ? 0U : 1U) < pointCount; ++i) {
            const std::size_t next = (i + 1) % pointCount;
            const GridPoint& a = left.mPoints[i];
            const GridPoint& b = right.mPoints[i];
            const GridPoint& c = right.mPoints[next];
            const GridPoint& d = left.mPoints[next];
            const std::array<std::uint32_t, 4> corners{
                IndexOf(a, left.mUpM), IndexOf(b, right.mUpM), IndexOf(c, right.mUpM),
                IndexOf(d, left.mUpM)};
            // The diagonal that leaves the larger of the two smaller triangles.
            const std::int64_t withoutD = TwiceArea(a, b, c);
            const std::int64_t withoutB = TwiceArea(a, c, d);
            const std::int64_t withoutC = TwiceArea(a, b, d);
            const std::int64_t withoutA = TwiceArea(b, c, d);
            if (std::min(withoutD, withoutB) >= std::min(withoutC, withoutA)) {
                AddTriangle(withoutD, {corners[0], corners[1], corners[2]}, colour);
                AddTriangle(withoutB, {corners[0], corners[2], corners[3]}, colour);
            } else {
                AddTriangle(withoutC, {corners[0], corners[1], corners[3]}, colour);
                AddTriangle(withoutA, {corners[1], corners[2], corners[3]}, colour);
            }
        }
    }

    [[nodiscard]] Sheet Take() { return std::move(mSheet); }

private:
    static std::int64_t TwiceArea(const GridPoint& a, const GridPoint& b,
                                  const GridPoint& c) noexcept {
        return ((b.mEast - a.mEast) * (c.mNorth - a.mNorth)) -
               ((b.mNorth - a.mNorth) * (c.mEast - a.mEast));
    }

    std::uint32_t IndexOf(const GridPoint& point, double upM) {
        const auto [place, added] = mPlaces.try_emplace(
            std::pair{point, upM}, static_cast<std::uint32_t>(mSheet.mPoints.size()));
        if (added) {
            mSheet.mPoints.push_back({.mEast = GuToMetres(point.mEast - mZero.mEast),
                                      .mNorth = GuToMetres(point.mNorth - mZero.mNorth),
                                      .mUp = upM});
        }
        return place->second;
    }

    void AddTriangle(std::int64_t twiceArea, const std::array<std::uint32_t, 3>& corners,
                     std::size_t colour) {
        if (twiceArea > 0) {
            mSheet.mTriangles.push_back({.mCorners = corners, .mColour = colour});
        }
    }

    GridPoint mZero;
    Sheet mSheet;
    std::map<std::pair<GridPoint, double>, std::uint32_t> mPlaces;
};

// ---------- What both lines need ----------

// What every step reads: the Layout, the land of its streets, the fields and the colours.
struct Given {
    GridPoint mZero;
    LinesLook mLook;
    std::span<const Ring> mStreetLand;
    std::span<const Ring> mFields;
    LinesColours mColours;
};

// The land of the lines, worked out before their faces: rings as Boolean and PiecesOf give them.
struct LinesLand {
    // The edges of the slopes away from the water, one for each ring of the water, before the quay
    // and what lies beyond the fields are left out, with one point for each point of the ring.
    std::vector<Path> mSlopeEdges;
    Rings mQuayReach;
    Rings mCut;
    std::vector<Rings> mWater;
    std::vector<Rings> mGreenBank;
    std::vector<Rings> mQuay;
    std::vector<Rings> mStreetBridges;
    // The strips along the river in which piers stand, without what lies beyond the fields.
    Rings mPierStrips;
    std::vector<Rings> mRailwayLand;
    // On the ground.
    std::vector<Rings> mBed;
    // The bridges over the cut, on the ground and on an embankment.
    std::vector<Rings> mRailwayBridges;
    // On the ground, the land of streets that the railway crosses. On an embankment, the gaps in
    // it.
    Rings mCrossed;
    std::vector<Rings> mStreetPiers;
    std::vector<Rings> mRailwayPiers;
};

// Boolean operations of which any may fail when Clipper2 does. Then the result is no use.
class Combiner {
public:
    [[nodiscard]] Rings Region(BooleanOperation operation, std::span<const Ring> a,
                               std::span<const Ring> b) {
        return Checked(Boolean(operation, a, b));
    }
    [[nodiscard]] std::vector<Rings> Pieces(BooleanOperation operation, std::span<const Ring> a,
                                            std::span<const Ring> b) {
        return Checked(PiecesOf(operation, a, b));
    }
    template <typename Value>
    [[nodiscard]] Value Checked(std::optional<Value> value) {
        mFailed = mFailed || !value.has_value();
        return std::move(value).value_or(Value{});
    }
    [[nodiscard]] bool Failed() const noexcept { return mFailed; }

private:
    bool mFailed = false;
};

// ---------- The land of the lines ----------

// The strips along `river`, kPierThickM wide, in which its bridges have piers.
Rings PierStripsOf(const River& river, Combiner& combine) {
    const double wideM = GuToMetres(river.mWaterWidthGu);
    const auto band = [&](double halfM) {
        return combine.Checked(WidenPaths(std::span(&river.mCentreLine, 1), MetresToGu(halfM),
                                          OffsetJoin::Mitre, PathCap::Butt));
    };
    // One strip on each side of the centre line, `besideM` from it.
    const auto both = [&](double besideM) {
        const Rings outer = band(besideM + (kPierThickM / 2.0));
        const Rings inner = band(besideM - (kPierThickM / 2.0));
        return combine.Region(BooleanOperation::Difference, outer, inner);
    };
    if (wideM >= kThreePiersFromM) {
        const Rings beside = both(wideM / 4.0);
        const Rings middle = band(kPierThickM / 2.0);
        return combine.Region(BooleanOperation::Union, beside, middle);
    }
    if (wideM > kTwoPiersBeyondM) {
        return both(wideM / 6.0);
    }
    return {};
}

// The piers of the bridges on `land`, kPierInM in from its edges.
std::vector<Rings> PiersOf(const Rings& strips, const Rings& land, std::span<const Ring> without,
                           Combiner& combine) {
    if (strips.empty()) {
        return {};
    }
    const Rings inner =
        combine.Checked(OffsetRings(land, -MetresToGu(kPierInM), OffsetJoin::Mitre));
    return combine.Pieces(BooleanOperation::Difference,
                          combine.Region(BooleanOperation::Intersection, inner, strips), without);
}

// Adds the land of `river` to `land`.
void AddRiverLand(const Layout& layout, const River& river, const Given& given, LinesLand& land,
                  Combiner& combine) {
    const double halfLandM =
        RiverValues(layout.mLinesInBorough, GuToMetres(river.mWaterWidthGu)).mHalfLandM;
    Bank bank = combine.Checked(BankOf(layout, given.mStreetLand, halfLandM, given.mFields));
    land.mQuayReach = std::move(bank.mQuayReach);

    // Water has its land to the right of each ring, on the outside of the outer ring and on the
    // inside of a hole.
    for (const Ring& ring : river.mWater) {
        land.mSlopeEdges.push_back(LineBeside(ring, true, kSlopeWideM));
    }
    const Rings slopes =
        combine.Region(BooleanOperation::Difference, land.mSlopeEdges, land.mQuayReach);
    land.mCut = combine.Region(BooleanOperation::Intersection,
                               combine.Region(BooleanOperation::Union, slopes, river.mWater),
                               given.mFields);
    land.mWater = combine.Pieces(BooleanOperation::Intersection, river.mWater, given.mFields);
    land.mStreetBridges =
        combine.Pieces(BooleanOperation::Intersection, given.mStreetLand, land.mCut);
    const Rings strips = PierStripsOf(river, combine);
    const Rings water = combine.Region(BooleanOperation::Intersection, river.mWater, given.mFields);
    land.mPierStrips = combine.Region(BooleanOperation::Intersection, strips, water);
    land.mStreetPiers = PiersOf(
        land.mPierStrips, Rings(given.mStreetLand.begin(), given.mStreetLand.end()), {}, combine);

    Rings taken = land.mCut;
    if (layout.mRailway.has_value()) {
        taken = combine.Region(BooleanOperation::Union, taken, layout.mRailway->mLand);
    }
    land.mGreenBank = combine.Pieces(BooleanOperation::Difference, bank.mGreen, taken);
    land.mQuay = combine.Pieces(BooleanOperation::Difference, bank.mQuay, taken);
}

// The rings of `pieces`, one piece after another.
Rings Flattened(std::span<const Rings> pieces) {
    Rings rings;
    for (const Rings& piece : pieces) {
        rings.insert(rings.end(), piece.begin(), piece.end());
    }
    return rings;
}

// The gaps in an embankment whose land is `visible`: where `streets` pass under it and where it
// crosses the cut, joined where less than kLeastBetweenGapsM would be left between two of them.
Rings GapsOf(const Rings& streets, const Rings& visible, const Rings& cut, Combiner& combine) {
    Rings gaps = combine.Region(BooleanOperation::Union, streets,
                                combine.Region(BooleanOperation::Intersection, visible, cut));
    if (gaps.size() < 2) {
        return gaps;
    }
    const std::int64_t halfGu = MetresToGu(kLeastBetweenGapsM / 2.0);
    const Rings joined = combine.Checked(OffsetRings(
        combine.Checked(OffsetRings(gaps, halfGu, OffsetJoin::Mitre)), -halfGu, OffsetJoin::Mitre));
    return combine.Region(BooleanOperation::Union, joined, gaps);
}

// Adds the land of `railway` to `land`, after that of the river.
void AddRailwayLand(const Layout& layout, const Railway& railway, const Given& given,
                    LinesLand& land, Combiner& combine) {
    land.mRailwayLand = combine.Pieces(
        BooleanOperation::Difference,
        combine.Region(BooleanOperation::Intersection, railway.mLand, given.mFields), land.mCut);
    const Rings visible = combine.Region(BooleanOperation::Intersection,
                                         combine.Checked(VisibleRailway(layout)), given.mFields);
    const Rings streets =
        Flattened(combine.Pieces(BooleanOperation::Intersection, given.mStreetLand, visible));
    if (given.mLook.mEmbankment) {
        land.mCrossed = GapsOf(streets, visible, land.mCut, combine);
        const Rings top =
            combine.Region(BooleanOperation::Intersection,
                           combine.Checked(WidenPaths(std::span(&railway.mCentreLine, 1),
                                                      MetresToGu(kEmbankmentTopWideM / 2.0),
                                                      OffsetJoin::Mitre, PathCap::Butt)),
                           given.mFields);
        land.mRailwayPiers = PiersOf(land.mPierStrips, top, given.mStreetLand, combine);
        return;
    }
    land.mCrossed = streets;
    const Rings open = combine.Region(BooleanOperation::Difference, visible, given.mStreetLand);
    land.mBed = combine.Pieces(BooleanOperation::Difference, open, land.mCut);
    land.mRailwayBridges = combine.Pieces(BooleanOperation::Intersection, open, land.mCut);
    land.mRailwayPiers = PiersOf(land.mPierStrips, open, {}, combine);
}

// ---------- The faces of the river ----------

// The slopes and the quay walls along one ring of the water, whose slope ends at `edge`.
Part SlopesAlong(const Ring& water, const Path& edge, const LinesLand& land, const Given& given) {
    StripBuilder strip(given.mZero);
    strip.Add({.mPoints = water, .mUpM = kWaterUpM}, {.mPoints = edge, .mUpM = kDistrictsUpM}, true,
              given.mColours.mPark);
    Sheet sheet = strip.Take();
    CutAlong(sheet, given.mFields, given.mZero);
    CutAlong(sheet, land.mQuayReach, given.mZero);

    std::vector<bool> slope;
    std::vector<bool> quay;
    for (const SheetTriangle& triangle : sheet.mTriangles) {
        const bool inFields = LiesIn(sheet, triangle, given.mFields, given.mZero);
        const bool isQuay = inFields && LiesIn(sheet, triangle, land.mQuayReach, given.mZero);
        slope.push_back(inFields && !isQuay);
        quay.push_back(isQuay);
    }
    Part part;
    for (std::size_t i = 0; i < sheet.mTriangles.size(); ++i) {
        if (slope[i]) {
            const auto& [corners, colour] = sheet.mTriangles[i];
            AddTriangle(part.mFaces, colour, sheet.mPoints[corners[0]], sheet.mPoints[corners[1]],
                        sheet.mPoints[corners[2]]);
        }
    }
    for (const SheetSide& side : SidesOf(sheet, slope)) {
        if (side.mBeyond.has_value() && quay[*side.mBeyond]) {
            // It looks back over the slope.
            AddWall(part.mFaces, given.mColours.mConcrete, sheet.mPoints[side.mTo],
                    sheet.mPoints[side.mFrom], kDistrictsUpM);
        }
    }
    for (const SheetSide& side : SidesOf(sheet, quay)) {
        const SheetPoint& from = sheet.mPoints[side.mFrom];
        const SheetPoint& to = sheet.mPoints[side.mTo];
        if (!side.mBeyond.has_value() && from.mUp == kWaterUpM && to.mUp == kWaterUpM) {
            AddWall(part.mFaces, given.mColours.mConcrete, from, to, kDistrictsUpM);
        }
    }
    return part;
}

// ---------- The faces of the railway ----------

// The embankment with the bridges over its gaps.
Part Embankment(const Railway& railway, const LinesLand& land, const Given& given) {
    const std::span<const GridPoint> line = railway.mCentreLine;
    const double topM = kEmbankmentTopWideM / 2.0;
    const double bottomM = kEmbankmentWidthM / 2.0;
    const std::array<StripLine, 4> lines{
        StripLine{.mPoints = LineBeside(line, false, -bottomM), .mUpM = 0.0},
        StripLine{.mPoints = LineBeside(line, false, -topM), .mUpM = kEmbankmentHighM},
        StripLine{.mPoints = LineBeside(line, false, topM), .mUpM = kEmbankmentHighM},
        StripLine{.mPoints = LineBeside(line, false, bottomM), .mUpM = 0.0}};
    StripBuilder strip(given.mZero);
    strip.Add(lines[0], lines[1], false, given.mColours.mPark);
    strip.Add(lines[1], lines[2], false, given.mColours.mGravel);
    strip.Add(lines[2], lines[3], false, given.mColours.mPark);
    Sheet sheet = strip.Take();
    CutAlong(sheet, given.mFields, given.mZero);
    CutAlong(sheet, land.mCrossed, given.mZero);
    CutAlong(sheet, land.mCut, given.mZero);

    std::vector<bool> earth;
    std::vector<bool> bridge;
    for (SheetTriangle& triangle : sheet.mTriangles) {
        const bool inFields = LiesIn(sheet, triangle, given.mFields, given.mZero);
        const bool overCut = inFields && LiesIn(sheet, triangle, land.mCut, given.mZero);
        const bool inGap =
            overCut || (inFields && LiesIn(sheet, triangle, land.mCrossed, given.mZero));
        earth.push_back(inFields && !inGap);
        bridge.push_back(inGap && triangle.mColour == given.mColours.mGravel);
        if (overCut) {
            triangle.mColour = given.mColours.mConcrete;
        }
    }
    Part part;
    for (std::size_t i = 0; i < sheet.mTriangles.size(); ++i) {
        if (earth[i]) {
            const auto& [corners, colour] = sheet.mTriangles[i];
            AddTriangle(part.mFaces, colour, sheet.mPoints[corners[0]], sheet.mPoints[corners[1]],
                        sheet.mPoints[corners[2]]);
        }
    }
    for (const SheetSide& side : SidesOf(sheet, earth)) {
        AddWall(part.mFaces, given.mColours.mConcrete, sheet.mPoints[side.mFrom],
                sheet.mPoints[side.mTo], 0.0);
    }
    AddSlab(part.mFaces, sheet, bridge,
            {.mTopM = kEmbankmentHighM,
             .mBottomM = kEmbankmentHighM - kBridgeThickM,
             .mSideColour = given.mColours.mConcrete});
    return part;
}

// The rail whose middle lies `besideM` to the right of the railway's centre line.
Part Rail(const Railway& railway, double besideM, const LinesLand& land, const Given& given) {
    const double baseM = given.mLook.mEmbankment ? kEmbankmentHighM : 0.0;
    StripBuilder strip(given.mZero);
    strip.Add({.mPoints = LineBeside(railway.mCentreLine, false, besideM - (kRailWideM / 2.0)),
               .mUpM = baseM},
              {.mPoints = LineBeside(railway.mCentreLine, false, besideM + (kRailWideM / 2.0)),
               .mUpM = baseM},
              false, given.mColours.mRail);
    Sheet sheet = strip.Take();
    CutAlong(sheet, given.mFields, given.mZero);
    if (!given.mLook.mEmbankment) {
        CutAlong(sheet, land.mCrossed, given.mZero);
    }

    Part part;
    std::vector<bool> raised;
    const auto addTop = [&](const SheetTriangle& triangle, double upM) {
        AddTriangle(part.mFaces, triangle.mColour,
                    AtHeight(sheet.mPoints[triangle.mCorners[0]], upM),
                    AtHeight(sheet.mPoints[triangle.mCorners[1]], upM),
                    AtHeight(sheet.mPoints[triangle.mCorners[2]], upM));
    };
    for (const SheetTriangle& triangle : sheet.mTriangles) {
        const bool inFields = LiesIn(sheet, triangle, given.mFields, given.mZero);
        const bool onStreet = inFields && !given.mLook.mEmbankment &&
                              LiesIn(sheet, triangle, land.mCrossed, given.mZero);
        raised.push_back(inFields && !onStreet);
        if (inFields) {
            addTop(triangle, onStreet ? kRailOnStreetUpM : baseM + kRailHighM);
        }
    }
    for (const SheetSide& side : SidesOf(sheet, raised)) {
        AddWall(part.mFaces, given.mColours.mRail,
                AtHeight(sheet.mPoints[side.mFrom], baseM + kRailHighM),
                AtHeight(sheet.mPoints[side.mTo], baseM + kRailHighM), baseM);
    }
    return part;
}

// ---------- All of it ----------

// One task: what it makes, and of which line.
struct Step {
    LineKind mLine = LineKind::River;
    std::function<Part()> mMake;
};

// The steps that make the faces of `river`.
void AddRiverSteps(const River& river, const LinesLand& land, const Given& given,
                   std::vector<Step>& steps) {
    const auto add = [&](std::function<Part()> make) {
        steps.push_back({.mLine = LineKind::River, .mMake = std::move(make)});
    };
    for (const Rings& piece : land.mWater) {
        add([&] {
            Part part;
            AddFlat(part, piece, given.mZero, kWaterUpM, given.mColours.mWater);
            return part;
        });
    }
    for (std::size_t i = 0; i < river.mWater.size(); ++i) {
        add([&, i] { return SlopesAlong(river.mWater[i], land.mSlopeEdges[i], land, given); });
    }
    for (const Rings& piece : land.mStreetBridges) {
        add([&] {
            Part part;
            AddSlab(part, piece, given.mZero,
                    {.mTopM = 0.0,
                     .mBottomM = -kBridgeThickM,
                     .mTopColour = given.mColours.mStreet,
                     .mSideColour = given.mColours.mConcrete});
            return part;
        });
    }
    for (const Rings& piece : land.mStreetPiers) {
        add([&] {
            Part part;
            AddSlab(part, piece, given.mZero,
                    {.mTopM = -kBridgeThickM,
                     .mBottomM = kWaterUpM,
                     .mTopColour = given.mColours.mConcrete,
                     .mSideColour = given.mColours.mConcrete});
            return part;
        });
    }
}

// The steps that make the faces of `railway`.
void AddRailwaySteps(const Railway& railway, const LinesLand& land, const Given& given,
                     std::vector<Step>& steps) {
    const auto add = [&](std::function<Part()> make) {
        steps.push_back({.mLine = LineKind::Railway, .mMake = std::move(make)});
    };
    const double baseM = given.mLook.mEmbankment ? kEmbankmentHighM : 0.0;
    for (const Rings& piece : land.mBed) {
        add([&] {
            Part part;
            AddFlat(part, piece, given.mZero, 0.0, given.mColours.mGravel);
            return part;
        });
    }
    if (given.mLook.mEmbankment) {
        add([&] { return Embankment(railway, land, given); });
    }
    for (const Rings& piece : land.mRailwayBridges) {
        add([&, baseM] {
            Part part;
            AddSlab(part, piece, given.mZero,
                    {.mTopM = baseM,
                     .mBottomM = baseM - kBridgeThickM,
                     .mTopColour = given.mColours.mConcrete,
                     .mSideColour = given.mColours.mConcrete});
            return part;
        });
    }
    for (const Rings& piece : land.mRailwayPiers) {
        add([&, baseM] {
            Part part;
            AddSlab(part, piece, given.mZero,
                    {.mTopM = baseM - kBridgeThickM,
                     .mBottomM = kWaterUpM,
                     .mTopColour = given.mColours.mConcrete,
                     .mSideColour = given.mColours.mConcrete});
            return part;
        });
    }
    for (const double track : {-kTracksApartM / 2.0, kTracksApartM / 2.0}) {
        for (const double rail : {-kRailsApartM / 2.0, kRailsApartM / 2.0}) {
            add([&, besideM = track + rail] { return Rail(railway, besideM, land, given); });
        }
    }
}

} // namespace

std::optional<LinesObjects> MakeLinesObjects(const Layout& layout, std::span<const Ring> streetLand,
                                             const Ring& fields, Executor* executor,
                                             const std::atomic<bool>* stop) noexcept {
    LinesObjects objects;
    if (IsStopped(stop)) {
        return objects;
    }
    const Given given{.mZero = layout.mCentre,
                      .mLook = LookOfLines(layout),
                      .mStreetLand = streetLand,
                      .mFields = std::span(&fields, 1),
                      .mColours = {}};
    LinesLand land;
    Combiner combine;
    std::vector<Step> steps;
    if (layout.mRiver.has_value()) {
        AddRiverLand(layout, *layout.mRiver, given, land, combine);
    }
    if (IsStopped(stop)) {
        return objects;
    }
    if (layout.mRailway.has_value()) {
        AddRailwayLand(layout, *layout.mRailway, given, land, combine);
    }
    if (combine.Failed()) {
        return std::nullopt;
    }
    if (layout.mRiver.has_value()) {
        AddRiverSteps(*layout.mRiver, land, given, steps);
    }
    if (layout.mRailway.has_value()) {
        AddRailwaySteps(*layout.mRailway, land, given, steps);
    }

    std::vector<Part> parts(steps.size());
    RunTasks(executor, steps.size(), [&](std::size_t task) {
        if (!IsStopped(stop)) {
            parts[task] = steps[task].mMake();
        }
    });
    if (IsStopped(stop)) {
        return objects;
    }
    std::vector<MeshFace> river;
    std::vector<MeshFace> railway;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        std::ranges::move(parts[i].mFaces,
                          std::back_inserter(steps[i].mLine == LineKind::River ? river : railway));
        objects.mLeftOut += parts[i].mLeftOut;
    }
    objects.mRiver = MeshOf(std::move(river));
    objects.mRailway = MeshOf(std::move(railway));
    objects.mCut = std::move(land.mCut);
    objects.mGreenBank = std::move(land.mGreenBank);
    objects.mQuay = std::move(land.mQuay);
    objects.mRailwayLand = std::move(land.mRailwayLand);
    return objects;
}

} // namespace CityGrammar::Detail
