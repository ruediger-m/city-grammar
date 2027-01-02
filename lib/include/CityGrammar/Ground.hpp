#pragma once

#include <CityGrammar/Buildings.hpp>
#include <CityGrammar/Mesh.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

// Everything of a finished Settlement in 3D that isn't a building, for a host such as the app: the
// ground, the walls on open land, the river and the railway in Parts of the ground, and the trees
// as copies of two models, and which of them look different from the last time. It stands beside
// MakeBuildings, as a step after MakeSettlement (#97).

namespace CityGrammar {

class Executor;
class LogSink;
class Surroundings;

/// One mesh of at most 2 MB of the ground, the walls on open land, the river, the railway or the
/// Surroundings.
struct PartOfGround {
    /// Its zero point, in metres east and north of the Settlement's origin: the Centre.
    Point mZero = {};
    /// Its points, in metres from mZero: x to the east, y up and z to the south.
    std::vector<MeshPoint> mPoints = {};
    /// Indices into mPoints, counter-clockwise as seen from the side that is seen.
    std::vector<std::array<std::uint32_t, 3>> mTriangles = {};
    /// One run for each colour that it has, in the order of the colours' indices, each an index in
    /// GroundOfSettlement::mColours. They cover its points and its triangles in their order, each
    /// exactly once.
    std::vector<ColourTriangles> mColours = {};
};

/// The ground, the walls on open land, the river, the railway or the Surroundings of a Settlement,
/// and whether it changed.
struct GroupOfGround {
    /// Its Parts of the ground: one, or several when it has more than 2 MB. None when the
    /// Settlement doesn't have it.
    std::vector<PartOfGround> mParts = {};
    /// Whether its Parts differ from those of the same group in the last result that MakeGround
    /// got, as it says.
    bool mChanged = true;
    /// A hash of its Parts, which MakeGround compares with the last result. It holds only on one
    /// system and in one version of the library, as DistrictBuildings::mHash does.
    std::uint64_t mHash = 0;
};

/// A tree model as one mesh, for a crown radius of 1 m, standing on the ground at its zero point.
struct TreeModelMesh {
    /// Its points, in metres from where its trunk stands: x to the east, y up and z to the south.
    std::vector<MeshPoint> mPoints = {};
    /// Indices into mPoints, counter-clockwise as seen from outside.
    std::vector<std::array<std::uint32_t, 3>> mTriangles = {};
    /// One run for each colour: its crown, in `light_leaves` or `dark_leaves`, then its trunk, in
    /// `trunk`, each an index in GroundOfSettlement::mColours.
    std::vector<ColourTriangles> mColours = {};
};

/// One tree of a Settlement, as a copy of one of the two models.
struct TreeOfSettlement {
    /// Where its trunk stands on the ground, in metres from TreesOfSettlement::mZero: x to the
    /// east, y up, which is 0, and z to the south.
    std::array<double, 3> mPositionM = {};
    /// The radius of its crown, in metres, which is also how much larger it is than its model in
    /// every direction.
    double mCrownRadiusM = 1.0;
    /// Its model, an index in TreesOfSettlement::mModels: 0 the light one, 1 the dark one.
    std::uint32_t mModel = 0;

    friend bool operator==(const TreeOfSettlement&, const TreeOfSettlement&) = default;
};

/// The trees of a Settlement, and whether they changed.
struct TreesOfSettlement {
    /// The zero point of the trees, in metres east and north of the Settlement's origin: the
    /// Centre, as that of the Parts of the ground.
    Point mZero = {};
    /// The two tree models, the light one and the dark one. Both are empty when the Settlement has
    /// no trees.
    std::array<TreeModelMesh, 2> mModels = {};
    /// The trees, in the order in which the Settlement keeps them.
    std::vector<TreeOfSettlement> mTrees = {};
    /// Whether the models or the trees differ from those of the last result that MakeGround got.
    bool mChanged = true;
    /// A hash of the zero point, the models and the trees, which MakeGround compares with the last
    /// result. It holds only on one system and in one version of the library.
    std::uint64_t mHash = 0;
};

/// Everything of a Settlement in 3D that isn't a building. It holds no pointers into the
/// Settlement, so that a host may keep it after the Settlement is gone.
struct GroundOfSettlement {
    /// The ground: the fields, the land of the Districts, the streets, the Blocks, the open land,
    /// the water and the footpaths, and the Bank and the railway's land, each a layer a little
    /// above the one below it, as the GLB file has them.
    GroupOfGround mGround = {};
    /// The walls on open land.
    GroupOfGround mWalls = {};
    /// The river, with its slopes and the bridges of the streets over it.
    GroupOfGround mRiver = {};
    /// The railway, with its embankment and its bridges.
    GroupOfGround mRailway = {};
    /// The Surroundings of a Borough, when MakeGround got them: their pale Blocks, the land of
    /// their streets and their buildings as plain boxes, as the object `surroundings_01` of the GLB
    /// file has them.
    GroupOfGround mSurroundings = {};
    /// The trees.
    TreesOfSettlement mTrees = {};
    /// Every colour of the library, so that ColourTriangles::mColour indexes it: the same as
    /// BuildingsOfSettlement::mColours, so that a host needs one set of materials for both.
    std::vector<MeshColour> mColours = {};
};

/// Everything of `settlement` in 3D that isn't a building, as MakeGlb makes it, in Parts of the
/// ground for each group, and which groups changed since `last`.
///
/// - The Parts of a group have its triangles, those of the GLB file, each once and at the same
///   place. A group of more than 2 MB of points and triangles, counted as a Part of buildings
///   counts them, is cut between triangles into Parts of at most that, in the order of its
///   triangles; each Part keeps only the points that its triangles use. A group of at most 2 MB is
///   one Part.
/// - Every Part, and the trees, are measured from the Centre.
/// - A group has not changed, GroupOfGround::mChanged false, when the same group of `last` has the
///   same hash, which stands for the same Parts byte for byte: zero points, points, triangles and
///   colours. Every other group has changed, and so have all when `last` is null. The trees are
///   compared by themselves in the same way: their zero point, their models and each tree.
///
/// It makes everything and only then compares: taking over what didn't change is not part of it.
/// The same input gives the same result, byte for byte, with any number of threads; between
/// systems, the meshes may differ by about 1 mm (ADR 0001).
///
/// Its tasks run on `executor`, or on the calling thread when it is null. `progress` hears, on the
/// calling thread, the step Step::Ground with the share 0 when it starts and 1 when it ends. When
/// the host sets the flag `stop`, from any thread, it returns soon with ErrorCode::Stopped and
/// nothing else. It changes neither `settlement` nor `last`. It logs under LogSource::Settlement to
/// `logSink`, if there is one: also a piece of the ground that it had to leave out, as MakeGlb
/// does.
///
/// Returns ErrorCode::NotEnoughMemory, as MakeBuildings does, when there isn't enough memory for
/// any of it: the land of the streets, the meshes, the Parts, the trees or their hashes.
///
/// With `surroundings` that have any, those that MakeSurroundings made of this Settlement, the
/// group GroundOfSettlement::mSurroundings holds them, and the fields of the ground are the palest
/// grey of the Surroundings and reach beyond them, as in the GLB file. Without them, with a null
/// pointer or with Surroundings that have none, that group has no Parts and everything else is the
/// same as before they existed.
///
/// Preconditions: `settlement` was not moved from, `last` stays valid until it returns, it isn't
/// called from inside a task of `executor`, and `surroundings`, when there are any, were made of
/// this Settlement or one equal to it: passing those of another Settlement is a mistake of the
/// host.
[[nodiscard]] Result<GroundOfSettlement>
MakeGround(const Settlement& settlement, Executor* executor, LogSink* logSink,
           const GroundOfSettlement* last = nullptr, ProgressRef progress = {},
           const std::atomic<bool>* stop = nullptr,
           const Surroundings* surroundings = nullptr) noexcept;

} // namespace CityGrammar
