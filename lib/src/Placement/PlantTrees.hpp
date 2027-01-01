#pragma once

#include "Growth/Directions.hpp"
#include "Layout/Layout.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

// The trees of a Pre-industrial District, as the prototype places them: orchards on the farms,
// and trees in the churchyard and on the green. Every random value comes from
// Hash(seed, StreamId::Trees, TreeSite, element, tree, TreeRoll) (ADR 0001).

namespace CityGrammar::Detail {

/// Where the trees of PlantTrees stand, the first word of their rolls after the stream. The numbers
/// go into Hash, so each keeps its own, and new ones go at the end (ADR 0001).
enum class TreeSite : std::uint8_t {
    /// An orchard on a farm's Lot, keyed by the Lot.
    Orchard = 0,
    /// A churchyard, keyed by its Block.
    Churchyard = 1,
    /// A green, keyed by its Block.
    Green = 2,
    /// A square of FurnishAmenityLand, keyed by its Block.
    Square = 3,
    /// A park of FurnishAmenityLand, keyed by its Block.
    Park = 4,
    /// A cemetery of FurnishAmenityLand, keyed by its Block.
    Cemetery = 5,
    /// A playground of AddLotAmenities, keyed by its Lot.
    Playground = 6,
    /// The square of a station, keyed by its Block (TakeOverStation in Placement/Station.hpp).
    Station = 7,
    /// The green axis of PlantAxisTrees, keyed by its street.
    GreenAxis = 8,
};

/// The questions whose answers are drawn for each tree of PlantTrees. The numbers go into Hash, so
/// each keeps its own, and new ones go at the end (ADR 0001).
enum class TreeRoll : std::uint8_t {
    /// Where it is tried along the width of its Lot, across the green, or across the longest edge
    /// of a park.
    Across = 0,
    /// Where it is tried along the depth of its Lot.
    Back = 1,
    /// Whether it is planted at all, on the green.
    Chance = 2,
    /// The radius of its crown.
    CrownRadius = 3,
    /// Its model.
    Model = 4,
    /// Where it is tried along the longest edge of a park.
    Along = 5,
};

/// The Choice per Lot, and its word, that make a Lot a farm, which has an orchard.
inline constexpr std::string_view kFarmChoice = "use";
inline constexpr std::string_view kFarmWord = "farm";

/// An orchard: one tree is tried for each kOrchardSquareMPerTree of its Lot, rounded, up to
/// kMostOrchardTrees, at a place drawn from -kOrchardBeyondSide to 1 + kOrchardBeyondSide of the
/// Lot's width, and over kOrchardDepthM from kOrchardBehindM behind the deepest corner of a
/// building on the Lot, or kOrchardFrontM behind the front on a Lot without one.
inline constexpr double kOrchardSquareMPerTree = 170.0;
inline constexpr std::size_t kMostOrchardTrees = 26;
inline constexpr double kOrchardBeyondSide = 0.25;
inline constexpr double kOrchardDepthM = 60.0;
inline constexpr double kOrchardBehindM = 5.0;
inline constexpr double kOrchardFrontM = 2.0;

/// The trees of a churchyard: kChurchyardTrees, round the centroid of the churchyard at the steps
/// kChurchyardTreeSteps of the table of directions round the circle, kChurchyardTreeEastM to the
/// east and west and kChurchyardTreeNorthM to the north and south of it, as far as each direction
/// says. A tree stands at least kChurchyardTreeFromEdgeM inside the churchyard.
inline constexpr std::size_t kChurchyardTrees = 9;
inline constexpr std::array<std::size_t, kChurchyardTrees> kChurchyardTreeSteps = {
    0, 3, 5, 8, 11, 13, 16, 19, 21};
inline constexpr double kChurchyardTreeEastM = 19.0;
inline constexpr double kChurchyardTreeNorthM = 15.0;
inline constexpr double kChurchyardTreeFromEdgeM = 2.5;

/// The trees of a green: along its middle, every kGreenTreeStepM from kGreenTreeFromEndM after its
/// start to kGreenTreeFromEndM before its end, one tried on either side, at a distance from the
/// middle drawn up to kGreenTreeAsideM, with the chance kGreenTreeChance. A tree stands at least
/// kGreenTreeFromEdgeM inside the green.
inline constexpr double kGreenTreeStepM = 9.0;
inline constexpr double kGreenTreeFromEndM = 20.0;
inline constexpr double kGreenTreeAsideM = 19.3;
inline constexpr double kGreenTreeChance = 0.7;
inline constexpr double kGreenTreeFromEdgeM = 3.0;

/// How far a tree stands from every building, in an orchard, in a churchyard and on a green, and
/// from the water, in metres.
inline constexpr double kOrchardTreeFromBuildingM = 1.0;
inline constexpr double kChurchyardTreeFromBuildingM = 3.0;
inline constexpr double kGreenTreeFromBuildingM = 4.0;
inline constexpr double kTreeFromWaterM = 3.0;

/// Plants the trees of District `district` of `layout`, with every random value from `seed`, and
/// adds them at the end of Layout::mTrees (ADR 0005): first the orchards, Lot by Lot, then the
/// churchyards and the greens, Block by Block.
/// - An orchard stands on each Lot whose kept Choice kFarmChoice (Lot::mKeptChoices) is kFarmWord,
///   in the frame of the Lot (FrameOfLot), whose front is its longest edge at a street. A Lot
///   without one has none.
/// - A churchyard is a Block of the Amenity church.
/// - A green is a Block of the Amenity green, and its middle `greenMiddle`, in metres, which Growth
///   sketched (GrowthChoice::mGreenMiddle), from one end to the other. A green whose middle has
///   fewer than two points gets none.
/// A tree stands only where its trunk lies inside its Lot or Block, at least as far from its edge
/// as its place says, from every Footprint as its place says, and kTreeFromWaterM from the water,
/// and not on the land of the streets, all decided exactly. Its crown radius is drawn from
/// kMinCrownRadiusM to kMaxCrownRadiusM, and its model is TreeModel::Light for kLightTreeShare of
/// them, else TreeModel::Dark. When Clipper2 fails
/// to work out the land of the streets, which on the grid is our bug, no tree stands. Precondition:
/// `district` indexes a District of `layout`, and Placement has placed its Lots.
void PlantTrees(Layout& layout, std::uint32_t district, std::uint64_t seed,
                std::span<const PointM> greenMiddle);

} // namespace CityGrammar::Detail
