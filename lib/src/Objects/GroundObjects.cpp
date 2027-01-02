#include "Objects/GroundObjects.hpp"

#include "Basics/Logging.hpp"
#include "Basics/NotEnoughMemory.hpp"
#include "Basics/RunTasks.hpp"
#include "Basics/Stop.hpp"
#include "Facades/FaceMesh.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Ground/FlatArea.hpp"
#include "Ground/GroundMesh.hpp"
#include "Layout/StreetLand.hpp"
#include "Objects/AreaPieces.hpp"
#include "Objects/LinesObjects.hpp"
#include "Objects/MeshParts.hpp"
#include "Objects/SurroundingsObjects.hpp"
#include "Rules/Colours.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <numeric>
#include <optional>
#include <string_view>
#include <utility>

namespace CityGrammar::Detail {

namespace {

// What MakeGroundObjects does, for the error when memory runs out.
constexpr std::string_view kMakeGround = "make the ground";

// ---------- The walls on open land ----------

// A point or a direction on the ground, in metres east and north.
struct Flat {
    double mEast = 0.0;
    double mNorth = 0.0;
};

Flat Plus(const Flat& a, const Flat& b) noexcept {
    return {.mEast = a.mEast + b.mEast, .mNorth = a.mNorth + b.mNorth};
}

Flat Minus(const Flat& a, const Flat& b) noexcept {
    return {.mEast = a.mEast - b.mEast, .mNorth = a.mNorth - b.mNorth};
}

Flat Times(const Flat& a, double factor) noexcept {
    return {.mEast = a.mEast * factor, .mNorth = a.mNorth * factor};
}

// A piece of a wall's line that is mitred at each of its inner points, and at every point when it
// is a loop.
struct WallRun {
    std::vector<Flat> mPoints;
    // Whether its last point joins its first. Then it has no ends.
    bool mLoop = false;
    // Whether its first or last end reaches half the thickness beyond its point, where the line
    // goes on in another piece.
    bool mSquareStart = false;
    bool mSquareEnd = false;
};

// One segment of a wall's line: its direction of unit length, its left normal and its length.
struct Segment {
    Flat mDirection;
    Flat mLeft;
    double mLengthM = 0.0;
};

Segment SegmentOf(const Flat& from, const Flat& to) noexcept {
    const Flat along = Minus(to, from);
    const double lengthM = std::sqrt((along.mEast * along.mEast) + (along.mNorth * along.mNorth));
    const Flat direction = Times(along, 1.0 / lengthM);
    return {.mDirection = direction,
            .mLeft = {.mEast = -direction.mNorth, .mNorth = direction.mEast},
            .mLengthM = lengthM};
}

// The point of the wall's left side at a mitred point between segments `before` and `after`,
// relative to the point; the right side's is the same the other way round.
Flat MitreOf(const Segment& before, const Segment& after) noexcept {
    const double cosine = (before.mDirection.mEast * after.mDirection.mEast) +
                          (before.mDirection.mNorth * after.mDirection.mNorth);
    return Times(Plus(before.mLeft, after.mLeft), (kWallThickM / 2.0) / (1.0 + cosine));
}

// How far the mitre between `before` and `after` reaches along each of them from their point, in
// metres, or nothing when the turn is too sharp to mitre.
std::optional<double> MitreReachM(const Segment& before, const Segment& after) noexcept {
    const double cosine = (before.mDirection.mEast * after.mDirection.mEast) +
                          (before.mDirection.mNorth * after.mDirection.mNorth);
    if (cosine < kLeastMitreCosine) {
        return std::nullopt;
    }
    const double sine = (before.mDirection.mEast * after.mDirection.mNorth) -
                        (before.mDirection.mNorth * after.mDirection.mEast);
    return (kWallThickM / 2.0) * std::abs(sine) / (1.0 + cosine);
}

// The pieces of the line `points`, in metres, each mitred at its inner points.
std::vector<WallRun> RunsOf(std::vector<Flat> points, bool loop) {
    const std::size_t pointCount = points.size();
    const std::size_t segmentCount = loop ? pointCount : pointCount - 1;
    std::vector<Segment> segments;
    segments.reserve(segmentCount);
    for (std::size_t i = 0; i < segmentCount; ++i) {
        segments.push_back(SegmentOf(points[i], points[(i + 1) % pointCount]));
    }
    // Which points are mitred, in order: each where the turn allows it and the mitre leaves room
    // on both segments, with what the mitres decided before reach along them.
    std::vector<bool> mitred(pointCount, false);
    std::vector<double> startReachM(segmentCount, 0.0);
    std::vector<double> endReachM(segmentCount, 0.0);
    for (std::size_t point = loop ? 0 : 1; point < (loop ? pointCount : pointCount - 1); ++point) {
        const std::size_t before = (point + segmentCount - 1) % segmentCount;
        const std::size_t after = point % segmentCount;
        const std::optional<double> reachM = MitreReachM(segments[before], segments[after]);
        if (reachM.has_value() && startReachM[before] + *reachM <= segments[before].mLengthM &&
            *reachM + endReachM[after] <= segments[after].mLengthM) {
            mitred[point] = true;
            endReachM[before] = *reachM;
            startReachM[after] = *reachM;
        }
    }

    std::vector<WallRun> runs;
    if (loop) {
        const auto split = std::ranges::find(mitred, false);
        if (split == mitred.end()) {
            runs.push_back({.mPoints = std::move(points), .mLoop = true});
            return runs;
        }
        // Begin at the first point that isn't mitred, and end there again.
        std::ranges::rotate(points, points.begin() + (split - mitred.begin()));
        std::rotate(mitred.begin(), split, mitred.end());
        points.push_back(points.front());
        mitred.push_back(false);
    }
    WallRun run{.mPoints = {points.front()}, .mSquareStart = loop};
    for (std::size_t i = 1; i < points.size(); ++i) {
        run.mPoints.push_back(points[i]);
        if (i + 1 < points.size() && !mitred[i]) {
            run.mSquareEnd = true;
            runs.push_back(std::move(run));
            run = WallRun{.mPoints = {points[i]}, .mSquareStart = true};
        }
    }
    run.mSquareEnd = loop;
    runs.push_back(std::move(run));
    return runs;
}

// A point of a wall at `upM`, as a mesh has it: x to the east, y up and z to the south.
std::array<float, 3> PositionOf(const Flat& point, double upM) noexcept {
    return {static_cast<float>(point.mEast), static_cast<float>(upM),
            static_cast<float>(-point.mNorth)};
}

// A normal that lies flat, pointing along `direction`.
std::array<float, 3> NormalOf(const Flat& direction) noexcept {
    return {static_cast<float>(direction.mEast), 0.0F, static_cast<float>(-direction.mNorth)};
}

// Adds the faces of `run` to `faces`: its two sides and its top for each segment, and its ends.
void AddFacesOf(const WallRun& run, std::size_t colour, std::vector<MeshFace>& faces) {
    const std::size_t pointCount = run.mPoints.size();
    const std::size_t segmentCount = run.mLoop ? pointCount : pointCount - 1;
    std::vector<Segment> segments;
    segments.reserve(segmentCount);
    for (std::size_t i = 0; i < segmentCount; ++i) {
        segments.push_back(SegmentOf(run.mPoints[i], run.mPoints[(i + 1) % pointCount]));
    }
    // The wall's left and right sides at each point.
    std::vector<Flat> left(pointCount);
    std::vector<Flat> right(pointCount);
    for (std::size_t i = 0; i < pointCount; ++i) {
        Flat offset;
        Flat point = run.mPoints[i];
        if (run.mLoop || (i > 0 && i + 1 < pointCount)) {
            offset = MitreOf(segments[(i + segmentCount - 1) % segmentCount],
                             segments[i % segmentCount]);
        } else if (i == 0) {
            offset = Times(segments.front().mLeft, kWallThickM / 2.0);
            if (run.mSquareStart) {
                point = Minus(point, Times(segments.front().mDirection, kWallThickM / 2.0));
            }
        } else {
            offset = Times(segments.back().mLeft, kWallThickM / 2.0);
            if (run.mSquareEnd) {
                point = Plus(point, Times(segments.back().mDirection, kWallThickM / 2.0));
            }
        }
        left[i] = Plus(point, offset);
        right[i] = Minus(point, offset);
    }
    const auto low = [](const Flat& point) {
        return PositionOf(point, -kWallDeepM);
    };
    const auto high = [](const Flat& point) {
        return PositionOf(point, kWallHighM);
    };
    const std::array<float, 3> up{0.0F, 1.0F, 0.0F};
    for (std::size_t i = 0; i < segmentCount; ++i) {
        const std::size_t next = (i + 1) % pointCount;
        const Flat& leftNormal = segments[i].mLeft;
        faces.push_back(
            {.mColour = colour,
             .mPositions = {low(left[i]), high(left[i]), high(left[next]), low(left[next])},
             .mNormal = NormalOf(leftNormal)});
        faces.push_back(
            {.mColour = colour,
             .mPositions = {low(right[i]), low(right[next]), high(right[next]), high(right[i])},
             .mNormal = NormalOf(Times(leftNormal, -1.0))});
        faces.push_back(
            {.mColour = colour,
             .mPositions = {high(left[i]), high(right[i]), high(right[next]), high(left[next])},
             .mNormal = up});
    }
    if (!run.mLoop) {
        faces.push_back({.mColour = colour,
                         .mPositions = {low(right.front()), high(right.front()), high(left.front()),
                                        low(left.front())},
                         .mNormal = NormalOf(Times(segments.front().mDirection, -1.0))});
        faces.push_back({.mColour = colour,
                         .mPositions = {low(left.back()), high(left.back()), high(right.back()),
                                        low(right.back())},
                         .mNormal = NormalOf(segments.back().mDirection)});
    }
}

// ---------- The ground ----------

// One flat area of the ground: its rings, its height, its colour, and the land that it leaves out.
struct GroundArea {
    std::span<const Ring> mArea;
    double mUpM = 0.0;
    std::size_t mColour = 0;
    std::span<const Ring> mWithout = {};
};

// The meshes of one flat area, and how many pieces of it could not be cut into triangles.
struct AreaMeshes {
    std::vector<GroundMesh> mPieces;
    std::size_t mLeftOut = 0;
};

// Whether the rectangles round `a` and `b` have a point in common.
bool MayTouch(std::span<const Ring> a, std::span<const Ring> b) {
    const auto boundsOf = [](std::span<const Ring> rings) {
        std::vector<GridPoint> points;
        for (const Ring& ring : rings) {
            points.insert(points.end(), ring.begin(), ring.end());
        }
        return BoundsOf(points);
    };
    if (a.empty() || b.empty()) {
        return false;
    }
    const Bounds first = boundsOf(a);
    const Bounds second = boundsOf(b);
    return first.mWest <= second.mEast && second.mWest <= first.mEast &&
           first.mSouth <= second.mNorth && second.mSouth <= first.mNorth;
}

// The meshes of `area`: one of the whole area, as the Layout has it, unless it leaves out land.
AreaMeshes MeshesOf(const GroundArea& area, const GridPoint& zero) {
    AreaMeshes meshes;
    const auto add = [&](std::span<const Ring> piece) {
        if (std::optional<GroundMesh> mesh = MakeFlatAreaMesh(piece, area.mUpM, zero)) {
            meshes.mPieces.push_back(std::move(*mesh));
        } else {
            ++meshes.mLeftOut;
        }
    };
    if (!MayTouch(area.mArea, area.mWithout)) {
        add(area.mArea);
        return meshes;
    }
    const std::optional<std::vector<Rings>> pieces =
        PiecesOf(BooleanOperation::Difference, area.mArea, area.mWithout);
    if (!pieces.has_value()) {
        ++meshes.mLeftOut;
        return meshes;
    }
    for (const Rings& piece : *pieces) {
        add(piece);
    }
    return meshes;
}

// The colours of the ground, as indices in Colours().
struct GroundColours {
    std::size_t mField = ColourIndex("field");
    std::size_t mLand = ColourIndex("land");
    std::size_t mStreet = ColourIndex("street");
    std::size_t mGarden = ColourIndex("garden");
    std::size_t mPark = ColourIndex("park");
    std::size_t mCourtyard = ColourIndex("courtyard");
    std::size_t mSquare = ColourIndex("square");
    std::size_t mWater = ColourIndex("water");
    std::size_t mPath = ColourIndex("path");
};

std::size_t ColourOf(const Block& block, const GroundColours& colours) noexcept {
    if (!block.mAmenity.has_value()) {
        return colours.mLand;
    }
    switch (*block.mAmenity) {
    case AmenityKind::Green:
    case AmenityKind::Park:
    case AmenityKind::Cemetery:
    case AmenityKind::Church:
    case AmenityKind::RainBasin:
        return colours.mPark;
    case AmenityKind::Playground:
        return colours.mPath;
    case AmenityKind::MarketSquare:
    case AmenityKind::TownHall:
    case AmenityKind::Square:
    case AmenityKind::School:
    case AmenityKind::Kindergarten:
    case AmenityKind::MarketHall:
    case AmenityKind::Court:
    case AmenityKind::Station:
        return colours.mSquare;
    }
    return colours.mSquare;
}

std::size_t ColourOf(const Layout& layout, const OpenLand& land,
                     const GroundColours& colours) noexcept {
    switch (land.mKind) {
    case OpenLandKind::Green: {
        const bool blockAmenity = layout.mBlocks[land.mBlock].mAmenity.has_value();
        const bool lotAmenity =
            land.mLot.has_value() && layout.mLots[*land.mLot].mAmenity.has_value();
        return blockAmenity || lotAmenity ? colours.mPark : colours.mGarden;
    }
    case OpenLandKind::Garden:
        return colours.mGarden;
    case OpenLandKind::Courtyard:
        return colours.mCourtyard;
    case OpenLandKind::Playground:
        return colours.mPath;
    case OpenLandKind::Square:
        return colours.mSquare;
    }
    return colours.mGarden;
}

// The land that the footpaths cover, each widened by its half width, joined; nothing when Clipper2
// fails. Throws std::bad_alloc when there isn't enough memory.
std::optional<std::vector<Rings>> FootpathLand(std::span<const Footpath> footpaths) {
    Rings widened;
    for (const Footpath& footpath : footpaths) {
        std::optional<Rings> land =
            WidenPaths(std::span(&footpath.mCentreLine, 1), footpath.mHalfWidthGu,
                       OffsetJoin::Mitre, PathCap::Butt);
        if (!land.has_value()) {
            return std::nullopt;
        }
        std::ranges::move(*land, std::back_inserter(widened));
    }
    return BooleanAreas(BooleanOperation::Union, widened, {});
}

// The land of the streets of `layout`, Corner land included (StreetLandOf), each piece by itself;
// nothing when Clipper2 fails. Throws std::bad_alloc when there isn't enough memory.
std::optional<std::vector<Rings>> StreetPieces(const Layout& layout) {
    const std::optional<Rings> land = StreetLandOf(layout);
    if (!land.has_value()) {
        return std::nullopt;
    }
    return BooleanAreas(BooleanOperation::Union, *land, {});
}

// The river and the railway of `layout` within `fields`, or none without either or when Clipper2
// fails; the error of MakeLinesObjects when it has one.
Result<LinesObjects> LinesOf(const Layout& layout, std::span<const Rings> streets,
                             const Ring& fields, Executor* executor, LogSink* logSink,
                             const std::atomic<bool>* stop) {
    if (!layout.mRiver.has_value() && !layout.mRailway.has_value()) {
        return LinesObjects{};
    }
    Result<std::optional<LinesObjects>> lines =
        MakeLinesObjects(layout, Flattened(streets), fields, executor, stop);
    if (!lines.has_value()) {
        return Unexpected(std::move(lines).error());
    }
    if (!lines->has_value()) {
        Log(logSink, LogLevel::Error, LogSource::Settlement,
            "The land of the river and the railway could not be worked out, so the ground leaves "
            "them out.");
        return LinesObjects{};
    }
    if ((*lines)->mLeftOut > 0 && !IsStopped(stop)) {
        Log(logSink, LogLevel::Warning, LogSource::Settlement,
            "{} flat pieces of the river and the railway could not be cut into triangles, so they "
            "are left out.",
            (*lines)->mLeftOut);
    }
    return std::move(**lines);
}

// The land at the height of the Districts that they leave out: the cut, the Bank and the land of
// the railway.
Rings NotDistrictLand(const LinesObjects& lines) {
    Rings land = lines.mCut;
    for (const std::vector<Rings>* pieces :
         {&lines.mGreenBank, &lines.mQuay, &lines.mRailwayLand}) {
        std::ranges::move(Flattened(*pieces), std::back_inserter(land));
    }
    return land;
}

// The fields: the rectangle round the Districts and `streets`, kFieldsBeyondM larger on each side,
// and round `surroundings`, kFieldsBeyondSurroundingsM larger, or none without any of them.
std::optional<Ring> FieldsOf(const Layout& layout, std::span<const Rings> streets,
                             const std::optional<Bounds>& surroundings) {
    std::vector<GridPoint> points;
    for (const District& district : layout.mDistricts) {
        for (const Ring& ring : district.mOutline) {
            points.insert(points.end(), ring.begin(), ring.end());
        }
    }
    for (const Rings& piece : streets) {
        for (const Ring& ring : piece) {
            points.insert(points.end(), ring.begin(), ring.end());
        }
    }
    std::vector<GridPoint> corners;
    if (!points.empty()) {
        const Bounds bounds = Grown(BoundsOf(points), MetresToGu(kFieldsBeyondM));
        corners.push_back({.mEast = bounds.mWest, .mNorth = bounds.mSouth});
        corners.push_back({.mEast = bounds.mEast, .mNorth = bounds.mNorth});
    }
    if (surroundings.has_value()) {
        const Bounds bounds = Grown(*surroundings, MetresToGu(kFieldsBeyondSurroundingsM));
        corners.push_back({.mEast = bounds.mWest, .mNorth = bounds.mSouth});
        corners.push_back({.mEast = bounds.mEast, .mNorth = bounds.mNorth});
    }
    if (corners.empty()) {
        return std::nullopt;
    }
    const Bounds bounds = BoundsOf(corners);
    return Ring{{.mEast = bounds.mWest, .mNorth = bounds.mSouth},
                {.mEast = bounds.mEast, .mNorth = bounds.mSouth},
                {.mEast = bounds.mEast, .mNorth = bounds.mNorth},
                {.mEast = bounds.mWest, .mNorth = bounds.mNorth}};
}

// A tree model as a mesh of two parts: its crown in `crownColour`, then its trunk.
FacadeMesh TreeModelOf(TreeModel model, std::size_t crownColour, std::size_t trunkColour) {
    const TreeMesh tree = MakeTreeMesh(model);
    FacadeMesh mesh;
    AddTo(mesh, tree.mCrown, crownColour);
    AddTo(mesh, tree.mTrunk, trunkColour);
    return mesh;
}

} // namespace

FacadeMesh MakeWallMesh(std::span<const Path> lines, const GridPoint& zero) {
    const std::size_t colour = ColourIndex("plinth");
    std::vector<MeshFace> faces;
    for (const Path& line : lines) {
        Path points;
        for (const GridPoint& point : line) {
            if (points.empty() || points.back() != point) {
                points.push_back(point);
            }
        }
        const bool loop = points.size() >= 4 && points.front() == points.back();
        if (loop) {
            points.pop_back();
        }
        if (points.size() < 2) {
            continue;
        }
        std::vector<Flat> flat;
        flat.reserve(points.size());
        for (const GridPoint& point : points) {
            flat.push_back({.mEast = GuToMetres(point.mEast - zero.mEast),
                            .mNorth = GuToMetres(point.mNorth - zero.mNorth)});
        }
        for (const WallRun& run : RunsOf(std::move(flat), loop)) {
            AddFacesOf(run, colour, faces);
        }
    }
    return MeshOf(std::move(faces));
}

namespace {

// Makes everything as MakeGroundObjects says, but throws when there isn't enough memory outside its
// tasks.
Result<GroundObjects> MakeObjects(const Layout& layout, Executor* executor, LogSink* logSink,
                                  const std::atomic<bool>* stop, const Surroundings* surroundings) {
    const GroundColours colours;
    GroundObjects objects{.mZero = layout.mCentre};
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }

    std::vector<Rings> streets;
    if (HasStreetLand(layout)) {
        if (std::optional<std::vector<Rings>> pieces = StreetPieces(layout)) {
            streets = std::move(*pieces);
        } else {
            Log(logSink, LogLevel::Error, LogSource::Settlement,
                "The land of {} streets and {} pieces of Corner land could not be worked out, so "
                "the ground leaves it out.",
                layout.mStreets.size(), layout.mCornerLand.size());
        }
    }
    std::vector<Rings> footpaths;
    if (!layout.mFootpaths.empty()) {
        if (std::optional<std::vector<Rings>> land = FootpathLand(layout.mFootpaths)) {
            footpaths = std::move(*land);
        } else {
            Log(logSink, LogLevel::Error, LogSource::Settlement,
                "The land of {} footpaths could not be worked out, so the ground leaves it out.",
                layout.mFootpaths.size());
        }
    }
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    std::optional<Bounds> surroundingsDrawn;
    if (surroundings != nullptr) {
        surroundingsDrawn = StrengthsOf(layout, *surroundings).mDrawn;
    }
    const std::optional<Ring> fields = FieldsOf(layout, streets, surroundingsDrawn);

    LinesObjects lines;
    if (fields.has_value()) {
        Result<LinesObjects> made = LinesOf(layout, streets, *fields, executor, logSink, stop);
        if (!made.has_value()) {
            return Unexpected(std::move(made).error());
        }
        lines = std::move(made).value();
    }
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    const Rings notDistricts = NotDistrictLand(lines);

    std::size_t surroundingsLeftOut = 0;
    if (surroundings != nullptr) {
        // What the Surroundings leave out: all land that the ground has below them at the heights
        // of the Districts and the streets, and the cut.
        Rings taken = notDistricts;
        for (const District& district : layout.mDistricts) {
            taken.insert(taken.end(), district.mOutline.begin(), district.mOutline.end());
        }
        std::ranges::move(Flattened(streets), std::back_inserter(taken));
        Result<SurroundingsObjects> made =
            MakeSurroundingsObjects(layout, *surroundings, taken, layout.mCentre, executor, stop);
        if (!made.has_value()) {
            return Unexpected(std::move(made).error());
        }
        if (IsStopped(stop)) {
            return Unexpected(StoppedError());
        }
        if (made->mStreetsFailed) {
            Log(logSink, LogLevel::Error, LogSource::Settlement,
                "The land of {} streets of the Surroundings could not be worked out, so the "
                "ground leaves it out.",
                surroundings->mStreets.size());
        }
        surroundingsLeftOut = made->mLeftOut;
        objects.mSurroundings = std::move(made->mMesh);
    }

    // Every flat area, from the bottom layer up, each layer in the order of the Layout.
    std::vector<GroundArea> areas;
    const auto add = [&](std::span<const Ring> area, double upM, std::size_t colour) {
        areas.push_back({.mArea = area, .mUpM = upM, .mColour = colour, .mWithout = lines.mCut});
    };
    // What already leaves out the cut.
    const auto addPieces = [&](std::span<const Rings> pieces, std::size_t colour) {
        for (const Rings& piece : pieces) {
            areas.push_back({.mArea = piece, .mUpM = kDistrictsUpM, .mColour = colour});
        }
    };
    if (fields.has_value()) {
        add(std::span(&*fields, 1), kFieldsUpM,
            surroundings != nullptr ? ColourIndex("surroundings_4") : colours.mField);
    }
    for (const District& district : layout.mDistricts) {
        areas.push_back({.mArea = district.mOutline,
                         .mUpM = kDistrictsUpM,
                         .mColour = colours.mLand,
                         .mWithout = notDistricts});
    }
    addPieces(lines.mGreenBank, colours.mPark);
    addPieces(lines.mQuay, colours.mSquare);
    addPieces(lines.mRailwayLand, colours.mLand);
    for (const Rings& piece : streets) {
        add(piece, kStreetsUpM, colours.mStreet);
    }
    for (const Block& block : layout.mBlocks) {
        add(block.mArea, kBlocksUpM, ColourOf(block, colours));
    }
    // A small square lies on the land of the streets, as on the Plan, beside the Block whose
    // corner it was; a cut-off corner stays street.
    for (const CornerLand& land : layout.mCornerLand) {
        if (land.mKind == CornerLandKind::SmallSquare) {
            add(land.mArea, kBlocksUpM, colours.mSquare);
        }
    }
    for (const OpenLand& land : layout.mOpenLand) {
        add(land.mArea, kOpenLandUpM, ColourOf(layout, land, colours));
    }
    for (const Rings& water : layout.mWater) {
        add(water, kOpenLandUpM, colours.mWater);
    }
    for (const Rings& piece : footpaths) {
        add(piece, kFootpathsUpM, colours.mPath);
    }
    std::erase_if(areas, [](const GroundArea& area) { return area.mArea.empty(); });

    std::vector<AreaMeshes> meshes(areas.size());
    const bool enoughMemory = TryTasks(executor, areas.size(), [&](std::size_t task) {
        if (IsStopped(stop)) {
            return;
        }
        meshes[task] = MeshesOf(areas[task], layout.mCentre);
    });
    // Areas that a stopped task skipped aren't left out by a failure, so nothing is logged.
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    if (!enoughMemory) {
        return Unexpected(NotEnoughMemory(kMakeGround));
    }

    // One part for each colour, in the order of Colours(), and within it the order of the areas.
    std::vector<std::size_t> order(areas.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_sort(order, {}, [&](std::size_t i) { return areas[i].mColour; });
    std::size_t leftOut = 0;
    for (const std::size_t i : order) {
        for (const GroundMesh& mesh : meshes[i].mPieces) {
            AddTo(objects.mGround, mesh, areas[i].mColour);
        }
        leftOut += meshes[i].mLeftOut;
    }
    if (leftOut > 0) {
        Log(logSink, LogLevel::Warning, LogSource::Settlement,
            "{} of {} flat areas of the ground could not be cut into triangles, so they are left "
            "out.",
            leftOut, areas.size());
    }
    if (surroundingsLeftOut > 0) {
        Log(logSink, LogLevel::Warning, LogSource::Settlement,
            "{} flat areas and boxes of the Surroundings could not be cut into triangles, so they "
            "are left out.",
            surroundingsLeftOut);
    }

    objects.mRiver = std::move(lines.mRiver);
    objects.mRailway = std::move(lines.mRailway);

    std::vector<Path> wallLines;
    wallLines.reserve(layout.mWalls.size());
    for (const WallLine& wall : layout.mWalls) {
        wallLines.push_back(wall.mLine);
    }
    objects.mWalls = MakeWallMesh(wallLines, layout.mCentre);

    if (!layout.mTrees.empty()) {
        const std::size_t trunk = ColourIndex("trunk");
        objects.mTreeModels = {TreeModelOf(TreeModel::Light, ColourIndex("light_leaves"), trunk),
                               TreeModelOf(TreeModel::Dark, ColourIndex("dark_leaves"), trunk)};
    }
    objects.mTrees.reserve(layout.mTrees.size());
    for (const Tree& tree : layout.mTrees) {
        objects.mTrees.push_back(
            {.mPositionM = {GuToMetres(tree.mPlace.mEast - layout.mCentre.mEast), 0.0,
                            -GuToMetres(tree.mPlace.mNorth - layout.mCentre.mNorth)},
             .mSize = GuToMetres(tree.mCrownRadiusGu),
             .mModel = tree.mModel});
    }
    return objects;
}

} // namespace

Result<GroundObjects> MakeGroundObjects(const Layout& layout, Executor* executor, LogSink* logSink,
                                        const std::atomic<bool>* stop,
                                        const Surroundings* surroundings) noexcept {
    try {
        return MakeObjects(layout, executor, logSink, stop, surroundings);
    } catch (...) {
        return Unexpected(NotEnoughMemory(kMakeGround));
    }
}

} // namespace CityGrammar::Detail
