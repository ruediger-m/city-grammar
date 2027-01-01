#pragma once

#include "Basics/Hash.hpp"
#include "Geometry/Grid.hpp"
#include "Growth/Directions.hpp"
#include "Layout/Layout.hpp"

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// What the street techniques that fill one convex piece of land share: `grids_between_main_streets`
// (Growth/GridStreets.hpp) and `cut_in_two` (Growth/CutInTwo.hpp). Each sketches its streets and
// Blocks in metres, with directions as vectors of doubles, and rounds them to the grid at the end
// (ADR 0009): every point where two new streets meet is worked out once, from the two lines alone,
// so both streets get the same grid point. Every random value comes from
// Hash(seed, StreamId::PieceStreets, Phase, piece, PieceRoll, ...) (ADR 0001).

namespace CityGrammar::Detail {

/// The questions that the street techniques of a piece ask Hash, each after the Phase and the
/// number of the piece. New ones go at the end.
enum class PieceRoll : std::uint32_t {
    /// How far a row street of a grid lies off its place, by its number.
    RowAt = 0,
    /// Whether a row street of a grid is wide, by its number.
    RowWide = 1,
    /// How far a cross street of a grid lies off its place, by its number.
    CrossAt = 2,
    /// Whether a cross street of a grid is wide, by its number.
    CrossWide = 3,
    /// Whether a cross street of a grid is left out in a row, by the number of the row (the planned
    /// row street it ends at) and its own.
    LeaveOut = 4,
    /// Whether the cross streets of a row of a grid are shifted, by the number of the row.
    RowShifted = 5,
    /// How far a cross street of a grid is shifted in a row, by the number of the row and its own.
    ShiftBy = 6,
    /// Which side of a cut in two gets one Block more, by the part.
    CutOdd = 7,
    /// How far a cut in two lies off its place, by the part.
    CutAt = 8,
    /// To which side the green axis leans, by the part.
    CutSide = 9,
    /// How far a cut in two leans, by the part.
    CutLean = 10,
    /// How far a cross street of `plain_rows` lies off its place, by the number of the row (the
    /// planned row street it ends at) and its own.
    PlainCrossAt = 11,
};

/// The smallest a Block beside a new street may be, in square metres, how deep between its
/// streets, and how deep on average, in metres. A street that would leave less is left out.
inline constexpr double kLeastBlockSquareM = 2600.0;
inline constexpr double kLeastBlockDepthM = 38.0;
inline constexpr double kLeastBlockMeanDepthM = 34.0;

/// How near a new street has to come to where an older one arrives to go on from it, as a share
/// of the Block, for a grid and for a cut in two.
inline constexpr double kGridGoesOnShare = 0.36;
inline constexpr double kCutGoesOnShare = 0.34;

/// The largest dot product of the direction of an older street with the normal of a new street
/// for the new one to go on from it: the older one runs at less than about 25 degrees to it.
inline constexpr double kGoesOnDot = 0.42;

/// An older street that ends at the edge of a piece.
struct OlderStreetEnd {
    /// Where it ends, on an edge of the piece.
    GridPoint mPoint = {};
    /// The direction in which it arrives there.
    Direction mArriving = {};
    /// Its width with the pavements, in metres.
    double mWidthM = 0.0;
};

/// A convex piece of land to fill with streets.
struct StreetPiece {
    /// Its ring: at least three grid points, counter-clockwise, convex, no three on a line.
    Ring mRing = {};
    /// For each edge, from point i to point i + 1 of the ring and the last one back to point 0,
    /// half the width of the street whose centre line it is, in grid units, above 0; std::nullopt
    /// where no street runs.
    std::vector<std::optional<std::int64_t>> mHalfWidthGuOfEachEdge = {};
    /// The older streets that end at its edges.
    std::vector<OlderStreetEnd> mOlderStreets = {};
};

/// Where Hash takes the random values of a piece from.
struct PieceKey {
    std::uint64_t mSeed = 0;
    /// The index of the Phase.
    std::size_t mPhase = 0;
    /// The number of the piece in its Phase.
    std::size_t mPiece = 0;
};

/// A point on an edge of a piece where a new street ends, which the older street there, if there
/// is one, has to hold.
struct EdgePoint {
    /// The edge, numbered as for StreetPiece::mHalfWidthGuOfEachEdge.
    std::size_t mEdge = 0;
    GridPoint mPoint = {};

    friend bool operator==(const EdgePoint&, const EdgePoint&) = default;
};

/// How far beyond an edge without a street a new street runs past half its width, in metres.
inline constexpr double kBeyondEdgeM = 1.0;

/// Sorts `points` on the edges of `ring` by edge, then by their distance from the first point of
/// their edge, then east and north, and drops the repeated ones, as PieceStreets::mEdgePoints has
/// them. Precondition: each edge indexes `ring`.
void SortEdgePoints(const Ring& ring, std::vector<EdgePoint>& points);

/// How a row of a grid was laid out, for the tests of its shares.
struct GridRow {
    /// For each cross street the row was given, from the one with the least distance along the
    /// long side: whether it was left out by chance.
    std::vector<bool> mLeftOut = {};
    /// Whether its cross streets were shifted.
    bool mShifted = false;
};

/// How a row of `plain_rows` was laid out, for the tests of its depths.
struct PlainRow {
    /// Its land as sketched, a convex ring in metres, counter-clockwise.
    std::vector<PointM> mLandM = {};
    /// Its middle direction, along which its length is measured.
    Direction mAlong = {};
    /// Whether it lies beside the field, with houses towards its street only.
    bool mIsField = false;
};

/// What a street technique laid out in a piece.
struct PieceStreets {
    /// The new streets, none of them a Main Street. Each runs from centre line to centre line, or
    /// to an edge without a street and, unless an older street ends there, on out of the piece
    /// (PieceSketch::AddStreet), and holds every point where another new one meets it.
    std::vector<Street> mStreets = {};
    /// The points on the edges where a new street ends, by edge and then along it.
    std::vector<EdgePoint> mEdgePoints = {};
    /// For `cut_in_two`, the index in mStreets of the green axis, if there is one.
    std::optional<std::size_t> mGreenAxis = std::nullopt;
    /// For `grids_between_main_streets`, how each row was laid out, from the one with the least
    /// distance across the long side.
    std::vector<GridRow> mRows = {};
    /// For `plain_rows`, how each row was laid out, from the first edge along the rows.
    std::vector<PlainRow> mPlainRows = {};
    /// The land of the Blocks as sketched, each a convex ring in metres, counter-clockwise.
    std::vector<std::vector<PointM>> mBlocksM = {};
};

/// A line through `mThrough` along `mAlong`.
struct SketchLine {
    PointM mThrough = {};
    Direction mAlong = {};
};

/// Who owns an edge of a SketchRegion: an edge of the piece or a new street.
struct EdgeOwner {
    bool mIsPieceEdge = true;
    std::size_t mIndex = 0;
};

/// A convex region of a piece while a technique lays it out: its points counter-clockwise, and for
/// each edge, from point i to point i + 1, who owns it.
struct SketchRegion {
    std::vector<PointM> mPoints = {};
    std::vector<EdgeOwner> mOwners = {};
};

/// The new streets of a piece while a technique sketches them, and where they end.
class PieceSketch {
public:
    /// A sketch of `piece`, whose edges own the regions of PieceRegion.
    explicit PieceSketch(const StreetPiece& piece);

    /// The whole piece as a region, every edge owned by the edge of the piece.
    [[nodiscard]] SketchRegion PieceRegion() const;

    /// The land of the piece: its region without half the width of each edge's street.
    [[nodiscard]] SketchRegion PieceLand() const;

    /// Adds the street along `line`, `widthM` wide, from where it enters `region` to where it
    /// leaves it, and makes the streets it ends on hold those points. An end within 1 m of where
    /// an older street of the piece arrives becomes that point. At an edge whose street is so much
    /// narrower that the flat end would leave a wedge of land beside it, the street turns to meet
    /// the edge square for its last `widthM` / 2 metres. At an edge without a street, it
    /// holds the point on the edge and turns there to run straight out of the piece, until its
    /// flat end lies 1 m outside it, so that the Blocks on its two sides don't join round its end;
    /// but where it ends on an older street's point, it stops there, so as not to cover that one.
    /// Returns its index, or none when the line doesn't cross the region.
    std::optional<std::size_t> AddStreet(const SketchRegion& region, const SketchLine& line,
                                         double widthM);

    /// The line of street `street`.
    [[nodiscard]] const SketchLine& LineOf(std::size_t street) const noexcept {
        return mStreets[street].mLine;
    }

    /// The streets rounded to the grid, and the points where they end on the edges of the piece.
    [[nodiscard]] PieceStreets Finish() const;

private:
    struct SketchPoint {
        PointM mAt = {};
        std::optional<GridPoint> mExact = std::nullopt;
        // For an end on an edge without a street, where the street runs on to outside the piece.
        std::optional<PointM> mOut = std::nullopt;
    };
    struct SketchStreet {
        SketchLine mLine = {};
        double mWidthM = 0.0;
        std::vector<SketchPoint> mPoints = {};
    };
    struct SketchEdgePoint {
        std::size_t mEdge = 0;
        SketchPoint mPoint = {};
    };

    [[nodiscard]] SketchLine OwnerLine(const EdgeOwner& owner) const noexcept;

    // Where a street along `along`, `widthM` wide, that ends at `end` on edge `edge`, which has a
    // street, turns to meet the edge square for its last `widthM` / 2 metres: where its flat end
    // would leave a wedge of land beside the edge's street, too wide for the corner that
    // StreetLand fills between them. None when it needn't, when it runs too flat to the edge, or
    // when the turned end would leave the edge. `isStart` says whether `end` is its first end.
    [[nodiscard]] std::optional<PointM> BendToEdge(const PointM& end, const Direction& along,
                                                   bool isStart, double widthM,
                                                   std::size_t edge) const;

    const StreetPiece* mPiece;
    std::vector<SketchStreet> mStreets;
    std::vector<SketchEdgePoint> mEdgePoints;
};

/// How far `point` lies left of `line`, as seen along it, in metres: below 0 on its right.
[[nodiscard]] double SideOf(const SketchLine& line, const PointM& point) noexcept;

/// The point `share` of the way from `a` to `b`: `a` at 0, `b` at 1.
[[nodiscard]] PointM Between(const PointM& a, const PointM& b, double share) noexcept;

/// The part of `region` at least `offsetM` metres left of `line`, as seen along it; the new edge
/// it gets there is owned by `owner`. Empty when less than a ring is left.
[[nodiscard]] SketchRegion KeepLeft(const SketchRegion& region, const SketchLine& line,
                                    double offsetM, const EdgeOwner& owner);

/// How near a point has to lie to an edge of a region, in metres, for OnPieceEdge.
inline constexpr double kOnEdgeM = 1.0;

/// Whether `point` lies within kOnEdgeM of an edge of `region` that is an edge of the piece.
[[nodiscard]] bool OnPieceEdge(const SketchRegion& region, const PointM& point);

/// The area of `points`, a ring counter-clockwise, in square metres.
[[nodiscard]] double AreaSquareM(std::span<const PointM> points) noexcept;

/// The centroid of `points`, a ring of an area above 0.
[[nodiscard]] PointM CentroidOf(std::span<const PointM> points) noexcept;

/// How far a set of points reaches along a direction: its least and its largest distance along
/// it from the origin, in metres.
struct Extent {
    double mLeastM = 0.0;
    double mLargestM = 0.0;
};

/// The least and the largest distance of `points` along `along`, from the origin, in metres.
[[nodiscard]] Extent ExtentAlong(std::span<const PointM> points, const Direction& along) noexcept;

/// The distance of `point` along `along` from the origin, in metres.
[[nodiscard]] double Along(const PointM& point, const Direction& along) noexcept;

/// Whether the land `points` is large and deep enough for a Block beside a new street: at least
/// kLeastBlockSquareM, and along both `along` and its left, at least kLeastBlockDepthM deep and
/// kLeastBlockMeanDepthM deep on average, its area divided by its length the other way. Each limit
/// with a little more, so that rounding to the grid leaves the Block within it.
[[nodiscard]] bool IsBlockLargeEnough(std::span<const PointM> points,
                                      const Direction& along) noexcept;

/// How many Blocks of `sizeM` lie along `extentM` of land with streets of `streetM` between them:
/// the whole number nearest, at least 1.
[[nodiscard]] std::size_t BlocksAlong(double extentM, double sizeM, double streetM) noexcept;

/// A random number in [0, 1) for `question` of `key`, with further coordinates `coordinates`.
template <std::integral... Coordinates>
[[nodiscard]] double PieceRandom(const PieceKey& key, PieceRoll question,
                                 Coordinates... coordinates) noexcept {
    return ToUnitDouble(Hash(key.mSeed, StreamId::PieceStreets, key.mPhase, key.mPiece,
                             static_cast<std::uint32_t>(question), coordinates...));
}

} // namespace CityGrammar::Detail
