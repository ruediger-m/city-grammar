#pragma once

#include "Layout/Layout.hpp"
#include "Layout/Surroundings.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>

#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace CityGrammar::Detail {

/// The colour of a hexadecimal number such as 0xdfe5c3, red in its highest byte of three.
[[nodiscard]] constexpr Rgb8 HexColour(std::uint32_t hex) noexcept {
    return {.mRed = static_cast<std::uint8_t>((hex >> 16U) & 0xffU),
            .mGreen = static_cast<std::uint8_t>((hex >> 8U) & 0xffU),
            .mBlue = static_cast<std::uint8_t>(hex & 0xffU)};
}

using CityGrammar::PlanStyle;

/// What DrawLayout draws: the options of MakePlan.
using DrawOptions = PlanOptions;

/// Whether `style` is one of the values of PlanStyle, and not some other number cast to it, as a
/// host may pass.
[[nodiscard]] constexpr bool IsPlanStyle(PlanStyle style) noexcept {
    return style == PlanStyle::Coloured || style == PlanStyle::BlackPlan ||
           style == PlanStyle::ByEra;
}

/// The colours of the style PlanStyle::Coloured.
struct ColouredColours {
    /// The paper, which shows as fields.
    Rgb8 mPaper = {};
    Rgb8 mDistrict = {};
    Rgb8 mStreetLand = {};
    /// A Block without an Amenity.
    Rgb8 mBlock = {};
    /// Open land of the kind OpenLandKind::Courtyard.
    Rgb8 mCourtyard = {};
    /// Open land of the kinds OpenLandKind::Green and OpenLandKind::Garden, and a Block that is a
    /// green or a rain basin.
    Rgb8 mGreen = {};
    /// Open land of the kind OpenLandKind::Playground, and a Block that is a playground.
    Rgb8 mPlayground = {};
    /// Open land of the kind OpenLandKind::Square, and a Block with an Amenity that has no colour
    /// of its own here, such as a market square or the grounds of a town hall.
    Rgb8 mSquare = {};
    /// A Block that is a park.
    Rgb8 mPark = {};
    /// A Block that is a cemetery or a churchyard.
    Rgb8 mCemetery = {};
    Rgb8 mFootpath = {};
    Rgb8 mWater = {};
    Rgb8 mTree = {};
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
    .mSquare = HexColour(0xe9e2d2),
    .mPark = HexColour(0xbcd19a),
    .mCemetery = HexColour(0xc9d3b8),
    .mFootpath = HexColour(0xf6f2e8),
    .mWater = HexColour(0xa9c7d8),
    .mTree = HexColour(0x8fae72),
    .mLotBorder = HexColour(0xa99e86),
    .mWall = HexColour(0x7a6a58),
    .mMainBuilding = HexColour(0x8c3f2f),
    .mSideWing = HexColour(0xcf8a5b),
    .mRearBuilding = HexColour(0xe0b45a),
    .mGarageOrShed = HexColour(0xc9b99a),
    .mAmenityBuilding = HexColour(0x4c5b78),
};

/// The colour of open land of `kind` in the style PlanStyle::Coloured.
[[nodiscard]] Rgb8 ColouredColourOf(OpenLandKind kind) noexcept;

/// The colour in which a piece of Corner land of `kind` is drawn over the land of the streets in
/// the style PlanStyle::Coloured: that of open land of the kind OpenLandKind::Square for a small
/// square, and none for a cut-off corner, which shows as street.
[[nodiscard]] std::optional<Rgb8> ColouredColourOf(CornerLandKind kind) noexcept;

/// The colour of `block` in the style PlanStyle::Coloured: kColoured.mBlock without an Amenity, and
/// the colour of its Amenity with one. The spec for exporting a Settlement names colours for a
/// green, a park, a cemetery, a playground and a square, so a churchyard takes the cemetery's, a
/// rain basin the green's, and every other Amenity, a market square too, the square's.
[[nodiscard]] Rgb8 ColouredColourOf(const Block& block) noexcept;

/// The colours of the river and the railway in the style PlanStyle::Coloured, from the spec for the
/// river and the railway. The water takes kColoured.mWater, and the land of the streets on them
/// kColoured.mStreetLand.
struct LineColours {
    /// The Bank where it is a green strip.
    Rgb8 mBank = {};
    /// The Bank where it is a quay.
    Rgb8 mQuay = {};
    Rgb8 mRailwayLand = {};
    Rgb8 mEmbankment = {};
    /// The lines along both edges of the embankment.
    Rgb8 mEmbankmentEdge = {};
    Rgb8 mTrack = {};
};

/// The colours of the river and the railway in the style PlanStyle::Coloured.
inline constexpr LineColours kLineColours{
    .mBank = HexColour(0xd3dfb4),
    .mQuay = HexColour(0xe9e2d2),
    .mRailwayLand = HexColour(0xd9dcc0),
    .mEmbankment = HexColour(0xcfc7b8),
    .mEmbankmentEdge = HexColour(0x8d8471),
    .mTrack = HexColour(0x4f4a42),
};

/// How wide each track is drawn, in metres. How far apart their middles are is kTracksApartM.
inline constexpr double kTrackWidthM = 1.3;

/// The width of the lines along both edges of the embankment, in metres.
inline constexpr double kEmbankmentEdgeWidthM = 0.8;

/// The sides of a street under the embankment, drawn dashed: the width of the line, and the
/// length of each dash and of each gap, in metres.
inline constexpr double kStreetSideWidthM = 0.8;
inline constexpr double kDashM = 3.0;
inline constexpr double kDashGapM = 2.0;

/// How far inside the embankment the middle of an edge of a Passage has to lie to be drawn as a
/// side of its street, in metres: an edge along the edge of the embankment isn't one.
inline constexpr double kStreetSideWithinEmbankmentM = 1.0;

/// A line of a Plan, in metres.
using PlanLine = std::vector<Point>;

/// What a Plan in the style PlanStyle::Coloured shows of the river and the railway of a Layout,
/// each cut off at the Plan's area, and for a stroke at that area less half its width, so that
/// nothing reaches beyond it. Each area is one outer ring and any holes, or several of them.
struct LinesOnPlan {
    /// The Bank that is a green strip: the river's land without the water, the land of the streets
    /// and the quay.
    Rings mBank = {};
    /// The Bank that is a quay: with LinesLook::mQuay, the part of the Bank within the half width
    /// of the river's land plus kQuayBeyondHalfLandM of a District (BankOf).
    Rings mQuay = {};
    /// The river's water.
    Rings mWater = {};
    /// The railway's land without the land of the streets.
    Rings mRailwayLand = {};
    /// With LinesLook::mEmbankment, the visible railway (VisibleRailway).
    Rings mEmbankment = {};
    /// The platforms of the station, each by itself (PlatformsOf in Plan/Platforms.hpp).
    std::vector<Rings> mPlatforms = {};
    /// With LinesLook::mEmbankment, the lines along both of its edges.
    std::vector<PlanLine> mEmbankmentEdges = {};
    /// On the ground, the part of each Passage of the railway that lies on the visible railway
    /// (VisibleRailway), each by itself.
    std::vector<Rings> mRailwayPassagesOnGround = {};
    /// The middle lines of the two tracks, kTracksApartM apart.
    std::vector<PlanLine> mTracks = {};
    /// With LinesLook::mEmbankment, the dashes along the sides of each street under it: the edges
    /// of each Passage of the railway that run across the visible railway.
    std::vector<PlanLine> mStreetSides = {};
    /// The Passages of the river, its bridges, each by itself.
    std::vector<Rings> mBridges = {};
};

/// What a Plan in the style PlanStyle::Coloured shows of the river and the railway of `layout`,
/// cut off at the area DrawLayout shows, with `surroundings` if there are any. Empty without them,
/// and std::nullopt when Clipper2 fails, which is our bug. Preconditions: as for DrawLayout.
[[nodiscard]] std::optional<LinesOnPlan>
LinesOnPlanOf(const Layout& layout, const Surroundings* surroundings = nullptr) noexcept;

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

/// The colours of the Era of each of the Layout's Districts in the style PlanStyle::ByEra, by the
/// District's index. An Era of kErasWithColours has its own colours, from kColoursOfNamedEras. The
/// others take kColoursOfOtherEras in turn, in the order in which the Districts first name them.
/// The Plan and the legend both take their colours from here, so they always agree.
[[nodiscard]] std::vector<EraColours> EraColoursOfDistricts(const Layout& layout);

/// The width of a Lot's border in a Plan, in metres.
inline constexpr double kLotBorderWidthM = 0.4;

/// The width of a wall line in a Plan, in metres.
inline constexpr double kWallWidthM = 0.6;

/// The margin a Plan shows around everything in a Layout, in metres.
inline constexpr double kLayoutMarginM = 10.0;

/// A Plan of `layout` in the style of `options`, each shape in its layer, from the bottom up.
///
/// PlanStyle::Coloured draws one area for each District (layer `districts`), one for the land of
/// all streets with the Corner land (StreetLandOf, layer `streets`), one for each Block and one for
/// each piece of open land in the colour of its kind, each Block in the colour that
/// ColouredColourOf gives it, one for each small square of the Corner land in the colour of open
/// land of the kind OpenLandKind::Square, then one stroke for each footpath, as wide as it is
/// (layer `blocks`), one stroke with the borders of all Lots and one with all wall lines (layer
/// `lots`), one area for each piece of water, then the river and the railway as LinesOnPlan gives
/// them, in this order: the Bank, the quay, the river's water, the railway's land and the
/// embankment, as areas; each platform of the station as an area, in PlatformColourOf; the edges of
/// the embankment as one stroke; each Passage of the railway on the ground as an area; the tracks
/// as one stroke; the sides of the streets under the embankment as one stroke; and each bridge as
/// an area, in the colours of kLineColours, the water's and the land of the streets' (layer
/// `water-and-railway`), then one area for each Footprint, in the colour of its BuildingPart, and a
/// Main Building on a Lot with an Amenity in a colour of its own (layer `buildings`), and last a
/// dot for each tree, a stroke of one point as wide as its crown (layer `trees`). Footpaths lie on
/// the land of the Blocks, under the borders of the Lots. PlanStyle::BlackPlan draws only the
/// Footprints, and PlanStyle::ByEra the land of the streets and the Footprints, each in the colour
/// of the Era of the District that its Lot's Block lies in. Each District, Block, piece of open
/// land and Footprint is a shape of its own because the rings of one area shape cancel each other
/// where they overlap: that is how a hole shows, and it must not happen between two elements.
///
/// Every style shows the same area: every point of the Layout and of its streets' land, the place
/// of each tree and the centre line of each footpath among them, with
/// kLayoutMarginM around them, so an empty Layout shows 20 m × 20 m around the origin. The river,
/// the railway and the Passages don't count, because they reach kLineReachM from the Centre: they
/// are cut off at that area instead. With
/// `options.mScaleBar`, AddScaleBar then adds a scale bar below it (layer `scale-bar`).
///
/// When StreetLandOf fails, which is our bug, it logs an error under `LogSource::Plan` to
/// `logSink`, if there is one, and leaves the streets' land out; when LinesOnPlanOf fails, it does
/// the same and leaves the river and the railway out. Preconditions: the Layout's
/// streets meet StreetLand's preconditions and each Footprint names a Lot of the Layout; for
/// PlanStyle::ByEra, each Lot also names a Block of the Layout, and each Block a District.
///
/// With `surroundings`, the Plan of a Borough, PlanStyle::Coloured and PlanStyle::ByEra first draw
/// them as AddSurroundings does, at the very bottom, and the area grows so that it holds every
/// Block and building of them with a strength above 0 (SurroundingsOnPlan::mDrawn); the river and
/// the railway run on to its edge. The paper of PlanStyle::Coloured is then
/// kSurroundingsColours.mPaper instead of the fields. PlanStyle::BlackPlan leaves them out, and its
/// area stays as it is. Everything of the Layout is drawn in its own layers as without them. When
/// what they show can't be worked out, which is our bug, it logs an error and leaves them out.
///
/// When the host sets the flag `stop`, it returns soon with the shapes it has so far, perhaps
/// without its area and its scale bar, and logs nothing more: it looks at the flag before and
/// after the land of the streets, which is one call to Clipper2, between the pieces of the land of
/// the streets of the Surroundings, between the kinds of elements and every few hundred shapes of
/// one kind. The caller tells such a Plan from the flag.
[[nodiscard]] Plan DrawLayout(const Layout& layout, LogSink* logSink = nullptr,
                              const DrawOptions& options = {},
                              const std::atomic<bool>* stop = nullptr,
                              const Surroundings* surroundings = nullptr) noexcept;

} // namespace CityGrammar::Detail
