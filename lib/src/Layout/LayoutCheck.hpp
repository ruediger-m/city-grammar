#pragma once

#include "Layout/Layout.hpp"

#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// The check every generated Layout has to pass, whatever its seed: it finds basic mistakes, so the
// tests of each generation step can call it. First it checks the data itself, which the geometry
// functions need to be sound; only when that has no mistakes does it look at the geometry.
//
// Adding a check: give its mistakes a LayoutMistake::Kind, at the end of the data mistakes or of
// the geometry ones, a line in Describe, and a function in the list of LayoutCheck.cpp.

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
        /// District, a Lot's Block or partner, a Footprint's Lot or Main Building, or the Block or
        /// Lot of open land or of a wall line.
        IndexOutOfRange,
        /// mFirst has a point outside the grid limit. For a street, its land has to fit too: every
        /// point lies within the limit less twice its half width and kStreetReachGu.
        PointOutsideGridLimit,
        /// mFirst has a ring that isn't a simple polygon.
        RingNotSimple,
        /// mFirst has rings not in the canonical form a Layout keeps: none, a ring of fewer than
        /// three points, one that doesn't start at its lowest point, an outer ring that doesn't run
        /// counter-clockwise or a hole that doesn't run clockwise, or holes out of order.
        RingNotCanonical,
        /// Street or footpath mFirst has a centre line of fewer than two points.
        CentreLineTooShort,
        /// Street or footpath mFirst has the same point twice in a row on its centre line.
        CentreLineRepeatsPoint,
        /// Street or footpath mFirst has a half width of 0 or less.
        HalfWidthNotPositive,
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

        // The geometry.

        /// Footprints mFirst and mSecond overlap by more than rounding to the grid explains.
        BuildingsOverlap,
        /// Lot mFirst runs along the land of the streets for less than kMinStreetFrontM.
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

/// Every mistake CheckLayout finds in `layout`, sorted by kind and then by the elements they name,
/// each once; empty when there is none. The checks:
/// - The data: every LayoutMistake::Kind before BuildingsOverlap. When there are any of these, it
///   returns them alone, since the geometry functions need sound input. The rings of open land
///   and of water are checked as those of a Block, and the points of a wall line, a tree, a
///   footpath and the Centre against the grid limit. A footpath's centre line and half width are
///   checked as a street's, but its land needn't fit within the grid limit, since no geometry check
///   uses it.
/// - Buildings overlap: two Footprints whose common area keeps something after it has been shrunk
///   by kRoundingGu from every side. Neighbours may share a wall. Along a wall that runs along a
///   grid axis, an overlap of up to 4 grid units passes and one of 5 is a mistake. Along a slanted
///   wall, rounding moves this limit: in trials it lay between 2.6 and 7.2 grid units, so an
///   overlap of 1 cm is always found.
/// - A Lot doesn't reach a street: less than kMinStreetFrontM of its edge lies within
///   kStreetReachGu of the land of the streets (StreetLand). Along an edge that runs along a grid
///   axis, a gap of 3 grid units passes and one of 4 is a mistake. Along a slanted edge, rounding
///   moves this limit: in trials it lay between 2.2 and 4.3 grid units. The length is estimated as
///   half the perimeter of the part of the Lot within that reach, which adds the width of that
///   part: a front up to 4 grid units shorter than kMinStreetFrontM passes, and up to 6 in trials
///   with slanted edges.
/// - The streets don't connect: they don't form one network through the points their centre lines
///   share, or two centre lines cross or touch without such a point.
/// - A Footprint reaches outside its Lot: the part of it outside the Lot keeps something after it
///   has been shrunk by kRoundingGu from every side, as for buildings that overlap. Along a wall
///   that runs along a grid axis, 4 grid units outside pass and 5 are a mistake.
/// When Clipper2 fails, which on the grid is our bug (Geometry/Clipper.hpp), the check couldn't
/// show the elements sound, so it reports the mistake it was looking for.
[[nodiscard]] std::vector<LayoutMistake> CheckLayout(const Layout& layout) noexcept;

/// A mistake as one line of text that names the elements to look at, such as
/// "Footprint 0 and Footprint 1 overlap".
[[nodiscard]] std::string Describe(const LayoutMistake& mistake);

} // namespace CityGrammar::Detail
