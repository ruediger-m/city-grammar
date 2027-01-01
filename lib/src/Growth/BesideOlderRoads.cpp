#include "Growth/BesideOlderRoads.hpp"

#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Growth/ConvexPieces.hpp"
#include "Growth/Directions.hpp"
#include "Growth/StreetNet.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// How often the place where a street or an edge of land gets kShortOfOlderM off an older road is
// halved while it is looked for.
constexpr int kWalkSteps = 50;

// Whether `a` and `b` follow each other on `line`, either way.
bool FollowEachOther(const Path& line, const GridPoint& a, const GridPoint& b) {
    return SegmentBetween(line, a, b).has_value();
}

bool Holds(const Path& line, const GridPoint& point) {
    return std::ranges::find(line, point) != line.end();
}

} // namespace

const Path& OlderRoads::LineOf(const OlderStretch& stretch) const {
    return mStreets[stretch.mOlder].mCentreLine;
}

const OlderStretch* OlderRoads::StretchOf(const GridPoint& point) const {
    for (const OlderStretch& stretch : mStretches) {
        if (Holds(stretch.mLine, point)) {
            return &stretch;
        }
    }
    return nullptr;
}

const OlderStretch* OlderRoads::StretchAlong(const GridPoint& a, const GridPoint& b) const {
    for (const OlderStretch& stretch : mStretches) {
        if (FollowEachOther(stretch.mLine, a, b)) {
            return &stretch;
        }
    }
    return nullptr;
}

bool OlderRoads::StaysOn(const GridPoint& point) const {
    return std::ranges::any_of(
        mStretches, [&](const OlderStretch& stretch) { return stretch.mNewFrom == point; });
}

std::size_t OlderRoads::OlderSegment(const OlderStretch& stretch, const GridPoint& point) const {
    return NearestSegment(LineOf(stretch), ToMetres(point)).first;
}

GridPoint OlderRoads::OffRoad(const GridPoint& point, const OlderStretch& stretch,
                              bool left) const {
    const Path& older = LineOf(stretch);
    const std::size_t segment = OlderSegment(stretch, point);
    const Direction along = DirectionFrom(ToMetres(older[segment]), ToMetres(older[segment + 1]));
    const Direction off = left ? LeftOf(along) : Opposite(LeftOf(along));
    return ToGrid(Moved(ToMetres(point), off, kShortOfOlderM));
}

std::optional<std::pair<GridPoint, std::size_t>>
OlderRoads::WalkOff(std::span<const GridPoint> chain, const OlderStretch& stretch) const {
    const Path& older = LineOf(stretch);
    const auto offM = [&older](const PointM& point) {
        return NearestSegment(older, point).second;
    };
    // The first point of `chain` off the road, and the first since it last came back nearer, before
    // it leaves the road's own land.
    const double landM = GuToMetres(mStreets[stretch.mOlder].mHalfWidthGu);
    std::optional<std::size_t> first;
    std::optional<std::size_t> last;
    bool leaves = false;
    for (std::size_t k = 1; k < chain.size() && !leaves; ++k) {
        const double off = offM(ToMetres(chain[k]));
        if (off < kShortOfOlderM) {
            last.reset();
            continue;
        }
        first = first.value_or(k);
        last = last.value_or(k);
        leaves = off >= landM;
    }
    if (!first.has_value()) {
        return std::nullopt;
    }
    const std::size_t k = leaves ? *last : *first;
    const PointM from = ToMetres(chain[k - 1]);
    const PointM to = ToMetres(chain[k]);
    double low = 0.0;
    double high = 1.0;
    for (int step = 0; step < kWalkSteps; ++step) {
        const double middle = (low + high) / 2.0;
        (offM(Between(from, to, middle)) < kShortOfOlderM ? low : high) = middle;
    }
    return std::pair{ToGrid(Between(from, to, high)), k - 1};
}

std::pair<GridPoint, std::size_t> OlderRoads::StartBeside(const Path& line) const {
    const OlderStretch* stretch = StretchOf(line.front());
    if (line.size() < 2 || stretch == nullptr || StaysOn(line.front())) {
        return {line.front(), 0};
    }
    const auto walked = WalkOff(line, *stretch);
    if (walked.has_value()) {
        return *walked;
    }
    const Path& older = LineOf(*stretch);
    const std::size_t segment = OlderSegment(*stretch, line.front());
    return {OffRoad(line.front(), *stretch,
                    Orientation(older[segment], older[segment + 1], line[1]) > 0),
            0};
}

void OlderRoads::MoveEndsBeside(Path& line) const {
    const Path reversed(line.rbegin(), line.rend());
    const auto [front, passedFront] = StartBeside(line);
    const auto [back, passedBack] = StartBeside(reversed);
    if (passedFront + passedBack + 2 > line.size()) {
        return;
    }
    // A point walked to may round onto the next point of the line: it is kept once.
    Path moved = {front};
    for (auto at = line.begin() + 1 + static_cast<std::ptrdiff_t>(passedFront);
         at != line.end() - 1 - static_cast<std::ptrdiff_t>(passedBack); ++at) {
        if (*at != moved.back()) {
            moved.push_back(*at);
        }
    }
    if (moved.back() != back) {
        moved.push_back(back);
    }
    if (moved.size() >= 2) {
        line = std::move(moved);
    }
}

Street OlderRoads::LinkOn(const Path& beside, const OlderStretch& stretch) const {
    const Street& road = mStreets[stretch.mOlder];
    const Path& older = road.mCentreLine;
    const PointM inner = ToMetres(stretch.mLine.front());
    const PointM outer = ToMetres(stretch.mLine.back());
    const bool frontIsOuter = DistanceBetweenM(ToMetres(beside.front()), outer) <
                              DistanceBetweenM(ToMetres(beside.back()), outer);
    const GridPoint& from = frontIsOuter ? beside.front() : beside.back();
    const std::size_t segment = OlderSegment(stretch, from);
    const bool runsOut = Dot(DirectionFrom(ToMetres(older[segment]), ToMetres(older[segment + 1])),
                             DirectionFrom(inner, outer)) > 0.0;
    return Street{.mCentreLine = {from, older[runsOut ? segment + 1 : segment]},
                  .mHalfWidthGu = road.mHalfWidthGu - MetresToGu(kShortOfOlderM),
                  .mIsMainStreet = false};
}

std::vector<bool> OlderRoads::StaysOf(const NewLand& land, const std::vector<bool>& along,
                                      std::span<const std::int64_t> halfWidthsGu) const {
    const std::size_t count = land.mRing.size();
    const auto farEnough = [&](std::size_t a, std::size_t b, double halfM) {
        return DistanceBetweenM(ToMetres(land.mRing[a % count]), ToMetres(land.mRing[b % count])) >=
               halfM;
    };
    std::vector<bool> stays(count, false);
    for (std::size_t i = 0; i < count; ++i) {
        if (!along[i] || along[(i + count - 1) % count]) {
            continue;
        }
        for (std::size_t step = 1; step < count && along[(i + step) % count]; ++step) {
            const GridPoint& point = land.mRing[(i + step) % count];
            const OlderStretch* stretch = StretchOf(point);
            if (stretch == nullptr) {
                continue;
            }
            const double halfM = GuToMetres(halfWidthsGu[IndexOf(*stretch)]);
            const bool nearStart = step == 1 && !farEnough(i, i + 1, halfM);
            const bool nearEnd =
                !along[(i + step + 1) % count] && !farEnough(i + step, i + step + 1, halfM);
            // Its neighbours move, so that the street beside the road runs along it nowhere.
            if (!nearStart && !nearEnd && Holds(LineOf(*stretch), point) &&
                !StaysOn(land.mRing[(i + step - 1) % count]) &&
                !StaysOn(land.mRing[(i + step + 1) % count])) {
                stays[(i + step) % count] = true;
                break;
            }
        }
    }
    return stays;
}

std::optional<bool> OlderRoads::CoversABuilding(const Street& street) const {
    const std::optional<Rings> land = StreetLand(std::span(&street, 1));
    if (!land.has_value()) {
        return std::nullopt;
    }
    if (land->empty()) {
        return false;
    }
    const Bounds bounds = BoundsOf(land->front());
    for (const Footprint& building : mBuildings) {
        if (!Touch(bounds, BoundsOf(building.mOutline))) {
            continue;
        }
        const std::optional<Rings> common =
            Boolean(BooleanOperation::Intersection, std::span(&building.mOutline, 1), *land);
        if (!common.has_value()) {
            return std::nullopt;
        }
        if (SquareMetresToTwiceArea(kMaxBuildingOnLandSquareM) <
            TwiceSignedArea(std::span<const Ring>(*common))) {
            return true;
        }
    }
    return false;
}

std::optional<LandBeside> OlderRoads::Beside(const NewLand& land, std::int64_t halfWidthGu) const {
    std::vector<std::int64_t> halfWidthsGu(mStretches.size(), halfWidthGu);
    // Every round makes the streets beside at least one more road as narrow as it.
    while (true) {
        StretchedBeside stretched = BesideAsWide(land, halfWidthsGu);
        bool narrowed = false;
        for (std::size_t i = 0; i < stretched.mBeside.mStreets.size(); ++i) {
            const std::size_t stretch = stretched.mStretchOf[i];
            const std::int64_t roadHalfGu = mStreets[mStretches[stretch].mOlder].mHalfWidthGu;
            if (roadHalfGu >= halfWidthsGu[stretch]) {
                continue;
            }
            const std::optional<bool> covers =
                CoversABuilding(stretched.mBeside.mStreets[i].mStreet);
            if (!covers.has_value()) {
                return std::nullopt;
            }
            if (*covers) {
                halfWidthsGu[stretch] = roadHalfGu;
                narrowed = true;
            }
        }
        if (!narrowed) {
            return std::move(stretched.mBeside);
        }
    }
}

OlderRoads::StretchedBeside
OlderRoads::BesideAsWide(const NewLand& land, std::span<const std::int64_t> halfWidthsGu) const {
    const std::size_t count = land.mRing.size();
    std::vector<bool> along(count, false);
    for (std::size_t i = 0; i < count; ++i) {
        along[i] = StretchAlong(land.mRing[i], land.mRing[(i + 1) % count]) != nullptr &&
                   land.mEdges[i].mHalfWidthGu.has_value();
    }
    const std::vector<bool> stays = StaysOf(land, along, halfWidthsGu);
    std::vector<GridPoint> ring = land.mRing;
    std::vector<bool> gone(count, false);
    for (std::size_t i = 0; i < count; ++i) {
        const GridPoint& point = land.mRing[i];
        const OlderStretch* stretch = StretchOf(point);
        const std::size_t before = (i + count - 1) % count;
        if (stretch == nullptr || StaysOn(point) || stays[i] || (!along[i] && !along[before])) {
            continue;
        }
        if (along[i] != along[before]) {
            // Along the other edge, away from the road.
            std::vector<GridPoint> chain;
            for (std::size_t step = 0; step < count; ++step) {
                const std::size_t j = along[i] ? (i + count - step) % count : (i + step) % count;
                chain.push_back(land.mRing[j]);
                // As far as the next run, whose first corner ends the last edge, as it ends
                // the street along it (MoveEndsBeside).
                if (step > 0 && (along[j] || along[(j + count - 1) % count])) {
                    break;
                }
            }
            const auto walked = WalkOff(chain, *stretch);
            if (walked.has_value()) {
                ring[i] = walked->first;
                for (std::size_t step = 1; step <= walked->second; ++step) {
                    gone[along[i] ? (i + count - step) % count : (i + step) % count] = true;
                }
                continue;
            }
        }
        const Path& older = LineOf(*stretch);
        const std::size_t segment = OlderSegment(*stretch, point);
        // The land lies to the left of its ring.
        const GridPoint& from = along[i] ? point : land.mRing[before];
        const GridPoint& to = along[i] ? land.mRing[(i + 1) % count] : point;
        const Direction road =
            DirectionFrom(ToMetres(older[segment]), ToMetres(older[segment + 1]));
        ring[i] =
            OffRoad(point, *stretch, Dot(DirectionFrom(ToMetres(from), ToMetres(to)), road) > 0.0);
    }
    // Where the other edge meets the road at a slant just beyond a point the road holds, the
    // end walked along it can pass the points beside the road next to it, and the street
    // would turn back there: those points go.
    for (std::size_t i = 0; i < count; ++i) {
        const bool start = along[i];
        if (start == along[(i + count - 1) % count] || gone[i]) {
            continue;
        }
        for (std::size_t step = 1; step < count; ++step) {
            const std::size_t j = start ? (i + step) % count : (i + count - step) % count;
            if (!along[j] || !along[(j + count - 1) % count] || stays[j]) {
                break;
            }
            if (gone[j]) {
                continue;
            }
            const PointM movedFrom = ToMetres(ring[j]);
            const PointM movedTo = ToMetres(ring[i]);
            const PointM from = ToMetres(land.mRing[j]);
            const PointM to = ToMetres(land.mRing[i]);
            const double dot =
                ((movedTo.mEastM - movedFrom.mEastM) * (to.mEastM - from.mEastM)) +
                ((movedTo.mNorthM - movedFrom.mNorthM) * (to.mNorthM - from.mNorthM));
            if (dot > 0.0) {
                break;
            }
            gone[j] = true;
        }
    }
    StretchedBeside stretched;
    LandBeside& beside = stretched.mBeside;
    NewLand& moved = beside.mLand;
    moved.mOlderStreets = land.mOlderStreets;
    std::vector<bool> movedAlong;
    // The stretch along which each edge of `moved` runs, if any.
    std::vector<const OlderStretch*> stretches;
    for (std::size_t i = 0; i < count; ++i) {
        if (gone[i]) {
            continue;
        }
        LandEdge edge = land.mEdges[i];
        const OlderStretch* stretch =
            along[i] ? StretchAlong(land.mRing[i], land.mRing[(i + 1) % count]) : nullptr;
        if (stretch != nullptr) {
            edge.mHalfWidthGu = halfWidthsGu[IndexOf(*stretch)];
        }
        if (!moved.mRing.empty() && moved.mRing.back() == ring[i]) {
            // Two corners moved onto one point: the edge between them has no length, so the
            // point takes the edge after it.
            moved.mEdges.back() = edge;
            movedAlong.back() = along[i];
            stretches.back() = stretch;
            continue;
        }
        moved.mRing.push_back(ring[i]);
        moved.mEdges.push_back(edge);
        movedAlong.push_back(along[i]);
        stretches.push_back(stretch);
    }
    if (moved.mRing.size() > 1 && moved.mRing.back() == moved.mRing.front()) {
        moved.mRing.pop_back();
        moved.mEdges.pop_back();
        movedAlong.pop_back();
        stretches.pop_back();
    }
    // Each run of edges beside an older road is a street.
    const std::size_t left = moved.mRing.size();
    for (std::size_t i = 0; i < left; ++i) {
        if (!movedAlong[i] || movedAlong[(i + left - 1) % left]) {
            continue;
        }
        Path line = {moved.mRing[i]};
        for (std::size_t j = i; movedAlong[j % left] && line.size() <= left; ++j) {
            const GridPoint& next = moved.mRing[(j + 1) % left];
            if (next != line.back()) {
                line.push_back(next);
            }
        }
        if (line.size() >= 2) {
            Street link = LinkOn(line, *stretches[i]);
            stretched.mStretchOf.push_back(IndexOf(*stretches[i]));
            beside.mStreets.push_back(
                {.mStreet = {.mCentreLine = std::move(line),
                             .mHalfWidthGu = halfWidthsGu[stretched.mStretchOf.back()],
                             .mIsMainStreet = false},
                 .mLink = std::move(link)});
        }
    }
    return stretched;
}

} // namespace CityGrammar::Detail
