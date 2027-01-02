#include "Growth/StreetNet.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Bounds.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Growth/Directions.hpp"
#include "Layout/Layout.hpp"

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

Bounds SegmentBounds(const GridPoint& a, const GridPoint& b) {
    return {.mWest = std::min(a.mEast, b.mEast),
            .mSouth = std::min(a.mNorth, b.mNorth),
            .mEast = std::max(a.mEast, b.mEast),
            .mNorth = std::max(a.mNorth, b.mNorth)};
}

// Whether segments `i` and `j` of one centre line meet only as they should: neighbours at their
// common point, others not at all.
bool MeetWellWithin(const Path& line, std::size_t i, std::size_t j) {
    if (i > j) {
        std::swap(i, j);
    }
    const SegmentIntersection meet = IntersectSegments(line[i], line[i + 1], line[j], line[j + 1]);
    if (j == i + 1) {
        return meet.mContact == SegmentContact::Touching && meet.mPoint == line[j];
    }
    return meet.mContact == SegmentContact::None;
}

// Whether segment `i` of `line` meets every segment of `other`, a different street, only at points
// that both hold.
bool MeetsWellWith(const Path& line, std::size_t i, const Path& other) {
    const Bounds bounds = SegmentBounds(line[i], line[i + 1]);
    for (std::size_t j = 0; j + 1 < other.size(); ++j) {
        if (!Touch(bounds, SegmentBounds(other[j], other[j + 1]))) {
            continue;
        }
        if (!MeetWell(line[i], line[i + 1], other[j], other[j + 1])) {
            return false;
        }
    }
    return true;
}

// Whether segment `i` of `line` meets the other segments of `line` only as it should.
bool MeetsWellWithin(const Path& line, std::size_t i) {
    const Bounds bounds = SegmentBounds(line[i], line[i + 1]);
    for (std::size_t j = 0; j + 1 < line.size(); ++j) {
        if (j == i || !Touch(bounds, SegmentBounds(line[j], line[j + 1]))) {
            continue;
        }
        if (!MeetWellWithin(line, i, j)) {
            return false;
        }
    }
    return true;
}

// A Way changed by the joints of a new street, and the indices of the points put into it.
struct ChangedWay {
    std::size_t mIndex = 0;
    Way mWay = {};
    std::vector<std::size_t> mNewPoints = {};
};

// Puts `point` into segment `segment` of `way` unless it is one of its ends, and returns the index
// of the new point, or none.
std::optional<std::size_t> Insert(Way& way, std::size_t segment, const GridPoint& point) {
    CITY_GRAMMAR_ASSERT(segment + 1 < way.mLine.size(), "A joint names a segment of its Way");
    if (point == way.mLine[segment] || point == way.mLine[segment + 1]) {
        return std::nullopt;
    }
    way.mLine.insert(way.mLine.begin() + static_cast<std::ptrdiff_t>(segment + 1), point);
    way.mHalfWidthGuOfEachSegment.insert(way.mHalfWidthGuOfEachSegment.begin() +
                                             static_cast<std::ptrdiff_t>(segment),
                                         way.mHalfWidthGuOfEachSegment[segment]);
    if (segment < way.mBuiltSegments) {
        ++way.mBuiltSegments;
    }
    return segment + 1;
}

} // namespace

Way PlainWay(Path line, std::int64_t halfWidthGu, std::uint32_t frontSides, bool isMainStreet) {
    CITY_GRAMMAR_ASSERT(line.size() >= 2, "A Way has at least two points");
    const std::size_t segments = line.size() - 1;
    return {.mLine = std::move(line),
            .mHalfWidthGuOfEachSegment = std::vector<std::int64_t>(segments, halfWidthGu),
            .mBuiltSegments = segments,
            .mFrontSides = frontSides,
            .mIsMainStreet = isMainStreet};
}

bool MeetWell(const GridPoint& p, const GridPoint& q, const GridPoint& r,
              const GridPoint& s) noexcept {
    const SegmentIntersection meet = IntersectSegments(p, q, r, s);
    if (meet.mContact == SegmentContact::None) {
        return true;
    }
    return meet.mContact == SegmentContact::Touching && (meet.mPoint == p || meet.mPoint == q) &&
           (meet.mPoint == r || meet.mPoint == s);
}

bool MeetsLineWell(const GridPoint& from, const GridPoint& to, const Path& line) noexcept {
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        if (!MeetWell(from, to, line[i], line[i + 1])) {
            return false;
        }
    }
    return true;
}

bool SegmentMeetsStreets(const GridPoint& from, const GridPoint& to,
                         std::span<const Street> streets, const Street* own) noexcept {
    for (const Street& street : streets) {
        const Path& line = street.mCentreLine;
        for (std::size_t i = 0; &street != own && i + 1 < line.size(); ++i) {
            if (IntersectSegments(from, to, line[i], line[i + 1]).mContact !=
                SegmentContact::None) {
                return true;
            }
        }
    }
    return false;
}

std::optional<std::size_t> SegmentBetween(const Path& line, const GridPoint& a,
                                          const GridPoint& b) {
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        if ((line[i] == a && line[i + 1] == b) || (line[i] == b && line[i + 1] == a)) {
            return i;
        }
    }
    return std::nullopt;
}

std::pair<std::size_t, double> NearestSegment(const Path& line, const PointM& point) {
    std::size_t nearest = 0;
    double nearestM = -1.0;
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        const double distanceM = DistanceBetweenM(
            point, NearestOnSegment(point, ToMetres(line[i]), ToMetres(line[i + 1])));
        if (nearestM < 0.0 || distanceM < nearestM) {
            nearest = i;
            nearestM = distanceM;
        }
    }
    return {nearest, nearestM};
}

bool StreetNet::TryAdd(Way way, std::span<const Joint> joints) {
    CITY_GRAMMAR_ASSERT(way.mLine.size() >= 2 &&
                            way.mHalfWidthGuOfEachSegment.size() + 1 == way.mLine.size(),
                        "A new Way has a half width for each segment");
    // Each Way the joints change, the later segments first, so that an insertion leaves the
    // segments before it where they are.
    std::vector<Joint> sorted(joints.begin(), joints.end());
    std::ranges::sort(sorted, [&](const Joint& a, const Joint& b) {
        if (a.mWay != b.mWay) {
            return a.mWay < b.mWay;
        }
        if (a.mSegment != b.mSegment) {
            return a.mSegment > b.mSegment;
        }
        const GridPoint& from = mWays[a.mWay].mLine[a.mSegment];
        return SquaredLength(from, a.mPoint) > SquaredLength(from, b.mPoint);
    });
    std::vector<ChangedWay> changed;
    for (const Joint& joint : sorted) {
        if (changed.empty() || changed.back().mIndex != joint.mWay) {
            changed.push_back({.mIndex = joint.mWay, .mWay = mWays[joint.mWay]});
        }
        ChangedWay& target = changed.back();
        const std::optional<std::size_t> inserted =
            Insert(target.mWay, joint.mSegment, joint.mPoint);
        if (inserted.has_value()) {
            for (std::size_t& index : target.mNewPoints) {
                if (index >= *inserted) {
                    ++index;
                }
            }
            target.mNewPoints.push_back(*inserted);
        }
    }
    const auto current = [&](std::size_t index) -> const Way& {
        for (const ChangedWay& changedWay : changed) {
            if (changedWay.mIndex == index) {
                return changedWay.mWay;
            }
        }
        return mWays[index];
    };

    const Path& line = way.mLine;
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        if (!MeetsWellWithin(line, i)) {
            return false;
        }
        for (std::size_t other = 0; other < mWays.size(); ++other) {
            if (!MeetsWellWith(line, i, current(other).mLine)) {
                return false;
            }
        }
    }
    for (const ChangedWay& changedWay : changed) {
        const Path& changedLine = changedWay.mWay.mLine;
        for (const std::size_t point : changedWay.mNewPoints) {
            for (const std::size_t segment : {point - 1, point}) {
                if (!MeetsWellWithin(changedLine, segment)) {
                    return false;
                }
                for (std::size_t other = 0; other < mWays.size(); ++other) {
                    if (other != changedWay.mIndex &&
                        !MeetsWellWith(changedLine, segment, current(other).mLine)) {
                        return false;
                    }
                }
            }
        }
    }
    for (ChangedWay& changedWay : changed) {
        mWays[changedWay.mIndex] = std::move(changedWay.mWay);
    }
    mWays.push_back(std::move(way));
    return true;
}

void StreetNet::Hold(std::size_t way, std::size_t segment, const GridPoint& point) {
    static_cast<void>(Insert(mWays[way], segment, point));
}

void StreetNet::AddChecked(Way way) {
    CITY_GRAMMAR_ASSERT(way.mLine.size() >= 2 &&
                            way.mHalfWidthGuOfEachSegment.size() + 1 == way.mLine.size(),
                        "A new Way has a half width for each segment");
    mWays.push_back(std::move(way));
}

bool StreetNet::MeetOnlyAtSharedPoints() const noexcept {
    struct Segment {
        std::size_t mWay = 0;
        std::size_t mIndex = 0;
    };
    std::vector<Segment> segments;
    std::vector<Bounds> bounds;
    for (std::size_t way = 0; way < mWays.size(); ++way) {
        const Path& line = mWays[way].mLine;
        for (std::size_t i = 0; i + 1 < line.size(); ++i) {
            segments.push_back({.mWay = way, .mIndex = i});
            bounds.push_back(SegmentBounds(line[i], line[i + 1]));
        }
    }
    for (const auto& [a, b] : TouchingPairs(bounds)) {
        const Segment& first = segments[a];
        const Segment& second = segments[b];
        const Path& firstLine = mWays[first.mWay].mLine;
        if (first.mWay == second.mWay) {
            if (!MeetWellWithin(firstLine, first.mIndex, second.mIndex)) {
                return false;
            }
            continue;
        }
        const Path& secondLine = mWays[second.mWay].mLine;
        if (!MeetWell(firstLine[first.mIndex], firstLine[first.mIndex + 1],
                      secondLine[second.mIndex], secondLine[second.mIndex + 1])) {
            return false;
        }
    }
    return true;
}

double StreetNet::FrontM() const noexcept {
    double frontM = 0.0;
    for (const Way& way : mWays) {
        double builtM = 0.0;
        for (std::size_t i = 0; i < way.mBuiltSegments; ++i) {
            builtM += DistanceM(way.mLine[i], way.mLine[i + 1]);
        }
        frontM += builtM * static_cast<double>(way.mFrontSides);
    }
    return frontM;
}

std::vector<Street> StreetNet::Streets() const {
    std::vector<Street> streets;
    for (const Way& way : mWays) {
        std::size_t from = 0;
        for (std::size_t i = 1; i <= way.mHalfWidthGuOfEachSegment.size(); ++i) {
            if (i < way.mHalfWidthGuOfEachSegment.size() &&
                way.mHalfWidthGuOfEachSegment[i] == way.mHalfWidthGuOfEachSegment[from]) {
                continue;
            }
            streets.push_back(
                {.mCentreLine = Path(way.mLine.begin() + static_cast<std::ptrdiff_t>(from),
                                     way.mLine.begin() + static_cast<std::ptrdiff_t>(i + 1)),
                 .mHalfWidthGu = way.mHalfWidthGuOfEachSegment[from],
                 .mIsMainStreet = way.mIsMainStreet});
            from = i;
        }
    }
    return streets;
}

} // namespace CityGrammar::Detail
