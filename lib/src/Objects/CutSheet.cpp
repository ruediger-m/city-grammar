#include "Objects/CutSheet.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Grid.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// A side of triangles, whichever way round: its lower index, then its higher one.
using SideKey = std::pair<std::uint32_t, std::uint32_t>;

SideKey KeyOf(std::uint32_t a, std::uint32_t b) noexcept {
    return {std::min(a, b), std::max(a, b)};
}

// A line that cuts, from its start along its direction of unit length, in metres.
struct CutLine {
    double mEast = 0.0;
    double mNorth = 0.0;
    double mAlongEast = 0.0;
    double mAlongNorth = 0.0;
    double mLengthM = 0.0;

    // How far `point` lies to the left of the line; 0 within kOnCutM of it.
    [[nodiscard]] double LeftM(const SheetPoint& point) const noexcept {
        const double leftM =
            (mAlongEast * (point.mNorth - mNorth)) - (mAlongNorth * (point.mEast - mEast));
        return std::abs(leftM) <= kOnCutM ? 0.0 : leftM;
    }

    // How far along the line `point` lies.
    [[nodiscard]] double AlongM(const SheetPoint& point) const noexcept {
        return (mAlongEast * (point.mEast - mEast)) + (mAlongNorth * (point.mNorth - mNorth));
    }
};

// Whether the line crosses between two points that lie `a` and `b` to its left.
bool Between(double a, double b) noexcept {
    return (a < 0.0 && b > 0.0) || (a > 0.0 && b < 0.0);
}

// Whether `line`, from its start to its end, runs through the inside of a triangle with the
// corners `corners`, which lie `leftM` to its left.
bool RunsThrough(const CutLine& line, const std::array<SheetPoint, 3>& corners,
                 const std::array<double, 3>& leftM) noexcept {
    double firstM = std::numeric_limits<double>::max();
    double lastM = std::numeric_limits<double>::lowest();
    const auto meet = [&](double alongM) {
        firstM = std::min(firstM, alongM);
        lastM = std::max(lastM, alongM);
    };
    bool crossed = false;
    for (std::size_t i = 0; i < 3; ++i) {
        const std::size_t next = (i + 1) % 3;
        if (leftM[i] == 0.0) {
            meet(line.AlongM(corners[i]));
        }
        if (Between(leftM[i], leftM[next])) {
            crossed = true;
            const double fromM = line.AlongM(corners[i]);
            const double toM = line.AlongM(corners[next]);
            meet(fromM + ((toM - fromM) * (leftM[i] / (leftM[i] - leftM[next]))));
        }
    }
    // A line that ends within kOnCutM of the side where it came in doesn't run through. How far it
    // is from one side to the other doesn't matter: the tip of a long, narrow triangle is cut off
    // too, however narrow it is there.
    const double withinM = std::min(lastM, line.mLengthM) - std::max(firstM, 0.0);
    return crossed && withinM > std::min(kOnCutM, (lastM - firstM) / 2.0);
}

// Adds what `triangle` becomes to `cut` when the sides in `added` have the new points there.
void Divide(const Sheet& sheet, const SheetTriangle& triangle,
            const std::map<SideKey, std::uint32_t>& added, std::vector<SheetTriangle>& cut) {
    const std::array<std::uint32_t, 3>& corners = triangle.mCorners;
    std::array<std::optional<std::uint32_t>, 3> middles;
    std::size_t count = 0;
    for (std::size_t i = 0; i < 3; ++i) {
        const auto found = added.find(KeyOf(corners[i], corners[(i + 1) % 3]));
        if (found != added.end()) {
            middles[i] = found->second;
            ++count;
        }
    }
    const auto add = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) {
        cut.push_back({.mCorners = {a, b, c}, .mColour = triangle.mColour});
    };
    if (count == 0) {
        cut.push_back(triangle);
        return;
    }
    // One line crosses at most two sides.
    CITY_GRAMMAR_ASSERT(count <= 2, "a line crosses all three sides of a triangle");
    for (std::size_t i = 0; i < 3; ++i) {
        const std::uint32_t from = corners[i];
        const std::uint32_t to = corners[(i + 1) % 3];
        const std::uint32_t third = corners[(i + 2) % 3];
        const std::optional<std::uint32_t> first = middles[i];
        const std::optional<std::uint32_t> second = middles[(i + 1) % 3];
        if (count == 1 && first.has_value()) {
            add(from, *first, third);
            add(*first, to, third);
        } else if (first.has_value() && second.has_value()) {
            // The corner `to` is cut off. The rest has four corners, cut along its shorter
            // diagonal.
            add(*first, to, *second);
            const auto squareM = [&](std::uint32_t a, std::uint32_t b) {
                const double eastM = sheet.mPoints[a].mEast - sheet.mPoints[b].mEast;
                const double northM = sheet.mPoints[a].mNorth - sheet.mPoints[b].mNorth;
                return (eastM * eastM) + (northM * northM);
            };
            if (squareM(from, *second) <= squareM(*first, third)) {
                add(from, *first, *second);
                add(from, *second, third);
            } else {
                add(from, *first, third);
                add(*first, *second, third);
            }
        }
    }
}

void CutAlongLine(Sheet& sheet, const CutLine& line) {
    std::map<SideKey, std::uint32_t> added;
    const double west = std::min(line.mEast, line.mEast + (line.mAlongEast * line.mLengthM));
    const double east = std::max(line.mEast, line.mEast + (line.mAlongEast * line.mLengthM));
    const double south = std::min(line.mNorth, line.mNorth + (line.mAlongNorth * line.mLengthM));
    const double north = std::max(line.mNorth, line.mNorth + (line.mAlongNorth * line.mLengthM));
    for (const SheetTriangle& triangle : sheet.mTriangles) {
        std::array<SheetPoint, 3> corners;
        std::array<double, 3> leftM{};
        for (std::size_t i = 0; i < 3; ++i) {
            corners[i] = sheet.mPoints[triangle.mCorners[i]];
            leftM[i] = line.LeftM(corners[i]);
        }
        const auto [westmost, eastmost] = std::ranges::minmax(corners, {}, &SheetPoint::mEast);
        const auto [southmost, northmost] = std::ranges::minmax(corners, {}, &SheetPoint::mNorth);
        if (westmost.mEast > east || eastmost.mEast < west || southmost.mNorth > north ||
            northmost.mNorth < south || !RunsThrough(line, corners, leftM)) {
            continue;
        }
        for (std::size_t i = 0; i < 3; ++i) {
            const std::size_t next = (i + 1) % 3;
            const SideKey key = KeyOf(triangle.mCorners[i], triangle.mCorners[next]);
            if (!Between(leftM[i], leftM[next]) || added.contains(key)) {
                continue;
            }
            // Always from the lower index, so that both neighbours would work out the same point.
            const SheetPoint from = sheet.mPoints[key.first];
            const SheetPoint to = sheet.mPoints[key.second];
            const double fromM = line.LeftM(from);
            const double part = fromM / (fromM - line.LeftM(to));
            added.emplace(key, static_cast<std::uint32_t>(sheet.mPoints.size()));
            sheet.mPoints.push_back({.mEast = from.mEast + ((to.mEast - from.mEast) * part),
                                     .mNorth = from.mNorth + ((to.mNorth - from.mNorth) * part),
                                     .mUp = from.mUp + ((to.mUp - from.mUp) * part)});
        }
    }
    if (added.empty()) {
        return;
    }
    std::vector<SheetTriangle> cut;
    cut.reserve(sheet.mTriangles.size() + (2 * added.size()));
    for (const SheetTriangle& triangle : sheet.mTriangles) {
        Divide(sheet, triangle, added, cut);
    }
    sheet.mTriangles = std::move(cut);
}

} // namespace

void CutAlong(Sheet& sheet, std::span<const Ring> rings, const GridPoint& zero) {
    for (const Ring& ring : rings) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const GridPoint& from = ring[i];
            const GridPoint& to = ring[(i + 1) % ring.size()];
            const double eastM = GuToMetres(to.mEast - from.mEast);
            const double northM = GuToMetres(to.mNorth - from.mNorth);
            const double lengthM = std::sqrt((eastM * eastM) + (northM * northM));
            // An edge this short can't leave a triangle on both its sides by more than kOnCutM.
            if (lengthM > kOnCutM) {
                CutAlongLine(sheet, {.mEast = GuToMetres(from.mEast - zero.mEast),
                                     .mNorth = GuToMetres(from.mNorth - zero.mNorth),
                                     .mAlongEast = eastM / lengthM,
                                     .mAlongNorth = northM / lengthM,
                                     .mLengthM = lengthM});
            }
        }
    }
}

bool LiesIn(const Sheet& sheet, const SheetTriangle& triangle, std::span<const Ring> rings,
            const GridPoint& zero) noexcept {
    double east = 0.0;
    double north = 0.0;
    for (const std::uint32_t corner : triangle.mCorners) {
        east += sheet.mPoints[corner].mEast / 3.0;
        north += sheet.mPoints[corner].mNorth / 3.0;
    }
    bool inside = false;
    for (const Ring& ring : rings) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const GridPoint& from = ring[i];
            const GridPoint& to = ring[(i + 1) % ring.size()];
            const double fromNorth = GuToMetres(from.mNorth - zero.mNorth);
            const double toNorth = GuToMetres(to.mNorth - zero.mNorth);
            if ((fromNorth > north) == (toNorth > north)) {
                continue;
            }
            const double fromEast = GuToMetres(from.mEast - zero.mEast);
            const double toEast = GuToMetres(to.mEast - zero.mEast);
            const double part = (north - fromNorth) / (toNorth - fromNorth);
            if (east < fromEast + ((toEast - fromEast) * part)) {
                inside = !inside;
            }
        }
    }
    return inside;
}

std::vector<SheetSide> SidesOf(const Sheet& sheet, const std::vector<bool>& part) {
    CITY_GRAMMAR_ASSERT(part.size() == sheet.mTriangles.size(),
                        "a part of a sheet needs one entry for each triangle");
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::size_t> triangles;
    for (std::size_t i = 0; i < sheet.mTriangles.size(); ++i) {
        const std::array<std::uint32_t, 3>& corners = sheet.mTriangles[i].mCorners;
        for (std::size_t side = 0; side < 3; ++side) {
            triangles.emplace(std::pair{corners[side], corners[(side + 1) % 3]}, i);
        }
    }
    std::vector<SheetSide> sides;
    for (std::size_t i = 0; i < sheet.mTriangles.size(); ++i) {
        if (!part[i]) {
            continue;
        }
        const std::array<std::uint32_t, 3>& corners = sheet.mTriangles[i].mCorners;
        for (std::size_t side = 0; side < 3; ++side) {
            const std::uint32_t from = corners[side];
            const std::uint32_t to = corners[(side + 1) % 3];
            const auto beyond = triangles.find({to, from});
            if (beyond == triangles.end()) {
                sides.push_back({.mFrom = from, .mTo = to});
            } else if (!part[beyond->second]) {
                sides.push_back({.mFrom = from, .mTo = to, .mBeyond = beyond->second});
            }
        }
    }
    return sides;
}

} // namespace CityGrammar::Detail
