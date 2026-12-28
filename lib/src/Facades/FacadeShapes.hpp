#pragma once

#include "Facades/Facade.hpp"
#include "Rules/BuildingLook.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

// The Shapes of a facade, each made in its piece of a wall as flat faces in the frame of the wall.
// MakeFacade turns them into a mesh.

namespace CityGrammar::Detail {

/// How far timber framing lies in front of the wall, in metres.
inline constexpr double kTimberOutM = 0.03;
/// How far frames lie in front of the wall, in metres.
inline constexpr double kFrameOutM = 0.06;
/// How far panes, doors and shutters lie in front of the wall, in metres.
inline constexpr double kPaneOutM = 0.09;
/// The shortest side a face may have, in metres. A shorter one is left out, so that no triangle
/// is without an area as a `float`.
inline constexpr double kLeastFaceSideM = 0.001;
/// How much a Shape may miss one of its limits and still count as at it, in metres. Where a piece
/// lies moves its sizes by the rounding of a `double`, so without this a Shape that only just fits
/// would stand in one storey and be missing in the next.
inline constexpr double kLimitRoundingM = 1e-6;

/// A point in the frame of a wall, in metres: along it from its start, which is on the left as
/// seen from outside, up from the ground, and out in front of it. The three turn as x, y and z do.
struct WallPoint {
    double mAlongM = 0.0;
    double mUpM = 0.0;
    double mOutM = 0.0;
};

/// The way a face of a wall's frame looks.
enum class FaceSide : std::uint8_t {
    /// Out, away from the wall.
    Front,
    /// Up.
    Top,
    /// Down.
    Bottom,
    /// Towards the wall's start, to the left as seen from outside.
    Left,
    /// Towards the wall's end.
    Right,
};

/// The direction of unit length that a face with the side `side` looks in.
[[nodiscard]] WallPoint DirectionOf(FaceSide side) noexcept;

/// The index in Colours() of the colour `name`. Precondition: it is one of them.
[[nodiscard]] std::size_t ColourIndex(std::string_view name) noexcept;

/// A flat face of four corners in a wall's frame: a rectangle, or a parallelogram for the brace of
/// timber framing.
struct WallFace {
    /// Its colour, an index in Colours().
    std::size_t mColour = 0;
    /// The way it looks.
    FaceSide mSide = FaceSide::Front;
    /// Its corners, counter-clockwise as seen from the way it looks.
    std::array<WallPoint, 4> mCorners{};
};

/// A piece of a wall that a rule ends in a Shape, in metres in the wall's frame.
struct ShapePiece {
    /// From its left to its right side, along the wall.
    double mLeftM = 0.0;
    double mRightM = 0.0;
    /// From its bottom to its top, above the ground.
    double mBottomM = 0.0;
    double mTopM = 0.0;
    /// The floor that its windows, shops and balconies stand on: that of its storey, or its
    /// bottom if that is higher.
    double mFloorM = 0.0;
    /// The number of its storey, 1 for the ground floor.
    std::size_t mStorey = 1;
};

/// What every Shape of one wall is made with.
struct ShapeSettings {
    /// How much it shows: LevelOfDetail::Full or LevelOfDetail::Simpler.
    LevelOfDetail mDetail = LevelOfDetail::Full;
    /// Whether the wall stands at the street.
    bool mAtStreet = true;
    /// The colours and window sizes of the building.
    BuildingLook mLook = {};
    /// The fact `building.ground_floor_height`, in metres, which a door's height is from.
    double mGroundFloorHeightM = 0.0;
};

/// Adds the faces of the Shape called `shape` in `piece` to `faces`: windows, shuttered windows,
/// timber framing, doors, gateways, shops, balconies, cornices and bands, with the sizes that the
/// constants in FacadeShapes.cpp name. A Shape that a wall doesn't have, such as `Dormer`, and one
/// that is too small for its piece, adds nothing.
void AddShape(std::string_view shape, const ShapePiece& piece, const ShapeSettings& settings,
              std::vector<WallFace>& faces);

/// Adds the faces of a window whose opening reaches from `leftM` to `rightM` along the wall and
/// from `bottomM` to `topM` up, all in metres, to `faces`: the frame and panes that a `Window` of
/// that size has, in the building's frame colour.
void AddWindowAt(double leftM, double rightM, double bottomM, double topM,
                 const ShapeSettings& settings, std::vector<WallFace>& faces);

} // namespace CityGrammar::Detail
