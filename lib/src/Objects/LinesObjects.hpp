#pragma once

#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"

#include <CityGrammar/Executor.hpp>

#include <atomic>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

// The river and the railway of a Layout in 3D: the water, its slopes and quay walls, the bridges of
// streets, the tracks, the embankment and the bridges of the railway. Heights are metres above the
// ground at 0.

namespace CityGrammar::Detail {

/// The river: how high its water lies, how wide the slope beside it is, seen from above, and the
/// widths of the water beyond which a bridge has two piers, and from which it has three.
inline constexpr double kWaterUpM = -3.0;
inline constexpr double kSlopeWideM = 7.0;
inline constexpr double kTwoPiersBeyondM = 25.0;
inline constexpr double kThreePiersFromM = 55.0;

/// A bridge: how thick it is, how thick its piers are along it, and how far they stand in from its
/// sides.
inline constexpr double kBridgeThickM = 1.0;
inline constexpr double kPierThickM = 2.0;
inline constexpr double kPierInM = 1.0;

/// The embankment: how high it is and how wide at the top. At the bottom it is kEmbankmentWidthM
/// wide.
inline constexpr double kEmbankmentHighM = 5.5;
inline constexpr double kEmbankmentTopWideM = 9.5;

/// How much land between two gaps in the embankment is too short to stand, in metres: then both
/// Passages share one gap.
inline constexpr double kLeastBetweenGapsM = 1.0;

/// The rails: how far apart the middles of the two rails of a track are, how wide and how high each
/// is, and how high it lies on a street that goes on over it.
inline constexpr double kRailsApartM = 1.44;
inline constexpr double kRailWideM = 0.1;
inline constexpr double kRailHighM = 0.15;
inline constexpr double kRailOnStreetUpM = 0.01;

/// The river and the railway of a Layout in 3D, and what the ground needs to know of them. All of
/// it ends at the edge of the fields. Every list of land is pieces, each an outer ring and its
/// holes, as PiecesOf gives them.
struct LinesObjects {
    /// The cut of the river: its water and its slopes. Nothing flat lies over it.
    Rings mCut = {};
    /// The Bank beside the cut that is a green strip, and the part that is a quay, without the land
    /// of streets and of the railway.
    std::vector<Rings> mGreenBank = {};
    std::vector<Rings> mQuay = {};
    /// The land of the railway beside the cut.
    std::vector<Rings> mRailwayLand = {};
    /// The water, the slopes, the quay walls and the bridges of streets with their piers. Empty
    /// without a river.
    FacadeMesh mRiver = {};
    /// The bed, the rails, the embankment and the bridges of the railway with their piers, and
    /// the platforms of a station. Empty without a railway.
    FacadeMesh mRailway = {};
    /// How many flat pieces of them could not be cut into triangles and are left out.
    std::size_t mLeftOut = 0;
};

/// The river and the railway of `layout` in 3D, in metres from its Centre, with `streetLand` the
/// land of its streets and `fields` the edge of the fields, counter-clockwise. How they look
/// follows from LookOfLines.
///
/// The river:
/// - its water at kWaterUpM, in `water`;
/// - beside a green Bank, a slope kSlopeWideM wide from the water up to the Bank at kDistrictsUpM,
///   in `park`, so that no slit is left between them; beside a quay (BankOf), a wall at the edge of
///   the water as high, in `concrete`, as well as at the end of a slope where a quay begins;
/// - for each piece of `streetLand` over the cut, a bridge: its top at 0 in `street`, its sides and
///   its underside kBridgeThickM lower in `concrete`;
/// - piers under it where the water is wide enough, along the river, up to its underside, in
///   `concrete`: two that divide the water into three equal parts, or three that divide it into
///   four.
///
/// The railway on the ground: a bed kRailwayOnGroundWidthM wide at 0, in `gravel`, beside streets
/// and the cut; and rails on it, in `dark_frame`, which on a street lie flat at kRailOnStreetUpM.
///
/// The railway on an embankment: slopes in `park` and a top in `gravel`, left out over the cut and
/// where a street passes under it, with a wall in `concrete` at each side of such a gap and at the
/// edge of the fields; over each gap a bridge as wide as the top, kBridgeThickM thick, in
/// `concrete`, its top in `gravel` where streets pass under it; and the rails along all of it.
/// Gaps with less than kLeastBetweenGapsM between them are one gap.
///
/// With a station (Layout::mStation), the railway has its two platforms too, PlatformFaces of its
/// centre line and Station::mMiddle, within the fields, in the same mesh: on the top of an
/// embankment, where they go on over its bridges, or on the ground, where they leave out the land
/// of streets and the cut and are closed there. The top of an embankment is then as EmbankmentTopOf
/// gives it, kTopAtPlatformsWideM wide along the platforms, while its bottom stays as wide, so its
/// slopes are steeper there; its bridges are as wide as its top, and their piers stand under the
/// wider top too. Without a station, nothing of this changes the mesh.
///
/// Over the cut the railway goes on as a bridge in `concrete`, with piers like those of streets.
/// Where the land of a street lies there too, a railway on the ground leaves it to the bridge of
/// the street.
///
/// The slopes and the embankment are cut in `double`s with only `+ - * /` and `sqrt`, against
/// kOnCutM and kShortEdgeM. Each bridge and pier is closed, and the embankment is closed but for
/// its bottom. The work is spread through RunTasks on `executor`, and the number of threads changes
/// nothing. Returns std::nullopt when Clipper2 fails, which on the grid is our bug. When `stop` is
/// set it returns soon, with a result that is incomplete. Preconditions: every point of `fields`
/// lies within kFlatAreaReachGu of the Centre, and it must not be called from inside a task of
/// `executor`.
[[nodiscard]] std::optional<LinesObjects> MakeLinesObjects(const Layout& layout,
                                                           std::span<const Ring> streetLand,
                                                           const Ring& fields, Executor* executor,
                                                           const std::atomic<bool>* stop) noexcept;

} // namespace CityGrammar::Detail
