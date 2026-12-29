#pragma once

#include "Geometry/Grid.hpp"
#include "Placement/LotFrame.hpp"
#include "Placement/Placement.hpp"
#include "Rules/RuleFile.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

// The shared courtyard of a Block that stays whole in the Contemporary Era: a playground, the
// footpaths that lead to it from the gaps in the edge, and trees. Placement lays it out once the
// buildings of the Block stand, so no rule of a Rule File says anything about it.

namespace CityGrammar::Detail {

/// The sides of a playground, in metres: 150 square metres.
inline constexpr double kPlaygroundLongM = 12.5;
inline constexpr double kPlaygroundShortM = 12.0;
/// The spacing of the grid of places a playground is tried at, in metres.
inline constexpr double kPlaygroundGridM = 4.0;
/// How far a playground keeps from every building and from the edge of its Block, in metres.
inline constexpr double kPlaygroundFromBuildingM = 3.0;
inline constexpr double kPlaygroundFromEdgeM = 8.0;

/// The width of a footpath, in metres.
inline constexpr double kFootpathWidthM = 2.4;
/// The spacing of the places a footpath may start at along a side at a street, and how far they
/// keep from each end of the side, in metres.
inline constexpr double kFootpathStepM = 3.0;
inline constexpr double kFootpathFromCornerM = 6.0;
/// How far the centre line of a footpath keeps from every building, in metres.
inline constexpr double kFootpathFromBuildingM = 2.5;
/// How far the start of a footpath keeps from the start of every other, in metres.
inline constexpr double kFootpathApartM = 32.0;
/// The most footpaths a shared courtyard has.
inline constexpr std::size_t kMostFootpaths = 4;

/// The area of a Block for each tree that is tried, in square metres, and how many times each is.
inline constexpr double kSquareMPerTree = 260.0;
inline constexpr std::size_t kTriesPerTree = 3;
/// How far a tree stands from the edge of its Block, from every building, from the playground,
/// from the centre line of every footpath and from every other tree, in metres.
inline constexpr double kTreeFromEdgeM = 2.0;
inline constexpr double kTreeFromBuildingM = 4.0;
inline constexpr double kTreeFromPlaygroundM = 2.0;
inline constexpr double kTreeFromFootpathM = 2.6;
inline constexpr double kTreeFromTreeM = 6.0;
/// The smallest and the largest crown radius of a tree of a shared courtyard, in metres.
inline constexpr double kSharedCourtyardCrownMinM = 2.2;
inline constexpr double kSharedCourtyardCrownMaxM = 3.4;

/// The questions whose answers are drawn for each tree of a shared courtyard
/// (StreamId::SharedCourtyard).
enum class SharedCourtyardRoll : std::uint8_t {
    /// Where it is tried along `across` of the Block's frame.
    Across,
    /// Where it is tried along `back`.
    Back,
    /// The radius of its crown.
    CrownRadius,
    /// Its model.
    Model,
};

/// Whether District Kind `kind` has `whole_block` as the technique of its `lots`, a plain word.
[[nodiscard]] bool CutsWholeBlocks(const DistrictKind& kind) noexcept;

/// The frame a shared courtyard is laid out in: that of the outer ring `outline` of its Block,
/// canonical and counter-clockwise, whose front is its longest side, the first of them when two are
/// as long (FrameOfEdge). Precondition: `outline` has at least three points.
[[nodiscard]] LotFrame SharedCourtyardFrame(const Ring& outline) noexcept;

/// The playground at the place (`across`, `back`) of the grid of `frame`: the rectangle whose
/// middle lies kPlaygroundGridM times `across` along `across` and times `back` along `back`, with
/// its kPlaygroundLongM side along `across` when `along`, else along `back`. Each corner is
/// rounded to the grid by itself (LotFrame::ToGrid), and the ring is canonical.
[[nodiscard]] Ring PlaygroundAt(const LotFrame& frame, std::int64_t across, std::int64_t back,
                                bool along);

/// Where a shared courtyard is laid out.
struct SharedCourtyardSite {
    /// The Lot, a whole Block, by its index in Layout::mLots.
    std::uint32_t mLot = 0;
    /// Its Block, by its index in Layout::mBlocks.
    std::uint32_t mBlock = 0;
    /// The Lot's area: one outer ring, canonical and counter-clockwise, then any holes.
    std::span<const Ring> mArea = {};
    /// The edges of the outer ring at a street, as StreetEdges gives them.
    std::span<const std::size_t> mStreetEdges = {};
    /// The Settlement's seed.
    std::uint64_t mSeed = 0;
};

/// Lays out the shared courtyard of `site` on what Placement made of it, `placement`: cuts a
/// playground out of its green land, and adds the footpaths and the trees.
///
/// The playground, open land of the kind OpenLandKind::Playground and no Amenity, is the first that
/// fits of the places of the grid of SharedCourtyardFrame (PlaygroundAt), both ways round, the
/// place whose middle lies nearest the centroid of the Lot first, then the one along `across`, then
/// the smaller `back`, then the smaller `across`. It fits when it lies wholly on the green land of
/// `placement`, at least kPlaygroundFromEdgeM from every edge of the Lot and
/// kPlaygroundFromBuildingM from every building, all decided exactly. It is cut out of the green
/// piece it lies in, and stands after the green land and the courtyards in the open land. When none
/// fits, or Clipper2 fails, which on the grid is our bug, there is no playground and no footpath.
///
/// A footpath may start every kFootpathStepM along each edge at a street, at least
/// kFootpathFromCornerM from either end of it, rounded to the grid. Its centre line runs straight
/// towards the middle of the playground and ends where it meets the playground's edge, rounded to
/// the grid. It counts when its centre line keeps at least kFootpathFromBuildingM from every
/// building, and it lies on the green land, half its width from all other open land but the
/// playground and from every edge of the Lot but the one it starts on, so it never leaves the Lot
/// at an inward corner, decided exactly. Of those, the one with the most room, the least distance
/// from its centre line to a building in metres as a `double` of `+ - * /` and `sqrt`, is taken
/// first, of equal ones the shortest, then the first in the order of the edges and along each, and
/// each next one only when its start lies at least kFootpathApartM from the start of every one
/// taken, up to kMostFootpaths. Each is kFootpathWidthM wide.
///
/// Then a tree is tried for each kSquareMPerTree of the Lot's area, rounded, and each up to
/// kTriesPerTree times, until it stands, at a place drawn over the extent of the frame. It stands
/// when it lies inside the green land, at least kTreeFromEdgeM from every edge of the Lot,
/// kTreeFromBuildingM from every building, kTreeFromPlaygroundM from the playground,
/// kTreeFromFootpathM from the centre line of every footpath and kTreeFromTreeM from every tree
/// before it, all exactly. Its crown radius lies from kSharedCourtyardCrownMinM to
/// kSharedCourtyardCrownMaxM, and it has either model, half each. Every random value comes from
/// Hash with the seed, StreamId::SharedCourtyard, the Block, the number of the tree, the number of
/// its try and a SharedCourtyardRoll.
///
/// Changes nothing else of `placement`. Preconditions: `site.mArea` is the area of the Lot that
/// `placement` was made for, and every point lies within the grid limit.
void AddSharedCourtyard(LotPlacement& placement, const SharedCourtyardSite& site);

} // namespace CityGrammar::Detail
