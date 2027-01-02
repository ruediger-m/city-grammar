#pragma once

#include "Geometry/Grid.hpp"
#include "Growth/Directions.hpp"
#include "Layout/Layout.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

// The streets of a first Phase while Growth lays them out: the Main Streets, and the lanes that
// grow from them. Each new street is added only when its centre line meets the others at points
// that both hold, and nowhere else, decided exactly on the grid (ADR 0001), as the top comment of
// Layout/Layout.hpp requires.

namespace CityGrammar::Detail {

/// A street of a StreetNet. Its width may change from one segment to the next: such a street
/// becomes several Streets of the Layout, which meet at the points where the width changes.
struct Way {
    /// Its centre line on the grid, at least two points, none twice in a row.
    Path mLine = {};
    /// Half the width of each segment, with its pavements, in grid units, above 0: segment i runs
    /// from point i to point i + 1.
    std::vector<std::int64_t> mHalfWidthGuOfEachSegment = {};
    /// How many of its first segments are built. The rest is a road through the fields, which lanes
    /// neither start from nor join.
    std::size_t mBuiltSegments = 0;
    /// On how many sides of its built part Main Buildings stand: 1 for a street round a square, a
    /// churchyard or the town, else 2.
    std::uint32_t mFrontSides = 2;
    /// Whether it is a Main Street.
    bool mIsMainStreet = false;
    /// Whether lanes start from its built part.
    bool mGrowsLanes = false;
    /// How many lanes lie between it and a Main Street: 0 for a Main Street, 1 for a lane that
    /// starts from one.
    std::uint32_t mDepth = 0;
    /// Whether its last point is an open end, which another lane may be linked to.
    bool mOpenEnd = false;
};

/// A Way along `line`, at least two points, of the half width `halfWidthGu` all along and built all
/// along, with Main Buildings on `frontSides` sides.
[[nodiscard]] Way PlainWay(Path line, std::int64_t halfWidthGu, std::uint32_t frontSides,
                           bool isMainStreet);

/// A point where a new street meets a Way of a StreetNet: `mPoint` on segment `mSegment` of Way
/// `mWay`, which then holds it.
struct Joint {
    std::size_t mWay = 0;
    std::size_t mSegment = 0;
    GridPoint mPoint = {};
};

/// Whether the segments p-q and r-s of two different streets meet only at a point that both hold
/// as an end, or not at all. Exact. Preconditions: as for IntersectSegments.
[[nodiscard]] bool MeetWell(const GridPoint& p, const GridPoint& q, const GridPoint& r,
                            const GridPoint& s) noexcept;

/// Whether the segment from `from` to `to` meets each segment of `line` well (MeetWell): only at a
/// point that both hold as an end, or not at all. Exact. Preconditions: as for IntersectSegments.
[[nodiscard]] bool MeetsLineWell(const GridPoint& from, const GridPoint& to,
                                 const Path& line) noexcept;

/// Whether the segment from `from` to `to` meets the centre line of any of `streets` but `own`,
/// which may be null, a touch at an end included. Exact.
[[nodiscard]] bool SegmentMeetsStreets(const GridPoint& from, const GridPoint& to,
                                       std::span<const Street> streets, const Street* own) noexcept;

/// The first segment of `line` whose points are `a` and `b`, either way, by the index of its first
/// point; none when they don't follow each other on it.
[[nodiscard]] std::optional<std::size_t> SegmentBetween(const Path& line, const GridPoint& a,
                                                        const GridPoint& b);

/// The segment of `line` nearest `point`, the first of those as near, by the index of its first
/// point, and how far it lies from `point`, in metres. Precondition: `line` has 2 points at least.
[[nodiscard]] std::pair<std::size_t, double> NearestSegment(const Path& line, const PointM& point);

/// The streets of a first Phase while Growth lays them out.
class StreetNet {
public:
    /// Adds `way` when it and the Ways it meets at `joints`, which then hold their points, meet
    /// every street only at points that both hold, and no centre line meets itself but at its next
    /// point. Each joint's point is the first or the last point of `way`. Returns whether it was
    /// added; when not, the net stays as it was. Exact. Preconditions: every point lies within the
    /// grid limit, `way` has one half width for each segment, and each joint names a segment of
    /// the net on which its point lies up to rounding to the grid.
    bool TryAdd(Way way, std::span<const Joint> joints);

    /// Makes Way `way` hold `point` on its segment `segment`: a new point between the two, unless
    /// it is one of them. A segment before the end of the built part leaves the new point built.
    void Hold(std::size_t way, std::size_t segment, const GridPoint& point);

    /// Whether every two centre lines of the net meet only at points that both hold, and none meets
    /// itself but at its next point. Exact.
    [[nodiscard]] bool MeetOnlyAtSharedPoints() const noexcept;

    /// The street front of the net in metres: the length of each built part times its sides with
    /// Main Buildings.
    [[nodiscard]] double FrontM() const noexcept;

    /// The streets of the Layout: each Way in its order, one Street for each run of segments of the
    /// same width.
    [[nodiscard]] std::vector<Street> Streets() const;

    /// The Ways, in the order they were added.
    [[nodiscard]] const std::vector<Way>& Ways() const noexcept { return mWays; }

    /// Adds `way` without a check, for the Main Streets of a sketch whose centre lines are checked
    /// already. Precondition: `way` has one half width for each segment.
    void AddChecked(Way way);

    /// Lets Way `way` be built for its first `segments` segments, the rest a road through the
    /// fields. Precondition: it has so many.
    void SetBuiltSegments(std::size_t way, std::size_t segments) noexcept {
        mWays[way].mBuiltSegments = segments;
    }

    /// Marks the last point of Way `way` as no open end any more.
    void CloseEnd(std::size_t way) noexcept { mWays[way].mOpenEnd = false; }

private:
    std::vector<Way> mWays;
};

} // namespace CityGrammar::Detail
