#pragma once

#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Ground/GroundMesh.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Surroundings.hpp"

#include <CityGrammar/Executor.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

// The Surroundings of a Borough in 3D: plain grey boxes on pale grey Blocks and streets. It is a
// part of section 6 of the spec for 3D buildings (#95), pulled forward.

namespace CityGrammar::Detail {

/// How high a building of the Surroundings is for each storey, and above them for its roof, in
/// metres.
inline constexpr double kSurroundingsStoreyM = 3.2;
inline constexpr double kSurroundingsRoofM = 3.0;

/// How high a box of the Surroundings with `storeys` is, in metres: kSurroundingsStoreyM for each
/// storey and kSurroundingsRoofM above them.
[[nodiscard]] double BoxHighM(std::int32_t storeys) noexcept;

/// The number of greys of the Surroundings.
inline constexpr std::size_t kSurroundingsGreys = 4;

/// The grey of a place of `strength` in 3D, as an index in Colours(): `surroundings_1` above
/// 0.75, `surroundings_2` above 0.5, `surroundings_3` above 0.25 and `surroundings_4` up to 0.25.
[[nodiscard]] std::size_t GreyOf(double strength) noexcept;

/// The grey one step paler than `grey`, or the palest, `surroundings_4`, for that one.
/// Precondition: `grey` is one of the greys of GreyOf.
[[nodiscard]] std::size_t PalerGrey(std::size_t grey) noexcept;

/// The box of a building of the Surroundings whose outline is `outline`: its walls from 0 to
/// `highM` and a flat top at `highM`, without a bottom, in metres from `zero`. Each wall has points
/// of its own, with its normal out of the box, and the top shares no point with them, but every
/// side of a triangle is the side of exactly one other triangle the other way round, but those at
/// the bottom. Points of the outline that repeat the one before, or lie on the straight line
/// between their neighbours, are left out first. Nothing when fewer than three points are left or
/// the top can't be cut into triangles. Preconditions: the outline runs counter-clockwise and lies
/// within kFlatAreaReachGu of `zero`.
[[nodiscard]] std::optional<GroundMesh> MakeBoxMesh(const Ring& outline, double highM,
                                                    const GridPoint& zero);

/// The Surroundings in 3D, and how many of their flat areas and boxes were left out because they
/// couldn't be cut into triangles.
struct SurroundingsObjects {
    /// One part for each grey, in the order of Colours().
    FacadeMesh mMesh = {};
    std::size_t mLeftOut = 0;
    /// Whether Clipper2 failed, which on the grid is our bug: then the land of the streets is left
    /// out.
    bool mStreetsFailed = false;
};

/// The Surroundings `surroundings` of `layout` in 3D, in metres from `zero`:
///
/// - each Block whose strength is above 0, a flat area at kBlocksUpM in GreyOf its strength;
/// - the land of the streets (SurroundingsStreetLand), cut where the strength passes from one
///   grey to the next, as CutByDistance cuts it, each piece a flat area at kStreetsUpM in the grey
///   PalerGrey gives the grey of its strength, so that the streets show between the Blocks, and
///   without what lies where the strength is 0;
/// - each building whose strength is above 0, MakeBoxMesh's box, BoxHighM of its storeys high, in
///   GreyOf its strength.
///
/// The flat areas leave out `without`, the land that the Layout and the river's cut take, and a
/// building that overlaps it is left out, so nothing of them lies on the same height in the same
/// place as the ground. One task for each flat area and each box, through RunTasks on `executor`,
/// so the number of threads changes nothing. When the host sets the flag `stop`, the tasks that
/// haven't begun skip their work, and it returns soon with what it has, which is incomplete.
/// Preconditions: as for MakeGroundObjects, the Surroundings and `without` included.
[[nodiscard]] SurroundingsObjects MakeSurroundingsObjects(const Layout& layout,
                                                          const Surroundings& surroundings,
                                                          std::span<const Ring> without,
                                                          const GridPoint& zero, Executor* executor,
                                                          const std::atomic<bool>* stop = nullptr);

} // namespace CityGrammar::Detail
