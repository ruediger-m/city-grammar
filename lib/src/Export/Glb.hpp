#pragma once

#include "Basics/CopySafeVariant.hpp"
#include "Buildings/BuildingMesh.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Result.hpp>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// Finished meshes as the bytes of a GLB file: named objects in a tree, materials and extra values
// in, plain glTF 2.0 out (https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html). Later code
// fills a GlbScene from a Settlement.

namespace CityGrammar::Detail {

/// The largest GLB file, in bytes: its header holds the length in 32 bits.
inline constexpr std::uint64_t kMaxGlbBytes = 0xFFFF'FFFFU;

/// How far the length of a normal may be from 1.
inline constexpr double kNormalLengthTolerance = 0.0001;

/// What a surface looks like. Nothing is metallic.
struct GlbMaterial {
    /// Not empty, valid UTF-8, and no other material's.
    std::string mName = {};
    /// The colour, in sRGB.
    Rgb8 mColour = {};
    /// From 0, a mirror, to 1, fully rough.
    double mRoughness = 1.0;
};

/// A run of a mesh's points and a run of its triangles that share a material.
struct GlbPiece {
    /// Its points are GlbMesh::mPoints[mFirstPoint] onwards.
    std::size_t mFirstPoint = 0;
    std::size_t mPointCount = 0;
    /// Its triangles are GlbMesh::mTriangles[mFirstTriangle] onwards, and their indices name its
    /// own points.
    std::size_t mFirstTriangle = 0;
    std::size_t mTriangleCount = 0;
    /// An index into GlbScene::mMaterials.
    std::size_t mMaterial = 0;
};

/// A mesh: points with normals and triangles as a BuildingMesh has them, cut into pieces.
struct GlbMesh {
    /// Not empty, valid UTF-8, and no other mesh's.
    std::string mName = {};
    /// Positions in metres from the object's origin, x to the east, y up and z to the south. Every
    /// number is finite, and every normal 1 long.
    std::vector<MeshPoint> mPoints = {};
    /// Indices into mPoints, counter-clockwise as seen from outside.
    std::vector<std::array<std::uint32_t, 3>> mTriangles = {};
    /// The pieces, which share no points. Between them they hold at least one triangle.
    std::vector<GlbPiece> mPieces = {};
};

/// The way an object's front faces, as a vector on the ground. It needs a length, not a unit one.
struct GlbFacing {
    double mEast = 0.0;
    double mNorth = -1.0;
};

/// The value of an extra value: a text, a whole number, a number or yes or no.
using GlbValue = CopySafeVariant<std::string, std::int64_t, double, bool>;

/// A named value that a program shows with an object or the file, as glTF's `extras`. Blender 5.3
/// leaves out one whose name is longer than 63 bytes, and shows a whole number that doesn't fit in
/// 32 bits as a text. Godot 4.7 reads every number as a `double`.
struct GlbExtra {
    /// Valid UTF-8, and no other extra value's of the same object.
    std::string mName = {};
    /// A text is valid UTF-8, and a number finite.
    GlbValue mValue = {};
};

/// One object of the tree, as a glTF node.
struct GlbObject {
    /// Not empty, valid UTF-8, and no other object's.
    std::string mName = {};
    /// An index into GlbScene::mMeshes, or none. Several objects can share a mesh.
    std::optional<std::size_t> mMesh = {};
    /// An index into GlbScene::mObjects, below this object's own, or none for an object at the top.
    std::optional<std::size_t> mParent = {};
    /// Where its origin is, relative to its parent's, in metres: x to the east, y up and z to the
    /// south. Each fits in a `float`, which programs read it as.
    std::array<double, 3> mPositionM = {};
    /// How much larger it is than its mesh, above 0. It fits in a `float` too, and isn't smaller
    /// than the smallest one of full precision, about 1.2e-38.
    double mSize = 1.0;
    /// Which way its front, its mesh's own +z, faces. None faces south and isn't turned.
    std::optional<GlbFacing> mFacing = {};
    /// Shown with the object.
    std::vector<GlbExtra> mExtras = {};
};

/// Everything a GLB file holds.
struct GlbScene {
    std::vector<GlbMaterial> mMaterials = {};
    std::vector<GlbMesh> mMeshes = {};
    /// Each one after its parent.
    std::vector<GlbObject> mObjects = {};
    /// Values of the whole file. They are written twice: into the extras of `asset`, where glTF
    /// keeps what is known about a file, and into those of its one glTF scene, because programs
    /// such as Blender show only the latter.
    std::vector<GlbExtra> mExtras = {};
};

/// The scene as the bytes of a GLB file, plain glTF 2.0 without extensions, with every mesh in one
/// buffer inside the file. It writes no file. The same scene gives the same bytes on every system.
///
/// Each mesh gets one primitive for each of its materials, in the materials' order, which joins its
/// pieces of that material in their order. Each primitive's accessors cover only its own points,
/// because programs such as Godot copy every point an accessor covers. For the same reason each
/// mesh has two buffer views of its own, one for its points and one for its indices. Indices
/// take 2 bytes for up to 65,535 points, else 4. Colours become linear, as LinearOfSrgb says, and a
/// turn a quaternion, as RotationOf says. The JSON has no spaces, and leaves out values that are
/// their defaults and lists that would be empty, so a scene without a mesh has no buffer.
///
/// Returns `ErrorCode::FileWriteFailed`, with a sentence that names the object, mesh or material,
/// when the scene breaks its comments: a number isn't finite, a size isn't above 0, a position or
/// size doesn't fit in a `float`, a facing has no length, a normal's length is more than
/// kNormalLengthTolerance from 1, a roughness isn't from 0 to 1, a run or an index lies outside its
/// list, a parent doesn't come earlier, a mesh has no triangles, a name is empty or not unique, a
/// name or text isn't valid UTF-8, or the file would be larger than kMaxGlbBytes, as GlbFileBytes
/// says. Returns `ErrorCode::NotEnoughMemory` when there isn't enough memory.
///
/// When the host sets the flag `stop`, from any thread, it returns `ErrorCode::Stopped` soon: it
/// looks at the flag between its parts, and for each mesh.
[[nodiscard]] Result<std::vector<std::uint8_t>>
EncodeGlb(const GlbScene& scene, const std::atomic<bool>* stop = nullptr) noexcept;

/// The linear value of one sRGB channel, as glTF's colours want it, from 0 to 1, rounded to the
/// nearest `float`: c / 12.92 up to c = 0.04045, else ((c + 0.055) / 1.055)^2.4, with c the
/// channel over 255.
[[nodiscard]] float LinearOfSrgb(std::uint8_t channel) noexcept;

/// The quaternion that turns +z to face `facing`, about the y axis, as x, y, z and w. South gives
/// (0, 0, 0, 1) and north (0, 1, 0, 0). The smaller of y and w comes from the larger, so a small
/// turn keeps its size exactly. Precondition: `facing` is finite and has a length.
[[nodiscard]] std::array<double, 4> RotationOf(const GlbFacing& facing) noexcept;

/// The bytes of a GLB file with a JSON chunk of `jsonBytes` and a binary chunk of `binaryBytes`,
/// none for no binary chunk, each filled up to a multiple of 4 bytes, with the headers. Returns
/// `ErrorCode::FileWriteFailed` when that is more than kMaxGlbBytes.
[[nodiscard]] Result<std::uint32_t> GlbFileBytes(std::uint64_t jsonBytes,
                                                 std::uint64_t binaryBytes) noexcept;

} // namespace CityGrammar::Detail
