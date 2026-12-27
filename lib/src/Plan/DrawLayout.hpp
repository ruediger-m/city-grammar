#pragma once

#include "Layout/Layout.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>

namespace CityGrammar::Detail {

/// The colours of a Plan of a Layout, all in one place. They are a first guess.
struct LayoutColours {
    Rgb8 mPaper = {};
    Rgb8 mDistrict = {};
    Rgb8 mStreetLand = {};
    Rgb8 mBlock = {};
    /// Open land of the kind OpenLandKind::Green.
    Rgb8 mGreen = {};
    /// Open land of the kind OpenLandKind::Courtyard.
    Rgb8 mCourtyard = {};
    /// Open land of the kind OpenLandKind::Playground.
    Rgb8 mPlayground = {};
    /// Open land of the kind OpenLandKind::Garden.
    Rgb8 mGarden = {};
    Rgb8 mLotOutline = {};
    Rgb8 mWall = {};
    Rgb8 mBuilding = {};
    Rgb8 mMainBuilding = {};
    /// A Main Building on a Lot with an Amenity.
    Rgb8 mAmenityBuilding = {};
};

/// The colours DrawLayout uses. A Main Building is darker than other buildings.
inline constexpr LayoutColours kLayoutColours{
    .mPaper = {.mRed = 250, .mGreen = 248, .mBlue = 242},
    .mDistrict = {.mRed = 226, .mGreen = 221, .mBlue = 204},
    .mStreetLand = {.mRed = 255, .mGreen = 255, .mBlue = 255},
    .mBlock = {.mRed = 214, .mGreen = 226, .mBlue = 196},
    .mGreen = {.mRed = 160, .mGreen = 200, .mBlue = 130},
    .mCourtyard = {.mRed = 222, .mGreen = 214, .mBlue = 190},
    .mPlayground = {.mRed = 236, .mGreen = 206, .mBlue = 140},
    .mGarden = {.mRed = 186, .mGreen = 214, .mBlue = 150},
    .mLotOutline = {.mRed = 120, .mGreen = 128, .mBlue = 110},
    .mWall = {.mRed = 90, .mGreen = 84, .mBlue = 78},
    .mBuilding = {.mRed = 196, .mGreen = 150, .mBlue = 132},
    .mMainBuilding = {.mRed = 140, .mGreen = 78, .mBlue = 62},
    .mAmenityBuilding = {.mRed = 70, .mGreen = 90, .mBlue = 150},
};

/// The width of a Lot's outline in a Plan, in metres.
inline constexpr double kLotOutlineWidthM = 0.4;

/// The width of a wall line in a Plan, in metres.
inline constexpr double kWallWidthM = 0.6;

/// The margin a Plan shows around everything in a Layout, in metres.
inline constexpr double kLayoutMarginM = 10.0;

/// A Plan of `layout`, its shapes from the bottom up: one area for each District, one for the land
/// of all streets (StreetLand), one for each Block, one for each piece of open land in the colour
/// of its kind, one stroke with the outlines of all Lots, one stroke with all wall lines, then one
/// area for each Footprint, a Main Building darker than other buildings and one on a Lot with an
/// Amenity in a colour of its own. Each District, Block, piece of open land and Footprint is a
/// shape of its own because the rings of one area shape cancel each other where they overlap: that
/// is how a hole shows, and it must not happen between two elements.
///
/// The Plan shows every point of the Layout and of its streets' land, with kLayoutMarginM around
/// them, so an empty Layout shows 20 m × 20 m around the origin.
///
/// When StreetLand fails, which is our bug, it logs an error under `LogSource::Plan` to `logSink`,
/// if there is one, and leaves the streets' land out. Preconditions: the Layout's streets meet
/// StreetLand's preconditions, and each Footprint names a Lot of the Layout.
[[nodiscard]] Plan DrawLayout(const Layout& layout, LogSink* logSink = nullptr) noexcept;

} // namespace CityGrammar::Detail
