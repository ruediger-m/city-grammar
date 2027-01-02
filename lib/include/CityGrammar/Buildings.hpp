#pragma once

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Export.hpp>
#include <CityGrammar/Mesh.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The 3D buildings of a finished Settlement, in the Parts of buildings that a host such as the app
// draws, and which Districts look different from the last time. It is the second step after
// MakeSettlement, which returns without them, so that the host can draw the Plan first (#97).

namespace CityGrammar {

class Executor;
class LogSink;

/// The triangles of one colour in a Part of buildings.
struct ColourTriangles {
    /// The colour, an index in BuildingsOfSettlement::mColours.
    std::uint32_t mColour = 0;
    /// Its points are PartOfBuildings::mPoints[mFirstPoint] onwards. No other colour uses them.
    std::size_t mFirstPoint = 0;
    std::size_t mPointCount = 0;
    /// Its triangles are PartOfBuildings::mTriangles[mFirstTriangle] onwards.
    std::size_t mFirstTriangle = 0;
    std::size_t mTriangleCount = 0;

    friend bool operator==(const ColourTriangles&, const ColourTriangles&) = default;
};

/// The triangles of one building in one colour of a Part of buildings.
struct BuildingTriangles {
    /// The building, with its number as WhatIsHere::mBuilding and DescribeBuilding have it: a Main
    /// Building, whose triangles include those of the buildings that belong to it, such as its
    /// side wings and sheds, as WhatIsHere::mMainBuilding counts them; or a building that belongs
    /// to no Main Building, because Placement left out that of its Lot.
    std::uint32_t mBuilding = 0;
    /// Its triangles are PartOfBuildings::mTriangles[mFirstTriangle] onwards, all of one colour.
    std::size_t mFirstTriangle = 0;
    std::size_t mTriangleCount = 0;

    friend bool operator==(const BuildingTriangles&, const BuildingTriangles&) = default;
};

/// The 3D buildings of one District that stand in one square of the ground, as one mesh.
struct PartOfBuildings {
    /// Its zero point, in metres east and north of the Settlement's origin.
    Point mZero = {};
    /// Its points, in metres from mZero: x to the east, y up and z to the south.
    std::vector<MeshPoint> mPoints = {};
    /// Indices into mPoints, counter-clockwise as seen from outside.
    std::vector<std::array<std::uint32_t, 3>> mTriangles = {};
    /// One run for each colour that it has, in the order of the colours' indices. They cover its
    /// points and its triangles in their order, each exactly once.
    std::vector<ColourTriangles> mColours = {};
    /// The triangles of each building in each colour, in the order of the triangles: they cover
    /// every triangle exactly once, and none is empty.
    std::vector<BuildingTriangles> mBuildings = {};
};

/// The 3D buildings of one District, and whether they changed.
struct DistrictBuildings {
    /// Its Parts of buildings: by square, from south to north and each row from west to east, and
    /// a square with more than about 2 MB in several. None when it has no buildings.
    std::vector<PartOfBuildings> mParts = {};
    /// Whether its Parts differ from those of the District with the same number in the last
    /// result that MakeBuildings got, as it says.
    bool mChanged = true;
    /// A hash of its Parts and the level of detail, which MakeBuildings compares with the last
    /// result. It holds only on one system and in one version of the library: the meshes may
    /// differ between systems by about 1 mm (ADR 0001).
    std::uint64_t mHash = 0;
    /// A hash of everything that its buildings are made from, worked out before any is made: the
    /// level of detail, the seed, what the Layout says of its buildings and the facts they get, and
    /// what the Rule File says of the buildings of its District Kind. MakeBuildings takes its Parts
    /// over from the last result when this is the same there. It holds as mHash does.
    std::uint64_t mMadeFrom = 0;
};

/// A colour that the Parts of buildings name, so that a host can make one material for each.
struct MeshColour {
    /// Its name, such as "ochre", as a Rule File gives it and a GLB file names its material.
    std::string mName = {};
    /// Its value.
    Rgb8 mRgb = {};

    friend bool operator==(const MeshColour&, const MeshColour&) = default;
};

/// The 3D buildings of a Settlement. It holds no pointers into the Settlement, so that a host may
/// keep it after the Settlement is gone.
struct BuildingsOfSettlement {
    /// How much each building shows.
    GlbDetail mDetail = GlbDetail::Simpler;
    /// One entry for each District, in the order of their numbers as WhatIsHere::mDistrict has
    /// them, also for a District without buildings.
    std::vector<DistrictBuildings> mDistricts = {};
    /// Every colour of the library, so that ColourTriangles::mColour indexes it. The same in every
    /// result of one version of the library.
    std::vector<MeshColour> mColours = {};
};

/// The 3D buildings of `settlement` in the level of detail `detail`, as MakeGlb makes them, joined
/// into Parts of buildings for each District, and which Districts changed since `last`.
///
/// - A Part holds the buildings of one District whose zero points lie in one square of 90 m,
///   counted from the Centre; a square with more than 2 MB of points and triangles fills several,
///   and a building larger than that is a Part by itself. A building is never split.
/// - A District has not changed, DistrictBuildings::mChanged false, when `last` was made in the
///   same level of detail and its District with the same number has the same hash, which stands for
///   the same Parts byte for byte: zero points, points, triangles, colours and buildings. Every
///   other District has changed, and so are all when `last` is null. The number of Districts may
///   differ from that of `last`.
///
/// After an edit, it makes only the buildings of the Districts that the edit changed. Before any
/// building is made, each District gets DistrictBuildings::mMadeFrom, a hash of everything that its
/// buildings are made from. A District whose hash is the same as that of the District with the same
/// number in `last`, made in the same level of detail, is taken over: its Parts are copied from
/// `last`, and it has not changed. So a comment, a label, the limits of a Slider, or a part of the
/// Rule File that making a building doesn't read, such as another District Kind or the rules of
/// Placement, makes nothing again; a colour, a size, a choice or a rule of `[kind.buildings]` makes
/// the Districts of that District Kind again, and of those that take it over with `based_on`; a
/// Slider makes those of the District Kinds whose rules for buildings name it; a new Phase makes
/// its own Districts, and older ones only where a fact of a building, such as `street.main`,
/// changed; and the level of detail or the seed makes everything. The rest is made as without
/// `last`, whole Districts at a time. The result is the same as without `last`, byte for byte, and
/// the same input gives the same result with any number of threads; between systems, the meshes may
/// differ by about 1 mm (ADR 0001).
///
/// The log says at the info level how many Districts were taken over, and the line about buildings
/// with a simpler roof counts only the buildings that were made.
///
/// Its tasks run on `executor`, or on the calling thread when it is null. `progress` hears, on the
/// calling thread, the step Step::Buildings with the share 0 when it starts and 1 when it ends.
/// When the host sets the flag `stop`, from any thread, it returns soon with ErrorCode::Stopped and
/// nothing else. It changes neither `settlement` nor `last`. It logs under LogSource::Settlement to
/// `logSink`, if there is one.
///
/// Returns ErrorCode::OutOfRange for a `detail` that isn't one of its values, and the first mistake
/// in making a building from the Rule Files that the Settlement was made from, as MakeGlb does.
/// Returns ErrorCode::NotEnoughMemory, as MakeGlb does, when there isn't enough memory.
/// Preconditions: `settlement` was not moved from, `last` stays valid until it returns, and it
/// isn't called from inside a task of `executor`.
[[nodiscard]] Result<BuildingsOfSettlement>
MakeBuildings(const Settlement& settlement, GlbDetail detail, Executor* executor, LogSink* logSink,
              const BuildingsOfSettlement* last = nullptr, ProgressRef progress = {},
              const std::atomic<bool>* stop = nullptr) noexcept;

/// The building of triangle `triangle` of `part`, as BuildingTriangles::mBuilding says. It searches
/// PartOfBuildings::mBuildings by halves, so it takes a time that grows only with the logarithm of
/// their number. Precondition: `triangle` indexes a triangle of `part`.
[[nodiscard]] std::uint32_t BuildingOfTriangle(const PartOfBuildings& part,
                                               std::size_t triangle) noexcept;

/// The triangles of building `building` in `part`, one run for each of its colours, in the order
/// of the triangles; none when the part doesn't hold it. Returns ErrorCode::NotEnoughMemory, as
/// MakeBuildings does, when there isn't enough memory for the list.
[[nodiscard]] Result<std::vector<BuildingTriangles>>
TrianglesOfBuilding(const PartOfBuildings& part, std::uint32_t building) noexcept;

} // namespace CityGrammar
