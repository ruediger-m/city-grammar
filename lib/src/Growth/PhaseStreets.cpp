#include "Growth/PhaseStreets.hpp"

#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/StreetNet.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Rounding.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <set>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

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

} // namespace CityGrammar::Detail
