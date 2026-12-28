#pragma once

#include "Layout/Layout.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>

#include <array>
#include <cstdint>
#include <string_view>

namespace CityGrammar::Detail {

/// The colour of a hexadecimal number such as 0xdfe5c3, red in its highest byte of three.
[[nodiscard]] constexpr Rgb8 HexColour(std::uint32_t hex) noexcept {
    return {.mRed = static_cast<std::uint8_t>((hex >> 16U) & 0xffU),
            .mGreen = static_cast<std::uint8_t>((hex >> 8U) & 0xffU),
            .mBlue = static_cast<std::uint8_t>(hex & 0xffU)};
}

/// How DrawLayout colours a Plan. It stays private until the spec decides what a host sees.
enum class PlanStyle : std::uint8_t {
    /// Every element of the Layout in a colour of its kind.
    Coloured,
    /// Only the buildings, black on white.
    BlackPlan,
    /// The land of the streets and the buildings, each building in the colour of its Era.
    ByEra,
};

/// What DrawLayout draws. It stays private until the spec decides what a host sees.
struct DrawOptions {
    /// How it colours the Plan.
    PlanStyle mStyle = PlanStyle::Coloured;
    /// Whether it adds a scale bar below the drawing, as AddScaleBar does.
    bool mScaleBar = true;
};

/// The colours of the style PlanStyle::Coloured.
struct ColouredColours {
    /// The paper, which shows as fields.
    Rgb8 mPaper = {};
    Rgb8 mDistrict = {};
    Rgb8 mStreetLand = {};
    Rgb8 mBlock = {};
    /// Open land of the kind OpenLandKind::Courtyard.
    Rgb8 mCourtyard = {};
    /// Open land of the kinds OpenLandKind::Green and OpenLandKind::Garden.
    Rgb8 mGreen = {};
    /// Open land of the kind OpenLandKind::Playground.
    Rgb8 mPlayground = {};
    Rgb8 mLotBorder = {};
    Rgb8 mWall = {};
    Rgb8 mMainBuilding = {};
    /// A side wing or a bay.
    Rgb8 mSideWing = {};
    Rgb8 mRearBuilding = {};
    /// A garage or a shed.
    Rgb8 mGarageOrShed = {};
    /// A Main Building on a Lot with an Amenity.
    Rgb8 mAmenityBuilding = {};
};

/// The colours of the style PlanStyle::Coloured, from the spec for exporting a Settlement.
inline constexpr ColouredColours kColoured{
    .mPaper = HexColour(0xdfe5c3),
    .mDistrict = HexColour(0xe6ead0),
    .mStreetLand = HexColour(0xffffff),
    .mBlock = HexColour(0xefe9dc),
    .mCourtyard = HexColour(0xe2dccb),
    .mGreen = HexColour(0xcfdcb4),
    .mPlayground = HexColour(0xe8cf94),
    .mLotBorder = HexColour(0xa99e86),
    .mWall = HexColour(0x7a6a58),
    .mMainBuilding = HexColour(0x8c3f2f),
    .mSideWing = HexColour(0xcf8a5b),
    .mRearBuilding = HexColour(0xe0b45a),
    .mGarageOrShed = HexColour(0xc9b99a),
    .mAmenityBuilding = HexColour(0x4c5b78),
};

/// The paper of the style PlanStyle::BlackPlan.
inline constexpr Rgb8 kBlackPlanPaper = HexColour(0xffffff);

/// Every building in the style PlanStyle::BlackPlan.
inline constexpr Rgb8 kBlackPlanBuilding = HexColour(0x1d1d1d);

/// The paper of the style PlanStyle::ByEra.
inline constexpr Rgb8 kByEraPaper = HexColour(0xe9e6df);

/// The land of the streets in the style PlanStyle::ByEra.
inline constexpr Rgb8 kByEraStreetLand = HexColour(0xffffff);

/// The colours of the buildings of one Era in the style PlanStyle::ByEra.
struct EraColours {
    Rgb8 mMainBuilding = {};
    /// Every building that isn't a Main Building.
    Rgb8 mBuilding = {};
};

/// The Eras that have colours of their own in the style PlanStyle::ByEra, spelt as their Rule
/// Files spell them. This is a table of colours, not a rule that shapes a Settlement.
inline constexpr std::array<std::string_view, 3> kErasWithColours{"Pre-industrial", "Gründerzeit",
                                                                  "Contemporary"};

/// The colours of the Eras of kErasWithColours, in the same order.
inline constexpr std::array<EraColours, 3> kColoursOfNamedEras{
    EraColours{.mMainBuilding = HexColour(0x7d5a3c), .mBuilding = HexColour(0xb99a78)},
    EraColours{.mMainBuilding = HexColour(0xa33a2c), .mBuilding = HexColour(0xd99a86)},
    EraColours{.mMainBuilding = HexColour(0x2f6f8f), .mBuilding = HexColour(0x9cc0cf)},
};

/// The colours of the other Eras, the first, second and third, then the first again, and so on,
/// counted in the order in which a Layout's Districts first name them.
inline constexpr std::array<EraColours, 3> kColoursOfOtherEras{
    EraColours{.mMainBuilding = HexColour(0x6b7f3a), .mBuilding = HexColour(0xb9c49a)},
    EraColours{.mMainBuilding = HexColour(0x7a4a86), .mBuilding = HexColour(0xc3a5cb)},
    EraColours{.mMainBuilding = HexColour(0xc07a1e), .mBuilding = HexColour(0xe6c391)},
};

/// The width of a Lot's border in a Plan, in metres.
inline constexpr double kLotBorderWidthM = 0.4;

/// The width of a wall line in a Plan, in metres.
inline constexpr double kWallWidthM = 0.6;

/// The margin a Plan shows around everything in a Layout, in metres.
inline constexpr double kLayoutMarginM = 10.0;

/// A Plan of `layout` in the style of `options`, each shape in its layer, from the bottom up.
///
/// PlanStyle::Coloured draws one area for each District (layer `districts`), one for the land of
/// all streets (StreetLand, layer `streets`), one for each Block and one for each piece of open
/// land in the colour of its kind (layer `blocks`), one stroke with the borders of all Lots and
/// one with all wall lines (layer `lots`), then one area for each Footprint, in the colour of its
/// BuildingPart, and a Main Building on a Lot with an Amenity in a colour of its own (layer
/// `buildings`). PlanStyle::BlackPlan draws only the Footprints, and PlanStyle::ByEra the land of
/// the streets and the Footprints, each in the colour of the Era of the District that its Lot's
/// Block lies in. Each District, Block, piece of open land and Footprint is a shape of its own
/// because the rings of one area shape cancel each other where they overlap: that is how a hole
/// shows, and it must not happen between two elements.
///
/// Every style shows the same area: every point of the Layout and of its streets' land, with
/// kLayoutMarginM around them, so an empty Layout shows 20 m × 20 m around the origin. With
/// `options.mScaleBar`, AddScaleBar then adds a scale bar below it (layer `scale-bar`).
///
/// When StreetLand fails, which is our bug, it logs an error under `LogSource::Plan` to `logSink`,
/// if there is one, and leaves the streets' land out. Preconditions: the Layout's streets meet
/// StreetLand's preconditions and each Footprint names a Lot of the Layout; for PlanStyle::ByEra,
/// each Lot also names a Block of the Layout, and each Block a District.
[[nodiscard]] Plan DrawLayout(const Layout& layout, LogSink* logSink = nullptr,
                              const DrawOptions& options = {}) noexcept;

} // namespace CityGrammar::Detail
