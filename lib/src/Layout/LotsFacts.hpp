#pragma once

#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Rules/Evaluation.hpp"

#include <cstdint>
#include <string>

// The facts of Section::Lots, which the Lots step asks before it cuts a Lot and Placement asks
// again of the Lot it places.

namespace CityGrammar::Detail {

/// The facts of the Phase that cuts or places the Lots, those that are the same everywhere in it.
struct PhaseFacts {
    /// The Rank, one of the words of the fact `rank`.
    std::string mRank = "village";
    /// The Region, one of the words of the fact `region`.
    std::string mRegion = "north";
    /// The number of Main Buildings the Phase asks for, the fact `phase.main_buildings`.
    double mMainBuildings = 0.0;
    /// The number of Main Buildings asked for in this Phase and all Phases before it, the fact
    /// `settlement.main_buildings`.
    double mSettlementMainBuildings = 0.0;
};

/// Where the facts of a Lot are taken.
struct LotsFactsPoints {
    /// The Centre, which `centre.distance` is measured from.
    GridPoint mCentre = {};
    /// The point of the Lot that `centre.distance` is measured to.
    GridPoint mInLot = {};
    /// The point whose nearest street (NearestStreet) gives `street.main` and `street.width`.
    GridPoint mAtStreet = {};
};

/// `block.depth`: the extent of the outer ring `outline` at right angles to its longest side, the
/// first of them when two are as long, in metres. 0 for fewer than two points.
[[nodiscard]] double BlockDepthM(const Ring& outline) noexcept;

/// The facts of Section::Lots for a Lot of Block `block` of `layout`: those of `phase`,
/// `centre.distance` and the facts of the street from `points`, in metres, and `block.area` and
/// `block.depth` (BlockDepthM) of the Block. Where `layout` has no street, `street.main` is no and
/// `street.width` is 0. Precondition: `block` indexes a Block of `layout`.
[[nodiscard]] FactValues LotsFacts(const Layout& layout, std::uint32_t block,
                                   const PhaseFacts& phase, const LotsFactsPoints& points);

} // namespace CityGrammar::Detail
