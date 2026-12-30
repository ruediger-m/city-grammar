#include "Lots/Lots.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Hash.hpp"
#include "Basics/Logging.hpp"
#include "Basics/RunTasks.hpp"
#include "Basics/Stop.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/LotsFacts.hpp"
#include "Layout/Rounding.hpp"
#include "Layout/StreetLand.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Notation.hpp"
#include "Rules/RuleFile.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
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

// The factor by which `vary` turns a width, for the share `share` of it (`vary` / 100) and the
// roll `roll` from 0 to below 1: from 1 - `share` to 1 + `share`.
double VariedBy(double share, double roll) noexcept {
    return 1.0 + (share * ((2.0 * roll) - 1.0));
}

// The techniques of `lots` that are built.
enum class LotsTechnique : std::uint8_t { NearestFront, Strips, WholeBlock };

// What a technique reads from `lots`. All but the technique may be missing, and `whole_block`
// reads none of them.
struct LotsValues {
    LotsTechnique mTechnique = LotsTechnique::NearestFront;
    const Cases<Value>* mWidth = nullptr;
    const Cases<Value>* mDepth = nullptr;
    const Cases<Value>* mVary = nullptr;
    const Cases<Value>* mCornerWidth = nullptr;
    const Cases<Value>* mRun = nullptr;
    const Cases<Value>* mShortSideDepth = nullptr;
};

// Whether `name` is a Choice of `kind` that is rolled for each building, Lot or Pair.
bool IsChoiceOfALot(const Name& name, const DistrictKind& kind) noexcept {
    if (name.mKind != NameKind::Choice || name.mIndex >= kind.mChoices.size()) {
        return false;
    }
    const ChoicePer per = kind.mChoices[name.mIndex].mPer;
    return per == ChoicePer::Building || per == ChoicePer::Lot || per == ChoicePer::Pair;
}

// The first Choice of a Lot (IsChoiceOfALot) that `calculation` names, or null.
const Name* ChoiceOfALotIn(const Calculation& calculation, const DistrictKind& kind) noexcept {
    if (calculation.mKind == CalculationKind::Name && IsChoiceOfALot(calculation.mName, kind)) {
        return &calculation.mName;
    }
    for (const Calculation& term : calculation.mTerms) {
        if (const Name* found = ChoiceOfALotIn(term, kind)) {
            return found;
        }
    }
    return nullptr;
}

// The first Choice of a Lot (IsChoiceOfALot) that `condition` names, or null.
const Name* ChoiceOfALotIn(const Condition& condition, const DistrictKind& kind) noexcept {
    if ((condition.mKind == ConditionKind::Fact || condition.mKind == ConditionKind::IsWord) &&
        IsChoiceOfALot(condition.mName, kind)) {
        return &condition.mName;
    }
    for (const Calculation& side : condition.mSides) {
        if (const Name* found = ChoiceOfALotIn(side, kind)) {
            return found;
        }
    }
    for (const Condition& part : condition.mParts) {
        if (const Name* found = ChoiceOfALotIn(part, kind)) {
            return found;
        }
    }
    return nullptr;
}

// The mistake in the value `key` of the lots of `kind`, if any, when it is worked out before
// `before`: then it can't roll a chance, nor a Choice per building, Lot or Pair.
std::optional<Error> RolledTooSoon(const Cases<Value>& cases, std::string_view key,
                                   const DistrictKind& kind, std::string_view before) {
    for (const Case<Value>& each : cases) {
        if (each.mChance.has_value()) {
            return Mistake(std::format("The {} of the lots of the District Kind {} has a chance, "
                                       "which it can't roll before {}",
                                       key, kind.mName, before));
        }
        const Name* found = nullptr;
        if (each.mWhen.has_value()) {
            found = ChoiceOfALotIn(each.mWhen->mValue, kind);
        }
        const Value& value = each.mDo.mValue;
        if (found == nullptr && value.mKind == ValueKind::Name &&
            IsChoiceOfALot(value.mName, kind)) {
            found = &value.mName;
        }
        if (found == nullptr && value.mKind == ValueKind::Calculation) {
            found = ChoiceOfALotIn(value.mCalculation, kind);
        }
        if (found != nullptr) {
            return Mistake(std::format(
                "The {} of the lots of the District Kind {} names the Choice {}, which is rolled "
                "for each building, Lot or Pair, and so not before {}",
                key, kind.mName, found->mText, before));
        }
    }
    return std::nullopt;
}

// The values of the `lots` of `kind`, or the mistake AddLots returns.
Result<LotsValues> ReadLotsValues(const DistrictKind& kind) {
    if (!kind.mLots.has_value()) {
        return Unexpected(Mistake(std::format(
            "The District Kind {} doesn't say how its Blocks are cut into Lots: it has no lots",
            kind.mName)));
    }
    const Technique& lots = *kind.mLots;
    const std::optional<std::string_view> technique = PlainWord(CasesOf(lots, "technique"));
    if (!technique.has_value()) {
        return Unexpected(
            Mistake(std::format("The lots of the District Kind {} name no technique", kind.mName)));
    }
    LotsValues values;
    if (*technique == "whole_block") {
        values.mTechnique = LotsTechnique::WholeBlock;
        return values;
    }
    if (*technique == "strips") {
        values.mTechnique = LotsTechnique::Strips;
    } else if (*technique != "nearest_front") {
        return Unexpected(Mistake(
            std::format("The lots of the District Kind {} use the technique {}, which isn't built",
                        kind.mName, *technique)));
    }
    const bool strips = values.mTechnique == LotsTechnique::Strips;
    if (strips) {
        for (const std::string_view key :
             {"semi_detached", "semi_detached_share", "small_apartment_building"}) {
            if (CasesOf(lots, key) != nullptr) {
                return Unexpected(Mistake(std::format(
                    "The lots of the District Kind {} have {}, which is for the village edge, "
                    "and strips can't cut that yet",
                    kind.mName, key)));
            }
        }
    }
    const std::optional<std::string_view> leftover = PlainWord(CasesOf(lots, "leftover"));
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
    values.mWidth = CasesOf(lots, "width");
    values.mDepth = CasesOf(lots, "depth");
    values.mVary = CasesOf(lots, "vary");
    values.mCornerWidth = CasesOf(lots, "corner_width");
    if (strips) {
        values.mRun = CasesOf(lots, "run");
        values.mShortSideDepth = CasesOf(lots, "short_side_depth");
    }
    for (const auto& [value, key] : {std::pair{values.mWidth, "width"}, {values.mDepth, "depth"}}) {
        if (value == nullptr) {
            return Unexpected(Mistake(
                std::format("The lots of the District Kind {} have no {}", kind.mName, key)));
        }
    }
    // `strips` works out all its values once for each side, before its Lots are cut;
    // `nearest_front` only `corner_width`.
    const std::array<std::pair<const Cases<Value>*, std::string_view>, 6> perSide = {{
        {values.mCornerWidth, "corner_width"},
        {strips ? values.mWidth : nullptr, "width"},
        {strips ? values.mDepth : nullptr, "depth"},
        {strips ? values.mVary : nullptr, "vary"},
        {values.mRun, "run"},
        {values.mShortSideDepth, "short_side_depth"},
    }};
    for (const auto& [cases, key] : perSide) {
        if (cases == nullptr) {
            continue;
        }
        if (std::optional<Error> mistake =
                RolledTooSoon(*cases, key, kind,
                              strips ? "the Lots of a side are cut" : "the corner Lot is cut")) {
            return Unexpected(std::move(*mistake));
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

// Sets how far each point of `front` lies from its start.
void Measure(Front& front) {
    front.mAtM = {0.0};
    for (std::size_t edge = 0; edge < front.Edges(); ++edge) {
        front.mAtM.push_back(front.mAtM.back() +
                             DistanceM(front.mPoints[edge], front.mPoints[edge + 1]));
    }
}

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
        Measure(front);
    }
    return fronts;
}

// A corner of a street front: the run of its points from mFirst to mLast, in front order, along
// which it turns. A sharp corner is one point, a cut-off or rounded one several.
struct CornerRun {
    std::size_t mFirst = 0;
    std::size_t mLast = 0;
};

// The corners of `front`, in front order: where the directions of two of its edges, with at most
// kCornerWithinM of the front between them, turn by more than 45 degrees to the left, towards the
// land of the Block, which lies left of its rings. The points between two such edges, and the end
// of the first, belong to one corner, and so do runs of them that overlap, so that a cut-off or
// rounded corner is one. A front all round its ring that turns everywhere, such as a small round
// Block, has none. Of one that doesn't run all round, the ends are no corners.
std::vector<CornerRun> CornersOf(const Front& front) {
    const std::size_t edges = front.Edges();
    // Point `edges` of a front all round is its point 0 again.
    const std::size_t points = front.mAllRound ? edges : edges + 1;
    const auto direction = [&front](std::size_t edge) {
        const GridPoint& from = front.mPoints[edge];
        const GridPoint& to = front.mPoints[edge + 1];
        return GridPoint{.mEast = to.mEast - from.mEast, .mNorth = to.mNorth - from.mNorth};
    };
    const auto lengthM = [&front](std::size_t edge) {
        return front.mAtM[edge + 1] - front.mAtM[edge];
    };
    // Which points lie in a corner, and which edges lie inside one, between two of its points.
    std::vector<bool> inCorner(points, false);
    std::vector<bool> inside(edges, false);
    for (std::size_t first = 0; first < edges; ++first) {
        const std::size_t limit = front.mAllRound ? first + edges : edges;
        double betweenM = 0.0;
        for (std::size_t second = first + 1; second < limit; ++second) {
            if (second > first + 1) {
                betweenM += lengthM((second - 1) % edges);
            }
            if (betweenM > kCornerWithinM) {
                break;
            }
            if (TurnsSharply(direction(first), direction(second % edges)) != SharpTurn::Left) {
                continue;
            }
            for (std::size_t point = first + 1; point <= second; ++point) {
                inCorner[point % points] = true;
            }
            for (std::size_t edge = first + 1; edge < second; ++edge) {
                inside[edge % edges] = true;
            }
        }
    }
    // Whether point `point` of a corner goes on that of the point before it.
    const auto goesOn = [&](std::size_t point) {
        if (point == 0 && !front.mAllRound) {
            return false;
        }
        const std::size_t before = (point + points - 1) % points;
        return inCorner[before] && inside[before];
    };
    std::vector<CornerRun> corners;
    std::optional<std::size_t> first;
    for (std::size_t point = 0; point < points && !first.has_value(); ++point) {
        if (inCorner[point] && !goesOn(point)) {
            first = point;
        }
    }
    if (!first.has_value()) {
        return corners;
    }
    for (std::size_t step = 0; step < points; ++step) {
        const std::size_t point = (*first + step) % points;
        if (!inCorner[point]) {
            continue;
        }
        if (goesOn(point)) {
            corners.back().mLast = point;
        } else {
            corners.push_back(CornerRun{.mFirst = point, .mLast = point});
        }
    }
    return corners;
}

// `front`, which runs all round its ring, starting at its point `start` instead.
Front StartingAt(const Front& front, std::size_t start) {
    Front turned{.mAllRound = true};
    for (std::size_t point = 0; point <= front.Edges(); ++point) {
        turned.mPoints.push_back(front.mPoints[(start + point) % front.Edges()]);
    }
    Measure(turned);
    return turned;
}

// A side of a street front: the stretch between the middles of two of its corners, or between a
// corner and an end of the front, or the whole front without a corner.
struct Side {
    // The indices of the corners at its start and end, if it has them.
    std::optional<std::size_t> mStart = std::nullopt;
    std::optional<std::size_t> mEnd = std::nullopt;
    // Where it starts and ends along the front. Round a front all round, the last side ends a
    // whole round on, beyond the front's end.
    double mFromM = 0.0;
    double mToM = 0.0;

    [[nodiscard]] double LengthM() const noexcept { return mToM - mFromM; }
};

// The corners of a front, where each lies along it, and its sides in front order.
struct FrontSides {
    std::vector<double> mCornerAtM = {};
    std::vector<Side> mSides = {};
    bool mAllRound = false;

    // The indices of the sides before and after corner `corner`.
    [[nodiscard]] std::size_t Before(std::size_t corner) const noexcept {
        if (!mAllRound) {
            return corner;
        }
        return corner == 0 ? mSides.size() - 1 : corner - 1;
    }
    [[nodiscard]] std::size_t After(std::size_t corner) const noexcept {
        return mAllRound ? corner : corner + 1;
    }
};

// The sides of `front`, whose corners are `corners` (CornersOf). A corner lies halfway along its
// run. A front all round its ring with corners starts at its first corner.
FrontSides SidesOf(const Front& front, std::span<const CornerRun> corners) {
    FrontSides sides{.mAllRound = front.mAllRound};
    const double lengthM = front.LengthM();
    if (corners.empty()) {
        sides.mSides.push_back(Side{.mFromM = 0.0, .mToM = lengthM});
        return sides;
    }
    for (const CornerRun& corner : corners) {
        sides.mCornerAtM.push_back((front.mAtM[corner.mFirst] + front.mAtM[corner.mLast]) / 2.0);
    }
    const std::vector<double>& atM = sides.mCornerAtM;
    const std::size_t count = atM.size();
    if (!front.mAllRound) {
        sides.mSides.push_back(Side{.mEnd = 0, .mFromM = 0.0, .mToM = atM[0]});
    }
    for (std::size_t c = 0; c < count; ++c) {
        if (c + 1 < count) {
            sides.mSides.push_back(
                Side{.mStart = c, .mEnd = c + 1, .mFromM = atM[c], .mToM = atM[c + 1]});
        } else if (front.mAllRound) {
            sides.mSides.push_back(
                Side{.mStart = c, .mEnd = 0, .mFromM = atM[c], .mToM = atM[0] + lengthM});
        } else {
            sides.mSides.push_back(Side{.mStart = c, .mFromM = atM[c], .mToM = lengthM});
        }
    }
    return sides;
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

// Where `atM` lies along `front`, from 0 to its length: round a front all round, it may lie before
// its start or beyond its end.
double RoundM(const Front& front, double atM) noexcept {
    const double lengthM = front.LengthM();
    if (atM < 0.0) {
        return atM + lengthM;
    }
    return atM > lengthM ? atM - lengthM : atM;
}

// The point `atM` along `front`, as RoundM takes it.
GridPoint PointRound(const Front& front, double atM) noexcept {
    return PointAt(front, RoundM(front, atM));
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

// A line that a Lot doesn't reach across, through a point of its street front.
struct EndLine {
    GridPoint mPoint = {};
    // Across the line, to the side on which the Lot lies.
    OffsetM mInto = {};
};

// One Lot along a front, or one part of a corner Lot round the start of a front all round.
struct CutLot {
    // The Lot's number among the Lots of the Block.
    std::size_t mLot = 0;
    double mFromM = 0.0;
    double mToM = 0.0;
    double mDepthM = 0.0;
    // For a corner Lot of `strips`, the lines of its two sides, which it doesn't reach across.
    std::vector<EndLine> mWithin = {};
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

// The lines of the sides at both ends of the Lot that runs from station `from` to station `to`.
std::vector<EndLine> EndLinesOf(const Station& from, const Station& to) {
    // The front runs to the right of the way into the Block.
    return {EndLine{.mPoint = from.mPoint,
                    .mInto = {.mEastM = from.mStep.mNorthM, .mNorthM = -from.mStep.mEastM}},
            EndLine{.mPoint = to.mPoint,
                    .mInto = {.mEastM = -to.mStep.mNorthM, .mNorthM = to.mStep.mEastM}}};
}

// How much nearer the line of `nearer`'s edge lies to `point` than that of `farther`'s, in metres.
double LeadM(const Piece& nearer, const Piece& farther, const GridPoint& point) noexcept {
    return Dot(farther.mNormal, Between(farther.mOrigin, point)) -
           Dot(nearer.mNormal, Between(nearer.mOrigin, point));
}

// The part of `area` where `lead`, which grows evenly along any line, is above 0. Its new corners
// are rounded to the grid.
template <typename Lead>
Ring PartAhead(const Ring& area, const Lead& lead) {
    Ring part;
    for (std::size_t i = 0; i < area.size(); ++i) {
        const GridPoint& a = area[i];
        const GridPoint& b = area[(i + 1) % area.size()];
        const double leadAM = lead(a);
        const double leadBM = lead(b);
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

// The part of `nearer`'s area that lies nearer the line of its edge than that of `farther`'s.
Ring NearerPart(const Piece& nearer, const Piece& farther) {
    return PartAhead(nearer.mArea,
                     [&](const GridPoint& point) { return LeadM(nearer, farther, point); });
}

// Adds the pieces of `lots`, the Lots of `front` in front order, the front numbered `frontIndex` of
// the Block, one for each edge each Lot touches. A piece runs
// from its two stations down to its Lot's depth, a quadrilateral, or to the point where its sides
// meet before that depth, a triangle, but not across the lines of CutLot::mWithin. Pieces side by
// side share their station, and each holds the point where the other's side ends on it, so that
// they share every point of the side and join without a gap that rounding opens.
void AddPiecesOfFront(const Front& front, std::size_t frontIndex, std::span<const CutLot> lots,
                      std::vector<Piece>& pieces) {
    struct Span {
        std::size_t mFirst = 0;
        std::size_t mLast = 0;
        double mDepthM = 0.0;
        // The index of its Lot in `lots`.
        std::size_t mCut = 0;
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
                                 .mCut = lot});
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
        Piece piece{.mLot = lots[span.mCut].mLot,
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
        for (const EndLine& line : lots[span.mCut].mWithin) {
            // The piece at that end already ends at its own side.
            if (from.mPoint != line.mPoint && to.mPoint != line.mPoint) {
                piece.mArea = PartAhead(piece.mArea, [&line](const GridPoint& point) {
                    return Dot(line.mInto, Between(line.mPoint, point));
                });
            }
        }
        if (piece.mArea.size() < 3) {
            continue;
        }
        piece.mBounds = BoundsOf(piece.mArea);
        pieces.push_back(std::move(piece));
    }
}

// The union of `rings`, grown and shrunk back by kRoundingGu, which joins what rounding parted;
// std::nullopt when Clipper2 fails.
std::optional<Rings> Joined(std::span<const Ring> rings) {
    std::optional<Rings> joined = Boolean(BooleanOperation::Union, rings, {});
    for (const std::int64_t byGu : {kRoundingGu, -kRoundingGu}) {
        if (joined.has_value()) {
            joined = OffsetRings(*joined, byGu, OffsetJoin::Mitre);
        }
    }
    return joined;
}

// Takes each of `pieces` whose outer ring still meets itself apart there (PartsWhereItMeetsItself),
// each part with what it holds of the piece's holes; false when Clipper2 fails.
bool TakeApartWhereTheyMeet(std::vector<Rings>& pieces) {
    std::vector<Rings> apart;
    for (Rings& piece : pieces) {
        if (piece.empty() || piece.front().size() < 3 || !FindDefect(piece.front()).has_value()) {
            apart.push_back(std::move(piece));
            continue;
        }
        const std::span<const Ring> holes = std::span<const Ring>(piece).subspan(1);
        for (Ring& part : PartsWhereItMeetsItself(piece.front())) {
            if (holes.empty()) {
                apart.push_back(Rings{std::move(part)});
                continue;
            }
            std::optional<std::vector<Rings>> holed =
                BooleanAreas(BooleanOperation::Difference, std::span(&part, 1), holes);
            if (!holed.has_value()) {
                return false;
            }
            std::ranges::move(*holed, std::back_inserter(apart));
        }
    }
    pieces = std::move(apart);
    return true;
}

// The connected pieces of `area`, each with the loops cut off that rounding to the grid leaves
// where a ring meets itself (CutRoundingLoops), and without those pieces that are only such
// slivers (IsRounding). Land that hangs together by a single point only is no connected piece
// (TakeApartWhereTheyMeet). Each tidied, in the order of their outer rings; std::nullopt when
// Clipper2 fails.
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
    }
    if (!TakeApartWhereTheyMeet(*pieces)) {
        return std::nullopt;
    }
    for (Rings& piece : *pieces) {
        if (IsRounding(piece)) {
            piece.clear();
        }
    }
    std::vector<Rings> tidied;
    for (Rings& piece : *pieces) {
        TidyArea(piece);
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
    // Each Lot's mPartner is the index of its partner among these Lots, not yet in the Layout.
    std::vector<Lot> mLots = {};
    std::vector<OpenLand> mGreen = {};
};

// What a Lot keeps by its number among the Lots of its Block, before it is cut.
struct NumberedLot {
    std::vector<KeptChoice> mKept = {};
    // The number of its partner in its Pair, if it has one.
    std::optional<std::size_t> mPartner = std::nullopt;
};

// The values of `strips` for one side, worked out once with the facts at its middle.
struct SideValues {
    double mWidthM = 0.0;
    std::optional<double> mCornerWidthM = std::nullopt;
    // `short_side_depth` on a short side.
    double mDepthM = 0.0;
    // A percentage.
    double mVary = 0.0;
    std::size_t mRun = 1;
};

// Adds `lot` to `lots`, in two parts where it runs round the start of a front all round of
// `lengthM`, before 0 or beyond the end.
void AddAlongFront(std::vector<CutLot>& lots, const CutLot& lot, double lengthM) {
    if (lot.mFromM < 0.0) {
        lots.push_back(CutLot{.mLot = lot.mLot,
                              .mFromM = lot.mFromM + lengthM,
                              .mToM = lengthM,
                              .mDepthM = lot.mDepthM,
                              .mWithin = lot.mWithin});
    }
    if (lot.mToM > lengthM) {
        lots.push_back(CutLot{.mLot = lot.mLot,
                              .mFromM = 0.0,
                              .mToM = lot.mToM - lengthM,
                              .mDepthM = lot.mDepthM,
                              .mWithin = lot.mWithin});
    }
    lots.push_back(CutLot{.mLot = lot.mLot,
                          .mFromM = std::max(lot.mFromM, 0.0),
                          .mToM = std::min(lot.mToM, lengthM),
                          .mDepthM = lot.mDepthM,
                          .mWithin = lot.mWithin});
}

// Cuts one Block into Lots.
class BlockCutter {
public:
    BlockCutter(const Layout& layout, std::uint32_t block, const RuleFile& file,
                std::size_t kindIndex, const LotsValues& values, std::uint64_t seed,
                const PhaseFacts& phase)
        : mLayout(layout), mBlockIndex(block), mBlock(layout.mBlocks[block]),
          mKind(file.mDistrictKinds[kindIndex]), mValues(values), mSeed(seed), mPhase(phase),
          mPhaseIndex(layout.mDistricts[mBlock.mDistrict].mPhase),
          mEvaluator(file, kindIndex, seed) {}

    // The Lots and green land of the Block, the mistake AddLots returns, or std::nullopt as the
    // value when Clipper2 fails.
    Result<std::optional<BlockLots>> Cut(std::span<const Ring> reach) {
        const bool strips = mValues.mTechnique == LotsTechnique::Strips;
        std::vector<Front> fronts = FrontsOf(mBlock.mArea, reach);
        std::vector<std::vector<CornerRun>> cornersOf(fronts.size());
        std::vector<FrontSides> sidesOf;
        for (std::size_t index = 0; index < fronts.size(); ++index) {
            Front& front = fronts[index];
            std::vector<CornerRun>& corners = cornersOf[index];
            // `strips` needs the corners for its sides, even without corner Lots.
            if (strips || mValues.mCornerWidth != nullptr) {
                corners = CornersOf(front);
                // Round a whole ring, the front starts at a corner, so that only that corner's Lot
                // runs round its start.
                if (front.mAllRound && !corners.empty() && corners.front().mFirst != 0) {
                    front = StartingAt(front, corners.front().mFirst);
                    corners = CornersOf(front);
                }
            }
            sidesOf.push_back(SidesOf(front, corners));
        }
        std::vector<SideValues> sideValues;
        if (strips) {
            Result<std::vector<SideValues>> values = StripValues(fronts, sidesOf);
            if (!values.has_value()) {
                return Unexpected(std::move(values).error());
            }
            sideValues = std::move(values).value();
        }
        std::vector<Piece> pieces;
        std::size_t firstSide = 0;
        for (std::size_t index = 0; index < fronts.size(); ++index) {
            const std::size_t sides = strips ? sidesOf[index].mSides.size() : 0;
            Result<std::vector<CutLot>> lots =
                CutFront(fronts[index], cornersOf[index], sidesOf[index],
                         std::span(sideValues).subspan(firstSide, sides), firstSide);
            if (!lots.has_value()) {
                return Unexpected(std::move(lots).error());
            }
            AddPiecesOfFront(fronts[index], index, lots.value(), pieces);
            firstSide += sides;
        }
        return Share(pieces);
    }

private:
    // The facts of Section::Lots at `at`.
    [[nodiscard]] FactValues FactsAt(const GridPoint& at) const {
        return LotsFacts(mLayout, mBlockIndex, mPhase,
                         {.mCentre = mLayout.mCentre, .mInLot = at, .mAtStreet = at});
    }

    // The number that `cases`, the value `key` of `lots`, give with `facts` at `place`, or none.
    std::optional<double> NumberOf(const Cases<Value>& cases, std::string_view key,
                                   const FactValues& facts, const Place& place) {
        const std::optional<std::size_t> found = mEvaluator.FirstCase(cases, key, facts, place);
        if (!found.has_value()) {
            return std::nullopt;
        }
        const std::optional<NumberOrWord> result =
            mEvaluator.ValueResult(cases[*found].mDo.mValue, facts, place);
        const double* number = result.has_value() ? std::get_if<double>(&*result) : nullptr;
        return number != nullptr ? std::optional<double>(*number) : std::nullopt;
    }

    // A length that `key` gives with `facts` at `place`, or the mistake AddLots returns, which
    // says that it is `where`, such as "for Lot 3", in the Block.
    Result<double> LengthOf(const Cases<Value>& cases, std::string_view key,
                            const FactValues& facts, const Place& place, std::string_view where) {
        const std::optional<double> lengthM = NumberOf(cases, key, facts, place);
        if (!lengthM.has_value() || !(*lengthM > 0.0) || !MetresFitGrid(*lengthM)) {
            return Unexpected(Mistake(
                std::format("The {} of the lots of the District Kind {} gives no length above 0 {} "
                            "of Block {}",
                            key, mKind.mName, where, mBlockIndex)));
        }
        return *lengthM;
    }

    // The percentage that `vary` gives with `facts` at `place`, 0 without it, or the mistake
    // AddLots returns, which says that it is `where`, such as "for Lot 3", in the Block.
    Result<double> VaryOf(const FactValues& facts, const Place& place, std::string_view where) {
        const std::optional<double> vary =
            mValues.mVary == nullptr ? 0.0 : NumberOf(*mValues.mVary, "vary", facts, place);
        if (!vary.has_value() || !(*vary >= 0.0 && *vary < 100.0)) {
            return Unexpected(Mistake(
                std::format("The vary of the lots of the District Kind {} gives no percentage from "
                            "0 to below 100 {} of Block {}",
                            mKind.mName, where, mBlockIndex)));
        }
        return *vary;
    }

    // The mistake AddLots returns when Lot number `lot` would be one too many.
    [[nodiscard]] std::optional<Error> TooMany(std::size_t lot) const {
        if (lot < kMostLotsInBlock) {
            return std::nullopt;
        }
        return Mistake(std::format(
            "The width of the lots of the District Kind {} makes more than {} Lots in Block {}",
            mKind.mName, kMostLotsInBlock, mBlockIndex));
    }

    // Rolls Lot number `lot`, with the facts `facts`.
    Result<RolledLot> Roll(const FactValues& facts, std::size_t lot) {
        const Place place{.mPhase = mPhaseIndex,
                          .mDistrict = mBlock.mDistrict,
                          .mBlock = mBlockIndex,
                          .mLot = lot};
        const std::string where = std::format("for Lot {}", lot);
        const Result<double> width = LengthOf(*mValues.mWidth, "width", facts, place, where);
        if (!width.has_value()) {
            return Unexpected(width.error());
        }
        const Result<double> depth = LengthOf(*mValues.mDepth, "depth", facts, place, where);
        if (!depth.has_value()) {
            return Unexpected(depth.error());
        }
        const Result<double> vary = VaryOf(facts, place, where);
        if (!vary.has_value()) {
            return Unexpected(vary.error());
        }
        const double share = vary.value() / 100.0;
        const double roll =
            ToUnitDouble(Hash(mSeed, StreamId::LotWidth, mPhaseIndex, mBlockIndex, lot));
        RolledLot rolled{.mWidthM = width.value() * VariedBy(share, roll),
                         .mLowestM = width.value() * (1.0 - share),
                         .mHighestM = width.value() * (1.0 + share),
                         .mDepthM = depth.value()};
        for (std::size_t choice = 0; choice < mKind.mChoices.size(); ++choice) {
            // Every Lot is a Pair by itself, so a Choice per Pair is the Lot's own too.
            const ChoicePer per = mKind.mChoices[choice].mPer;
            if (per != ChoicePer::Lot && per != ChoicePer::Pair) {
                continue;
            }
            if (std::optional<NumberOrWord> result = mEvaluator.Kept(choice, place)) {
                rolled.mKept.push_back(
                    KeptChoice{.mChoice = mKind.mChoices[choice].mName, .mResult = *result});
            }
        }
        return rolled;
    }

    // Cuts the stretch of `front` from `fromM` to `toM` into Lots by `nearest_front`, as AddLots
    // says the rest of a side is cut, numbered from the size of mNumbered, and adds each to it.
    // None when the stretch is shorter than its first Lot can be.
    Result<std::vector<CutLot>> CutStretch(const Front& front, double fromM, double toM) {
        const std::size_t firstLot = mNumbered.size();
        const double lengthM = toM - fromM;
        std::vector<RolledLot> rolled;
        double sumM = 0.0;
        // The rolls of the last Lot are undone when it gets no land, so that the next Lot gets its
        // number and rolls afresh.
        Evaluator beforeLast = mEvaluator;
        while (sumM < lengthM) {
            if (std::optional<Error> mistake = TooMany(firstLot + rolled.size())) {
                return Unexpected(std::move(*mistake));
            }
            beforeLast = mEvaluator;
            Result<RolledLot> lot =
                Roll(FactsAt(PointAt(front, std::min(fromM + sumM + kLotFactsAlongM, toM))),
                     firstLot + rolled.size());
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
        double atM = fromM;
        for (std::size_t i = 0; i < widths.size(); ++i) {
            const double endM = std::min(atM + widths[i], toM);
            lots.push_back(CutLot{.mLot = mNumbered.size(),
                                  .mFromM = atM,
                                  .mToM = endM,
                                  .mDepthM = rolled[i].mDepthM});
            mNumbered.push_back(NumberedLot{.mKept = std::move(rolled[i].mKept)});
            atM = endM;
        }
        // Where the widths fill the stretch, the last Lot ends at its end, whatever the sum
        // rounded.
        if (!lots.empty() && (allFit || fewerFit)) {
            lots.back().mToM = toM;
        }
        return lots;
    }

    // The `corner_width` that the facts `facts` give, or the mistake AddLots returns.
    Result<double> CornerWidthOf(const FactValues& facts) {
        // RolledTooSoon made sure that it rolls nothing of a Lot, so the Lot's number counts for
        // nothing.
        const Place place{
            .mPhase = mPhaseIndex, .mDistrict = mBlock.mDistrict, .mBlock = mBlockIndex};
        return LengthOf(*mValues.mCornerWidth, "corner_width", facts, place, "at a corner");
    }

    // The values of `strips` for each side of `fronts`, whose sides are `sidesOf`, in front order,
    // or the mistake AddLots returns.
    Result<std::vector<SideValues>> StripValues(std::span<const Front> fronts,
                                                std::span<const FrontSides> sidesOf) {
        // Each side's direction from its start to its end, and the longest side, the first of
        // them.
        std::vector<GridPoint> directions;
        std::size_t longest = 0;
        double longestM = 0.0;
        for (std::size_t index = 0; index < fronts.size(); ++index) {
            for (const Side& side : sidesOf[index].mSides) {
                const GridPoint from = PointRound(fronts[index], side.mFromM);
                const GridPoint to = PointRound(fronts[index], side.mToM);
                if (side.LengthM() > longestM) {
                    longest = directions.size();
                    longestM = side.LengthM();
                }
                directions.push_back(
                    GridPoint{.mEast = to.mEast - from.mEast, .mNorth = to.mNorth - from.mNorth});
            }
        }
        const bool shortSides = directions.size() >= 4;
        // They are worked out before the Lots are cut, so the Lot's number counts for nothing
        // (RolledTooSoon).
        const Place place{
            .mPhase = mPhaseIndex, .mDistrict = mBlock.mDistrict, .mBlock = mBlockIndex};
        std::vector<SideValues> values;
        for (std::size_t index = 0; index < fronts.size(); ++index) {
            for (const Side& side : sidesOf[index].mSides) {
                const std::size_t number = values.size();
                const FactValues facts =
                    FactsAt(PointRound(fronts[index], (side.mFromM + side.mToM) / 2.0));
                const std::string where = std::format("for side {}", number);
                // The lengths, in the order in which their mistakes count.
                std::optional<double> width;
                std::optional<double> cornerWidth;
                std::optional<double> depth;
                std::optional<double> shortSideDepth;
                const std::array<
                    std::tuple<const Cases<Value>*, std::string_view, std::optional<double>*>, 4>
                    lengths = {{{mValues.mWidth, "width", &width},
                                {mValues.mCornerWidth, "corner_width", &cornerWidth},
                                {mValues.mDepth, "depth", &depth},
                                {mValues.mShortSideDepth, "short_side_depth", &shortSideDepth}}};
                for (const auto& [cases, key, into] : lengths) {
                    if (cases == nullptr) {
                        continue;
                    }
                    Result<double> lengthM = LengthOf(*cases, key, facts, place, where);
                    if (!lengthM.has_value()) {
                        return Unexpected(std::move(lengthM).error());
                    }
                    *into = lengthM.value();
                }
                const Result<double> vary = VaryOf(facts, place, where);
                if (!vary.has_value()) {
                    return Unexpected(vary.error());
                }
                const bool shortSide =
                    shortSides && IsShortSide(directions[longest], directions[number]);
                // ReadLotsValues made sure that there are `width` and `depth`.
                SideValues each{
                    .mWidthM = width.value_or(0.0),
                    .mCornerWidthM = cornerWidth,
                    .mDepthM = shortSide ? shortSideDepth.value_or(depth.value_or(0.0))
                                         : depth.value_or(0.0),
                    .mVary = vary.value(),
                };
                const std::optional<double> run =
                    mValues.mRun == nullptr ? 1.0 : NumberOf(*mValues.mRun, "run", facts, place);
                if (!run.has_value() || !(*run >= 1.0) ||
                    !(*run <= static_cast<double>(kMostLotsInBlock)) || std::floor(*run) != *run) {
                    return Unexpected(Mistake(std::format(
                        "The run of the lots of the District Kind {} gives no whole number from 1 "
                        "to {} for side {} of Block {}",
                        mKind.mName, kMostLotsInBlock, number, mBlockIndex)));
                }
                each.mRun = static_cast<std::size_t>(*run);
                values.push_back(each);
            }
        }
        return values;
    }

    // Cuts the rest of a side, the stretch of its front from `fromM` to `toM`, into Lots by
    // `strips`, as AddLots says, with the values `values` of side number `side` of the Block,
    // numbered from the size of mNumbered, and adds each to it. None when no Lot is due and
    // `cornersAtBoth`, which says that the side has corner Lots at both ends.
    Result<std::vector<CutLot>> CutStrips(double fromM, double toM, const SideValues& values,
                                          std::size_t side, bool cornersAtBoth) {
        const double restM = toM - fromM;
        // Rounded to the nearest whole number, halves up.
        const double due = std::floor((restM / values.mWidthM) + 0.5);
        if (!(due < static_cast<double>(kMostLotsInBlock))) {
            if (std::optional<Error> mistake = TooMany(kMostLotsInBlock)) {
                return Unexpected(std::move(*mistake));
            }
            return std::vector<CutLot>{};
        }
        auto count = static_cast<std::size_t>(due);
        if (count == 0) {
            if (cornersAtBoth) {
                return std::vector<CutLot>{};
            }
            count = 1;
        }
        if (std::optional<Error> mistake = TooMany(mNumbered.size() + count - 1)) {
            return Unexpected(std::move(*mistake));
        }
        const std::vector<StripRun> runs =
            RollRuns(HashPrefix(mSeed, StreamId::LotRun, mPhaseIndex, mBlockIndex, side), count,
                     values.mRun, values.mVary);
        double factorsSum = 0.0;
        for (const StripRun& run : runs) {
            factorsSum += static_cast<double>(run.mLots) * run.mFactor;
        }
        std::vector<CutLot> lots;
        double atM = fromM;
        for (const StripRun& run : runs) {
            const double widthM = restM * run.mFactor / factorsSum;
            for (std::size_t i = 0; i < run.mLots; ++i) {
                const std::size_t inSide = lots.size();
                const std::size_t number = mNumbered.size();
                NumberedLot numbered;
                // The first and second Lot of the side are partners, the third and fourth, and so
                // on, and an odd last one is a Pair by itself.
                if (inSide % 2 == 1) {
                    numbered.mPartner = number - 1;
                } else if (inSide + 1 < count) {
                    numbered.mPartner = number + 1;
                }
                mNumbered.push_back(std::move(numbered));
                const double endM = std::min(atM + widthM, toM);
                lots.push_back(
                    CutLot{.mLot = number, .mFromM = atM, .mToM = endM, .mDepthM = values.mDepthM});
                atM = endM;
            }
        }
        // The last Lot ends at the side's end, whatever the sum rounded.
        if (!lots.empty()) {
            lots.back().mToM = toM;
        }
        return lots;
    }

    // Cuts `front`, whose corners are `corners` (CornersOf) and sides `sides` (SidesOf), into
    // Lots, as AddLots says, numbered from the size of mNumbered, and adds each to it. For
    // `strips`, `values` are those of its sides, the first of which is side number `firstSide` of
    // the Block. The Lots come in front order. A front all round its ring with corners starts at
    // its first corner.
    Result<std::vector<CutLot>> CutFront(const Front& front, std::span<const CornerRun> corners,
                                         const FrontSides& sides,
                                         std::span<const SideValues> values,
                                         std::size_t firstSide) {
        const bool strips = mValues.mTechnique == LotsTechnique::Strips;
        const double lengthM = front.LengthM();
        if (!strips && corners.empty()) {
            return CutStretch(front, 0.0, lengthM);
        }
        // A corner Lot, from mFromM to mToM along the front, which round a front all round can
        // start before 0.
        struct CornerLot {
            double mFromM = 0.0;
            double mToM = 0.0;
            FactValues mFacts = {};
            std::size_t mLot = 0;
            double mDepthM = 0.0;
        };
        const std::vector<double>& cornerAtM = sides.mCornerAtM;
        const bool allRound = front.mAllRound;
        const auto isMain = [](const FactValues& facts) {
            const bool* main = std::get_if<bool>(&facts.Get("street.main"));
            return main != nullptr && *main;
        };
        // `strips` without `corner_width` has sides, but no corner Lots.
        const bool cornerLotsToo = !strips || mValues.mCornerWidth != nullptr;
        std::vector<CornerLot> cornerLots;
        for (std::size_t c = 0; c < corners.size() && cornerLotsToo; ++c) {
            const double beforeM = sides.mSides[sides.Before(c)].LengthM();
            const double afterM = sides.mSides[sides.After(c)].LengthM();
            CornerLot lot;
            double widthBeforeM = 0.0;
            double widthAfterM = 0.0;
            if (strips) {
                // With `corner_width`, every side has one.
                widthBeforeM = values[sides.Before(c)].mCornerWidthM.value_or(0.0);
                widthAfterM = values[sides.After(c)].mCornerWidthM.value_or(0.0);
            } else {
                const FactValues before =
                    FactsAt(PointRound(front, cornerAtM[c] - std::min(kLotFactsAlongM, beforeM)));
                const FactValues after =
                    FactsAt(PointRound(front, cornerAtM[c] + std::min(kLotFactsAlongM, afterM)));
                const Result<double> fromBefore = CornerWidthOf(before);
                if (!fromBefore.has_value()) {
                    return Unexpected(fromBefore.error());
                }
                const Result<double> fromAfter = CornerWidthOf(after);
                if (!fromAfter.has_value()) {
                    return Unexpected(fromAfter.error());
                }
                widthBeforeM = fromBefore.value();
                widthAfterM = fromAfter.value();
                lot.mFacts = isMain(before) || !isMain(after) ? before : after;
            }
            lot.mFromM = cornerAtM[c] - std::min(widthBeforeM, beforeM / 2.0);
            lot.mToM = cornerAtM[c] + std::min(widthAfterM, afterM / 2.0);
            cornerLots.push_back(std::move(lot));
        }
        // The front starts at the first point of its first corner. Where that corner's middle
        // lies further on than its Lot reaches back, the Lot reaches back to the start, so that
        // no other Lot runs round it.
        if (allRound && !cornerLots.empty()) {
            cornerLots.front().mFromM = std::min(cornerLots.front().mFromM, 0.0);
        }

        std::vector<CutLot> lots;
        for (std::size_t s = 0; s < sides.mSides.size(); ++s) {
            const Side& side = sides.mSides[s];
            const bool startCorner = cornerLotsToo && side.mStart.has_value();
            const bool endCorner = cornerLotsToo && side.mEnd.has_value();
            if (startCorner) {
                CornerLot& corner = cornerLots[*side.mStart];
                corner.mLot = mNumbered.size();
                if (std::optional<Error> mistake = TooMany(corner.mLot)) {
                    return Unexpected(std::move(*mistake));
                }
                if (strips) {
                    // The deeper of its two sides.
                    corner.mDepthM =
                        std::max(values[s].mDepthM, values[sides.Before(*side.mStart)].mDepthM);
                    mNumbered.emplace_back();
                } else {
                    Result<RolledLot> rolled = Roll(corner.mFacts, corner.mLot);
                    if (!rolled.has_value()) {
                        return Unexpected(std::move(rolled).error());
                    }
                    corner.mDepthM = rolled.value().mDepthM;
                    mNumbered.push_back(NumberedLot{.mKept = std::move(rolled.value().mKept)});
                }
            }
            const double fromM = startCorner ? cornerLots[*side.mStart].mToM : side.mFromM;
            double toM = side.mToM;
            if (endCorner) {
                // Round a front all round, the last side ends where the first corner Lot starts,
                // a whole round on.
                toM = *side.mEnd == 0 && allRound ? cornerLots[0].mFromM + lengthM
                                                  : cornerLots[*side.mEnd].mFromM;
            } else if (!strips) {
                toM = lengthM;
            }
            if (!(toM > fromM)) {
                continue;
            }
            Result<std::vector<CutLot>> rest =
                strips ? CutStrips(fromM, toM, values[s], firstSide + s, startCorner && endCorner)
                       : CutStretch(front, fromM, toM);
            if (!rest.has_value()) {
                return Unexpected(std::move(rest).error());
            }
            if (!rest.value().empty()) {
                for (const CutLot& lot : rest.value()) {
                    AddAlongFront(lots, lot, lengthM);
                }
            } else if (strips && side.mStart.has_value() && side.mEnd.has_value()) {
                // Between two corner Lots, each takes half of the side.
                const double middleM = (side.mFromM + side.mToM) / 2.0;
                cornerLots[*side.mStart].mToM = middleM;
                cornerLots[*side.mEnd].mFromM =
                    *side.mEnd == 0 && allRound ? middleM - lengthM : middleM;
            } else if (side.mStart.has_value()) {
                cornerLots[*side.mStart].mToM = toM;
            } else if (side.mEnd.has_value()) {
                cornerLots[*side.mEnd].mFromM = fromM;
            }
        }
        for (const CornerLot& corner : cornerLots) {
            CutLot lot{.mLot = corner.mLot,
                       .mFromM = corner.mFromM,
                       .mToM = corner.mToM,
                       .mDepthM = corner.mDepthM};
            if (strips) {
                lot.mWithin = EndLinesOf(StationAt(front, RoundM(front, corner.mFromM)),
                                         StationAt(front, RoundM(front, corner.mToM)));
            }
            AddAlongFront(lots, lot, lengthM);
        }
        // A Lot can be empty, so ties are broken by their end and number (a total order, as the
        // same Layout on every system needs).
        std::ranges::sort(
            lots, {}, [](const CutLot& lot) { return std::tuple{lot.mFromM, lot.mToM, lot.mLot}; });
        return lots;
    }

    // Shares the Block among the Lots of `pieces`, as AddLots says, with what mNumbered keeps
    // for each Lot; std::nullopt when Clipper2 fails.
    std::optional<BlockLots> Share(const std::vector<Piece>& pieces) {
        // The land each piece keeps: its area without what pieces of other Lots, whose edges'
        // lines lie nearer, take of it.
        std::vector<Rings> landOfLot(mNumbered.size());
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
            // Two claims whose pieces share a side are cut off at points of it that are rounded
            // apart. The hair between them would stay with this Lot, as a needle into the others'
            // land.
            if (claimed.size() > 1) {
                std::optional<Rings> joined = Joined(claimed);
                if (!joined.has_value()) {
                    return std::nullopt;
                }
                claimed = std::move(*joined);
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
        // The index of each Lot among those of the Block that get land.
        std::vector<std::optional<std::size_t>> indexOf(landOfLot.size());
        for (std::size_t lot = 0; lot < landOfLot.size(); ++lot) {
            // Joins the parts of a Lot where rounding the points at which other Lots claim its land
            // parted them.
            const std::optional<Rings> joined = Joined(landOfLot[lot]);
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
            indexOf[lot] = result.mLots.size();
            result.mLots.push_back(Lot{.mBlock = mBlockIndex,
                                       .mArea = std::move(area),
                                       .mKeptChoices = std::move(mNumbered[lot].mKept)});
        }
        // A Lot whose partner got no land has none.
        for (std::size_t lot = 0; lot < landOfLot.size(); ++lot) {
            const std::optional<std::size_t> partner = mNumbered[lot].mPartner;
            const std::optional<std::size_t> index = indexOf[lot];
            if (!index.has_value() || !partner.has_value()) {
                continue;
            }
            if (const std::optional<std::size_t> partnerIndex = indexOf[*partner]) {
                result.mLots[*index].mPartner = static_cast<std::uint32_t>(*partnerIndex);
            }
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
    const DistrictKind& mKind;
    LotsValues mValues;
    std::uint64_t mSeed;
    const PhaseFacts& mPhase;
    std::size_t mPhaseIndex;
    Evaluator mEvaluator;
    // What each Lot keeps by its number, in the order of the numbers.
    std::vector<NumberedLot> mNumbered = {};
};

// The Lots of `whole_block`: each Block of `blocks` without an Amenity, with its rings, as one
// Lot.
void AddWholeBlocks(Layout& layout, std::span<const std::uint32_t> blocks) {
    for (const std::uint32_t block : blocks) {
        const Block& theBlock = layout.mBlocks[block];
        if (!theBlock.mAmenity.has_value() && !theBlock.mArea.empty()) {
            layout.mLots.push_back(Lot{.mBlock = block, .mArea = theBlock.mArea});
        }
    }
}

} // namespace

std::vector<StripRun> RollRuns(const HashPrefix& side, std::size_t count, std::size_t run,
                               double vary) {
    CITY_GRAMMAR_ASSERT(run >= 1 && vary >= 0.0 && vary < 100.0,
                        "RollRuns takes a run of at least 1 and a vary from 0 to below 100");
    const double share = vary / 100.0;
    std::vector<StripRun> runs;
    std::size_t lots = 0;
    while (lots < count) {
        const std::size_t number = runs.size();
        const double lengthRoll =
            ToUnitDouble(side.Hash(number, static_cast<std::uint8_t>(StripRoll::Length)));
        const double factorRoll =
            ToUnitDouble(side.Hash(number, static_cast<std::uint8_t>(StripRoll::Factor)));
        // ToUnitDouble stays below 1, so the length stays at most `run`.
        const auto length =
            std::min(run, 1 + static_cast<std::size_t>(lengthRoll * static_cast<double>(run)));
        runs.push_back(StripRun{.mLots = std::min(length, count - lots),
                                .mFactor = VariedBy(share, factorRoll)});
        lots += runs.back().mLots;
    }
    return runs;
}

bool IsShortSide(const GridPoint& longest, const GridPoint& side) noexcept {
    if (longest == GridPoint{} || side == GridPoint{}) {
        return false;
    }
    // 25 dot² < 9 (dot² + cross²), as |a|² |b|² = dot² + cross², is 16 dot² < 9 cross².
    Int128 dot = Multiply(longest.mEast, side.mEast) + Multiply(longest.mNorth, side.mNorth);
    Int128 cross = Multiply(longest.mEast, side.mNorth) - Multiply(longest.mNorth, side.mEast);
    if (dot.Sign() < 0) {
        dot = -dot;
    }
    if (cross.Sign() < 0) {
        cross = -cross;
    }
    return Int128(4) * dot < Int128(3) * cross;
}

Result<void> AddLots(Layout& layout, std::uint32_t district, const RuleFile& file,
                     std::uint64_t seed, const PhaseFacts& phase, Executor* executor,
                     LogSink* logSink, const std::atomic<bool>* stop) noexcept {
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
    const Result<LotsValues> values = ReadLotsValues(*kind);
    if (!values.has_value()) {
        return Unexpected(values.error());
    }
    std::vector<std::uint32_t> blocks;
    for (std::size_t i = 0; i < layout.mBlocks.size(); ++i) {
        if (layout.mBlocks[i].mDistrict == district) {
            blocks.push_back(static_cast<std::uint32_t>(i));
        }
    }
    if (values.value().mTechnique == LotsTechnique::WholeBlock) {
        AddWholeBlocks(layout, blocks);
        return {};
    }
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    const std::optional<Rings> reach = StreetReach(layout);
    if (!reach.has_value()) {
        Log(logSink, LogLevel::Error, LogSource::Settlement,
            "The land of the streets could not be worked out, so District {} gets no Lots.",
            district);
        return {};
    }
    const BoundedRings nearReach(*reach);

    const auto kindIndex = static_cast<std::size_t>(kind - file.mDistrictKinds.begin());
    std::vector<std::optional<BlockLots>> results(blocks.size());
    std::vector<std::optional<Error>> mistakes(blocks.size());
    RunTasks(executor, blocks.size(), [&](std::size_t task) {
        // A stopped task skips its work: what is cut then is thrown away below.
        if (IsStopped(stop)) {
            return;
        }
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
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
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
        // The partners are numbered among the Lots of the Block, which follow those before.
        const auto first = static_cast<std::uint32_t>(layout.mLots.size());
        for (Lot& lot : result->mLots) {
            if (lot.mPartner.has_value()) {
                *lot.mPartner += first;
            }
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
