#pragma once

#include "Facades/FacadeShapes.hpp"

#include <cstddef>
#include <span>
#include <vector>

// The Shapes `Bay` and `FlatBay` of the rules of `buildings`: a bay in front of its piece of wall,
// with slanted sides, windows in each storey and a small roof, pointed or flat. It isn't part of
// the Footprint and changes nothing in the Layout. The `Bay` of Placement, a small building, is
// another thing.

namespace CityGrammar::Detail {

/// The widest a bay is, in metres.
inline constexpr double kWidestBayM = 2.9;
/// The narrowest bay there is, in metres. A narrower one is left out.
inline constexpr double kNarrowestBayM = 1.6;
/// How far a bay stands out from the wall, in metres.
inline constexpr double kBayDepthM = 1.0;
/// How far each slanted side of a bay comes in on its way out, in metres.
inline constexpr double kBaySideInM = 0.35;

/// The roof of a bay.
enum class BayRoof {
    /// Three triangles that rise to the wall at the top of the piece, as on the Shape `Bay`.
    Pointed,
    /// Flat, at the top of the piece, as on the Shape `FlatBay`, so that a cornice can run on
    /// above it.
    Flat,
};

/// A flat, convex face that looks in any direction, in the frame of a wall.
struct FrameFace {
    /// Its colour, an index in Colours().
    std::size_t mColour = 0;
    /// Its corners, at least three, counter-clockwise as seen from the way it looks.
    std::vector<WallPoint> mCorners;
    /// The way it looks, of unit length.
    WallPoint mNormal;
};

/// Adds the faces of a bay in `piece` to `faces`, by the rules of the Shape `Bay` in a wall, or
/// of `FlatBay` with BayRoof::Flat:
///
/// - It stands in the middle of the piece, as wide as it but kWidestBayM at most, kBayDepthM out
///   from the wall, with each side coming in kBaySideInM on its way out.
/// - Its walls, in the building's wall colour, reach from the floor of the second storey,
///   `upperFloorsM[0]`, or the bottom of the piece if that is higher, to 0.5 m below its top, or
///   with BayRoof::Flat to its top.
/// - Its roof is three triangles in the roof colour, one above each wall, that meet in the middle
///   of the bay, on the wall, at the top of the piece. With BayRoof::Flat it is one flat face in
///   the roof colour that looks up, at the top of the walls, from them back to the wall. Its foot
///   is three triangles in `light_trim` under its walls, that meet 0.4 m below them: the only part
///   that may reach below the piece.
/// - Each of its three walls has a window in each storey whose floor `upperFloorsM` holds, made as
///   AddWindowAt makes one, in the middle of the wall, leaving 0.12 m free beside it and 1.7 m wide
///   at most, with the building's window height and sill. A window that doesn't end 0.15 m below
///   the end of the walls, or begins below their start, is left out.
/// - In LevelOfDetail::Full, two strips of `light_trim` 0.15 m high run round the three walls,
///   one at their top that sticks out 0.12 m and one at their bottom that sticks out 0.08 m, and
///   the roof and foot begin at their outer edge. Then the upper strip reaches beyond the bay on
///   either side, and the roof with it: both may stand a little beyond the piece.
///
/// Gives nothing when the bay would be narrower than kNarrowestBayM, or no window fits into its
/// front in any storey, so the piece stays plain. Then too when `upperFloorsM` is empty: a
/// building of one storey has no bay.
///
/// Each face that would be seen from in front of the wall looks outwards, and the bay is closed
/// but at the wall: its faces leave no gap to look inside through.
///
/// Preconditions: `upperFloorsM` holds the floors of the storeys above the ground floor, in
/// metres, from the second storey up, each higher than the one before.
void AddBay(const ShapePiece& piece, std::span<const double> upperFloorsM,
            const ShapeSettings& settings, BayRoof roof, std::vector<FrameFace>& faces);

} // namespace CityGrammar::Detail
