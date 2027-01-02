#include "Growth/PhaseStreets.hpp"

#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/Directions.hpp"
#include "Growth/StreetNet.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/Rounding.hpp"
#include "Layout/StreetLand.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// Whether the land of `streets` (StreetLand) covers more than kMaxBuildingOnLandSquareM of one of
// `buildings`, or std::nullopt when Clipper2 fails.
std::optional<bool> CoversABuilding(std::span<const Street> streets,
                                    std::span<const Footprint> buildings) {
    const std::optional<Rings> land = StreetLand(streets);
    if (!land.has_value()) {
        return std::nullopt;
    }
    if (land->empty()) {
        return false;
    }
    Bounds reach = BoundsOf(land->front());
    for (const Ring& ring : *land) {
        const Bounds each = BoundsOf(ring);
        reach = {.mWest = std::min(reach.mWest, each.mWest),
                 .mSouth = std::min(reach.mSouth, each.mSouth),
                 .mEast = std::max(reach.mEast, each.mEast),
                 .mNorth = std::max(reach.mNorth, each.mNorth)};
    }
    for (const Footprint& building : buildings) {
        if (!Touch(BoundsOf(building.mOutline), reach)) {
            continue;
        }
        const std::optional<Rings> both =
            Boolean(BooleanOperation::Intersection, std::span(&building.mOutline, 1), *land);
        if (!both.has_value()) {
            return std::nullopt;
        }
        if (SquareMetresToTwiceArea(kMaxBuildingOnLandSquareM) <
            TwiceSignedArea(std::span<const Ring>(*both))) {
            return true;
        }
    }
    return false;
}

// The streets of `sets` that hold `point`, `own` as `replaced`.
std::vector<Street> StreetsAt(const GridPoint& point, std::span<const std::span<const Street>> sets,
                              const Street* own, const Street& replaced) {
    std::vector<Street> at;
    for (const std::span<const Street>& streets : sets) {
        for (const Street& street : streets) {
            if (std::ranges::find(street.mCentreLine, point) != street.mCentreLine.end()) {
                at.push_back(&street == own ? replaced : street);
            }
        }
    }
    return at;
}

} // namespace

void MergeNearPoints(std::span<const Street> older, std::vector<Street>& round,
                     std::vector<Street>& fill) {
    std::set<GridPoint> held;
    for (const Street& street : older) {
        held.insert(street.mCentreLine.begin(), street.mCentreLine.end());
    }
    std::map<GridPoint, GridPoint> mergedInto;
    const auto kept = [&](GridPoint point) {
        for (auto at = mergedInto.find(point); at != mergedInto.end();
             at = mergedInto.find(point)) {
            point = at->second;
        }
        return point;
    };
    for (const std::vector<Street>* streets : {&round, &fill}) {
        for (const Street& street : *streets) {
            for (std::size_t i = 1; i < street.mCentreLine.size(); ++i) {
                const GridPoint a = kept(street.mCentreLine[i - 1]);
                const GridPoint b = kept(street.mCentreLine[i]);
                if (a == b || !WithinRounding(a, b) || (held.contains(a) && held.contains(b))) {
                    continue;
                }
                if (held.contains(b)) {
                    mergedInto.emplace(a, b);
                } else {
                    mergedInto.emplace(b, a);
                }
            }
        }
    }
    if (mergedInto.empty()) {
        return;
    }
    for (std::vector<Street>* streets : {&round, &fill}) {
        for (Street& street : *streets) {
            Path line;
            for (const GridPoint& point : street.mCentreLine) {
                const GridPoint to = kept(point);
                if (line.empty() || line.back() != to) {
                    line.push_back(to);
                }
            }
            street.mCentreLine = std::move(line);
        }
        std::erase_if(*streets, [](const Street& street) { return street.mCentreLine.size() < 2; });
    }
}

void CutCrossingRunOuts(std::span<const Street> older, std::span<const Street> round,
                        std::vector<Street>& fill, std::span<const Rings> outline) {
    std::map<GridPoint, std::size_t> holders;
    for (const std::span<const Street>& streets :
         std::array<std::span<const Street>, 3>{older, round, fill}) {
        for (const Street& street : streets) {
            for (const GridPoint& point : street.mCentreLine) {
                ++holders[point];
            }
        }
    }
    const auto outside = [&](const GridPoint& point) {
        return holders[point] == 1 && std::ranges::none_of(outline, [&](const Rings& area) {
                   return Locate(area.front(), point) != RingSide::Outside;
               });
    };
    const auto meets = [&](const Street* own, const GridPoint& from, const GridPoint& to) {
        return std::ranges::any_of(std::array<std::span<const Street>, 3>{older, round, fill},
                                   [&](const std::span<const Street>& streets) {
                                       return SegmentMeetsStreets(from, to, streets, own);
                                   });
    };
    for (Street& street : fill) {
        Path& line = street.mCentreLine;
        if (line.size() > 2 && outside(line.front()) && meets(&street, line[0], line[1])) {
            line.erase(line.begin());
        }
        if (line.size() > 2 && outside(line.back()) &&
            meets(&street, line[line.size() - 2], line.back())) {
            line.pop_back();
        }
    }
}

bool TurnOntoOlderStreets(std::span<const Street> older, std::span<const Street> round,
                          std::vector<Street>& fill, std::span<const Footprint> buildings) {
    for (Street& street : fill) {
        for (const bool atFront : {true, false}) {
            Path& line = street.mCentreLine;
            if (line.size() < 2) {
                continue;
            }
            const GridPoint end = atFront ? line.front() : line.back();
            const GridPoint next = atFront ? line[1] : line[line.size() - 2];
            const auto olderAt = std::ranges::find_if(older, [&](const Street& each) {
                return each.mCentreLine.size() >= 2 &&
                       (each.mCentreLine.front() == end || each.mCentreLine.back() == end);
            });
            if (olderAt == older.end()) {
                continue;
            }
            const Path& olderLine = olderAt->mCentreLine;
            const GridPoint& before =
                olderLine.front() == end ? olderLine[1] : olderLine[olderLine.size() - 2];
            const Direction arriving = DirectionFrom(ToMetres(before), ToMetres(end));
            const double cosine = Dot(DirectionFrom(ToMetres(end), ToMetres(next)), arriving);
            if (!(cosine < kStraightOnCosine) || !(cosine >= kGoesOnCosine)) {
                continue;
            }
            const std::array<std::span<const Street>, 3> sets{older, round, fill};
            const std::optional<bool> covers =
                CoversABuilding(StreetsAt(end, sets, &street, street), buildings);
            if (!covers.has_value()) {
                return false;
            }
            const double turnM = 2.0 * GuToMetres(street.mHalfWidthGu);
            if (!*covers || !(DistanceBetweenM(ToMetres(end), ToMetres(next)) > 2.0 * turnM)) {
                continue;
            }
            const GridPoint turn = ToGrid(Moved(ToMetres(end), arriving, turnM));
            const bool meetsWell = std::ranges::all_of(sets, [&](std::span<const Street> streets) {
                return std::ranges::all_of(streets, [&](const Street& other) {
                    const Path& otherLine = other.mCentreLine;
                    for (std::size_t i = 0; &other != &street && i + 1 < otherLine.size(); ++i) {
                        if (!MeetWell(end, turn, otherLine[i], otherLine[i + 1]) ||
                            !MeetWell(turn, next, otherLine[i], otherLine[i + 1])) {
                            return false;
                        }
                    }
                    return true;
                });
            });
            if (!meetsWell) {
                continue;
            }
            Street turned = street;
            turned.mCentreLine.insert(
                atFront ? turned.mCentreLine.begin() + 1 : turned.mCentreLine.end() - 1, turn);
            const std::optional<bool> stillCovers =
                CoversABuilding(StreetsAt(end, sets, &street, turned), buildings);
            if (!stillCovers.has_value()) {
                return false;
            }
            if (!*stillCovers) {
                street = std::move(turned);
            }
        }
    }
    return true;
}

} // namespace CityGrammar::Detail
