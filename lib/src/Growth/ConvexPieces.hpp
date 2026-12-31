#pragma once

#include "Geometry/Grid.hpp"
#include "Growth/Directions.hpp"
#include "Growth/PieceStreets.hpp"
#include "Layout/Layout.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// New land of a later Phase, cut by streets into convex pieces that the street techniques of a
// piece can fill (Growth/PieceStreets.hpp). The land and the parts it is cut into keep their real
// rings on the grid, every point of every street of their edges; their corners are the points that
// aren't slight (LandSketch::Corners). The decisions are sketched in metres, with doubles, and
// every point is on the grid as soon as it is decided (ADR 0009).

namespace CityGrammar::Detail {

/// An edge of new land: the street whose centre line it is, if any.
struct LandEdge {
    /// Half the width of the street whose centre line it is, in grid units, above 0; std::nullopt
    /// where no street runs.
    std::optional<std::int64_t> mHalfWidthGu = std::nullopt;
    /// Whether that street is a Main Street.
    bool mIsMainStreet = false;
    /// Whether that street is the border to the older District.
    bool mIsBorder = false;
};

/// One side of new land of a later Phase.
struct NewLand {
    /// Its ring: at least three grid points, counter-clockwise, a simple polygon without holes. It
    /// may have inward corners.
    Ring mRing = {};
    /// For each edge, from point i to point i + 1 and the last one back to point 0, its street.
    std::vector<LandEdge> mEdges = {};
    /// The older streets that end at its edges.
    std::vector<OlderStreetEnd> mOlderStreets = {};
};

/// Who owns an edge of a part of the land: an edge of the land, or a cut.
struct PartOwner {
    /// Whether it is an edge of the land, else a cut.
    bool mIsLandEdge = true;
    /// The index of that edge, as for NewLand::mEdges, or of that cut, in the order they are made.
    std::size_t mIndex = 0;

    friend bool operator==(const PartOwner&, const PartOwner&) = default;
};

/// A part of new land: its real ring, counter-clockwise and simple, and who owns each of its edges,
/// edge i from point i to point i + 1.
struct LandPart {
    Ring mRing = {};
    std::vector<PartOwner> mOwners = {};
};

/// A point on the real ring of a part: on its edge `mEdge`, which it may end.
struct RingPoint {
    std::size_t mEdge = 0;
    GridPoint mPoint = {};
};

/// A point on an edge of the land where a new street ends.
struct LandEdgePoint {
    /// The edge, numbered as for NewLand::mEdges.
    std::size_t mEdge = 0;
    GridPoint mPoint = {};

    friend bool operator==(const LandEdgePoint&, const LandEdgePoint&) = default;
};

/// How far a corner of a part may lie inside the line through its neighbours, in metres, and
/// still be slight: no street cuts there, and the piece has the straight line instead.
inline constexpr double kSlightCornerM = 1.6;

/// How near an older street has to arrive to an inward corner, in metres, for its direction to be
/// tried for the cut from there.
inline constexpr double kOlderNearCornerM = 26.0;

/// How long an edge of a part has to be, in metres, for a cut at a right angle to it to be tried.
inline constexpr double kRightAngleEdgeM = 40.0;

/// What a cut at an inward corner should not leave, after a street that reaches no other because
/// both its ends lie on edges without a street: a part under kLeastPartSquareM, without the street,
/// and one less than kLeastPartDepthM deep on average.
inline constexpr double kLeastPartSquareM = 3500.0;
inline constexpr double kLeastPartDepthM = 48.0;

/// How much going on from an older street counts for the direction of a cut, against the sine of
/// its sharpest corner: about as much as 25 degrees.
inline constexpr double kGoesOnCounts = 0.42;

/// How deep a cut may go on cutting the parts of the parts, before what is left stays green.
inline constexpr std::size_t kMostCutDepth = 24;

/// What MakeConvex gives: the convex parts, and those it couldn't make convex.
struct ConvexParts {
    std::vector<LandPart> mConvex = {};
    std::vector<LandPart> mLeft = {};
};

/// New land while it is cut into parts: the streets that cut it, and the points where streets end
/// on its edges and on those streets.
class LandSketch {
public:
    /// A sketch of `land`. Precondition: `land` has one LandEdge for each edge, and every point
    /// lies within the grid limit with room for the streets that run out of it.
    explicit LandSketch(const NewLand& land);

    /// The whole land as one part.
    [[nodiscard]] LandPart Whole() const;

    /// The indices of the corners of `part`: its points but the slight ones. A point is slight
    /// where it lies on the line through the corners before and after it, or less than
    /// kSlightCornerM inside it; the one nearest that line is dropped first, until none is left.
    [[nodiscard]] std::vector<std::size_t> Corners(const LandPart& part) const;

    /// Whether `part` is convex: whether its corners turn left, exactly.
    [[nodiscard]] bool IsConvex(const LandPart& part) const;

    /// Cuts `part` at its inward corners by streets `widthM` wide until each part is convex: the
    /// sharpest inward corner first, by the best of the directions tried there (see FillLand.hpp).
    /// A part that no cut divides, or one still not convex after kMostCutDepth cuts, is given back
    /// in ConvexParts::mLeft.
    [[nodiscard]] ConvexParts MakeConvex(const LandPart& part, double widthM);

    /// Cuts the convex `part` along `line` by a street `widthM` wide, from edge to edge, the part
    /// left of it first. None when the line doesn't cross the real ring of the part twice, or a
    /// part would be no simple polygon.
    [[nodiscard]] std::optional<std::array<LandPart, 2>>
    CutAcross(const LandPart& part, const SketchLine& line, double widthM);

    /// Half the width of the street of `owner`, in grid units; none for an edge without a street.
    [[nodiscard]] std::optional<std::int64_t> HalfWidthGuOf(const PartOwner& owner) const noexcept;

    /// Whether `owner` is an edge of the land on a Main Street.
    [[nodiscard]] bool IsMainStreet(const PartOwner& owner) const noexcept;
    /// Whether `owner` is an edge of the land on the border to the older District.
    [[nodiscard]] bool IsBorder(const PartOwner& owner) const noexcept;

    /// Records that a new street ends at `point` on the edge of `owner`: the cut then holds it, or,
    /// on an edge of the land, it becomes a LandEdgePoint.
    void Hold(const PartOwner& owner, const GridPoint& point);

    /// The land.
    [[nodiscard]] const NewLand& Land() const noexcept { return *mLand; }

    /// The streets that cut the land, each holding every point where another street ends on it.
    [[nodiscard]] std::vector<Street> Streets() const;

    /// The points on the edges of the land where new streets end, by edge and then along it, each
    /// once.
    [[nodiscard]] std::vector<LandEdgePoint> EdgePoints() const;

private:
    /// A street that cuts the land, from edge to edge.
    struct Cut {
        GridPoint mFrom = {};
        GridPoint mTo = {};
        std::int64_t mHalfWidthGu = 0;
        /// Where it runs on out of the land beyond each end, at an edge without a street.
        std::optional<GridPoint> mOutFrom = std::nullopt;
        std::optional<GridPoint> mOutTo = std::nullopt;
        std::vector<GridPoint> mHeld = {};
    };

    /// A cut tried at an inward corner, and how good it is.
    struct Candidate;

    /// Cuts `part` at its sharpest inward corner by a street `widthM` wide, or gives back none when
    /// no cut divides it. Only where none does from any inward corner, it tries the points of the
    /// ring WithinRounding of each: rounding to the grid can fold the ring there by a grid unit or
    /// two, so that every cut from the corner itself leaves the land.
    std::optional<std::array<LandPart, 2>> CutAtCorner(const LandPart& part, double widthM);

    /// The best cut by a street `widthM` wide at `corners[at]`, an inward corner of `part`, whose
    /// corners are `corners`, from the point `index` of its ring: that corner, or a point
    /// WithinRounding of it. None when no direction tried divides it.
    [[nodiscard]] std::optional<Candidate> BestCut(const LandPart& part,
                                                   std::span<const std::size_t> corners,
                                                   std::size_t at, std::size_t index,
                                                   double widthM) const;

    /// Adds a cut `widthM` wide from `from` to `to` on the edges of `part`, running on out of the
    /// land at `outFrom` and `outTo`, the ends held by their owners, and gives back the two parts,
    /// the one after `from` first. Precondition: the cut divides `part` (SplitPart).
    std::array<LandPart, 2> AddCut(const LandPart& part, const RingPoint& from, const RingPoint& to,
                                   std::optional<GridPoint> outFrom, std::optional<GridPoint> outTo,
                                   double widthM);

    /// Whether `owner` is an edge of the land without a street.
    [[nodiscard]] bool HasNoStreet(const PartOwner& owner) const noexcept;

    /// Where a street `widthM` wide that ends at `end` on the ring of `part` runs on out of the
    /// land: none unless the edge there has no street, nor, at a point of the ring, the edge before
    /// it. It turns square to the edge, as the streets in a piece do, so that streets that end near
    /// each other on the edge run on side by side.
    [[nodiscard]] std::optional<GridPoint> OutAt(const LandPart& part, const RingPoint& end,
                                                 double widthM) const;

    const NewLand* mLand;
    std::vector<Cut> mCuts;
    std::vector<LandEdgePoint> mEdgePoints;
};

/// The two parts of `part` when it is cut from `from` to `to`, each a point on its real ring, and
/// the new edge between them is owned by `owner`: the part from `from` on along the ring first.
/// None when a part would have fewer than three points. Precondition: the two points lie on
/// different places of the ring.
[[nodiscard]] std::optional<std::array<LandPart, 2>>
SplitPart(const LandPart& part, const RingPoint& from, const RingPoint& to, const PartOwner& owner);

} // namespace CityGrammar::Detail
