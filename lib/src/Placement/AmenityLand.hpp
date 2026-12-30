#pragma once

#include "Layout/Layout.hpp"

#include <cstdint>

// The open land of the squares, parks and cemeteries of the Gründerzeit: their trees, footpaths and
// walls, as the prototype lays them out. Every random value comes from
// Hash(seed, StreamId::Trees, TreeSite, Block, tree, TreeRoll) (ADR 0001).

namespace CityGrammar::Detail {

/// The rows of trees of a square: along every edge of the Block inset by kSquareTreeRowInsetM.
inline constexpr double kSquareTreeRowInsetM = 5.0;

/// The rows of trees of a cemetery: along every edge of the Block inset by
/// kCemeteryTreeRowInsetM.
inline constexpr double kCemeteryTreeRowInsetM = 4.0;

/// In a row of trees, one stands every kTreeRowStepM from the start of each edge, the last at
/// least kTreeRowFromEndM before its end.
inline constexpr double kTreeRowStepM = 9.0;
inline constexpr double kTreeRowFromEndM = 4.0;

/// A park: one tree is tried for each kParkSquareMPerTree of it, rounded, and kept when it stands
/// at least kParkTreeFromEdgeM inside the park.
inline constexpr double kParkSquareMPerTree = 110.0;
inline constexpr double kParkTreeFromEdgeM = 3.0;

/// The footpaths of a cemetery end kCemeteryFootpathFromEndM inside the Block's extent.
inline constexpr double kCemeteryFootpathFromEndM = 2.0;

/// The wall of a cemetery runs kCemeteryWallInsetM inside the Block's edge.
inline constexpr double kCemeteryWallInsetM = 0.5;

/// How far a tree keeps from the edge of a footpath, in metres: it stands at least half the
/// footpath's width and this far from its centre line.
inline constexpr double kAmenityTreeFromFootpathEdgeM = 1.0;

/// Furnishes the open land of the squares, parks and cemeteries of District `district` of
/// `layout`, with every random value from `seed`: Block by Block, in the order of
/// Layout::mBlocks, those whose Block::mAmenity is AmenityKind::Square, AmenityKind::Park or
/// AmenityKind::Cemetery. It adds their trees at the end of Layout::mTrees, their footpaths at the
/// end of Layout::mFootpaths and their walls at the end of Layout::mWalls, and changes nothing
/// that is already there (ADR 0005).
/// - A square gets rows of trees along every edge of its Block inset by kSquareTreeRowInsetM.
/// - A park gets one footpath through the centroid of its Block, along the direction of its
///   longest edge, from where that line first crosses the Block's outer ring to where it last
///   does, and round(area / kParkSquareMPerTree) trees tried, each drawn evenly within the
///   Block's extent along and across its longest edge.
/// - A cemetery gets two footpaths through the centroid of its Block, one along its longest edge
///   and one at right angles to it, each ending kCemeteryFootpathFromEndM inside the Block's
///   extent in its direction; rows of trees along every edge of the Block inset by
///   kCemeteryTreeRowInsetM; and a closed wall line round each ring of the Block inset by
///   kCemeteryWallInsetM, of the Block and no Lot.
/// A row of trees has one every kTreeRowStepM from the start of each edge, the last at least
/// kTreeRowFromEndM before its end. Each footpath is kFootpathWidthM wide. A tree stands only
/// where its trunk lies inside its Block, at least kChurchyardTreeFromBuildingM from every
/// Footprint and, as in PlantTrees, kTreeFromWaterM from the water, not on the land of the streets
/// (StreetLandOf, Corner land included), and at least half a footpath's width and
/// kAmenityTreeFromFootpathEdgeM from the centre line of every footpath that was there before and
/// of those of its Block, all decided exactly. Its crown radius and model are drawn as in
/// PlantTrees. Directions come from Growth/Directions.hpp, and lengths in metres only from
/// `+ - * /` and square roots (ADR 0001). When Clipper2 fails to work out the land of the streets
/// or an inset, which on the grid is our bug, nothing is added: none of the District, or none of
/// that row or wall. Precondition: `district` indexes a District of `layout`, and Placement has
/// placed its Footprints.
void FurnishAmenityLand(Layout& layout, std::uint32_t district, std::uint64_t seed);

} // namespace CityGrammar::Detail
