#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

// Where the street of a Lot is, and the frame that Placement cuts the Lot in: `across` along its
// front, left to right as seen from the street, and `back` from the street into the Lot. Directions
// are unit vectors, worked out with `sqrt` alone, and points go back to the grid only through
// MetresToGu (ADR 0001).

namespace CityGrammar::Detail {

/// The frame of a Lot with its street on one side. Positions in it are in metres from the start of
/// the front, the first point of the front edge in the Lot's counter-clockwise canonical ring.
struct LotFrame {
    /// The start of the front edge.
    GridPoint mOrigin = {};
    /// The front edge's index in the Lot's outer ring: it runs from that point to the next.
    std::size_t mFrontEdge = 0;
    /// `across` as a unit vector, east and north.
    double mAcrossEast = 1.0;
    double mAcrossNorth = 0.0;
    /// The smallest and the largest `across` position of the Lot's corners, in metres.
    double mLeftM = 0.0;
    double mRightM = 0.0;
    /// The smallest and the largest `back` position of the Lot's corners, in metres. The front
    /// lies at 0.
    double mFrontM = 0.0;
    double mBackM = 0.0;
    /// `lot.depth`: the smallest extent along `back` at the `across` position of each corner, in
    /// metres. The left or right end counts only when a side runs along `back` there, up to
    /// rounding to the grid. The tip of a leaning side doesn't, because any Lot has a depth of 0
    /// there. The cuts of a whole Lot run to mBackM instead: this says how much land there is over
    /// all of the width, for rules that ask for it, while a row of buildings may reach further back
    /// where the Lot is deeper, and is cut to the Lot where it isn't.
    double mDepthM = 0.0;

    /// `lot.width`: the Lot's extent along `across`, in metres.
    [[nodiscard]] double WidthM() const noexcept { return mRightM - mLeftM; }

    /// The grid point at `acrossM` and `backM`, rounded by MetresToGu from the origin.
    [[nodiscard]] GridPoint ToGrid(double acrossM, double backM) const noexcept;

    /// The `across` position of a grid point, in metres.
    [[nodiscard]] double AcrossOf(const GridPoint& point) const noexcept;

    /// The `back` position of a grid point, in metres.
    [[nodiscard]] double BackOf(const GridPoint& point) const noexcept;
};

/// `outline` grown by kRoundingGu, with mitred corners, to find what lies on it within rounding;
/// `outline` itself when Clipper2 fails, which on the grid is our bug.
[[nodiscard]] Rings GrownByRounding(const Ring& outline);

/// Whether the wall from `from` to `to`, an edge of a building's counter-clockwise outline, looks
/// at a street across nothing but open land of its Lot: the line from the wall's middle, outwards
/// at right angles to it, leaves the Lot `lot` through an edge at a street (MiddleOnLand on
/// `reach`), and meets none of the Lot's buildings `buildings` before that. How far away the street
/// is doesn't matter, and nor do walls on open land or Bays, which only stand on a wall.
/// `buildings` may hold the building itself, whose other walls can stand in the way too. Which
/// edges the line meets is exact. Which of them comes first is compared as a `double`.
/// Preconditions: `from` and `to` differ, the middle lies inside `lot`, and every point lies within
/// the grid limit.
[[nodiscard]] bool LooksAtStreet(const GridPoint& from, const GridPoint& to,
                                 std::span<const Ring> lot, std::span<const Footprint> buildings,
                                 std::span<const Ring> reach) noexcept;

/// The frame whose `across` runs along the line from `from` to `to`, with `back` to its left, and
/// whose extents and depth are those of the ring `outline`, which needn't touch the line, such as
/// a ring piece of `around` along a side of its Block. mFrontEdge stays 0. Precondition: `from` and
/// `to` differ.
[[nodiscard]] LotFrame FrameOfLine(const GridPoint& from, const GridPoint& to,
                                   const Ring& outline) noexcept;

/// The frame of the Lot with the outer ring `outline`, canonical and counter-clockwise, whose front
/// is its edge `edge`. Precondition: `edge` indexes an edge of `outline` that isn't a single point.
[[nodiscard]] LotFrame FrameOfEdge(const Ring& outline, std::size_t edge) noexcept;

/// The indices of the edges of the outer ring `outline` whose middle lies on `reach`
/// (MiddleOnLand): the edges at a street, in ring order.
[[nodiscard]] std::vector<std::size_t> StreetEdges(const Ring& outline,
                                                   std::span<const Ring> reach);

/// `lot.corner`: the two of the edges `edges` of `outline` at which a street front turns by more
/// than 45 degrees, to either side or straight back (TurnsSharply). A street front is a
/// run of edges with no other edge between them, so streets at two opposite sides of a Lot make no
/// corner. An edge shorter than 0.25 m, such as a jog of a grid unit that rounding leaves, is
/// neither of the two, but still joins the edges beside it. Of several such pairs, it is the one
/// with the fewest edges between, then the first in the order of `edges`. The second edge follows
/// the first round the ring, so the corner lies at the end of the first and the start of the
/// second. std::nullopt when there are none. Exact, with no angles (ADR 0001). Precondition:
/// `edges` index edges of `outline`, each once, in ring order, as StreetEdges gives them.
[[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>>
CornerEdges(const Ring& outline, std::span<const std::size_t> edges) noexcept;

/// The street front of a corner Lot: the run of the edges `edges` of `outline` with no other edge
/// between them that holds the edge `edge`, in ring order from its first edge. All of `edges`, in
/// their order, when every edge of `outline` is at a street. Precondition: `edges` index edges of
/// `outline`, each once, in ring order, as StreetEdges gives them, and hold `edge`.
[[nodiscard]] std::vector<std::size_t>
StreetFront(const Ring& outline, std::span<const std::size_t> edges, std::size_t edge);

/// The frame of the Lot with the outer ring `outline`, canonical and counter-clockwise: its front
/// is the longest of its edges at a street `streetEdges` (StreetEdges), the first of them when two
/// are as long. With `facing`, the direction in which the Lot's front faces (LotDraw::mFacing),
/// only the edges whose direction turns from it by 45 degrees or less count (TurnsSharply),
/// exactly, and all of them when none does. std::nullopt when there are none. Preconditions:
/// `streetEdges` index edges of `outline`, and `facing` isn't zero.
[[nodiscard]] std::optional<LotFrame>
FrameOfLot(const Ring& outline, std::span<const std::size_t> streetEdges,
           const std::optional<GridPoint>& facing = std::nullopt) noexcept;

/// How far the frame of a Lot may reach beyond its street front on one side along `across`, in
/// metres, and still keep that side for the Lot's rules (FrontAcrossM).
inline constexpr double kBeyondFrontM = 2.0;

/// A stretch along `across` of a LotFrame, from mLeftM to mRightM, in metres.
struct AcrossSpan {
    double mLeftM = 0.0;
    double mRightM = 0.0;

    /// How long the stretch is, in metres.
    [[nodiscard]] double WidthM() const noexcept { return mRightM - mLeftM; }

    /// The `across` position of its middle, in metres.
    [[nodiscard]] double MiddleM() const noexcept { return (mLeftM + mRightM) / 2.0; }
};

/// Where the rules of the Lot with the outer ring `outline` and the frame `frame` cut it along
/// `across`, in metres: on each side, the end of its street front, where the frame reaches more
/// than kBeyondFrontM beyond it, else the frame's side (LotFrame::mLeftM, LotFrame::mRightM). The
/// street front reaches from the smallest to the largest `across` position of the ends of those of
/// the edges at a street `streetEdges` whose direction turns from that of the front edge by 45
/// degrees or less (TurnsSharply). So a Lot at the slanted end of a Block, much wider behind than
/// at the street, is built on along its front (#299). The frame's sides when none of
/// `streetEdges` faces that way. Precondition: `frame` is a frame of `outline` with a front edge
/// (FrameOfEdge), and `streetEdges` index edges of `outline`.
[[nodiscard]] AcrossSpan FrontAcrossM(const Ring& outline, const LotFrame& frame,
                                      std::span<const std::size_t> streetEdges) noexcept;

/// The depth of the outer ring `outline` at the `across` position `acrossM` of `frame`, in metres:
/// from the lowest to the highest point where the line along `back` there meets the ring, and 0
/// where it doesn't.
[[nodiscard]] double DepthAtM(const LotFrame& frame, const Ring& outline, double acrossM) noexcept;

/// The streets of a Lot and the frame it is built in, which Placement and the 3D buildings share so
/// that both take the facts of the Lot at the same front. The indices are of the edges of the Lot's
/// outer ring.
struct LotFront {
    /// The edges at a street (StreetEdges).
    std::vector<std::size_t> mStreets = {};
    /// The two edges of `lot.corner` (CornerEdges), if there are any; none on a Lot cut by Draws.
    std::optional<std::pair<std::size_t, std::size_t>> mCorner = {};
    /// On a corner Lot the street front that turns (StreetFront), else all of mStreets.
    std::vector<std::size_t> mFront = {};
    /// Whether the Lot is a whole Block: its area equals its Block's.
    bool mWholeBlock = false;
    /// The frame, if the Lot has one.
    std::optional<LotFrame> mFrame = {};
};

/// The front of `lot`, a Lot of `block`, where `reach` is StreetReach of the Layout. A Lot cut by
/// Draws has no `lot.corner`, so its front is all of mStreets. Its frame is that of the longest
/// edge of mFront (FrameOfLot), of those that face the way of LotDraw::mFacing for a Lot cut by
/// Draws, and none when there is no edge at a street. A
/// whole Block with an edge at a street measures from its longest side instead (LongestEdge),
/// wherever its streets are, and so does one with an Amenity and no edge at a street, such as a
/// churchyard on the green. Precondition: `lot` has an area.
[[nodiscard]] LotFront FrontOfLot(const Lot& lot, const Block& block, std::span<const Ring> reach);

/// Where the rules of `lot`, whose front is `front` (FrontOfLot), cut it along `across`, in metres,
/// and so where its building stands in the middle and how wide `lot.width` is: on a Lot cut by
/// Draws that isn't a whole Block, its street front (FrontAcrossM), and on any other Lot the whole
/// frame (LotFrame::mLeftM, LotFrame::mRightM). The Lots step measures a
/// Lot's depth for a house at the same place as Placement builds it (#299). Precondition:
/// `front.mFrame` has a value, and `lot` has an area.
[[nodiscard]] AcrossSpan RulesAcrossM(const Lot& lot, const LotFront& front) noexcept;

} // namespace CityGrammar::Detail
