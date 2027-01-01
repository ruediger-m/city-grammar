#pragma once

#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Ground/Trees.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Surroundings.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>

#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// Everything of a finished Layout that isn't a building, in 3D: the ground, the river, the railway,
// the walls on open land and the trees. It is a part of the 3D buildings (#95), pulled forward so
// that whole Settlements can be looked at early, and stays private until that spec makes it public.

namespace CityGrammar::Detail {

/// How far each layer of the ground lies above the one below it, in metres, so that nothing
/// flickers.
inline constexpr double kGroundLayerM = 0.03;

/// The heights of the layers of the ground, in metres. The walls of buildings begin at 0, so
/// nothing next to a building lies lower.
inline constexpr double kFieldsUpM = -2.0 * kGroundLayerM;
inline constexpr double kDistrictsUpM = -kGroundLayerM;
inline constexpr double kStreetsUpM = 0.0;
inline constexpr double kBlocksUpM = kGroundLayerM;
inline constexpr double kOpenLandUpM = 2.0 * kGroundLayerM;
inline constexpr double kFootpathsUpM = 3.0 * kGroundLayerM;

/// How far the fields reach beyond the Districts and streets on each side, in metres.
inline constexpr double kFieldsBeyondM = 150.0;

/// How far the fields reach beyond the Blocks and buildings of the Surroundings that are drawn, in
/// metres: as far as the area of the Plan, which has the same margin (kLayoutMarginM).
inline constexpr double kFieldsBeyondSurroundingsM = 10.0;

/// The size of a wall on open land, in metres: how high it stands above the ground, how deep it
/// stands in it, and how thick it is.
inline constexpr double kWallHighM = 1.8;
inline constexpr double kWallDeepM = 0.1;
inline constexpr double kWallThickM = 0.3;

/// The turn of a wall's line, as the cosine of the angle between two segments, below which the
/// wall isn't mitred at their point: there the mitre would reach out more than twice half the
/// thickness, as Clipper2's default limit says.
inline constexpr double kLeastMitreCosine = -0.5;

/// One tree of the Layout, standing where its trunk stands.
struct PlacedTree {
    /// Where the trunk stands on the ground, in metres from the zero point: x to the east, y up,
    /// which is 0, and z to the south.
    std::array<double, 3> mPositionM = {};
    /// How much larger it is than its model: the radius of its crown, in metres.
    double mSize = 1.0;
    /// Its model, which names a mesh of GroundObjects::mTreeModels.
    TreeModel mModel = TreeModel::Light;
};

/// Everything of a Layout that isn't a building, in 3D. Positions are metres from mZero: x to the
/// east, y up and z to the south.
struct GroundObjects {
    /// The zero point: the Layout's Centre.
    GridPoint mZero = {};
    /// The ground: one part for each colour that it has, in the order of Colours().
    FacadeMesh mGround = {};
    /// The river with the bridges of streets, and the railway with its bridges, as
    /// LinesObjects::mRiver and mRailway. Each is empty when the Layout doesn't have that line.
    FacadeMesh mRiver = {};
    FacadeMesh mRailway = {};
    /// The walls on open land, in the colour `plinth`.
    FacadeMesh mWalls = {};
    /// With Surroundings, MakeSurroundingsObjects's mesh of them; without them, none.
    std::optional<FacadeMesh> mSurroundings = std::nullopt;
    /// The two tree models, in the order of TreeModel, for a crown radius of 1 m on the ground at
    /// their zero points: each a part for its crown, in `light_leaves` or `dark_leaves`, then one
    /// for its trunk, in `trunk`. Both are empty when the Layout has no trees.
    std::array<FacadeMesh, 2> mTreeModels = {};
    /// The trees, in the order of Layout::mTrees.
    std::vector<PlacedTree> mTrees = {};
};

/// The mesh of the walls whose lines are `lines`, in the colour `plinth`, in metres from `zero`.
///
/// Each line becomes a wall kWallThickM thick with the line in its middle, from kWallDeepM in the
/// ground to kWallHighM above it. At a point where the line turns, the wall is mitred, unless the
/// turn is sharper than kLeastMitreCosine allows, or the mitre would reach past the end of a
/// segment; there it is two pieces, each ending half its thickness beyond the point, so that they
/// close the corner. A line that ends at its first point closes on itself there. Its two ends are
/// flat at its first and last points, so a gap between two lines is a gate.
///
/// Each flat face has points of its own, with its normal. The mesh is closed but at the bottom:
/// every side of a triangle is the side of exactly one other triangle the other way round, but
/// those in the ground, of a piece by itself. Points of a line that follow one at the same place
/// count once, and a line with one point gives nothing.
[[nodiscard]] FacadeMesh MakeWallMesh(std::span<const Path> lines, const GridPoint& zero);

/// Everything of `layout` that isn't a building, in 3D, measured from its Centre.
///
/// The ground is flat areas, MakeFlatAreaMesh's, each layer kGroundLayerM above the one below it:
///
/// - at kFieldsUpM, `field`: the rectangle round all Districts and the land of all streets,
///   kFieldsBeyondM larger on each side;
/// - at kDistrictsUpM, `land`: each District's outline;
/// - at kStreetsUpM, `street`: the land of the streets, StreetLandOf, which has the Corner land in
///   it, each piece by itself; it is there too when the Layout has Corner land but no streets;
/// - at kBlocksUpM, each Block: `land` without an Amenity; `park` for a green, a park, a cemetery,
///   a church or a rain basin, `path` for a playground, and `square` for any other; and each small
///   square of the Corner land, `square`, as the Plan draws it. A cut-off corner shows the street;
/// - at kOpenLandUpM, each piece of open land: a green `park` on a Block or a Lot with an Amenity
///   and else `garden`, a garden `garden`, a courtyard `courtyard`, a playground `path` and a
///   square `square`; and the water, `water`;
/// - at kFootpathsUpM, `path`: all footpaths, each widened by its half width with mitred joins
///   and flat ends, joined, each piece by itself.
///
/// A Layout with a river or a railway has them as MakeLinesObjects makes them, within the fields,
/// with the same land of the streets as the ground, Corner land included.
/// Then nothing of the ground lies over the river's cut, and three more flat areas lie at
/// kDistrictsUpM, which the Districts leave out: the Bank beside the cut, `park` for a green strip
/// and `square` for a quay, and the railway's land, `land`.
///
/// The walls are MakeWallMesh's of Layout::mWalls. Each tree is placed with its crown radius as
/// its size, so all of them share the two models of MakeTreeMesh.
///
/// One task for each flat area, through TryTasks on `executor`, so the number of threads changes
/// nothing. An area that MakeFlatAreaMesh can't mesh is left out, and once all are made one line
/// in the log says how many those were; none when there were none. When Clipper2 fails, which on
/// the grid is our bug, the streets with the Corner land, the footpaths, or the river and the
/// railway are left out and an error says so, the first with how many streets and pieces of Corner
/// land it left out, as the Plan's does. An empty Layout gives no ground, no walls and no trees.
/// Preconditions: every point of the Layout lies within kFlatAreaReachGu of its Centre, east and
/// north, with the fields; and it must not be called from inside a task of `executor`.
///
/// With `surroundings`, the Surroundings of a Borough, the fields are `surroundings_4`, the palest
/// grey, instead of `field`, and reach at least kFieldsBeyondSurroundingsM beyond every Block and
/// building of the Surroundings whose strength is above 0 (SurroundingsStrengths::mDrawn), as far
/// as the Plan's area, so the river and the railway run on to their edge.
/// GroundObjects::mSurroundings is then MakeSurroundingsObjects's mesh of them, which leaves out
/// the Districts, the land of the streets, the river's cut, the Bank and the railway's land. What
/// it leaves out because it can't be cut into triangles, a warning of its own counts, and when
/// Clipper2 fails, an error says that the land of their streets is left out. Without them,
/// everything is as it was before they existed.
///
/// Returns ErrorCode::NotEnoughMemory when there isn't enough memory for any of it, from the land
/// that Clipper2 works out to the last mesh, the river, the railway and the Surroundings included.
/// Then it logs nothing more. When the host sets the flag `stop`, from any thread, the tasks that
/// haven't begun skip their work, and it returns ErrorCode::Stopped soon and logs nothing more.
[[nodiscard]] Result<GroundObjects>
MakeGroundObjects(const Layout& layout, Executor* executor, LogSink* logSink,
                  const std::atomic<bool>* stop = nullptr,
                  const Surroundings* surroundings = nullptr) noexcept;

} // namespace CityGrammar::Detail
