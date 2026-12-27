#pragma once

#include "Basics/Hash.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Roofs/StraightSkeleton.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

// The straight skeleton's test outlines: the corpus of hand-made shapes, and random outlines
// drawn from a seed.
namespace SkeletonOutlines {

using CityGrammar::Detail::EdgeProfile;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::EdgeSpeed;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::kGridUnitsPerMetre;
using CityGrammar::Detail::Ring;

/// A grid point given in metres, which must lie on the grid.
inline GridPoint At(double eastM, double northM) {
    return {.mEast = CityGrammar::Detail::MetresToGu(eastM),
            .mNorth = CityGrammar::Detail::MetresToGu(northM)};
}

/// The outline moved by a whole number of grid units.
inline Ring Moved(const Ring& outline, std::int64_t eastGu, std::int64_t northGu) {
    Ring moved;
    for (const GridPoint& point : outline) {
        moved.push_back({.mEast = point.mEast + eastGu, .mNorth = point.mNorth + northGu});
    }
    return moved;
}

/// The outline turned by the integer matrix [[a, -b], [b, a]] about the origin: a turn by the
/// angle of (a, b), scaled by its length, which keeps right angles right and points on the grid.
inline Ring Turned(const Ring& outline, std::int64_t a, std::int64_t b) {
    Ring turned;
    for (const GridPoint& point : outline) {
        turned.push_back({.mEast = a * point.mEast - b * point.mNorth,
                          .mNorth = b * point.mEast + a * point.mNorth});
    }
    return turned;
}

/// The outline mirrored east to west, its order reversed so it stays counter-clockwise.
inline Ring Mirrored(const Ring& outline) {
    Ring mirrored;
    for (auto point = outline.rbegin(); point != outline.rend(); ++point) {
        mirrored.push_back({.mEast = -point->mEast, .mNorth = point->mNorth});
    }
    return mirrored;
}

/// The same outline, starting at its point `first`.
inline Ring StartingAt(const Ring& outline, std::size_t first) {
    Ring rotated;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        rotated.push_back(outline[(first + i) % outline.size()]);
    }
    return rotated;
}

/// A rectangle with edges along the grid's axes, in metres.
inline Ring Rectangle(double eastM, double northM, double widthM, double depthM) {
    return {At(eastM, northM), At(eastM + widthM, northM), At(eastM + widthM, northM + depthM),
            At(eastM, northM + depthM)};
}

/// An L: a horizontal arm 30 m long and `armM` deep, and a vertical one `stemM` wide and 20 m tall.
inline Ring LShape(double armM, double stemM) {
    return {At(0, 0), At(30, 0), At(30, armM), At(stemM, armM), At(stemM, 20), At(0, 20)};
}

/// A T: a bar from 0 to 30 m east and 20 to 30 m north, on a stem from `leftM` to `rightM` east.
inline Ring TShape(double leftM, double rightM) {
    return {At(leftM, 0), At(rightM, 0), At(rightM, 20), At(30, 20),
            At(30, 30),   At(0, 30),     At(0, 20),      At(leftM, 20)};
}

/// A U: a base 30 m wide and `baseM` deep, with two arms `armM` wide reaching 20 m north.
inline Ring UShape(double baseM, double armM) {
    return {At(0, 0),        At(30, 0),    At(30, 20), At(30 - armM, 20), At(30 - armM, baseM),
            At(armM, baseM), At(armM, 20), At(0, 20)};
}

/// A plus sign: a centre square `widthM` wide with four arms `widthM` wide reaching `reachM`
/// beyond it.
inline Ring Plus(double widthM, double reachM) {
    const double a = reachM;
    const double b = reachM + widthM;
    const double c = 2 * reachM + widthM;
    return {At(a, 0), At(b, 0), At(b, a), At(c, a), At(c, b), At(b, b),
            At(b, c), At(a, c), At(a, b), At(0, b), At(0, a), At(a, a)};
}

/// An H: two posts `postM` wide and 30 m tall, 30 m apart from their west to their east side,
/// joined in the middle by a bar `barM` tall.
inline Ring HShape(double postM, double barM) {
    const double low = 15 - barM / 2;
    const double high = 15 + barM / 2;
    return {
        At(0, 0),      At(postM, 0), At(postM, low),     At(30 - postM, low),  At(30 - postM, 0),
        At(30, 0),     At(30, 30),   At(30 - postM, 30), At(30 - postM, high), At(postM, high),
        At(postM, 30), At(0, 30)};
}

/// The octagon whose sides along the axes are 4 m long and whose others cut the corners of a
/// 10 m square.
inline Ring Octagon() {
    return {At(3, 0), At(7, 0), At(10, 3), At(10, 7), At(7, 10), At(3, 10), At(0, 7), At(0, 3)};
}

/// A rectangle 20 m wide and 10 m deep, notched 2 m deep in the middle of its south and north
/// sides, whose notches' reflex corners meet head-on in its centre.
inline Ring Notched() {
    return {At(0, 0),   At(8, 0),   At(10, 2), At(12, 0), At(20, 0),
            At(20, 10), At(12, 10), At(10, 8), At(8, 10), At(0, 10)};
}

/// The corpus's right-angled shapes, with edges along the grid's axes.
inline std::vector<Ring> RightAngledCorpus() {
    return {Rectangle(0, 0, 20, 8), Rectangle(0, 0, 10, 10),
            Rectangle(0, 0, 8, 20), LShape(10, 10),
            LShape(8, 12),          LShape(12, 6),
            TShape(10, 20),         TShape(12, 18),
            TShape(8, 22),          UShape(10, 10),
            UShape(6, 8),           UShape(12, 7),
            Plus(10, 10),           Plus(6, 8),
            HShape(8, 8),           HShape(6, 10)};
}

/// The corpus's other shapes: convex polygons, triangles at sharp forks, irregular quadrilaterals
/// along a curving street, and reflex corners that meet head-on.
inline std::vector<Ring> OtherCorpus() {
    return {
        // Convex polygons.
        {At(0, 0), At(20, 0), At(26, 9), At(12, 18), At(-3, 10)},
        {At(0, 0), At(14, -2), At(25, 4), At(27, 15), At(15, 22), At(2, 17)},
        Octagon(),
        {At(0, 0), At(5, 0), At(9, 3), At(4, 3)},
        // Triangles at sharp forks.
        {At(0, 0), At(40, 0), At(0, 30)},
        {At(0, 0), At(100, 0), At(100, 6)},
        {At(0, 0), At(60, 4), At(1, 9)},
        // Irregular quadrilaterals along a curve.
        {At(0, 0), At(20, -3), At(22, 9), At(2, 10)},
        {At(0, 0), At(12, 1.5), At(11, 13), At(-1, 11)},
        {At(0, 0), At(9, -0.5), At(10.5, 14), At(0.5, 12.5)},
        // Reflex corners that meet head-on.
        Notched(),
    };
}

/// The corpus's nearly parallel neighbouring edges: a rectangle 20 m wide and 10 m deep whose
/// south side bends in the middle, inwards or outwards, by about 10 degrees, 1 degree and the
/// least the grid allows; forks whose edges are nearly antiparallel, at the least angle the grid
/// allows; and a spike two grid units wide on a rectangle.
inline std::vector<Ring> NearParallelCorpus() {
    std::vector<Ring> corpus;
    for (const std::int64_t riseGu : {1806, 179, 1, -1, -179, -1806}) {
        corpus.push_back({At(0, 0),
                          {.mEast = 10 * kGridUnitsPerMetre, .mNorth = riseGu},
                          At(20, 0),
                          At(20, 10),
                          At(0, 10)});
    }
    corpus.push_back({At(0, 0), At(100, 0), {.mEast = 100 * kGridUnitsPerMetre, .mNorth = 1}});
    corpus.push_back({At(0, 0),
                      {.mEast = 40 * kGridUnitsPerMetre, .mNorth = -1},
                      {.mEast = 40 * kGridUnitsPerMetre, .mNorth = 1}});
    corpus.push_back({At(0, 0),
                      At(20, 0),
                      At(20, 10),
                      {.mEast = 10 * kGridUnitsPerMetre + 1, .mNorth = 10 * kGridUnitsPerMetre},
                      At(10, 30),
                      {.mEast = 10 * kGridUnitsPerMetre - 1, .mNorth = 10 * kGridUnitsPerMetre},
                      At(0, 10)});
    return corpus;
}

/// The whole corpus.
inline std::vector<Ring> Corpus() {
    std::vector<Ring> corpus = RightAngledCorpus();
    for (const std::vector<Ring>& more : {OtherCorpus(), NearParallelCorpus()}) {
        corpus.insert(corpus.end(), more.begin(), more.end());
    }
    return corpus;
}

/// An outline with a speed for each of its edges, where edge i runs from point i to point i + 1.
struct OutlineWithSpeeds {
    Ring mOutline;
    std::vector<EdgeSpeed> mSpeeds;
};

/// The outline with the edges listed Vertical and the others Pitched.
inline OutlineWithSpeeds WithVertical(Ring outline, std::initializer_list<std::size_t> vertical) {
    std::vector<EdgeSpeed> speeds(outline.size(), EdgeSpeed::Pitched);
    for (const std::size_t edge : vertical) {
        speeds[edge] = EdgeSpeed::Vertical;
    }
    return {.mOutline = std::move(outline), .mSpeeds = std::move(speeds)};
}

/// Mirrored with its speeds: its edge i is the outline's edge count - 2 - i, reversed.
inline OutlineWithSpeeds Mirrored(const OutlineWithSpeeds& shape) {
    const std::size_t count = shape.mSpeeds.size();
    std::vector<EdgeSpeed> speeds;
    for (std::size_t edge = 0; edge < count; ++edge) {
        speeds.push_back(shape.mSpeeds[(2 * count - 2 - edge) % count]);
    }
    return {.mOutline = Mirrored(shape.mOutline), .mSpeeds = std::move(speeds)};
}

/// StartingAt with its speeds: its edge i is the outline's edge first + i.
inline OutlineWithSpeeds StartingAt(const OutlineWithSpeeds& shape, std::size_t first) {
    const std::size_t count = shape.mSpeeds.size();
    std::vector<EdgeSpeed> speeds;
    for (std::size_t edge = 0; edge < count; ++edge) {
        speeds.push_back(shape.mSpeeds[(first + edge) % count]);
    }
    return {.mOutline = StartingAt(shape.mOutline, first), .mSpeeds = std::move(speeds)};
}

/// Turned with its speeds, which keep their edges.
inline OutlineWithSpeeds Turned(const OutlineWithSpeeds& shape, std::int64_t a, std::int64_t b) {
    return {.mOutline = Turned(shape.mOutline, a, b), .mSpeeds = shape.mSpeeds};
}

/// A main part 14 m wide and 10 m deep with an arm 6 m square on its north side, flush with its
/// east side.
inline Ring ArmOnAMainPart() {
    return {At(0, 0), At(14, 0), At(14, 16), At(8, 16), At(8, 10), At(0, 10)};
}

/// The corpus's right-angled outlines with Vertical edges: gables on
/// rectangles and on L, T and U shapes, shared walls on both sides, and Vertical edges next to
/// Pitched ones.
inline std::vector<OutlineWithSpeeds> RightAngledVerticalCorpus() {
    return {
        // Gables on rectangles. A terrace between shared walls, with its eaves to the street, is
        // the same roof.
        WithVertical(Rectangle(0, 0, 20, 8), {1, 3}),
        WithVertical(Rectangle(0, 0, 8, 20), {0, 2}),
        WithVertical(Rectangle(0, 0, 10, 10), {1, 3}),
        WithVertical(Rectangle(0, 0, 8, 12), {1, 3}),
        // A row with its gables to the street and Pitched shared walls, so a valley between houses.
        WithVertical(Rectangle(0, 0, 8, 12), {0, 2}),
        // A gable at one end and a hip at the other.
        WithVertical(Rectangle(0, 0, 20, 8), {1}),
        // A roof that leans on a wall, and one between three walls.
        WithVertical(Rectangle(0, 0, 20, 8), {2}),
        WithVertical(Rectangle(0, 0, 20, 8), {1, 2, 3}),
        // Two Vertical edges at a corner, as a corner house's shared walls.
        WithVertical(Rectangle(0, 0, 10, 10), {0, 1}),
        WithVertical(Rectangle(0, 0, 20, 8), {1, 2}),
        // Gables at the ends of an L's arms.
        WithVertical(LShape(10, 10), {1, 4}),
        WithVertical(LShape(8, 12), {1, 4}),
        WithVertical(LShape(12, 6), {1, 4}),
        // Gables at the end of a T's stem and both ends of its bar.
        WithVertical(TShape(10, 20), {0, 3, 5}),
        WithVertical(TShape(12, 18), {0, 3, 5}),
        WithVertical(TShape(8, 22), {0, 3, 5}),
        // Gables at the ends of a U's arms.
        WithVertical(UShape(10, 10), {2, 6}),
        WithVertical(UShape(6, 8), {2, 6}),
        WithVertical(UShape(12, 7), {2, 6}),
        // Shared walls on both sides of an L, a T and a U.
        WithVertical(LShape(10, 10), {1, 5}),
        WithVertical(TShape(10, 20), {3, 5}),
        WithVertical(UShape(10, 10), {1, 7}),
        // A Vertical edge at a reflex corner, next to a Pitched one.
        WithVertical(LShape(10, 10), {2}),
        WithVertical(LShape(8, 12), {3}),
        // Vertical edges on both sides of a reflex corner: an arm's hip reaches the wall that goes
        // on along its line, and the roof goes on past the wall's top.
        WithVertical(LShape(10, 22), {2, 3}),
        WithVertical(LShape(10, 26), {2, 3}),
        // The same, where the arm's roof ends just as its hip reaches the reflex corner.
        WithVertical(ArmOnAMainPart(), {3, 4}),
    };
}

/// The corpus's other outlines with Vertical edges: shared walls along a curving street, gables on
/// irregular quadrilaterals, and a gable on a triangle at a sharp fork.
inline std::vector<OutlineWithSpeeds> OtherVerticalCorpus() {
    return {
        WithVertical({At(0, 0), At(20, -3), At(22, 9), At(2, 10)}, {1, 3}),
        WithVertical({At(0, 0), At(12, 1.5), At(11, 13), At(-1, 11)}, {1, 3}),
        WithVertical({At(0, 0), At(9, -0.5), At(10.5, 14), At(0.5, 12.5)}, {0, 2}),
        WithVertical({At(0, 0), At(40, 0), At(0, 30)}, {2}),
        WithVertical({At(0, 0), At(20, 0), At(26, 9), At(12, 18), At(-3, 10)}, {1, 3}),
    };
}

/// The whole corpus with Vertical edges.
inline std::vector<OutlineWithSpeeds> VerticalCorpus() {
    std::vector<OutlineWithSpeeds> corpus = RightAngledVerticalCorpus();
    const std::vector<OutlineWithSpeeds> other = OtherVerticalCorpus();
    corpus.insert(corpus.end(), other.begin(), other.end());
    return corpus;
}

/// The kinds of random outline, each drawn from a seed.
enum class Family : std::uint8_t {
    /// Points anywhere within 40 m, joined in order of their angle about the centre.
    Star,
    /// The same on a grid of whole metres within 12 m, so edges often share directions and events
    /// often coincide.
    CoarseStar,
    /// Shapes of grid cells, with edges along the axes, from columns and rows of a few widths, so
    /// many events coincide exactly.
    Cells,
    /// Cell shapes turned exactly by a Pythagorean angle, so right angles stay right but events
    /// that coincided come a rounding error apart.
    TurnedCells,
    /// Cell shapes turned by any angle and rounded to the grid, as a building on a turned Lot
    /// is: near right angles, nearly parallel sides and nearly coinciding events.
    RoundedCells,
    /// Stars with points put near the middle of their edges, so neighbouring edges are nearly
    /// parallel, bending either way.
    NearParallel,
};

inline constexpr std::array<Family, 6> kFamilies{Family::Star,         Family::CoarseStar,
                                                 Family::Cells,        Family::TurnedCells,
                                                 Family::RoundedCells, Family::NearParallel};

inline std::string_view NameOf(Family family) {
    switch (family) {
    case Family::Star:
        return "Star";
    case Family::CoarseStar:
        return "CoarseStar";
    case Family::Cells:
        return "Cells";
    case Family::TurnedCells:
        return "TurnedCells";
    case Family::RoundedCells:
        return "RoundedCells";
    case Family::NearParallel:
        return "NearParallel";
    }
    return "?";
}

/// Values drawn in turn from the library's hash of a seed, so every standard library draws the
/// same.
class Draws {
public:
    explicit Draws(std::uint64_t seed) : mSeed(seed) {}

    std::uint64_t Next() {
        return CityGrammar::Detail::MixBits(CityGrammar::Detail::MixBits(mSeed) ^
                                            (++mIndex * CityGrammar::Detail::kGoldenGamma));
    }

    /// A value within [low, high].
    std::int64_t Within(std::int64_t low, std::int64_t high) {
        const auto range = static_cast<std::uint64_t>(high - low) + 1;
        return low + static_cast<std::int64_t>(Next() % range);
    }

private:
    std::uint64_t mSeed;
    std::uint64_t mIndex = 0;
};

/// Whether an outline is one the skeleton takes: 3 to 12 points, no point
/// repeated, counter-clockwise, and simple, with neighbouring edges that may continue along one
/// line but not double back.
inline bool IsUsableOutline(const Ring& outline) {
    using CityGrammar::Detail::IntersectSegments;
    using CityGrammar::Detail::SegmentContact;
    const std::size_t count = outline.size();
    if (count < 3 || count > 12) {
        return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
        if (!CityGrammar::Detail::IsWithinGridLimit(outline[i]) ||
            outline[i] == outline[(i + 1) % count]) {
            return false;
        }
    }
    if (CityGrammar::Detail::TwiceSignedArea(outline).Sign() <= 0) {
        return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
        for (std::size_t j = i + 1; j < count; ++j) {
            const bool neighbours = j == i + 1 || (i == 0 && j == count - 1);
            const SegmentContact contact = IntersectSegments(outline[i], outline[(i + 1) % count],
                                                             outline[j], outline[(j + 1) % count])
                                               .mContact;
            if (neighbours ? contact == SegmentContact::Overlapping
                           : contact != SegmentContact::None) {
                return false;
            }
        }
    }
    return true;
}

namespace Internal {

// Which half-turn a direction lies in, for sorting by angle exactly: 0 for angles in [0, 180)
// degrees, 1 for [180, 360).
inline int HalfOf(const GridPoint& point) {
    return point.mNorth > 0 || (point.mNorth == 0 && point.mEast > 0) ? 0 : 1;
}

// Points about the origin, joined in order of their angle, exactly. Points at the same angle
// keep only the first.
inline Ring StarOf(std::vector<GridPoint> points) {
    std::erase_if(points, [](const GridPoint& point) { return point == GridPoint{}; });
    const auto before = [](const GridPoint& a, const GridPoint& b) {
        if (HalfOf(a) != HalfOf(b)) {
            return HalfOf(a) < HalfOf(b);
        }
        return CityGrammar::Detail::Orientation(GridPoint{}, a, b) > 0;
    };
    std::stable_sort(points.begin(), points.end(), before);
    Ring star;
    for (const GridPoint& point : points) {
        if (star.empty() || before(star.back(), point)) {
            star.push_back(point);
        }
    }
    return star;
}

inline Ring Star(Draws& draws, std::int64_t reachGu, std::int64_t stepGu) {
    const auto count = static_cast<std::size_t>(draws.Within(3, 12));
    std::vector<GridPoint> points;
    for (std::size_t i = 0; i < count; ++i) {
        points.push_back({.mEast = draws.Within(-reachGu, reachGu) * stepGu,
                          .mNorth = draws.Within(-reachGu, reachGu) * stepGu});
    }
    return StarOf(std::move(points));
}

// A shape of cells in a grid of 4 by 4, grown from one cell, with the widths of its columns and
// the heights of its rows drawn from a few values. Nothing when it has a hole, touches itself at
// a corner or needs more than 12 points.
inline std::optional<Ring> Cells(Draws& draws) {
    constexpr int kSide = 4;
    constexpr std::array<double, 6> kSizesM{4, 6, 6, 8, 8, 10};
    std::array<double, kSide + 1> eastsM{};
    std::array<double, kSide + 1> northsM{};
    for (std::size_t i = 0; i < eastsM.size() - 1; ++i) {
        eastsM[i + 1] = eastsM[i] + kSizesM[static_cast<std::size_t>(draws.Within(0, 5))];
        northsM[i + 1] = northsM[i] + kSizesM[static_cast<std::size_t>(draws.Within(0, 5))];
    }
    // Padded by one empty cell on every side.
    std::array<std::array<bool, kSide + 2>, kSide + 2> filled{};
    const auto cell = [&filled](int column, int row) -> bool& {
        return filled[static_cast<std::size_t>(column + 1)][static_cast<std::size_t>(row + 1)];
    };
    // Drawn one after the other: compilers evaluate the arguments of one call in different orders.
    const auto firstColumn = static_cast<int>(draws.Within(0, kSide - 1));
    const auto firstRow = static_cast<int>(draws.Within(0, kSide - 1));
    cell(firstColumn, firstRow) = true;
    const auto grow = draws.Within(0, 7);
    for (std::int64_t added = 0, tries = 0; added < grow && tries < 64; ++tries) {
        const auto column = static_cast<int>(draws.Within(0, kSide - 1));
        const auto row = static_cast<int>(draws.Within(0, kSide - 1));
        if (cell(column, row)) {
            continue;
        }
        if (cell(column - 1, row) || cell(column + 1, row) || cell(column, row - 1) ||
            cell(column, row + 1)) {
            cell(column, row) = true;
            ++added;
        }
    }
    // A hole is an empty cell that the outside can't reach.
    std::array<std::array<bool, kSide + 2>, kSide + 2> outside{};
    std::vector<std::pair<int, int>> pending{{-1, -1}};
    outside[0][0] = true;
    while (!pending.empty()) {
        const auto [column, row] = pending.back();
        pending.pop_back();
        for (const auto& [dc, dr] :
             {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
            const int c = column + dc;
            const int r = row + dr;
            if (c < -1 || r < -1 || c > kSide || r > kSide || cell(c, r)) {
                continue;
            }
            bool& seen = outside[static_cast<std::size_t>(c + 1)][static_cast<std::size_t>(r + 1)];
            if (!seen) {
                seen = true;
                pending.emplace_back(c, r);
            }
        }
    }
    for (int c = 0; c < kSide; ++c) {
        for (int r = 0; r < kSide; ++r) {
            if (!cell(c, r) &&
                !outside[static_cast<std::size_t>(c + 1)][static_cast<std::size_t>(r + 1)]) {
                return std::nullopt;
            }
        }
    }
    // The boundary's edges, counter-clockwise around each cell, where no cell is on the other
    // side: from each corner, at most one.
    constexpr int kCorners = kSide + 1;
    constexpr std::size_t kCornerCount = std::size_t{kCorners} * std::size_t{kCorners};
    std::array<int, kCornerCount> next{};
    next.fill(-1);
    int edges = 0;
    int start = -1;
    const auto add = [&](int fromC, int fromR, int toC, int toR) {
        int& slot = next[static_cast<std::size_t>(fromC * kCorners + fromR)];
        if (slot != -1) {
            edges = -1000;
        }
        slot = toC * kCorners + toR;
        start = fromC * kCorners + fromR;
        ++edges;
    };
    for (int c = 0; c < kSide; ++c) {
        for (int r = 0; r < kSide; ++r) {
            if (!cell(c, r)) {
                continue;
            }
            if (!cell(c, r - 1)) {
                add(c, r, c + 1, r);
            }
            if (!cell(c + 1, r)) {
                add(c + 1, r, c + 1, r + 1);
            }
            if (!cell(c, r + 1)) {
                add(c + 1, r + 1, c, r + 1);
            }
            if (!cell(c - 1, r)) {
                add(c, r + 1, c, r);
            }
        }
    }
    if (edges < 4) {
        return std::nullopt;
    }
    std::vector<int> corners{start};
    for (int at = next[static_cast<std::size_t>(start)]; at != start;
         at = next[static_cast<std::size_t>(at)]) {
        corners.push_back(at);
    }
    if (static_cast<int>(corners.size()) != edges) {
        return std::nullopt;
    }
    Ring ring;
    const std::size_t count = corners.size();
    for (std::size_t i = 0; i < count; ++i) {
        const int before = corners[(i + count - 1) % count];
        const int at = corners[i];
        const int after = corners[(i + 1) % count];
        const bool straight =
            (before / kCorners == at / kCorners && at / kCorners == after / kCorners) ||
            (before % kCorners == at % kCorners && at % kCorners == after % kCorners);
        if (!straight) {
            ring.push_back(At(eastsM[static_cast<std::size_t>(at / kCorners)],
                              northsM[static_cast<std::size_t>(at % kCorners)]));
        }
    }
    if (ring.size() > 12) {
        return std::nullopt;
    }
    return StartingAt(ring, static_cast<std::size_t>(
                                draws.Within(0, static_cast<std::int64_t>(ring.size()) - 1)));
}

} // namespace Internal

/// The random outline of a family and a seed, or nothing when the draw isn't one the skeleton
/// takes.
inline std::optional<Ring> RandomOutline(Family family, std::uint64_t seed) {
    Draws draws(seed * 8 + static_cast<std::uint64_t>(family));
    std::optional<Ring> outline;
    switch (family) {
    case Family::Star:
        outline = Internal::Star(draws, 40 * kGridUnitsPerMetre, 1);
        break;
    case Family::CoarseStar:
        outline = Internal::Star(draws, 12, kGridUnitsPerMetre);
        break;
    case Family::Cells:
        outline = Internal::Cells(draws);
        break;
    case Family::TurnedCells: {
        constexpr std::array<std::pair<std::int64_t, std::int64_t>, 6> kTurns{
            {{4, 3}, {3, 4}, {12, 5}, {5, 12}, {-15, 8}, {7, -24}}};
        outline = Internal::Cells(draws);
        if (outline) {
            const auto& [a, b] = kTurns[static_cast<std::size_t>(draws.Within(0, 5))];
            outline = Turned(*outline, a, b);
        }
        break;
    }
    case Family::RoundedCells: {
        outline = Internal::Cells(draws);
        if (outline) {
            const auto a = static_cast<double>(draws.Within(-1000, 1000));
            const auto b = static_cast<double>(draws.Within(-1000, 1000));
            const double length = std::sqrt(a * a + b * b);
            if (length == 0.0) {
                return std::nullopt;
            }
            Ring turned;
            for (const GridPoint& point : *outline) {
                const auto east = static_cast<double>(point.mEast);
                const auto north = static_cast<double>(point.mNorth);
                turned.push_back({.mEast = static_cast<std::int64_t>(
                                      std::llround((a * east - b * north) / length)),
                                  .mNorth = static_cast<std::int64_t>(
                                      std::llround((b * east + a * north) / length))});
            }
            outline = std::move(turned);
        }
        break;
    }
    case Family::NearParallel: {
        const Ring star = Internal::Star(draws, 30 * kGridUnitsPerMetre, 1);
        Ring bent;
        for (std::size_t i = 0; i < star.size(); ++i) {
            const GridPoint& from = star[i];
            const GridPoint& to = star[(i + 1) % star.size()];
            bent.push_back(from);
            if (bent.size() + (star.size() - i) <= 12 && draws.Within(0, 1) == 0) {
                bent.push_back({.mEast = (from.mEast + to.mEast) / 2 + draws.Within(-16, 16),
                                .mNorth = (from.mNorth + to.mNorth) / 2 + draws.Within(-16, 16)});
            }
        }
        outline = std::move(bent);
        break;
    }
    }
    if (!outline || !IsUsableOutline(*outline)) {
        return std::nullopt;
    }
    return outline;
}

namespace Internal {

// Gives each edge along one line with the edge before it that edge's value, as the skeleton asks.
// Two rounds carry a value along every run of edges on one line, even one that wraps past the
// first edge. Usable outlines never double back, so a zero cross product means one line.
template <typename Value>
void CarryAlongLines(const Ring& outline, std::vector<Value>& values) {
    const std::size_t count = outline.size();
    for (int round = 0; round < 2; ++round) {
        for (std::size_t edge = 0; edge < count; ++edge) {
            const std::size_t before = (edge + count - 1) % count;
            const GridPoint& from = outline[before];
            const GridPoint& corner = outline[edge];
            const GridPoint& to = outline[(edge + 1) % count];
            const std::int64_t cross = ((corner.mEast - from.mEast) * (to.mNorth - corner.mNorth)) -
                                       ((corner.mNorth - from.mNorth) * (to.mEast - corner.mEast));
            if (cross == 0) {
                values[edge] = values[before];
            }
        }
    }
}

} // namespace Internal

/// Random sides for the edges of a family's outline of a seed, for the profiled roofs: each edge a
/// shared wall one time in three, and of the others, one in two at the street. Edges along one line
/// take the side of the edge before them. Where that leaves every edge a shared wall, every edge is
/// at the street. They are drawn apart from the outline and the speeds.
inline std::vector<EdgeSide> RandomSides(Family family, std::uint64_t seed, const Ring& outline) {
    Draws draws(~(seed * 8 + static_cast<std::uint64_t>(family)) ^ 0x5151U);
    std::vector<EdgeSide> sides;
    for (std::size_t edge = 0; edge < outline.size(); ++edge) {
        switch (draws.Within(0, 5)) {
        case 0:
        case 1:
            sides.push_back(EdgeSide::SharedWall);
            break;
        case 2:
        case 3:
            sides.push_back(EdgeSide::Street);
            break;
        default:
            sides.push_back(EdgeSide::Other);
            break;
        }
    }
    Internal::CarryAlongLines(outline, sides);
    if (std::all_of(sides.begin(), sides.end(),
                    [](EdgeSide side) { return side == EdgeSide::SharedWall; })) {
        sides.assign(outline.size(), EdgeSide::Street);
    }
    return sides;
}

/// Random profiles for the edges of a family's outline of a seed: each edge a wall one time in
/// four, and otherwise a face with an upright part half the time, of up to 1.5 m, a slope from 0.1
/// to 3, and half the time a change of slope up to 4 m above the upright part, to another slope
/// from 0.1 to 3. Edges along one line take the profile of the edge before them. Where that leaves
/// every edge a wall, none is.
inline std::vector<EdgeProfile> RandomProfiles(Family family, std::uint64_t seed,
                                               const Ring& outline) {
    Draws draws(~(seed * 8 + static_cast<std::uint64_t>(family)) ^ 0xA7A7U);
    // Values drawn one after the other: compilers evaluate the arguments of one call in different
    // orders.
    const auto slope = [&draws] {
        return static_cast<double>(draws.Within(1, 30)) / 10.0;
    };
    std::vector<EdgeProfile> profiles;
    for (std::size_t edge = 0; edge < outline.size(); ++edge) {
        EdgeProfile profile = CityGrammar::Detail::kWallFace;
        profile.mWall = draws.Within(0, 3) == 0;
        if (draws.Within(0, 1) == 0) {
            profile.mUprightM = static_cast<double>(draws.Within(1, 15)) / 10.0;
        }
        profile.mSlope = slope();
        if (draws.Within(0, 1) == 0) {
            const double aboveM = static_cast<double>(draws.Within(1, 40)) / 10.0;
            profile.mChange = CityGrammar::Detail::SlopeChange{
                .mHeightM = profile.mUprightM + aboveM, .mSlope = slope()};
        }
        profiles.push_back(profile);
    }
    Internal::CarryAlongLines(outline, profiles);
    if (std::all_of(profiles.begin(), profiles.end(),
                    [](const EdgeProfile& profile) { return profile.mWall; })) {
        for (EdgeProfile& profile : profiles) {
            profile.mWall = false;
        }
    }
    return profiles;
}

/// Random speeds for the edges of a family's outline of a seed: each edge Vertical one time in
/// three, except that an edge along one line with the edge before it takes that edge's speed, as
/// the skeleton asks. Where that leaves no edge Pitched, every edge is. They are drawn apart from
/// the outline, which stays the same.
inline std::vector<EdgeSpeed> RandomSpeeds(Family family, std::uint64_t seed, const Ring& outline) {
    Draws draws(~(seed * 8 + static_cast<std::uint64_t>(family)));
    const std::size_t count = outline.size();
    std::vector<EdgeSpeed> speeds;
    for (std::size_t edge = 0; edge < count; ++edge) {
        speeds.push_back(draws.Within(0, 2) == 0 ? EdgeSpeed::Vertical : EdgeSpeed::Pitched);
    }
    Internal::CarryAlongLines(outline, speeds);
    if (std::none_of(speeds.begin(), speeds.end(),
                     [](EdgeSpeed speed) { return speed == EdgeSpeed::Pitched; })) {
        speeds.assign(count, EdgeSpeed::Pitched);
    }
    return speeds;
}

} // namespace SkeletonOutlines
