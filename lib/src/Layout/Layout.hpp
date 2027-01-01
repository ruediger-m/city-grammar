#pragma once

#include "Basics/CopySafeVariant.hpp"
#include "Geometry/Grid.hpp"
#include "Ground/Trees.hpp"
#include "Rules/Facts.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// The Layout as data: the Phases, Districts, streets, Blocks, Lots, Footprints, open land, walls,
// trees, footpaths, water, Corner land, river, railway, Passages and station of a Settlement,
// before anything is 3D. Every generation step reads and writes it, so it holds only what the
// glossary names. It stays private until the spec decides what a host sees of a Layout.
//
// The rules every step keeps:
// - Elements name each other by their index in their list. New ones go at the end of their list,
//   so an index stays right when a later Phase adds more (ADR 0005).
// - Era and District Kind are text, not an enum: a new Era should mostly be a new Rule File.
// - Positions, widths and heights are in grid units, and rings are in the canonical form of
//   Geometry/Rings.hpp (ADR 0001). An area of one outer ring and any holes holds the outer ring,
//   counter-clockwise, first, then its holes, clockwise, sorted by their first points: each ring
//   canonical by itself, as BooleanAreas in Geometry/Clipper.hpp gives them.
// - Streets meet where their centre lines share a point. A street that crosses another one, or
//   ends at its side, holds that point in its centre line, and so does the other street. So whether
//   two streets meet is always an exact question.
// - Where a District borders on a street, its outline runs along that street's centre line.

namespace CityGrammar::Detail {

/// One Phase of a Settlement's growth: its Era, the Rank it ends with, and how many Main Buildings
/// it asked for and made.
struct Phase {
    /// The name of its Era, as its Rule File spells it.
    std::string mEra = {};
    /// Its Rank, one of the words of the fact `rank`: `village`, `small_town`,
    /// `middle_sized_town` or `big_city`.
    std::string mRank = "village";
    /// The number of Main Buildings it was asked for.
    std::uint32_t mMainBuildingsAsked = 0;
    /// The number of Main Buildings it made.
    std::uint32_t mMainBuildingsMade = 0;

    friend bool operator==(const Phase&, const Phase&) = default;
};

/// A part of a Settlement built in one Era and one District Kind.
struct District {
    /// Its outline: one outer ring, then any holes, because a District can lie around another one.
    Rings mOutline = {};
    /// The name of its Era, as its Rule File spells it: the same as that of its Phase.
    std::string mEra = {};
    /// The name of its District Kind, as its Era's Rule File spells it.
    std::string mDistrictKind = {};
    /// The index of the Phase that made it in Layout::mPhases.
    std::uint32_t mPhase = 0;

    friend bool operator==(const District&, const District&) = default;
};

/// A street: its centre line and how wide it is.
struct Street {
    /// Its centre line, at least two points. It holds every point where it meets another street.
    Path mCentreLine = {};
    /// Half its width with the pavements, in grid units, above 0.
    std::int64_t mHalfWidthGu = 0;
    /// Whether it is a Main Street.
    bool mIsMainStreet = false;
    /// Whether it is the green axis of a Contemporary District, which leads to its park.
    bool mIsGreenAxis = false;

    friend bool operator==(const Street&, const Street&) = default;
};

/// The land between streets, always inside one District.
struct Block {
    /// The index of its District in Layout::mDistricts.
    std::uint32_t mDistrict = 0;
    /// Its area: one outer ring, then any holes.
    Rings mArea = {};
    /// The Amenity that takes the whole Block, such as a green, a market square or a churchyard
    /// that Growth lays out; std::nullopt for a Block of Lots.
    std::optional<AmenityKind> mAmenity = std::nullopt;
    /// For an Amenity that takes several Blocks, such as a large cemetery: the index in
    /// Layout::mBlocks of the first Block it took, which stands for all of them when Amenities are
    /// counted. std::nullopt for that first Block and for every other Block.
    std::optional<std::uint32_t> mPartOf = std::nullopt;

    friend bool operator==(const Block&, const Block&) = default;
};

/// The result of a Choice that was rolled for a Lot before it was cut, kept so that Placement gets
/// the same one (#102).
struct KeptChoice {
    /// The name of the Choice, as its District Kind spells it.
    std::string mChoice = {};
    /// Its result, a number or a word: a NumberOrWord of Rules/Notation.hpp.
    CopySafeVariant<double, std::string> mResult = 0.0;

    friend bool operator==(const KeptChoice&, const KeptChoice&) = default;
};

/// What a Draw of the village edge gives, for the technique `strips` with `semi_detached`, in the
/// order of the words of the fact `lot.cut_for` after `none`.
enum class DrawKind : std::uint8_t {
    SingleHouse,
    /// A pair of semi-detached houses, two Lots of equal width.
    SemiDetached,
    SmallApartmentBuilding,
};

/// What the Draw that gave a Lot of the village edge gave it, which a Lot cut otherwise doesn't
/// have.
struct LotDraw {
    /// What the Lot was cut for: the source of the fact `lot.cut_for`. Each of the two Lots of a
    /// pair of semi-detached houses was cut for DrawKind::SemiDetached.
    DrawKind mCutFor = DrawKind::SingleHouse;
    /// Which way the Lot's front faces: the direction of the edge of the street front it was cut
    /// from, at the middle of the Lot along that front, in grid units. It runs as the Block's ring
    /// does there, so left to right as seen from the street, like the Lot's own edges at that
    /// street, and is never zero. Placement takes its front edge by it (FrameOfLot).
    GridPoint mFacing = {};

    friend bool operator==(const LotDraw&, const LotDraw&) = default;
};

/// A piece of a Block that is built on as one property.
struct Lot {
    /// The index of its Block in Layout::mBlocks.
    std::uint32_t mBlock = 0;
    /// Its area: one outer ring, then any holes, because a Block can stay whole as one Lot.
    Rings mArea = {};
    /// The index in Layout::mLots of its partner in a Pair, which names this Lot back; std::nullopt
    /// for a Lot that is a Pair by itself.
    std::optional<std::uint32_t> mPartner = std::nullopt;
    /// The Amenity the Lot is for; std::nullopt for an ordinary Lot. It is the source of the fact
    /// `lot.amenity`, which is `none` when this is empty.
    std::optional<AmenityKind> mAmenity = std::nullopt;
    /// The results of the Choices that were rolled for it before it was cut, each Choice once.
    /// Placement uses them and doesn't roll those Choices again, because asked with the facts of
    /// the cut Lot, such as another `centre.distance`, a Choice can take another case. Lots made
    /// by hand have none.
    std::vector<KeptChoice> mKeptChoices = {};
    /// What the Draw that gave it gave, for a Lot cut by Draws (AddLots); std::nullopt for any
    /// other Lot.
    std::optional<LotDraw> mDraw = std::nullopt;

    friend bool operator==(const Lot&, const Lot&) = default;
};

/// How a Footprint is roofed.
enum class RoofType : std::uint8_t {
    Flat,
    Gabled,
    Hipped,
    /// Steep below and flatter above.
    Mansard,
    /// Steep at the street, nearly flat behind.
    SteepToStreet,
};

/// What part of a group of buildings a Footprint is.
enum class BuildingPart : std::uint8_t {
    /// A building in its own right.
    MainBuilding,
    /// A wing that runs back from the side of a Main Building.
    SideWing,
    /// A building at the back of the Lot, behind its Main Building.
    RearBuilding,
    /// A garage.
    Garage,
    /// A shed.
    Shed,
    /// A bay: a small building on the side of another one, whose storeys, heights and roof it
    /// copies.
    Bay,
};

/// Which way a wall faces, in the order of the words of the fact `wall.faces`.
enum class WallFace : std::uint8_t {
    /// Towards the street.
    Street,
    /// Towards the courtyard or the garden behind.
    Courtyard,
    /// Towards a neighbour, as a shared wall does.
    Neighbour,
};

/// The rule that decided something about a Footprint, by name rather than by file position, so that
/// a new comment in a Rule File changes nothing. It is part of no hash of the Layout.
struct RuleSource {
    /// The name of the District Kind whose rules it is in, as its Era's Rule File spells it.
    std::string mDistrictKind = {};
    /// The Section it is in.
    Section mSection = Section::Placement;
    /// The name of the rule.
    std::string mName = {};
    /// The case of the rule that applied, counted from 0.
    std::uint32_t mCase = 0;

    friend bool operator==(const RuleSource&, const RuleSource&) = default;
};

/// The outline of a building on the ground, with its storeys, heights, roof and walls.
struct Footprint {
    /// The index of its Lot in Layout::mLots.
    std::uint32_t mLot = 0;
    /// Its outline: one canonical ring, counter-clockwise, without holes.
    Ring mOutline = {};
    /// For each edge of the outline, whether it is a wall shared with a neighbour. Edge i runs from
    /// point i to point i + 1 of the ring, the last one back to point 0, so there is one entry for
    /// each point.
    std::vector<bool> mSharedWalls = {};
    /// Its storeys above the ground, 1 or more.
    std::int32_t mStoreys = 1;
    /// The height of its eaves above the ground, in grid units.
    std::int64_t mEavesHeightGu = 0;
    /// How it is roofed.
    RoofType mRoofType = RoofType::Flat;
    /// What part of a group of buildings it is. It is a Main Building when this is
    /// BuildingPart::MainBuilding, and only then.
    BuildingPart mPart = BuildingPart::MainBuilding;
    /// For a Footprint that isn't a Main Building, the index in Layout::mFootprints of the Main
    /// Building it belongs to; std::nullopt for a Main Building.
    std::optional<std::uint32_t> mMainBuilding = std::nullopt;
    /// The slope of its roof as a rise over a run, 0 for a flat roof.
    double mRoofPitch = 0.0;
    /// The height of its ground floor above the ground, in grid units.
    std::int64_t mBaseHeightGu = 0;
    /// The height of its ground floor, in grid units.
    std::int64_t mGroundFloorHeightGu = 0;
    /// The height of each storey above the ground floor, in grid units.
    std::int64_t mStoreyHeightGu = 0;
    /// For each edge of the outline, numbered as for mSharedWalls, which way its wall faces.
    std::vector<WallFace> mFaces = {};
    /// For each edge of the outline, numbered as for mSharedWalls: for a shared wall, the eaves
    /// height of the neighbour in grid units, because the part above it is a bare fire wall;
    /// std::nullopt for any other wall.
    std::vector<std::optional<std::int64_t>> mNeighbourEavesGu = {};
    /// The key that the building's Choices per building are rolled with, so that the Buildings step
    /// can roll them again the same way.
    std::uint64_t mBuildingKey = 0;
    /// The rule that placed it, which the app shows when a person clicks the building. It is no
    /// file position, so a new comment in a Rule File changes nothing, and it is part of no hash of
    /// the Layout.
    RuleSource mPlacedBy = {};
    /// The rule that gave it its storeys, which the app shows when a person clicks the building. It
    /// is no file position, so a new comment in a Rule File changes nothing, and it is part of no
    /// hash of the Layout.
    RuleSource mStoreysFrom = {};

    friend bool operator==(const Footprint&, const Footprint&) = default;
};

/// What kind of open land a piece is.
enum class OpenLandKind : std::uint8_t {
    /// A lawn, a park or a green.
    Green,
    /// A courtyard.
    Courtyard,
    /// A playground.
    Playground,
    /// A garden. No Shape makes one yet.
    Garden,
    /// A paved square, such as a market square.
    Square,
};

/// A piece of the open land of a Lot or a Block.
struct OpenLand {
    /// What kind it is.
    OpenLandKind mKind = OpenLandKind::Green;
    /// The index of its Block in Layout::mBlocks.
    std::uint32_t mBlock = 0;
    /// The index of its Lot in Layout::mLots; std::nullopt for open land of the Block that belongs
    /// to no Lot.
    std::optional<std::uint32_t> mLot = std::nullopt;
    /// Its area: one outer ring, then any holes.
    Rings mArea = {};

    friend bool operator==(const OpenLand&, const OpenLand&) = default;
};

/// The line of a wall on open land, such as one around a courtyard. A gate is a gap between two
/// lines.
struct WallLine {
    /// The index of its Block in Layout::mBlocks.
    std::uint32_t mBlock = 0;
    /// The index of its Lot in Layout::mLots; std::nullopt for a wall of the Block that belongs to
    /// no Lot.
    std::optional<std::uint32_t> mLot = std::nullopt;
    /// The line, at least two points.
    Path mLine = {};

    friend bool operator==(const WallLine&, const WallLine&) = default;
};

/// The smallest radius of a tree's crown, in metres.
inline constexpr double kMinCrownRadiusM = 1.6;

/// The largest radius of a tree's crown, in metres.
inline constexpr double kMaxCrownRadiusM = 3.4;

/// The share of trees whose model is TreeModel::Light; the others are TreeModel::Dark.
inline constexpr double kLightTreeShare = 0.5;

/// A tree.
struct Tree {
    /// Where its trunk stands.
    GridPoint mPlace = {};
    /// The radius of its crown in grid units, from kMinCrownRadiusM to kMaxCrownRadiusM, each
    /// rounded to the grid.
    std::int64_t mCrownRadiusGu = 0;
    /// Its model.
    TreeModel mModel = TreeModel::Light;

    friend bool operator==(const Tree&, const Tree&) = default;
};

/// A footpath. It is no street: it is not part of StreetLand, and no Lot has to reach one.
struct Footpath {
    /// Its centre line, at least two points, none twice in a row.
    Path mCentreLine = {};
    /// Half its width, in grid units, above 0.
    std::int64_t mHalfWidthGu = 0;

    friend bool operator==(const Footpath&, const Footpath&) = default;
};

/// What kind of Corner land a piece is.
enum class CornerLandKind : std::uint8_t {
    /// A small square at the sharply pointed corner of a Block, with trees.
    SmallSquare,
    /// A corner of a Block cut off straight.
    CutOff,
};

/// A piece of Corner land: what a corner of a Block lost to the street. It belongs to the land of
/// the streets from then on, so that the houses beside it face it.
struct CornerLand {
    /// What kind it is.
    CornerLandKind mKind = CornerLandKind::CutOff;
    /// Its area: one outer ring, then any holes.
    Rings mArea = {};

    friend bool operator==(const CornerLand&, const CornerLand&) = default;
};

/// One of the two lines: the river or the railway.
enum class LineKind : std::uint8_t {
    River,
    Railway,
};

/// The river, as a Layout keeps it. Growth lays it out (Growth/RiverAndRailway.hpp).
struct River {
    /// Its centre line, at least two points, none twice in a row.
    Path mCentreLine = {};
    /// The width of the water, in grid units, above 0.
    std::int64_t mWaterWidthGu = 0;
    /// The water: one outer ring, then any holes.
    Rings mWater = {};
    /// All the land it takes, the water and the Bank on both sides: one outer ring, then any holes.
    Rings mLand = {};

    friend bool operator==(const River&, const River&) = default;
};

/// The railway, as a Layout keeps it. Growth lays it out (Growth/RiverAndRailway.hpp). How wide it
/// shows, and whether it runs on an embankment, follows from the Rank (LookOfLines).
struct Railway {
    /// Its centre line, at least two points, none twice in a row.
    Path mCentreLine = {};
    /// All the land it takes: one outer ring, then any holes.
    Rings mLand = {};

    friend bool operator==(const Railway&, const Railway&) = default;
};

/// A Passage: where a street crosses the river or the railway. Its area is the land of the street
/// on the water, a bridge, or on the railway at the width of the embankment, whatever the Rank
/// (FindPassages in Layout/Passages.hpp).
struct Passage {
    /// The index of its street in Layout::mStreets.
    std::uint32_t mStreet = 0;
    /// The line it crosses.
    LineKind mLine = LineKind::River;
    /// Its area: one outer ring, then any holes.
    Rings mArea = {};

    friend bool operator==(const Passage&, const Passage&) = default;
};

/// The station, as a Layout keeps it: which Lot it takes, which wall of its building is the front,
/// and where its place is. Its square is the Block of that Lot, and its building that Lot's one
/// Main Building, each with the Amenity station (TakeOverStation in Placement/Station.hpp).
struct Station {
    /// The index of its Lot in Layout::mLots, which takes the whole of its Block.
    std::uint32_t mLot = 0;
    /// Which edge of the outline of its building is the front, which faces the street, numbered as
    /// for Footprint::mSharedWalls.
    std::uint32_t mFront = 0;
    /// The middle of the place, on the edge of the railway's land (StationPlace::mMiddle).
    GridPoint mMiddle = {};

    friend bool operator==(const Station&, const Station&) = default;
};

/// The Phases, Districts, streets, Blocks, Lots, Footprints, open land, walls, trees, footpaths,
/// water, Corner land, river, railway, Passages and station of a Settlement.
struct Layout {
    /// The Phases of its growth, the first one first.
    std::vector<Phase> mPhases = {};
    /// Where the Settlement started to grow: its Centre.
    GridPoint mCentre = {};
    std::vector<District> mDistricts = {};
    std::vector<Street> mStreets = {};
    std::vector<Block> mBlocks = {};
    std::vector<Lot> mLots = {};
    std::vector<Footprint> mFootprints = {};
    /// The open land of the Lots and Blocks: green, courtyards, playgrounds, gardens and squares.
    std::vector<OpenLand> mOpenLand = {};
    /// The lines of the walls on open land.
    std::vector<WallLine> mWalls = {};
    std::vector<Tree> mTrees = {};
    std::vector<Footpath> mFootpaths = {};
    /// The water, such as ponds: each an area of one outer ring, then any holes.
    std::vector<Rings> mWater = {};
    /// What the corners of Blocks lost to the streets: small squares and cut-off corners.
    std::vector<CornerLand> mCornerLand = {};
    /// The river, if there is one.
    std::optional<River> mRiver = std::nullopt;
    /// The railway, if there is one.
    std::optional<Railway> mRailway = std::nullopt;
    /// Whether the river and the railway lie in a Borough, which a Layout doesn't say otherwise:
    /// with the Rank, it decides how they look (LookOfLines). It means nothing without them.
    bool mLinesInBorough = false;
    /// Where the streets cross the river and the railway.
    std::vector<Passage> mPassages = {};
    /// The station, if there is one.
    std::optional<Station> mStation = std::nullopt;

    friend bool operator==(const Layout&, const Layout&) = default;
};

} // namespace CityGrammar::Detail
