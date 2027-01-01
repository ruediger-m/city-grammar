#pragma once

#include "Layout/Layout.hpp"

#include <compare>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The check every generated Layout has to pass, whatever its seed: it finds basic mistakes, so the
// tests of each generation step can call it. First it checks the data itself, which the geometry
// functions need to be sound; only when that has no mistakes does it look at the geometry.
// Beside it are the checks that need more than one Layout, or a table: that a later Phase keeps
// the older ones, and that storeys lie within a table.
//
// Adding a check: give its mistakes a LayoutMistake::Kind, at the end of its group, a line in
// Describe, and, for a check of CheckLayout, a function in the list of LayoutCheck.cpp. The groups
// are the data mistakes, the geometry ones, those of CheckOlderPhasesKept and those of
// CheckStoreys.

namespace CityGrammar::Detail {

/// The kinds of element a Layout holds, each in a list of its own.
enum class LayoutElement : std::uint8_t {
    District,
    Street,
    Block,
    Lot,
    Footprint,
    OpenLand,
    WallLine,
    Phase,
    Tree,
    Footpath,
    Water,
    /// The Centre, Layout::mCentre, which is no list: its index is always 0.
    Centre,
    CornerLand,
    /// The river, Layout::mRiver, which is no list: its index is always 0.
    River,
    /// The railway, Layout::mRailway, which is no list: its index is always 0.
    Railway,
    Passage,
    /// The station, Layout::mStation, which is no list: its index is always 0.
    Station,
};

/// An element of a Layout: its kind and its index in its list.
struct ElementIndex {
    LayoutElement mElement = LayoutElement::District;
    std::uint32_t mIndex = 0;

    friend auto operator<=>(const ElementIndex&, const ElementIndex&) = default;
};

/// A mistake that CheckLayout found, with the elements it concerns.
struct LayoutMistake {
    /// What the mistake is. Mistakes are reported in this order.
    enum class Kind : std::uint8_t {
        // The data itself. When there are any of these, the geometry isn't checked.

        /// mFirst names an element that isn't there, mSecond: a District's Phase, a Block's
        /// District or the first Block of its Amenity, a Lot's Block or partner, a Footprint's Lot
        /// or Main Building, the Block or Lot of open land or of a wall line, or the street or the
        /// line of a Passage.
        IndexOutOfRange,
        /// mFirst has a point outside the grid limit. For a street, its land has to fit too: every
        /// point lies within the limit less twice its half width and kStreetReachGu. So does the
        /// railway's band: every point lies within the limit less kEmbankmentWidthM.
        PointOutsideGridLimit,
        /// mFirst has a ring that isn't a simple polygon.
        RingNotSimple,
        /// mFirst has rings not in the canonical form a Layout keeps: none, a ring of fewer than
        /// three points, one that doesn't start at its lowest point, an outer ring that doesn't run
        /// counter-clockwise or a hole that doesn't run clockwise, or holes out of order.
        RingNotCanonical,
        /// Street, footpath, river or railway mFirst has a centre line of fewer than two points.
        CentreLineTooShort,
        /// Street, footpath, river or railway mFirst has the same point twice in a row on its
        /// centre line.
        CentreLineRepeatsPoint,
        /// Street or footpath mFirst has a half width of 0 or less.
        HalfWidthNotPositive,
        /// The river, mFirst, has water of a width of 0 or less.
        WaterWidthNotPositive,
        /// Footprint mFirst has fewer than one storey.
        TooFewStoreys,
        /// Footprint mFirst hasn't one shared-wall entry for each edge of its outline.
        SharedWallsNotOnePerEdge,
        /// Lot mFirst names itself as its partner.
        LotIsOwnPartner,
        /// Lot mFirst names Lot mSecond as its partner, but Lot mSecond doesn't name it back.
        PartnersNotMutual,
        /// Footprint mFirst is a Main Building, but names a Main Building it belongs to.
        MainBuildingBelongsToAnother,
        /// Footprint mFirst names Footprint mSecond as its Main Building, which isn't one.
        NotAMainBuilding,
        /// Footprint mFirst hasn't one entry of mFaces for each edge of its outline.
        FacesNotOnePerEdge,
        /// Footprint mFirst hasn't one entry of mNeighbourEavesGu for each edge of its outline.
        NeighbourEavesNotOnePerEdge,
        /// Wall line mFirst has fewer than two points.
        WallLineTooShort,
        /// Open land or wall line mFirst names Lot mSecond, which isn't in the Block it names.
        LotNotInItsBlock,
        /// Tree mFirst has a crown radius below kMinCrownRadiusM or above kMaxCrownRadiusM, each
        /// rounded to the grid.
        CrownRadiusOutOfRange,
        /// District mFirst has another Era than Phase mSecond, which made it.
        EraNotThatOfPhase,
        /// The station, mFirst, names Lot mSecond, which hasn't the Amenity station, or whose Block
        /// hasn't, or which doesn't take the whole of its Block.
        StationLotNotStation,
        /// The station, mFirst, names Lot mSecond, on which not exactly one building stands, a Main
        /// Building: none, another part, or a second one, such as a shed.
        StationBuildingsNotOne,
        /// The station, mFirst, names as its front an edge that the outline of its building,
        /// mSecond, hasn't.
        StationFrontNotAnEdge,

        // The geometry.

        /// Footprints mFirst and mSecond overlap by more than rounding to the grid explains.
        BuildingsOverlap,
        /// Lot mFirst runs along the land of the streets for less than kMinStreetFrontM, and isn't
        /// the Lot of an Amenity that takes the whole Block of an Amenity.
        LotAwayFromStreets,
        /// Street mSecond has no connection to street mFirst, the first street of the Layout,
        /// through points that centre lines share. Reported once for each network apart from
        /// street 0's, by its first street.
        StreetsNotConnected,
        /// The centre lines of streets mFirst and mSecond cross, touch or run along each other
        /// other than at a point that both hold.
        StreetsMeetWithoutSharedPoint,
        /// Footprint mFirst reaches outside Lot mSecond, its own, by more than rounding to the grid
        /// explains.
        FootprintOutsideLot,
        /// Footprint mFirst covers more than kMaxBuildingOnLandSquareM of the land of the streets.
        BuildingOnStreet,
        /// Footprint mFirst covers more than kMaxBuildingOnLandSquareM of District mSecond, which
        /// an older Phase made than the one that made the Footprint's own District.
        BuildingOnOlderPhase,
        /// Lots mFirst and mSecond overlap by more than rounding to the grid explains.
        LotsOverlap,
        /// Blocks mFirst and mSecond overlap by more than rounding to the grid explains.
        BlocksOverlap,
        /// Phase mFirst made no District.
        PhaseWithoutDistrict,
        /// District mFirst, made by a Phase after the first, isn't connected to a District of an
        /// earlier Phase, neither directly nor through Districts of its own Phase.
        DistrictApart,
        /// Block mFirst is larger than kMaxBlockSquareM.
        BlockTooLarge,
        /// Corner land mFirst and Block mSecond overlap by more than rounding to the grid explains.
        CornerLandOverlapsBlock,
        /// Footprint mFirst overlaps the land of mSecond, the river or the railway, by more than
        /// rounding to the grid explains.
        BuildingOnRiverOrRailway,
        /// Block mFirst reaches into the land of mSecond, the river or the railway, by more than
        /// kMaxBlockOnLinesSquareM.
        BlockOnRiverOrRailway,

        // Found by CheckOlderPhasesKept, which compares two Layouts.

        /// Element mFirst of the older Layout is another in the newer one.
        ElementChanged,
        /// Element mFirst of the older Layout isn't in the newer one.
        ElementMissing,
        /// The newer Layout has a river, mFirst, that the older one hadn't. A later Phase may add
        /// a railway, but no river.
        RiverAdded,

        // Found by CheckStoreys, against a table.

        /// District mFirst has a District Kind that the table lacks.
        DistrictKindNotInTable,
        /// District mFirst has a District Kind whose row lacks the Rank of Phase mSecond, which
        /// made it.
        RankNotInTable,
        /// Footprint mFirst, a Main Building, has storeys outside the range that the table gives
        /// for District mSecond, the one it stands in.
        StoreysOutsideTable,
    };

    Kind mKind = Kind::IndexOutOfRange;
    ElementIndex mFirst = {};
    /// The second element, for a mistake that concerns two.
    std::optional<ElementIndex> mSecond = std::nullopt;

    friend auto operator<=>(const LayoutMistake&, const LayoutMistake&) = default;
};

/// What rounding to the grid can leave between elements that should meet exactly, in grid units,
/// about 2 mm. So much overlap between neighbours, or so much gap between a Lot and its street, is
/// not a mistake. CheckLayout says how much more it lets pass.
inline constexpr std::int64_t kRoundingGu = 2;

/// How much of a Lot's edge has to run along the land of the streets, in metres. An estimate.
inline constexpr double kMinStreetFrontM = 1.0;

/// How far the land of the streets is grown to find the Lots along it, in grid units: twice
/// kRoundingGu, so that a gap of kRoundingGu still leaves a band of Lot that the rounding of a
/// slanted offset doesn't close. So this, not kRoundingGu, is about where a gap becomes a mistake.
inline constexpr std::int64_t kStreetReachGu = 2 * kRoundingGu;

/// How much of the land of the streets, or of an older Phase's District, a Footprint may cover, in
/// square metres.
inline constexpr std::int64_t kMaxBuildingOnLandSquareM = 1;

/// How large a Block may be, in square metres: 5 ha.
inline constexpr std::int64_t kMaxBlockSquareM = 50'000;

/// How far a Block may reach into the land of the river or the railway, in square metres.
inline constexpr std::int64_t kMaxBlockOnLinesSquareM = 50;

/// Whether a Block of `area`, less its holes, is larger than kMaxBlockSquareM, compared exactly.
[[nodiscard]] bool IsBlockTooLarge(std::span<const Ring> area);

/// Every mistake CheckLayout finds in `layout`, sorted by kind and then by the elements they name,
/// each once; empty when there is none. The checks:
/// - The data: every LayoutMistake::Kind before BuildingsOverlap. When there are any of these, it
///   returns them alone, since the geometry functions need sound input. The rings of open land,
///   of water and of Corner land are checked as those of a Block, and the points of a wall line, a
///   tree, a footpath and the Centre against the grid limit. A footpath's centre line and half
///   width are checked as a street's, but its land needn't fit within the grid limit, since no
///   geometry check uses it. The rings of the river, the railway and the Passages are checked as
///   those of a Block, and the centre lines of the river and the railway as a street's: the
///   railway's band, at most kEmbankmentWidthM (Layout/Passages.hpp) wide, has to fit within the
///   grid limit, as a street's land does. The river's water has a width above 0. A Passage names a
///   street of the Layout, and a line that it has. The station names a Lot of the Layout, with the
///   Amenity station, that takes the whole of its Block, which has that Amenity too, with exactly
///   one building, a Main Building, whose outline has the edge that the station names as its front;
///   and the middle of its place lies within the grid limit. Its square and its building are
///   checked as any other Block and Footprint.
/// - Buildings overlap: two Footprints whose common area keeps something after it has been shrunk
///   by kRoundingGu from every side. Neighbours may share a wall. Along a wall that runs along a
///   grid axis, an overlap of up to 4 grid units passes and one of 5 is a mistake. Along a slanted
///   wall, rounding moves this limit: in trials it lay between 2.6 and 7.2 grid units, so an
///   overlap of 1 cm is always found.
/// - A Lot doesn't reach a street: less than kMinStreetFrontM of its edge lies within
///   kStreetReachGu of the land of the streets (StreetLandOf, Corner land included). Along an edge
///   that runs along a grid axis, a gap of 3 grid units passes and one of 4 is a mistake. Along a
///   slanted edge, rounding moves this limit: in trials it lay between 2.2 and 4.3 grid units. The
///   length is estimated as half the perimeter of the part of the Lot within that reach, which adds
///   the width of that part: a front up to 4 grid units shorter than kMinStreetFrontM passes, and
///   up to 6 in trials with slanted edges. The Lot of an Amenity that takes the whole Block of an
///   Amenity (Lot::mAmenity and Block::mAmenity, with the same mArea), such as a churchyard on the
///   green, needn't reach one: it is reached across the open land around it. A Lot that takes only
///   a part of such a Block, such as a town hall on its market square, has to.
/// - The streets don't connect: they don't form one network through the points their centre lines
///   share, or two centre lines cross or touch without such a point.
/// - A Footprint reaches outside its Lot: the part of it outside the Lot keeps something after it
///   has been shrunk by kRoundingGu from every side, as for buildings that overlap. Along a wall
///   that runs along a grid axis, 4 grid units outside pass and 5 are a mistake.
/// - A building stands on a street or on older land: the common area of a Footprint with the land
///   of the streets (StreetLandOf), or with a District that an older Phase made than its own
///   District's, is above kMaxBuildingOnLandSquareM. Older means a smaller index in
///   Layout::mPhases. The areas are compared exactly, as twice square grid units (ADR 0001).
/// - Lots overlap, or Blocks overlap: as for buildings that overlap.
/// - A Phase doesn't join the Settlement: a Phase made no District, or a District of a Phase after
///   the first isn't connected to one of an earlier Phase. It is connected when it touches one, or
///   touches a connected District of its own Phase. The chain runs only through its own Phase, so
///   a District that only a later Phase connects is a mistake. Each District apart is reported.
///   Two Districts touch when they share an edge or a point, up to kRoundingGu: along an edge that
///   runs along a grid axis, a gap of 2 grid units passes and one of 3 is a mistake.
/// - A Block is too large: its area, less its holes, is above kMaxBlockSquareM, compared exactly.
///   That holds for a Block with an Amenity too.
/// - Corner land overlaps a Block: as for buildings that overlap.
/// - A building stands on the land of the river or the railway: as for buildings that overlap.
/// - A Block reaches into the land of the river or the railway: their common area is above
///   kMaxBlockOnLinesSquareM, compared exactly.
/// When Clipper2 fails, which on the grid is our bug (Geometry/Clipper.hpp), the check couldn't
/// show the elements sound, so it reports the mistake it was looking for.
[[nodiscard]] std::vector<LayoutMistake> CheckLayout(const Layout& layout) noexcept;

/// Every element of `before` that `after` doesn't keep, sorted by kind and then by element, as
/// CheckLayout sorts them; empty when `after` keeps them all. It compares list by list, the Phases,
/// the Centre, the Corner land and the Passages included: the element at each index of `before` has
/// to be equal to the one at the same index of `after`. It is ElementChanged when it isn't, and
/// ElementMissing when `after` has no element at that index. Elements that `after` adds at the end
/// of a list are no mistake, since a later Phase adds what it makes there (ADR 0005). A river or a
/// railway of `before` has to be in `after` as it is, and so does whether they lie in a Borough,
/// or each of them is ElementChanged; one that `after` lacks is ElementMissing. A railway that
/// `after` adds is no mistake, but a river is RiverAdded. So is a station that `after` adds, but
/// one of `before` has to be in `after` as it is. It doesn't throw, but isn't noexcept: comparing a
/// Lot compares the std::variant of its kept Choices, which the standard library does through
/// std::get, so clang-tidy's bugprone-exception-escape can't show that nothing escapes.
[[nodiscard]] std::vector<LayoutMistake> CheckOlderPhasesKept(const Layout& before,
                                                              const Layout& after);

/// The lowest and the highest storeys a Main Building may have.
struct StoreysRange {
    std::int32_t mLowest = 1;
    std::int32_t mHighest = 1;

    friend bool operator==(const StoreysRange&, const StoreysRange&) = default;
};

/// The storeys that the Main Buildings of each District Kind may have at each Rank: by the name of
/// the District Kind, as its Era's Rule File spells it, and then by the word of the Rank, as
/// Phase::mRank holds it.
using StoreysTable =
    std::map<std::string, std::map<std::string, StoreysRange, std::less<>>, std::less<>>;

/// Every mistake CheckStoreys finds in `layout` against `table`, sorted as CheckLayout sorts them;
/// empty when there is none:
/// - The data mistakes of CheckLayout, alone when there are any, since the others need sound
///   indices.
/// - DistrictKindNotInTable for each District whose District Kind the table lacks, and
///   RankNotInTable for each whose row in it lacks the Rank of its Phase.
/// - StoreysOutsideTable for each Main Building on a Lot without an Amenity whose storeys lie
///   outside the range of its District's Kind and its Phase's Rank. Other parts of a building, and
///   the buildings of an Amenity, may have any storeys.
[[nodiscard]] std::vector<LayoutMistake> CheckStoreys(const Layout& layout,
                                                      const StoreysTable& table) noexcept;

/// A mistake as one line of text that names the elements to look at, such as
/// "Footprint 0 and Footprint 1 overlap".
[[nodiscard]] std::string Describe(const LayoutMistake& mistake);

} // namespace CityGrammar::Detail
