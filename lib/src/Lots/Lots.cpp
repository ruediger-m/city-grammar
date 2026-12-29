#include "Lots/Lots.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Hash.hpp"
#include "Basics/Logging.hpp"
#include "Basics/RunTasks.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/Rounding.hpp"
#include "Layout/StreetLand.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Where a front turns back so far that the two normals nearly cancel out, 1 + their dot product
// falls below this, and the side follows the next edge's normal rather than a bisector that
// rounding points anywhere.
constexpr double kLeastTurnBack = 1.0 / 64.0;

// The shortest edge a street front keeps, in metres.
constexpr double kShortestFrontEdgeM = 0.25;

// How far outside the Block a piece starts, in metres, across its street front.
constexpr double kOutsideM = 0.5;

// A vector in metres, east and north.
struct OffsetM {
    double mEastM = 0.0;
    double mNorthM = 0.0;
};

OffsetM operator+(const OffsetM& a, const OffsetM& b) noexcept {
    return {.mEastM = a.mEastM + b.mEastM, .mNorthM = a.mNorthM + b.mNorthM};
}

OffsetM operator*(double factor, const OffsetM& a) noexcept {
    return {.mEastM = factor * a.mEastM, .mNorthM = factor * a.mNorthM};
}

double Dot(const OffsetM& a, const OffsetM& b) noexcept {
    return (a.mEastM * b.mEastM) + (a.mNorthM * b.mNorthM);
}

// From the grid point `from` to `to`, in metres: exact, since grid units are (ADR 0001).
OffsetM Between(const GridPoint& from, const GridPoint& to) noexcept {
    return {.mEastM = GuToMetres(to.mEast - from.mEast),
            .mNorthM = GuToMetres(to.mNorth - from.mNorth)};
}

// `point` moved by `by`, rounded to the grid.
GridPoint Moved(const GridPoint& point, const OffsetM& by) noexcept {
    return {.mEast = point.mEast + MetresToGu(by.mEastM),
            .mNorth = point.mNorth + MetresToGu(by.mNorthM)};
}

// The left-hand normal of the edge from `from` to `to`, a unit vector. A Block's rings keep its
// land on their left, the outer ring running counter-clockwise and the holes clockwise, so it
// points into the Block. Precondition: `from` and `to` differ.
OffsetM LeftNormal(const GridPoint& from, const GridPoint& to) noexcept {
    const OffsetM along = Between(from, to);
    const double lengthM = std::sqrt(Dot(along, along));
    return {.mEastM = -along.mNorthM / lengthM, .mNorthM = along.mEastM / lengthM};
}

Error Mistake(std::string message) {
    return Error{.mCode = ErrorCode::OutOfRange, .mMessage = std::move(message)};
}

// What `nearest_front` reads from `lots`. `vary` may be missing.
struct NearestFront {
    const Cases<Value>* mWidth = nullptr;
    const Cases<Value>* mDepth = nullptr;
    const Cases<Value>* mVary = nullptr;
};

// The value `key` of `technique`, or null.
const Cases<Value>* Find(const Technique& technique, std::string_view key) noexcept {
    const auto found = std::ranges::find(technique.mValues, key, &TechniqueValue::mKey);
    return found == technique.mValues.end() ? nullptr : &found->mValue;
}

// The word of a value that is one plain word, or none.
std::optional<std::string> PlainWord(const Cases<Value>* cases) {
    if (cases == nullptr || cases->size() != 1) {
        return std::nullopt;
    }
    const Case<Value>& only = cases->front();
    if (only.mWhen.has_value() || only.mChance.has_value() ||
        only.mDo.mValue.mKind != ValueKind::Word) {
        return std::nullopt;
    }
    return only.mDo.mValue.mWord;
}

// The values of `nearest_front` in the `lots` of `kind`, or the mistake AddLots returns.
Result<NearestFront> ReadNearestFront(const DistrictKind& kind) {
    if (!kind.mLots.has_value()) {
        return Unexpected(Mistake(std::format(
            "The District Kind {} doesn't say how its Blocks are cut into Lots: it has no lots",
            kind.mName)));
    }
    const Technique& lots = *kind.mLots;
    const std::optional<std::string> technique = PlainWord(Find(lots, "technique"));
    if (!technique.has_value()) {
        return Unexpected(
            Mistake(std::format("The lots of the District Kind {} name no technique", kind.mName)));
    }
    if (*technique != "nearest_front") {
        return Unexpected(Mistake(
            std::format("The lots of the District Kind {} use the technique {}, which isn't built",
                        kind.mName, *technique)));
    }
    const std::optional<std::string> leftover = PlainWord(Find(lots, "leftover"));
    if (!leftover.has_value()) {
        return Unexpected(Mistake(
            std::format("The lots of the District Kind {} don't say what happens to the leftover",
                        kind.mName)));
    }
    if (*leftover != "green") {
        return Unexpected(Mistake(std::format(
            "The lots of the District Kind {} have leftover = \"{}\", which isn't built: only "
            "\"green\" is",
            kind.mName, *leftover)));
    }
    NearestFront values{
        .mWidth = Find(lots, "width"), .mDepth = Find(lots, "depth"), .mVary = Find(lots, "vary")};
    for (const auto& [value, key] : {std::pair{values.mWidth, "width"}, {values.mDepth, "depth"}}) {
        if (value == nullptr) {
            return Unexpected(Mistake(
                std::format("The lots of the District Kind {} have no {}", kind.mName, key)));
        }
    }
    return values;
}

// A street front: a run of edges of one of the Block's rings along the land of the streets.
struct Front {
    // Its points in ring order, one more than its edges. For a ring that runs along streets all
    // round, its first point again at the end.
    Path mPoints = {};
    // Whether it runs all round its ring.
    bool mAllRound = false;
    // How far each point lies from the start along the front, in metres.
    std::vector<double> mAtM = {};

    [[nodiscard]] std::size_t Edges() const noexcept { return mPoints.size() - 1; }
    [[nodiscard]] double LengthM() const noexcept { return mAtM.back(); }
};

// Drops the points of `front` that make an edge shorter than kShortestFrontEdgeM, such as the
// jogs of a grid unit that rounding leaves in a Block's rings, whose direction says nothing. A
// front keeps its ends, and a front all round its ring its first point.
void DropShortEdges(Front& front) {
    const Path& points = front.mPoints;
    Path kept = {points.front()};
    for (std::size_t i = 1; i + 1 < points.size(); ++i) {
        if (DistanceM(kept.back(), points[i]) >= kShortestFrontEdgeM) {
            kept.push_back(points[i]);
        }
    }
    while (kept.size() > 1 && DistanceM(kept.back(), points.back()) < kShortestFrontEdgeM) {
        kept.pop_back();
    }
    kept.push_back(points.back());
    front.mPoints = std::move(kept);
}

// The street fronts of `area`, whose edges are at a street when their middle lies on `reach`, in
// the order of the rings and then of their first edges.
std::vector<Front> FrontsOf(const Rings& area, std::span<const Ring> reach) {
    std::vector<Front> fronts;
    for (const Ring& ring : area) {
        const std::size_t count = ring.size();
        std::vector<bool> atStreet(count);
        for (std::size_t i = 0; i < count; ++i) {
            atStreet[i] = MiddleOnLand(reach, ring[i], ring[(i + 1) % count]);
        }
        if (std::ranges::none_of(atStreet, [](bool at) { return at; })) {
            continue;
        }
        if (std::ranges::all_of(atStreet, [](bool at) { return at; })) {
            Front front{.mPoints = ring, .mAllRound = true};
            front.mPoints.push_back(ring.front());
            fronts.push_back(std::move(front));
            continue;
        }
        for (std::size_t first = 0; first < count; ++first) {
            if (!atStreet[first] || atStreet[(first + count - 1) % count]) {
                continue;
            }
            Front front{.mPoints = {ring[first]}};
            for (std::size_t edge = first; atStreet[edge]; edge = (edge + 1) % count) {
                front.mPoints.push_back(ring[(edge + 1) % count]);
            }
            fronts.push_back(std::move(front));
        }
    }
    for (Front& front : fronts) {
        DropShortEdges(front);
        front.mAtM.push_back(0.0);
        for (std::size_t edge = 0; edge < front.Edges(); ++edge) {
            front.mAtM.push_back(front.mAtM.back() +
                                 DistanceM(front.mPoints[edge], front.mPoints[edge + 1]));
        }
    }
    return fronts;
}

// A point of a street front where a side between two Lots, or the end of a Lot, starts.
struct Station {
    GridPoint mPoint = {};
    // The direction the side runs into the Block, scaled so that one step of it goes 1 m deeper
    // from the line of the edge, or the two edges, beside the point.
    OffsetM mStep = {};
    // The index of the front's edge that follows the point.
    std::size_t mEdgeAfter = 0;
};

// The station at point `index` of `front`: at right angles to the edge at the end of a front that
// doesn't run all round, else halving the angle between its two edges, where both their normals
// give the same depth.
Station StationAtPoint(const Front& front, std::size_t index) {
    const std::size_t edges = front.Edges();
    const auto normal = [&front](std::size_t edge) {
        return LeftNormal(front.mPoints[edge], front.mPoints[edge + 1]);
    };
    Station station{.mPoint = front.mPoints[index], .mEdgeAfter = index % edges};
    if (!front.mAllRound && index == 0) {
        station.mStep = normal(0);
    } else if (!front.mAllRound && index == edges) {
        station.mStep = normal(edges - 1);
    } else {
        const OffsetM before = normal(index == 0 ? edges - 1 : index - 1);
        const OffsetM after = normal(index % edges);
        const double sum = 1.0 + Dot(before, after);
        station.mStep = sum < kLeastTurnBack ? after : (1.0 / sum) * (before + after);
    }
    return station;
}

// The point kOutsideM outside the Block from `station`, back along its side.
GridPoint Outside(const Station& station) noexcept {
    // How far a step goes along the side, for 1 m deeper.
    const double slant = std::sqrt(Dot(station.mStep, station.mStep));
    return Moved(station.mPoint, (-kOutsideM / slant) * station.mStep);
}

// The edge of `front` on which the point `atM` along it lies, the later one at a point.
std::size_t EdgeAt(const Front& front, double atM) noexcept {
    const auto after = std::ranges::upper_bound(front.mAtM, atM);
    const auto edge = static_cast<std::size_t>(
        std::max<std::ptrdiff_t>(0, std::distance(front.mAtM.begin(), after) - 1));
    return std::min(edge, front.Edges() - 1);
}

// The point `atM` along `front`, rounded to the grid.
GridPoint PointAt(const Front& front, double atM) noexcept {
    const std::size_t edge = EdgeAt(front, atM);
    const double lengthM = front.mAtM[edge + 1] - front.mAtM[edge];
    const double share = std::clamp((atM - front.mAtM[edge]) / lengthM, 0.0, 1.0);
    return Moved(front.mPoints[edge],
                 share * Between(front.mPoints[edge], front.mPoints[edge + 1]));
}

// The station at `atM` along `front`: that of a point of the front when it rounds onto one, else
// at right angles to its edge.
Station StationAt(const Front& front, double atM) {
    const std::size_t edge = EdgeAt(front, atM);
    const GridPoint point = PointAt(front, atM);
    if (point == front.mPoints[edge]) {
        return StationAtPoint(front, edge);
    }
    if (point == front.mPoints[edge + 1]) {
        return StationAtPoint(front, edge + 1);
    }
    return {.mPoint = point,
            .mStep = LeftNormal(front.mPoints[edge], front.mPoints[edge + 1]),
            .mEdgeAfter = edge};
}

// The rolled width of one Lot, before the front is shared out, with its limits and depth.
struct RolledLot {
    double mWidthM = 0.0;
    double mLowestM = 0.0;
    double mHighestM = 0.0;
    double mDepthM = 0.0;
    std::vector<KeptChoice> mKept = {};
};

// One Lot along a front.
struct CutLot {
    double mFromM = 0.0;
    double mToM = 0.0;
    double mDepthM = 0.0;
    std::vector<KeptChoice> mKept = {};
};

// The land that a Lot may take from one edge of its street front, before other Lots claim it.
struct Piece {
    // The Lot's number among the Lots of the Block.
    std::size_t mLot = 0;
    // Down to the Lot's depth, between the sides at its two stations, counter-clockwise.
    Ring mArea = {};
    Bounds mBounds = {};
    // A point of the edge, and the edge's normal into the Block, to measure from its line.
    GridPoint mOrigin = {};
    OffsetM mNormal = {};
    // The front it lies on, and the indices of its two stations in that front's.
    std::size_t mFront = 0;
    std::size_t mFirstStation = 0;
    std::size_t mLastStation = 0;
};

// Whether two pieces lie side by side on one front, with a station in common, whose side already
// parts them.
bool SideBySide(const Piece& a, const Piece& b) noexcept {
    return a.mFront == b.mFront &&
           (a.mFirstStation == b.mLastStation || a.mLastStation == b.mFirstStation);
}

// Where a piece's side ends: how deep, and at which point.
struct Mark {
    double mDepthM = 0.0;
    GridPoint mPoint = {};
};

// Adds the pieces of `lots`, the Lots of `front`, the front numbered `frontIndex` of the Block,
// numbered from `firstLot` among the Block's Lots, one for each edge each Lot touches. A piece runs
// from its two stations down to its Lot's depth, a quadrilateral, or to the point where its sides
// meet before that depth, a triangle. Pieces side by side share their station, and each holds the
// point where the other's side ends on it, so that they share every point of the side and join
// without a gap that rounding opens.
void AddPiecesOfFront(const Front& front, std::size_t frontIndex, std::span<const CutLot> lots,
                      std::size_t firstLot, std::vector<Piece>& pieces) {
    struct Span {
        std::size_t mFirst = 0;
        std::size_t mLast = 0;
        double mDepthM = 0.0;
        std::size_t mLot = 0;
    };
    std::vector<Station> stations;
    std::vector<Span> spans;
    for (std::size_t lot = 0; lot < lots.size(); ++lot) {
        std::vector<Station> own = {StationAt(front, lots[lot].mFromM)};
        for (std::size_t point = 1; point < front.Edges(); ++point) {
            if (front.mAtM[point] > lots[lot].mFromM && front.mAtM[point] < lots[lot].mToM) {
                own.push_back(StationAtPoint(front, point));
            }
        }
        own.push_back(StationAt(front, lots[lot].mToM));
        const auto repeats = std::ranges::unique(own, {}, &Station::mPoint);
        own.erase(repeats.begin(), repeats.end());
        if (stations.empty() || !(stations.back().mPoint == own.front().mPoint)) {
            stations.push_back(own.front());
        }
        for (std::size_t i = 1; i < own.size(); ++i) {
            stations.push_back(own[i]);
            spans.push_back(Span{.mFirst = stations.size() - 2,
                                 .mLast = stations.size() - 1,
                                 .mDepthM = lots[lot].mDepthM,
                                 .mLot = firstLot + lot});
        }
    }
    // Round a whole ring, the last Lot can end where the first starts.
    if (front.mAllRound && stations.size() > 2 &&
        stations.back().mPoint == stations.front().mPoint) {
        for (Span& span : spans) {
            span.mLast = span.mLast == stations.size() - 1 ? 0 : span.mLast;
        }
        stations.pop_back();
    }

    // Where each span's sides end, and the marks those ends leave on each station's side.
    std::vector<std::array<Mark, 2>> ends(spans.size());
    std::vector<std::vector<Mark>> marks(stations.size());
    for (std::size_t i = 0; i < spans.size(); ++i) {
        const Station& from = stations[spans[i].mFirst];
        const Station& to = stations[spans[i].mLast];
        const OffsetM along = Between(from.mPoint, to.mPoint);
        const double lengthM = std::sqrt(Dot(along, along));
        const OffsetM unit = (1.0 / lengthM) * along;
        // The sides reach each other where the start's moves along the edge as far beyond the
        // end's as the edge is long.
        const double closing = Dot(from.mStep, unit) - Dot(to.mStep, unit);
        const double depthM = spans[i].mDepthM;
        if (closing > 0.0 && lengthM / closing < depthM) {
            const double meetM = lengthM / closing;
            const GridPoint meet = Moved(from.mPoint, meetM * from.mStep);
            ends[i] = {Mark{.mDepthM = meetM, .mPoint = meet},
                       Mark{.mDepthM = meetM, .mPoint = meet}};
        } else {
            ends[i] = {Mark{.mDepthM = depthM, .mPoint = Moved(from.mPoint, depthM * from.mStep)},
                       Mark{.mDepthM = depthM, .mPoint = Moved(to.mPoint, depthM * to.mStep)}};
        }
        marks[spans[i].mFirst].push_back(ends[i][0]);
        marks[spans[i].mLast].push_back(ends[i][1]);
    }
    for (std::vector<Mark>& onSide : marks) {
        std::ranges::sort(onSide, [](const Mark& a, const Mark& b) {
            return a.mDepthM != b.mDepthM ? a.mDepthM < b.mDepthM
                                          : std::ranges::lexicographical_compare(
                                                std::array{a.mPoint.mNorth, a.mPoint.mEast},
                                                std::array{b.mPoint.mNorth, b.mPoint.mEast});
        });
    }

    for (std::size_t i = 0; i < spans.size(); ++i) {
        const Span& span = spans[i];
        const Station& from = stations[span.mFirst];
        Piece piece{.mLot = span.mLot,
                    .mOrigin = from.mPoint,
                    .mNormal = LeftNormal(front.mPoints[from.mEdgeAfter],
                                          front.mPoints[from.mEdgeAfter + 1]),
                    .mFront = frontIndex,
                    .mFirstStation = span.mFirst,
                    .mLastStation = span.mLast};
        const Station& to = stations[span.mLast];
        // From outside the Block, so that the piece covers the Block's edge whatever the rounding
        // of its stations, and claims that edge from others.
        piece.mArea = {Outside(from), Outside(to), to.mPoint};
        // Out along the end's side, then back along the start's.
        for (const Mark& mark : marks[span.mLast]) {
            if (mark.mDepthM < ends[i][1].mDepthM) {
                piece.mArea.push_back(mark.mPoint);
            }
        }
        piece.mArea.push_back(ends[i][1].mPoint);
        piece.mArea.push_back(ends[i][0].mPoint);
        for (auto mark = marks[span.mFirst].rbegin(); mark != marks[span.mFirst].rend(); ++mark) {
            if (mark->mDepthM < ends[i][0].mDepthM) {
                piece.mArea.push_back(mark->mPoint);
            }
        }
        piece.mArea.push_back(from.mPoint);
        const auto repeats = std::ranges::unique(piece.mArea);
        piece.mArea.erase(repeats.begin(), repeats.end());
        while (piece.mArea.size() > 1 && piece.mArea.back() == piece.mArea.front()) {
            piece.mArea.pop_back();
        }
        if (piece.mArea.size() < 3) {
            continue;
        }
        piece.mBounds = BoundsOf(piece.mArea);
        pieces.push_back(std::move(piece));
    }
}

// How much nearer the line of `nearer`'s edge lies to `point` than that of `farther`'s, in metres.
double LeadM(const Piece& nearer, const Piece& farther, const GridPoint& point) noexcept {
    return Dot(farther.mNormal, Between(farther.mOrigin, point)) -
           Dot(nearer.mNormal, Between(nearer.mOrigin, point));
}

// The part of `nearer`'s area that lies nearer the line of its edge than that of `farther`'s.
Ring NearerPart(const Piece& nearer, const Piece& farther) {
    Ring part;
    const Ring& area = nearer.mArea;
    for (std::size_t i = 0; i < area.size(); ++i) {
        const GridPoint& a = area[i];
        const GridPoint& b = area[(i + 1) % area.size()];
        const double leadAM = LeadM(nearer, farther, a);
        const double leadBM = LeadM(nearer, farther, b);
        if (leadAM > 0.0) {
            part.push_back(a);
        }
        if ((leadAM > 0.0) != (leadBM > 0.0)) {
            part.push_back(Moved(a, (leadAM / (leadAM - leadBM)) * Between(a, b)));
        }
    }
    const auto repeats = std::ranges::unique(part);
    part.erase(repeats.begin(), repeats.end());
    if (part.size() > 1 && part.front() == part.back()) {
        part.pop_back();
    }
    return part.size() < 3 ? Ring{} : part;
}

// Drops the points where the area's rings run straight on and puts it back in the form a Layout
// keeps, as the Blocks step does.
void Tidy(Rings& area) {
    for (Ring& ring : area) {
        DropStraightPoints(ring);
    }
    MakeCanonicalArea(area);
}

// The connected pieces of `area`, each with the loops cut off that rounding to the grid leaves
// where a ring meets itself (CutRoundingLoops), and without those pieces that are only such
// slivers (IsRounding). Each tidied, in the order of their outer rings; std::nullopt when Clipper2
// fails.
std::optional<std::vector<Rings>> SmoothedPieces(const Rings& area) {
    std::optional<std::vector<Rings>> pieces = BooleanAreas(BooleanOperation::Union, area, {});
    if (!pieces.has_value()) {
        return std::nullopt;
    }
    for (Rings& piece : *pieces) {
        for (std::size_t i = 0; i < piece.size(); ++i) {
            // CutRoundingLoops takes a ring counter-clockwise, and the holes run clockwise.
            if (i > 0) {
                std::ranges::reverse(piece[i]);
            }
            CutRoundingLoops(piece[i]);
            if (i > 0) {
                std::ranges::reverse(piece[i]);
            }
        }
        if (IsRounding(piece)) {
            piece.clear();
        }
    }
    std::vector<Rings> tidied;
    for (Rings& piece : *pieces) {
        Tidy(piece);
        if (!piece.empty()) {
            tidied.push_back(std::move(piece));
        }
    }
    // Tidying can move where an outer ring starts, so they are sorted again on the rings they keep.
    std::ranges::sort(tidied, [](const Rings& a, const Rings& b) {
        return std::ranges::lexicographical_compare(a.front(), b.front());
    });
    return tidied;
}

// What one Block gets.
struct BlockLots {
    std::vector<Lot> mLots = {};
    std::vector<OpenLand> mGreen = {};
};

// Cuts one Block into Lots.
class BlockCutter {
public:
    BlockCutter(const Layout& layout, std::uint32_t block, const RuleFile& file,
                std::size_t kindIndex, const NearestFront& values, std::uint64_t seed,
                const PhaseFacts& phase)
        : mLayout(layout), mBlockIndex(block), mBlock(layout.mBlocks[block]), mFile(file),
          mKind(file.mDistrictKinds[kindIndex]), mValues(values), mSeed(seed), mPhase(phase),
          mPhaseIndex(layout.mDistricts[mBlock.mDistrict].mPhase),
          mEvaluator(file, kindIndex, seed),
          mBlockAreaSquareM(TwiceAreaToSquareMetres(TwiceSignedArea(mBlock.mArea))),
          mBlockDepthM(BlockDepthM(mBlock.mArea.front())) {}

    // The Lots and green land of the Block, the mistake AddLots returns, or std::nullopt as the
    // value when Clipper2 fails.
    Result<std::optional<BlockLots>> Cut(std::span<const Ring> reach) {
        std::vector<Piece> pieces;
        std::vector<std::vector<KeptChoice>> kept;
        const std::vector<Front> fronts = FrontsOf(mBlock.mArea, reach);
        for (std::size_t front = 0; front < fronts.size(); ++front) {
            Result<std::vector<CutLot>> lots = CutFront(fronts[front], kept.size());
            if (!lots.has_value()) {
                return Unexpected(std::move(lots).error());
            }
            AddPiecesOfFront(fronts[front], front, lots.value(), kept.size(), pieces);
            for (CutLot& lot : lots.value()) {
                kept.push_back(std::move(lot.mKept));
            }
        }
        return Share(pieces, kept);
    }

private:
    // The facts of Section::Lots at `at`.
    [[nodiscard]] FactValues FactsAt(const GridPoint& at) const {
        FactValues facts;
        facts.Set("rank", mPhase.mRank);
        facts.Set("region", mPhase.mRegion);
        facts.Set("centre.distance", DistanceM(at, mLayout.mCentre));
        facts.Set("phase.main_buildings", mPhase.mMainBuildings);
        const std::optional<std::size_t> street = NearestStreet(mLayout.mStreets, at);
        facts.Set("street.main", street.has_value() && mLayout.mStreets[*street].mIsMainStreet);
        facts.Set("street.width", street.has_value()
                                      ? GuToMetres(2 * mLayout.mStreets[*street].mHalfWidthGu)
                                      : 0.0);
        facts.Set("block.area", mBlockAreaSquareM);
        facts.Set("block.depth", mBlockDepthM);
        return facts;
    }

    // The number that `cases`, the value `key` of `lots`, give with `facts` at `place`, or none.
    std::optional<double> NumberOf(const Cases<Value>& cases, std::string_view key,
                                   const FactValues& facts, const Place& place) {
        const std::optional<std::size_t> found = mEvaluator.FirstCase(cases, key, facts, place);
        if (!found.has_value()) {
            return std::nullopt;
        }
        const Value& value = cases[*found].mDo.mValue;
        switch (value.mKind) {
        case ValueKind::Number:
            return value.mNumber;
        case ValueKind::Calculation:
            return mEvaluator.Calculate(value.mCalculation, facts, place);
        case ValueKind::Name:
            if (value.mName.mKind == NameKind::Slider) {
                return mFile.mSliders[value.mName.mIndex].mValue;
            }
            if (value.mName.mKind == NameKind::Choice) {
                const std::optional<NumberOrWord> result =
                    mEvaluator.ChoiceResult(value.mName.mIndex, facts, place);
                if (result.has_value()) {
                    if (const double* number = std::get_if<double>(&*result)) {
                        return *number;
                    }
                }
            }
            return std::nullopt;
        case ValueKind::Word:
            break;
        }
        return std::nullopt;
    }

    // A length that `key` gives for Lot `lot`, or the mistake AddLots returns.
    Result<double> LengthOf(const Cases<Value>& cases, std::string_view key,
                            const FactValues& facts, const Place& place) {
        const std::optional<double> lengthM = NumberOf(cases, key, facts, place);
        if (!lengthM.has_value() || !(*lengthM > 0.0) || !MetresFitGrid(*lengthM)) {
            return Unexpected(Mistake(std::format(
                "The {} of the lots of the District Kind {} gives no length above 0 for Lot {} of "
                "Block {}",
                key, mKind.mName, place.mLot, mBlockIndex)));
        }
        return *lengthM;
    }

    // Rolls Lot number `lot`, which starts `atM` along `front`.
    Result<RolledLot> Roll(const Front& front, double atM, std::size_t lot) {
        const FactValues facts =
            FactsAt(PointAt(front, std::min(atM + kLotFactsAlongM, front.LengthM())));
        const Place place{.mPhase = mPhaseIndex,
                          .mDistrict = mBlock.mDistrict,
                          .mBlock = mBlockIndex,
                          .mLot = lot};
        const Result<double> width = LengthOf(*mValues.mWidth, "width", facts, place);
        if (!width.has_value()) {
            return Unexpected(width.error());
        }
        const Result<double> depth = LengthOf(*mValues.mDepth, "depth", facts, place);
        if (!depth.has_value()) {
            return Unexpected(depth.error());
        }
        const std::optional<double> vary =
            mValues.mVary == nullptr ? 0.0 : NumberOf(*mValues.mVary, "vary", facts, place);
        if (!vary.has_value() || !(*vary >= 0.0 && *vary < 100.0)) {
            return Unexpected(Mistake(std::format(
                "The vary of the lots of the District Kind {} gives no percentage from 0 to below "
                "100 for Lot {} of Block {}",
                mKind.mName, lot, mBlockIndex)));
        }
        const double share = *vary / 100.0;
        const double roll =
            ToUnitDouble(Hash(mSeed, StreamId::LotWidth, mPhaseIndex, mBlockIndex, lot));
        RolledLot rolled{.mWidthM = width.value() * (1.0 + (share * ((2.0 * roll) - 1.0))),
                         .mLowestM = width.value() * (1.0 - share),
                         .mHighestM = width.value() * (1.0 + share),
                         .mDepthM = depth.value()};
        for (std::size_t choice = 0; choice < mKind.mChoices.size(); ++choice) {
            if (mKind.mChoices[choice].mPer != ChoicePer::Lot) {
                continue;
            }
            if (std::optional<NumberOrWord> result = mEvaluator.Kept(choice, place)) {
                rolled.mKept.push_back(
                    KeptChoice{.mChoice = mKind.mChoices[choice].mName, .mResult = *result});
            }
        }
        return rolled;
    }

    // Cuts `front` into Lots, numbered from `firstLot`, as AddLots says.
    Result<std::vector<CutLot>> CutFront(const Front& front, std::size_t firstLot) {
        const double lengthM = front.LengthM();
        std::vector<RolledLot> rolled;
        double sumM = 0.0;
        // The rolls of the last Lot are undone when it gets no land, so that the next Lot gets its
        // number and rolls afresh.
        Evaluator beforeLast = mEvaluator;
        while (sumM < lengthM) {
            if (firstLot + rolled.size() >= kMostLotsInBlock) {
                return Unexpected(Mistake(std::format(
                    "The width of the lots of the District Kind {} makes more than {} Lots in "
                    "Block {}",
                    mKind.mName, kMostLotsInBlock, mBlockIndex)));
            }
            beforeLast = mEvaluator;
            Result<RolledLot> lot = Roll(front, sumM, firstLot + rolled.size());
            if (!lot.has_value()) {
                return Unexpected(std::move(lot).error());
            }
            sumM += lot.value().mWidthM;
            rolled.push_back(std::move(lot).value());
        }
        const auto sumOf = [&rolled](std::size_t count, double RolledLot::* width) {
            double sum = 0.0;
            for (std::size_t i = 0; i < count; ++i) {
                sum += rolled[i].*width;
            }
            return sum;
        };
        if (rolled.empty()) {
            return std::vector<CutLot>{};
        }
        const std::size_t all = rolled.size();
        const double lowestOfAllM = sumOf(all, &RolledLot::mLowestM);
        const double fewerM = sumM - rolled.back().mWidthM;
        const double highestOfFewerM = sumOf(all - 1, &RolledLot::mHighestM);
        const bool allFit = lowestOfAllM <= lengthM;
        const bool fewerFit = all >= 2 && highestOfFewerM >= lengthM;
        std::vector<double> widths;
        if (allFit && (!fewerFit || sumM - lengthM <= lengthM - fewerM)) {
            const double roomM = sumM - lowestOfAllM;
            const double shrink = roomM > 0.0 ? (sumM - lengthM) / roomM : 0.0;
            for (const RolledLot& lot : rolled) {
                widths.push_back(lot.mWidthM - (shrink * (lot.mWidthM - lot.mLowestM)));
            }
        } else {
            const double roomM = highestOfFewerM - fewerM;
            const double stretch = fewerFit && roomM > 0.0 ? (lengthM - fewerM) / roomM : 1.0;
            for (std::size_t i = 0; i + 1 < all; ++i) {
                widths.push_back(rolled[i].mWidthM +
                                 (stretch * (rolled[i].mHighestM - rolled[i].mWidthM)));
            }
            mEvaluator = std::move(beforeLast);
        }
        std::vector<CutLot> lots;
        double atM = 0.0;
        for (std::size_t i = 0; i < widths.size(); ++i) {
            const double toM = std::min(atM + widths[i], lengthM);
            lots.push_back(CutLot{.mFromM = atM,
                                  .mToM = toM,
                                  .mDepthM = rolled[i].mDepthM,
                                  .mKept = std::move(rolled[i].mKept)});
            atM = toM;
        }
        // Where the widths fill the front, the last Lot ends at its end, whatever the sum rounded.
        if (!lots.empty() && (allFit || fewerFit)) {
            lots.back().mToM = lengthM;
        }
        return lots;
    }

    // Shares the Block among the Lots of `pieces`, as AddLots says, with the Choices `kept` for
    // each Lot; std::nullopt when Clipper2 fails.
    std::optional<BlockLots> Share(const std::vector<Piece>& pieces,
                                   std::vector<std::vector<KeptChoice>>& kept) const {
        // The land each piece keeps: its area without what pieces of other Lots, whose edges'
        // lines lie nearer, take of it.
        std::vector<Rings> landOfLot(kept.size());
        for (const Piece& piece : pieces) {
            Rings claimed;
            for (const Piece& other : pieces) {
                if (other.mLot == piece.mLot || SideBySide(other, piece) ||
                    !Touch(other.mBounds, piece.mBounds)) {
                    continue;
                }
                Ring part = NearerPart(other, piece);
                if (!part.empty()) {
                    claimed.push_back(std::move(part));
                }
            }
            std::optional<Rings> keptLand =
                Boolean(BooleanOperation::Difference, std::span(&piece.mArea, 1), claimed);
            if (!keptLand.has_value()) {
                return std::nullopt;
            }
            landOfLot[piece.mLot].insert(landOfLot[piece.mLot].end(), keptLand->begin(),
                                         keptLand->end());
        }
        BlockLots result;
        Rings allLots;
        for (std::size_t lot = 0; lot < landOfLot.size(); ++lot) {
            // Grown and shrunk back by kRoundingGu, which joins the parts of a Lot where rounding
            // the points at which other Lots claim its land parted them.
            std::optional<Rings> joined = Boolean(BooleanOperation::Union, landOfLot[lot], {});
            for (const std::int64_t byGu : {kRoundingGu, -kRoundingGu}) {
                if (joined.has_value()) {
                    joined = OffsetRings(*joined, byGu, OffsetJoin::Mitre);
                }
            }
            if (!joined.has_value()) {
                return std::nullopt;
            }
            std::optional<Rings> onBlock =
                Boolean(BooleanOperation::Intersection, *joined, mBlock.mArea);
            // Where rounding still lets it reach onto an earlier Lot, the earlier one keeps it.
            if (onBlock.has_value()) {
                onBlock = Boolean(BooleanOperation::Difference, *onBlock, allLots);
            }
            if (!onBlock.has_value()) {
                return std::nullopt;
            }
            std::optional<std::vector<Rings>> parts = SmoothedPieces(*onBlock);
            if (!parts.has_value()) {
                return std::nullopt;
            }
            if (parts->empty()) {
                continue;
            }
            // The first of the largest.
            Rings area =
                std::move(*std::ranges::max_element(*parts, [](const Rings& a, const Rings& b) {
                    return TwiceSignedArea(a) < TwiceSignedArea(b);
                }));
            allLots.insert(allLots.end(), area.begin(), area.end());
            result.mLots.push_back(Lot{.mBlock = mBlockIndex,
                                       .mArea = std::move(area),
                                       .mKeptChoices = std::move(kept[lot])});
        }
        // The Lots grown by kRoundingGu, so that the hairs between them that rounding leaves don't
        // become green.
        std::optional<Rings> grownLots = OffsetRings(allLots, kRoundingGu, OffsetJoin::Mitre);
        if (!grownLots.has_value()) {
            return std::nullopt;
        }
        const std::optional<Rings> left =
            Boolean(BooleanOperation::Difference, mBlock.mArea, *grownLots);
        if (!left.has_value()) {
            return std::nullopt;
        }
        std::optional<std::vector<Rings>> green = SmoothedPieces(*left);
        if (!green.has_value()) {
            return std::nullopt;
        }
        for (Rings& piece : *green) {
            result.mGreen.push_back(OpenLand{.mKind = OpenLandKind::Green,
                                             .mBlock = mBlockIndex,
                                             .mLot = std::nullopt,
                                             .mArea = std::move(piece)});
        }
        return result;
    }

    const Layout& mLayout;
    std::uint32_t mBlockIndex;
    const Block& mBlock;
    const RuleFile& mFile;
    const DistrictKind& mKind;
    NearestFront mValues;
    std::uint64_t mSeed;
    const PhaseFacts& mPhase;
    std::size_t mPhaseIndex;
    Evaluator mEvaluator;
    double mBlockAreaSquareM;
    double mBlockDepthM;
};

} // namespace

Result<void> AddLots(Layout& layout, std::uint32_t district, const RuleFile& file,
                     std::uint64_t seed, const PhaseFacts& phase, Executor* executor,
                     LogSink* logSink) noexcept {
    CITY_GRAMMAR_ASSERT(district < layout.mDistricts.size(), "AddLots takes a District's index");
    if (district >= layout.mDistricts.size()) {
        return {};
    }
    const District& theDistrict = layout.mDistricts[district];
    if (theDistrict.mEra != file.mEra) {
        return Unexpected(Mistake(std::format("District {} is of the Era {}, not of the Era {}",
                                              district, theDistrict.mEra, file.mEra)));
    }
    const auto kind =
        std::ranges::find(file.mDistrictKinds, theDistrict.mDistrictKind, &DistrictKind::mName);
    if (kind == file.mDistrictKinds.end()) {
        return Unexpected(Mistake(
            std::format("District {} is of the District Kind {}, which the Rule File of the Era "
                        "{} lacks",
                        district, theDistrict.mDistrictKind, theDistrict.mEra)));
    }
    const Result<NearestFront> values = ReadNearestFront(*kind);
    if (!values.has_value()) {
        return Unexpected(values.error());
    }
    const std::optional<Rings> reach = StreetReach(layout);
    if (!reach.has_value()) {
        Log(logSink, LogLevel::Error, LogSource::Settlement,
            "The land of the streets could not be worked out, so District {} gets no Lots.",
            district);
        return {};
    }
    const BoundedRings nearReach(*reach);

    std::vector<std::uint32_t> blocks;
    for (std::size_t i = 0; i < layout.mBlocks.size(); ++i) {
        if (layout.mBlocks[i].mDistrict == district) {
            blocks.push_back(static_cast<std::uint32_t>(i));
        }
    }
    const auto kindIndex = static_cast<std::size_t>(kind - file.mDistrictKinds.begin());
    std::vector<std::optional<BlockLots>> results(blocks.size());
    std::vector<std::optional<Error>> mistakes(blocks.size());
    RunTasks(executor, blocks.size(), [&](std::size_t task) {
        const Block& block = layout.mBlocks[blocks[task]];
        if (block.mAmenity.has_value() || block.mArea.empty()) {
            results[task] = BlockLots{};
            return;
        }
        BlockCutter cutter(layout, blocks[task], file, kindIndex, values.value(), seed, phase);
        Result<std::optional<BlockLots>> cut =
            cutter.Cut(nearReach.Near(Grown(BoundsOf(block.mArea.front()), kStreetReachGu)));
        if (cut.has_value()) {
            results[task] = std::move(cut).value();
        } else {
            mistakes[task] = std::move(cut).error();
        }
    });
    for (std::optional<Error>& mistake : mistakes) {
        if (mistake.has_value()) {
            return Unexpected(std::move(*mistake));
        }
    }
    for (std::size_t task = 0; task < blocks.size(); ++task) {
        std::optional<BlockLots>& result = results[task];
        if (!result.has_value()) {
            Log(logSink, LogLevel::Error, LogSource::Settlement,
                "The Lots of Block {} could not be worked out, so it gets none.", blocks[task]);
            continue;
        }
        for (Lot& lot : result->mLots) {
            layout.mLots.push_back(std::move(lot));
        }
    }
    for (std::optional<BlockLots>& result : results) {
        if (result.has_value()) {
            for (OpenLand& green : result->mGreen) {
                layout.mOpenLand.push_back(std::move(green));
            }
        }
    }
    return {};
}

} // namespace CityGrammar::Detail
