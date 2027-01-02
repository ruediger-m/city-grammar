#pragma once

#include "Layout/Layout.hpp"

#include <CityGrammar/Log.hpp>

#include <array>
#include <cstdint>

// The corners of the Blocks of a later Phase, as in the Gründerzeit: a sharply pointed Block ends
// in a small square with trees, and its other corners are cut off. What a corner loses becomes
// Corner land, which belongs to the land of the streets, so that the houses beside it face it. It
// runs after the Blocks step and before the Lots are cut, but not for a District whose Blocks stay
// whole as one Lot each (MakeSettlement, #394). Every random value comes from
// Hash(seed, StreamId::BlockCorners, Block, tree, CornerTreeRoll) (ADR 0001).

namespace CityGrammar::Detail {

/// A small square: at a corner whose cosine is at least kSmallSquareCosineAbove /
/// kSmallSquareCosineBelow, about 45° or sharper.
inline constexpr std::int64_t kSmallSquareCosineAbove = 7;
inline constexpr std::int64_t kSmallSquareCosineBelow = 10;

/// A small square is cut off where the Block is kSmallSquareWidthM wide, at most
/// kSmallSquareFarthestM from its corner along the line that halves the angle, and only where at
/// least kSmallSquareLeastRestSquareM of the Block is left.
inline constexpr double kSmallSquareWidthM = 24.0;
inline constexpr double kSmallSquareFarthestM = 70.0;
inline constexpr std::int64_t kSmallSquareLeastRestSquareM = 2'500;

/// Where the trees of a small square stand on the line that halves its angle, as shares of the way
/// from the corner to the cut.
inline constexpr std::array<double, 2> kSmallSquareTreesAt = {0.45, 0.75};

/// How far a corner is cut off, along the line that halves its angle, in metres: kCutCornerM, at a
/// corner whose cosine is above kSharpCornerCosineAbove / kSharpCornerCosineBelow, about 66° or
/// sharper, kCutSharpCornerM, and at one whose cosine is above kSharperCornerCosineAbove /
/// kSharperCornerCosineBelow, about 41° or sharper, kCutSharperCornerM.
inline constexpr double kCutCornerM = 3.0;
inline constexpr double kCutSharpCornerM = 7.5;
inline constexpr double kCutSharperCornerM = 15.0;
inline constexpr std::int64_t kSharpCornerCosineAbove = 2;
inline constexpr std::int64_t kSharpCornerCosineBelow = 5;
inline constexpr std::int64_t kSharperCornerCosineAbove = 3;
inline constexpr std::int64_t kSharperCornerCosineBelow = 4;

/// The longest new edge that cutting off a corner makes, in metres, so that the Lots still see one
/// corner (kCornerWithinM of Lots/Lots.hpp).
inline constexpr double kLongestCutEdgeM = 8.5;

/// The shortest that a side of a Block may become by cutting off its corners, in metres.
inline constexpr double kShortestCutSideM = 10.0;

/// How far a point of a Block's ring may lie off the straight line of a side that still runs on
/// past it, in grid units. Where the ends of two streets meet at a Block, rounding to the grid
/// leaves such points along a straight side, almost all of them within 2 grid units of it.
inline constexpr std::int64_t kStraightSideGu = 4;

/// The longest that a side of a Block may be along each grid axis, in grid units, about 65 km, so
/// that the cosines of its corners are compared exactly in Int128. A Block with a longer one keeps
/// its corners.
inline constexpr std::int64_t kLongestCornerSideGu = std::int64_t{1} << 26;

/// The questions whose answers are drawn for each tree of a small square. The numbers go into
/// Hash, so each keeps its own, and new ones go at the end (ADR 0001).
enum class CornerTreeRoll : std::uint8_t {
    /// The radius of its crown.
    CrownRadius = 0,
    /// Its model.
    Model = 1,
};

/// Gives the Blocks of District `district` their corners, as a later Phase of the Gründerzeit has
/// them, with every random value from `seed`. It changes the outer rings of those Blocks and adds
/// what they lose to the end of Layout::mCornerLand, and the trees to the end of Layout::mTrees.
///
/// - A side of a Block runs from one corner to the next. It runs on past the points where only
///   rounding to the grid bends it: while each lies within kStraightSideGu of the straight line
///   from the side's start to its end, decided exactly, and its edges all lie at a street or none
///   does. An edge lies at a street when its middle lies on the land of the streets of the Layout
///   grown by kStreetReachGu (StreetReach), Corner land included.
/// - A small square: at a corner where both sides lie at a street, which turns towards the Block,
///   and whose cosine is at least kSmallSquareCosineAbove / kSmallSquareCosineBelow, compared
///   exactly. The cut runs at right angles to the line that halves the angle, where the lines of
///   its two sides lie kSmallSquareWidthM apart. Not if that lies more than kSmallSquareFarthestM
///   from the corner, if a side ends before the cut, or if less than kSmallSquareLeastRestSquareM
///   of the Block would be left. A Block gets at most one, at its sharpest corner where these
///   hold, the first of them in its ring if two are as sharp. Its two trees stand on the line that
///   halves the angle, at kSmallSquareTreesAt of the way from the corner to the cut, their crown
///   radii drawn from kMinCrownRadiusM to kMaxCrownRadiusM, and their models TreeModel::Light for
///   kLightTreeShare of them, else TreeModel::Dark.
/// - Cut-off corners: then every corner of the Block, the two that a small square leaves
///   included, that turns by more than 45° towards the Block (TurnsSharply), with streets on both
///   sides, is cut off straight, at right angles to the line that halves its angle, kCutCornerM,
///   kCutSharpCornerM or kCutSharperCornerM from the corner by how sharp it is. Where the new edge
///   would be longer than kLongestCutEdgeM, the cut moves towards the corner until it isn't. Not
///   where one of its two sides would become shorter than kShortestCutSideM, counting the cut at
///   the other end of the side if that corner could be cut too.
/// - The new points are rounded to the grid: a piece of Corner land and its Block share the new
///   edge exactly. A piece keeps the points of the ring between the new points and the corner, so
///   it can have more than three. Where rounding would leave a ring that isn't simple, the Block
///   keeps those corners.
/// - The Corner land of a Block comes in the order of its Blocks, the small square first, then the
///   cut-off corners in the order of the Block's ring. The rings stay canonical, and the Blocks
///   lose the points where their rings run straight on.
///
/// Blocks with an Amenity keep their corners, and so do Blocks with holes, Blocks with a side
/// longer than kLongestCornerSideGu, and those that a Lot, open land or a wall line names already.
/// So does every Block when District `district` isn't of the last Phase of the Layout (ADR 0005).
/// When Clipper2 fails to work out the land of the streets, which on the grid is our bug, it logs
/// an error under `LogSource::Settlement` to `logSink`, if there is one, and cuts no corner.
/// Preconditions: `district` indexes a District of the Layout, CheckLayout finds none of the data
/// mistakes in it, and the Layout's streets meet StreetLand's preconditions.
void CutBlockCorners(Layout& layout, std::uint32_t district, std::uint64_t seed,
                     LogSink* logSink = nullptr) noexcept;

} // namespace CityGrammar::Detail
