#include "Export/Glb.hpp"

#include "Basics/Assert.hpp"
#include "Basics/NotEnoughMemory.hpp"
#include "Basics/Stop.hpp"
#include "Buildings/BuildingMesh.hpp"
#include "Rules/Utf8.hpp"

#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The numbers of glTF and GLB.
constexpr std::uint32_t kGlbMagic = 0x46546C67U;        // "glTF"
constexpr std::uint32_t kJsonChunkType = 0x4E4F534AU;   // "JSON"
constexpr std::uint32_t kBinaryChunkType = 0x004E4942U; // "BIN\0"
constexpr std::uint64_t kHeaderBytes = 12;
constexpr std::uint64_t kChunkHeaderBytes = 8;
constexpr int kUnsignedShort = 5123;
constexpr int kFloat = 5126;
constexpr int kUnsignedInt = 5125;
constexpr int kArrayBuffer = 34962;
constexpr int kElementArrayBuffer = 34963;

// A point in the buffer: its position, then its normal, three floats each.
constexpr std::uint64_t kPointBytes = 24;
constexpr std::uint64_t kNormalOffset = 12;
// The most points whose indices fit in 2 bytes: 65,535 itself is not allowed there, since it
// restarts a strip in some programs.
constexpr std::uint64_t kMostPointsForShortIndices = 65535;

Unexpected Malformed(std::string message) {
    return Unexpected(Error{.mCode = ErrorCode::FileWriteFailed, .mMessage = std::move(message)});
}

// ((c + 0.055) / 1.055)^2.4 is x² times the fifth root of x². The root comes from Newton's steps,
// which use only + − × ÷, so it is the same on every system (ADR 0001) and needs no pow. From 1,
// above every root here, the steps fall towards the root, and stop when they no longer do.
constexpr double FifthRoot(double value) {
    double root = 1.0;
    for (int step = 0; step < 100; ++step) {
        const double fourth = root * root * root * root;
        const double next = ((4.0 * root) + (value / fourth)) / 5.0;
        if (!(next < root)) {
            break;
        }
        root = next;
    }
    return root;
}

constexpr std::array<float, 256> MakeLinearOfSrgb() {
    std::array<float, 256> linear{};
    for (std::size_t channel = 0; channel < linear.size(); ++channel) {
        const double c = static_cast<double>(channel) / 255.0;
        if (c <= 0.04045) {
            linear[channel] = static_cast<float>(c / 12.92);
        } else {
            const double base = (c + 0.055) / 1.055;
            const double square = base * base;
            linear[channel] = static_cast<float>(square * FifthRoot(square));
        }
    }
    return linear;
}

constexpr std::array<float, 256> kLinearOfSrgb = MakeLinearOfSrgb();

bool IsUtf8(std::string_view text) {
    return DecodeUtf8(text).mValid;
}

bool IsFinite(const std::array<float, 3>& vector) {
    return std::ranges::all_of(vector, [](float value) { return std::isfinite(value); });
}

// Programs read positions and sizes as `float`, where a larger number becomes infinite.
bool FitsInFloat(double value) {
    return std::abs(value) <= static_cast<double>(std::numeric_limits<float>::max());
}

// Whether the run lies within a list of `size` elements.
bool RunFits(std::size_t first, std::size_t count, std::size_t size) {
    return first <= size && count <= size - first;
}

// What is wrong with the names of a list of materials, meshes or objects, or nothing.
template <class Item>
std::optional<std::string> NamesProblem(const std::vector<Item>& items, std::string_view kind,
                                        std::string_view kinds) {
    std::set<std::string_view> seen;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const std::string& name = items[i].mName;
        if (name.empty()) {
            return std::format("The {} at index {} has no name", kind, i);
        }
        if (!IsUtf8(name)) {
            return std::format("The name of the {} at index {} isn't valid UTF-8", kind, i);
        }
        if (!seen.insert(name).second) {
            return std::format("Two {} are called \"{}\"", kinds, name);
        }
    }
    return std::nullopt;
}

// What is wrong with the extra values of `owner`, such as `the object "house"`, or nothing.
std::optional<std::string> ExtrasProblem(const std::vector<GlbExtra>& extras,
                                         const std::string& owner) {
    std::set<std::string_view> seen;
    for (const GlbExtra& extra : extras) {
        if (!IsUtf8(extra.mName)) {
            return std::format("An extra value of {} has a name that isn't valid UTF-8", owner);
        }
        if (!seen.insert(extra.mName).second) {
            return std::format("Two extra values of {} are called \"{}\"", owner, extra.mName);
        }
        if (const auto* text = std::get_if<std::string>(&extra.mValue);
            text != nullptr && !IsUtf8(*text)) {
            return std::format("The extra value \"{}\" of {} isn't valid UTF-8", extra.mName,
                               owner);
        }
        if (const auto* number = std::get_if<double>(&extra.mValue);
            number != nullptr && !std::isfinite(*number)) {
            return std::format("The extra value \"{}\" of {} is {}, not a finite number",
                               extra.mName, owner, *number);
        }
    }
    return std::nullopt;
}

std::optional<std::string> MaterialProblem(const GlbMaterial& material) {
    if (!(material.mRoughness >= 0.0 && material.mRoughness <= 1.0)) {
        return std::format("The material \"{}\" has a roughness of {}, but needs one from 0 to 1",
                           material.mName, material.mRoughness);
    }
    return std::nullopt;
}

std::optional<std::string> MeshProblem(const GlbMesh& mesh, std::size_t materialCount) {
    for (const MeshPoint& point : mesh.mPoints) {
        if (!IsFinite(point.mPosition) || !IsFinite(point.mNormal)) {
            return std::format("A point of the mesh \"{}\" isn't finite", mesh.mName);
        }
        const auto x = static_cast<double>(point.mNormal[0]);
        const auto y = static_cast<double>(point.mNormal[1]);
        const auto z = static_cast<double>(point.mNormal[2]);
        const double length = std::sqrt((x * x) + (y * y) + (z * z));
        if (!(std::abs(length - 1.0) <= kNormalLengthTolerance)) {
            return std::format("A normal of the mesh \"{}\" is {} long, not 1", mesh.mName, length);
        }
    }
    std::size_t triangleCount = 0;
    for (const GlbPiece& piece : mesh.mPieces) {
        if (!RunFits(piece.mFirstPoint, piece.mPointCount, mesh.mPoints.size())) {
            return std::format("A piece of the mesh \"{}\" has points outside its list",
                               mesh.mName);
        }
        if (!RunFits(piece.mFirstTriangle, piece.mTriangleCount, mesh.mTriangles.size())) {
            return std::format("A piece of the mesh \"{}\" has triangles outside its list",
                               mesh.mName);
        }
        if (piece.mMaterial >= materialCount) {
            return std::format("A piece of the mesh \"{}\" has the material at index {}, but there "
                               "are {} materials",
                               mesh.mName, piece.mMaterial, materialCount);
        }
        for (const auto& triangle :
             std::span(mesh.mTriangles).subspan(piece.mFirstTriangle, piece.mTriangleCount)) {
            for (const std::uint32_t index : triangle) {
                if (index < piece.mFirstPoint || index - piece.mFirstPoint >= piece.mPointCount) {
                    return std::format("A triangle of the mesh \"{}\" names the point {}, which "
                                       "lies outside its piece",
                                       mesh.mName, index);
                }
            }
        }
        triangleCount += piece.mTriangleCount;
    }
    if (triangleCount == 0) {
        return std::format("The mesh \"{}\" has no triangles", mesh.mName);
    }
    return std::nullopt;
}

std::optional<std::string> ObjectProblem(const GlbScene& scene, std::size_t index) {
    const GlbObject& object = scene.mObjects[index];
    if (object.mMesh && *object.mMesh >= scene.mMeshes.size()) {
        return std::format("The object \"{}\" has the mesh at index {}, but there are {} meshes",
                           object.mName, *object.mMesh, scene.mMeshes.size());
    }
    if (object.mParent && *object.mParent >= index) {
        return std::format("The object \"{}\" has its parent at index {}, but it has to come "
                           "before the object's own, {}",
                           object.mName, *object.mParent, index);
    }
    if (!std::ranges::all_of(object.mPositionM,
                             [](double value) { return std::isfinite(value); })) {
        return std::format("The position of the object \"{}\" isn't finite", object.mName);
    }
    if (!std::ranges::all_of(object.mPositionM, FitsInFloat)) {
        return std::format("The position of the object \"{}\" is too large for a float",
                           object.mName);
    }
    if (!(std::isfinite(object.mSize) && object.mSize > 0.0)) {
        return std::format("The object \"{}\" has a size of {}, but needs a finite one above 0",
                           object.mName, object.mSize);
    }
    if (!FitsInFloat(object.mSize) ||
        object.mSize < static_cast<double>(std::numeric_limits<float>::min())) {
        return std::format(
            "The object \"{}\" has a size of {}, which is too large or too small for "
            "a float",
            object.mName, object.mSize);
    }
    if (object.mFacing) {
        const GlbFacing& facing = *object.mFacing;
        if (!std::isfinite(facing.mEast) || !std::isfinite(facing.mNorth)) {
            return std::format("The direction of the object \"{}\" isn't finite", object.mName);
        }
        if (facing.mEast == 0.0 && facing.mNorth == 0.0) {
            return std::format("The direction of the object \"{}\" has no length", object.mName);
        }
    }
    return ExtrasProblem(object.mExtras, std::format("the object \"{}\"", object.mName));
}

// What is wrong with the scene, or nothing when it can be written.
std::optional<std::string> SceneProblem(const GlbScene& scene, const std::atomic<bool>* stop) {
    std::optional<std::string> problem = NamesProblem(scene.mMaterials, "material", "materials");
    if (!problem) {
        problem = NamesProblem(scene.mMeshes, "mesh", "meshes");
    }
    if (!problem) {
        problem = NamesProblem(scene.mObjects, "object", "objects");
    }
    for (std::size_t i = 0; !problem && i < scene.mMaterials.size(); ++i) {
        problem = MaterialProblem(scene.mMaterials[i]);
    }
    // The meshes hold nearly all the work, so they look at the flag. A stopped check finds nothing.
    for (std::size_t i = 0; !problem && i < scene.mMeshes.size() && !IsStopped(stop); ++i) {
        problem = MeshProblem(scene.mMeshes[i], scene.mMaterials.size());
    }
    for (std::size_t i = 0; !problem && i < scene.mObjects.size(); ++i) {
        problem = ObjectProblem(scene, i);
    }
    if (!problem) {
        problem = ExtrasProblem(scene.mExtras, "the file");
    }
    return problem;
}

// One primitive of a mesh: the pieces of one material, and where it lies in the buffer.
struct Primitive {
    std::size_t mMaterial = 0;
    std::vector<std::size_t> mPieces;
    std::uint64_t mPointCount = 0;
    std::uint64_t mIndexCount = 0;
    // Whether each index takes 4 bytes rather than 2.
    bool mIsWide = false;
    // Bytes from the start of its mesh's two buffer views.
    std::uint64_t mPointOffset = 0;
    std::uint64_t mIndexOffset = 0;
    std::array<float, 3> mMin{};
    std::array<float, 3> mMax{};

    // The bytes of its indices, before they are filled up to a multiple of 4.
    [[nodiscard]] std::uint64_t IndexBytes() const { return mIndexCount * (mIsWide ? 4U : 2U); }
};

// The primitives of one mesh and its two buffer views, one with its points and one with its
// indices. Each mesh has views of its own, because Godot copies the whole view for every accessor
// it reads: with one view for all meshes, 5,000 buildings took it many minutes instead of seconds.
struct MeshPlan {
    std::vector<Primitive> mPrimitives;
    // Bytes from the start of all points and of all indices to the mesh's own.
    std::uint64_t mPointOffset = 0;
    std::uint64_t mIndexOffset = 0;
    std::uint64_t mPointBytes = 0;
    std::uint64_t mIndexBytes = 0;
};

// Where everything goes in the buffer: the points of all meshes, then the indices of all.
struct BufferPlan {
    std::vector<MeshPlan> mMeshes;
    std::uint64_t mPointBytes = 0;
    std::uint64_t mIndexBytes = 0;
};

std::uint64_t RoundUpTo4(std::uint64_t bytes) {
    return (bytes + 3) / 4 * 4;
}

// The plan of the buffer, or part of it when the host stopped the work.
BufferPlan PlanBuffer(const GlbScene& scene, const std::atomic<bool>* stop) {
    BufferPlan plan;
    for (const GlbMesh& mesh : scene.mMeshes) {
        if (IsStopped(stop)) {
            break;
        }
        std::vector<std::size_t> materials;
        for (const GlbPiece& piece : mesh.mPieces) {
            if (piece.mTriangleCount > 0) {
                materials.push_back(piece.mMaterial);
            }
        }
        std::ranges::sort(materials);
        const auto [last, end] = std::ranges::unique(materials);
        materials.erase(last, end);

        MeshPlan& meshPlan = plan.mMeshes.emplace_back();
        meshPlan.mPointOffset = plan.mPointBytes;
        meshPlan.mIndexOffset = plan.mIndexBytes;
        for (const std::size_t material : materials) {
            Primitive& primitive = meshPlan.mPrimitives.emplace_back();
            primitive.mMaterial = material;
            bool hasPoint = false;
            for (std::size_t p = 0; p < mesh.mPieces.size(); ++p) {
                const GlbPiece& piece = mesh.mPieces[p];
                if (piece.mMaterial != material || piece.mTriangleCount == 0) {
                    continue;
                }
                primitive.mPieces.push_back(p);
                primitive.mPointCount += piece.mPointCount;
                primitive.mIndexCount += std::uint64_t{3} * piece.mTriangleCount;
                for (const MeshPoint& point :
                     std::span(mesh.mPoints).subspan(piece.mFirstPoint, piece.mPointCount)) {
                    for (std::size_t axis = 0; axis < 3; ++axis) {
                        const float value = point.mPosition[axis];
                        primitive.mMin[axis] =
                            hasPoint ? std::min(primitive.mMin[axis], value) : value;
                        primitive.mMax[axis] =
                            hasPoint ? std::max(primitive.mMax[axis], value) : value;
                    }
                    hasPoint = true;
                }
            }
            primitive.mIsWide = primitive.mPointCount > kMostPointsForShortIndices;
            primitive.mPointOffset = meshPlan.mPointBytes;
            primitive.mIndexOffset = meshPlan.mIndexBytes;
            meshPlan.mPointBytes += kPointBytes * primitive.mPointCount;
            // Each run of indices starts on a multiple of 4 bytes, so 4-byte ones are aligned.
            meshPlan.mIndexBytes += RoundUpTo4(primitive.IndexBytes());
        }
        plan.mPointBytes += meshPlan.mPointBytes;
        plan.mIndexBytes += meshPlan.mIndexBytes;
    }
    return plan;
}

// JSON, written without spaces.

// A whole number, or the shortest decimal that reads back to the same number, in any locale.
template <class Number>
void AppendNumber(std::string& json, Number value) {
    std::array<char, 32> buffer{};
    const std::to_chars_result result =
        std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    json.append(buffer.data(), result.ptr);
}

void AppendText(std::string& json, std::string_view text) {
    constexpr std::string_view kHexDigits = "0123456789abcdef";
    json += '"';
    for (const char character : text) {
        switch (character) {
        case '"':
            json += "\\\"";
            break;
        case '\\':
            json += "\\\\";
            break;
        case '\n':
            json += "\\n";
            break;
        case '\r':
            json += "\\r";
            break;
        case '\t':
            json += "\\t";
            break;
        default: {
            const auto byte = static_cast<unsigned char>(character);
            if (byte < 0x20U) {
                json += "\\u00";
                json += kHexDigits[static_cast<std::size_t>(byte >> 4U)];
                json += kHexDigits[static_cast<std::size_t>(byte & 0xFU)];
            } else {
                json += character;
            }
        }
        }
    }
    json += '"';
}

void AppendKey(std::string& json, std::string_view key) {
    json += '"';
    json += key;
    json += "\":";
}

template <class Number, std::size_t Size>
void AppendNumbers(std::string& json, const std::array<Number, Size>& values) {
    json += '[';
    for (std::size_t i = 0; i < Size; ++i) {
        if (i > 0) {
            json += ',';
        }
        AppendNumber(json, values[i]);
    }
    json += ']';
}

// The smallest or largest position of a primitive. Every digit of the `float` is there, because
// programs that read it as a `double` would else find points outside its bounds.
void AppendBound(std::string& json, const std::array<float, 3>& bound) {
    AppendNumbers(json, std::array<double, 3>{static_cast<double>(bound[0]),
                                              static_cast<double>(bound[1]),
                                              static_cast<double>(bound[2])});
}

void AppendExtras(std::string& json, const std::vector<GlbExtra>& extras) {
    json += "\"extras\":{";
    for (std::size_t i = 0; i < extras.size(); ++i) {
        if (i > 0) {
            json += ',';
        }
        AppendText(json, extras[i].mName);
        json += ':';
        const GlbValue& value = extras[i].mValue;
        if (const auto* text = std::get_if<std::string>(&value)) {
            AppendText(json, *text);
        } else if (const auto* whole = std::get_if<std::int64_t>(&value)) {
            AppendNumber(json, *whole);
        } else if (const auto* number = std::get_if<double>(&value)) {
            // A number that reads like a whole one keeps its point, so it comes back as a number.
            const std::size_t start = json.size();
            AppendNumber(json, *number);
            if (json.find_first_of(".e", start) == std::string::npos) {
                json += ".0";
            }
        } else {
            json += std::get<bool>(value) ? "true" : "false";
        }
    }
    json += '}';
}

void AppendNode(std::string& json, const GlbObject& object,
                const std::vector<std::size_t>& children) {
    json += '{';
    AppendKey(json, "name");
    AppendText(json, object.mName);
    if (object.mMesh) {
        json += ",\"mesh\":";
        AppendNumber(json, *object.mMesh);
    }
    if (!children.empty()) {
        json += ",\"children\":[";
        for (std::size_t i = 0; i < children.size(); ++i) {
            if (i > 0) {
                json += ',';
            }
            AppendNumber(json, children[i]);
        }
        json += ']';
    }
    if (std::ranges::any_of(object.mPositionM, [](double value) { return value != 0.0; })) {
        json += ",\"translation\":";
        AppendNumbers(json, object.mPositionM);
    }
    if (object.mFacing) {
        const std::array<double, 4> rotation = RotationOf(*object.mFacing);
        if (rotation[1] != 0.0) {
            json += ",\"rotation\":";
            AppendNumbers(json, rotation);
        }
    }
    if (object.mSize != 1.0) {
        json += ",\"scale\":";
        AppendNumbers(json, std::array<double, 3>{object.mSize, object.mSize, object.mSize});
    }
    if (!object.mExtras.empty()) {
        json += ',';
        AppendExtras(json, object.mExtras);
    }
    json += '}';
}

void AppendMaterial(std::string& json, const GlbMaterial& material) {
    json += '{';
    AppendKey(json, "name");
    AppendText(json, material.mName);
    json += ",\"pbrMetallicRoughness\":{";
    const std::array<float, 4> colour{LinearOfSrgb(material.mColour.mRed),
                                      LinearOfSrgb(material.mColour.mGreen),
                                      LinearOfSrgb(material.mColour.mBlue), 1.0F};
    if (std::ranges::any_of(colour, [](float value) { return value != 1.0F; })) {
        json += "\"baseColorFactor\":";
        AppendNumbers(json, colour);
        json += ',';
    }
    json += "\"metallicFactor\":0";
    if (material.mRoughness != 1.0) {
        json += ",\"roughnessFactor\":";
        AppendNumber(json, material.mRoughness);
    }
    json += "}}";
}

// The meshes and their accessors: three for each primitive, its positions, normals and indices.
void AppendMeshesAndAccessors(std::string& json, const GlbScene& scene, const BufferPlan& plan) {
    std::string accessors;
    std::uint64_t accessor = 0;
    json += ",\"meshes\":[";
    for (std::size_t m = 0; m < scene.mMeshes.size(); ++m) {
        if (m > 0) {
            json += ',';
        }
        json += '{';
        AppendKey(json, "name");
        AppendText(json, scene.mMeshes[m].mName);
        json += ",\"primitives\":[";
        const std::vector<Primitive>& primitives = plan.mMeshes[m].mPrimitives;
        const std::uint64_t pointView = 2 * std::uint64_t{m};
        for (std::size_t p = 0; p < primitives.size(); ++p) {
            const Primitive& primitive = primitives[p];
            if (p > 0) {
                json += ',';
            }
            json += "{\"attributes\":{\"POSITION\":";
            AppendNumber(json, accessor);
            json += ",\"NORMAL\":";
            AppendNumber(json, accessor + 1);
            json += "},\"indices\":";
            AppendNumber(json, accessor + 2);
            json += ",\"material\":";
            AppendNumber(json, primitive.mMaterial);
            json += '}';
            accessor += 3;

            accessors += accessors.empty() ? "{" : ",{";
            accessors += "\"bufferView\":";
            AppendNumber(accessors, pointView);
            if (primitive.mPointOffset != 0) {
                accessors += ",\"byteOffset\":";
                AppendNumber(accessors, primitive.mPointOffset);
            }
            accessors += ",\"componentType\":";
            AppendNumber(accessors, kFloat);
            accessors += ",\"count\":";
            AppendNumber(accessors, primitive.mPointCount);
            accessors += ",\"type\":\"VEC3\",\"max\":";
            AppendBound(accessors, primitive.mMax);
            accessors += ",\"min\":";
            AppendBound(accessors, primitive.mMin);
            accessors += "},{\"bufferView\":";
            AppendNumber(accessors, pointView);
            accessors += ",\"byteOffset\":";
            AppendNumber(accessors, primitive.mPointOffset + kNormalOffset);
            accessors += ",\"componentType\":";
            AppendNumber(accessors, kFloat);
            accessors += ",\"count\":";
            AppendNumber(accessors, primitive.mPointCount);
            accessors += ",\"type\":\"VEC3\"},{\"bufferView\":";
            AppendNumber(accessors, pointView + 1);
            if (primitive.mIndexOffset != 0) {
                accessors += ",\"byteOffset\":";
                AppendNumber(accessors, primitive.mIndexOffset);
            }
            accessors += ",\"componentType\":";
            AppendNumber(accessors, primitive.mIsWide ? kUnsignedInt : kUnsignedShort);
            accessors += ",\"count\":";
            AppendNumber(accessors, primitive.mIndexCount);
            accessors += ",\"type\":\"SCALAR\"}";
        }
        json += "]}";
    }
    json += "],\"accessors\":[";
    json += accessors;
    json += ']';
}

// The two buffer views of each mesh, its points and its indices, and the one buffer.
void AppendViewsAndBuffer(std::string& json, const BufferPlan& plan) {
    json += ",\"bufferViews\":[";
    for (std::size_t m = 0; m < plan.mMeshes.size(); ++m) {
        const MeshPlan& mesh = plan.mMeshes[m];
        json += m > 0 ? ",{" : "{";
        json += "\"buffer\":0";
        if (mesh.mPointOffset != 0) {
            json += ",\"byteOffset\":";
            AppendNumber(json, mesh.mPointOffset);
        }
        json += ",\"byteLength\":";
        AppendNumber(json, mesh.mPointBytes);
        json += ",\"byteStride\":";
        AppendNumber(json, kPointBytes);
        json += ",\"target\":";
        AppendNumber(json, kArrayBuffer);
        json += "},{\"buffer\":0,\"byteOffset\":";
        AppendNumber(json, plan.mPointBytes + mesh.mIndexOffset);
        json += ",\"byteLength\":";
        AppendNumber(json, mesh.mIndexBytes);
        json += ",\"target\":";
        AppendNumber(json, kElementArrayBuffer);
        json += '}';
    }
    json += "],\"buffers\":[{\"byteLength\":";
    AppendNumber(json, plan.mPointBytes + plan.mIndexBytes);
    json += "}]";
}

std::string MakeJson(const GlbScene& scene, const BufferPlan& plan) {
    std::string json = R"({"asset":{"generator":"City Grammar","version":"2.0")";
    // The file's extra values stand here and on the scene, as GlbScene::mExtras says.
    if (!scene.mExtras.empty()) {
        json += ',';
        AppendExtras(json, scene.mExtras);
    }
    json += "},\"scene\":0";

    std::vector<std::vector<std::size_t>> children(scene.mObjects.size());
    std::vector<std::size_t> roots;
    for (std::size_t i = 0; i < scene.mObjects.size(); ++i) {
        if (const std::optional<std::size_t> parent = scene.mObjects[i].mParent) {
            children[*parent].push_back(i);
        } else {
            roots.push_back(i);
        }
    }
    json += ",\"scenes\":[{";
    if (!roots.empty()) {
        json += "\"nodes\":[";
        for (std::size_t i = 0; i < roots.size(); ++i) {
            if (i > 0) {
                json += ',';
            }
            AppendNumber(json, roots[i]);
        }
        json += ']';
    }
    if (!scene.mExtras.empty()) {
        if (!roots.empty()) {
            json += ',';
        }
        AppendExtras(json, scene.mExtras);
    }
    json += "}]";

    if (!scene.mObjects.empty()) {
        json += ",\"nodes\":[";
        for (std::size_t i = 0; i < scene.mObjects.size(); ++i) {
            if (i > 0) {
                json += ',';
            }
            AppendNode(json, scene.mObjects[i], children[i]);
        }
        json += ']';
    }
    if (!scene.mMaterials.empty()) {
        json += ",\"materials\":[";
        for (std::size_t i = 0; i < scene.mMaterials.size(); ++i) {
            if (i > 0) {
                json += ',';
            }
            AppendMaterial(json, scene.mMaterials[i]);
        }
        json += ']';
    }
    if (!scene.mMeshes.empty()) {
        AppendMeshesAndAccessors(json, scene, plan);
        AppendViewsAndBuffer(json, plan);
    }
    json += '}';
    return json;
}

// Writes numbers little-endian into bytes that are already there, whatever the processor.
class ByteWriter {
public:
    explicit ByteWriter(std::vector<std::uint8_t>& bytes) noexcept : mBytes(bytes) {}

    void Put32(std::uint32_t value) noexcept {
        for (unsigned shift = 0; shift < 32; shift += 8) {
            mBytes[mAt++] = static_cast<std::uint8_t>(value >> shift);
        }
    }
    void Put16(std::uint16_t value) noexcept {
        mBytes[mAt++] = static_cast<std::uint8_t>(value);
        mBytes[mAt++] = static_cast<std::uint8_t>(value >> 8U);
    }
    void PutFloats(const std::array<float, 3>& values) noexcept {
        for (const float value : values) {
            Put32(std::bit_cast<std::uint32_t>(value));
        }
    }
    void PutText(std::string_view text) noexcept {
        for (const char character : text) {
            mBytes[mAt++] = static_cast<std::uint8_t>(character);
        }
    }
    // Moves on by `count` bytes, which stay as they are.
    void Skip(std::size_t count) noexcept { mAt += count; }
    [[nodiscard]] std::size_t At() const noexcept { return mAt; }

private:
    std::vector<std::uint8_t>& mBytes;
    std::size_t mAt = 0;
};

// Writes the buffer, or stops part of the way when the host stopped the work.
void WriteBuffer(ByteWriter& writer, const GlbScene& scene, const BufferPlan& plan,
                 const std::atomic<bool>* stop) {
    for (std::size_t m = 0; m < scene.mMeshes.size(); ++m) {
        if (IsStopped(stop)) {
            return;
        }
        const GlbMesh& mesh = scene.mMeshes[m];
        for (const Primitive& primitive : plan.mMeshes[m].mPrimitives) {
            for (const std::size_t p : primitive.mPieces) {
                const GlbPiece& piece = mesh.mPieces[p];
                for (const MeshPoint& point :
                     std::span(mesh.mPoints).subspan(piece.mFirstPoint, piece.mPointCount)) {
                    writer.PutFloats(point.mPosition);
                    writer.PutFloats(point.mNormal);
                }
            }
        }
    }
    for (std::size_t m = 0; m < scene.mMeshes.size(); ++m) {
        if (IsStopped(stop)) {
            return;
        }
        const GlbMesh& mesh = scene.mMeshes[m];
        for (const Primitive& primitive : plan.mMeshes[m].mPrimitives) {
            // The primitive's points are its pieces' points, one piece after the other.
            std::uint64_t base = 0;
            for (const std::size_t p : primitive.mPieces) {
                const GlbPiece& piece = mesh.mPieces[p];
                for (const auto& triangle :
                     std::span(mesh.mTriangles)
                         .subspan(piece.mFirstTriangle, piece.mTriangleCount)) {
                    for (const std::uint32_t index : triangle) {
                        const std::uint64_t own = base + (index - piece.mFirstPoint);
                        if (primitive.mIsWide) {
                            writer.Put32(static_cast<std::uint32_t>(own));
                        } else {
                            writer.Put16(static_cast<std::uint16_t>(own));
                        }
                    }
                }
                base += piece.mPointCount;
            }
            // The zeros up to a multiple of 4 bytes are there already.
            const std::uint64_t indexBytes = primitive.IndexBytes();
            writer.Skip(static_cast<std::size_t>(RoundUpTo4(indexBytes) - indexBytes));
        }
    }
}

Result<std::vector<std::uint8_t>> Encode(const GlbScene& scene, const std::atomic<bool>* stop) {
    std::optional<std::string> problem = SceneProblem(scene, stop);
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    if (problem) {
        return Malformed(std::move(*problem));
    }
    const BufferPlan plan = PlanBuffer(scene, stop);
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    const std::uint64_t binaryBytes = plan.mPointBytes + plan.mIndexBytes;
    // Before the JSON is written, so that a scene far too large stops early.
    if (Result<std::uint32_t> bytes = GlbFileBytes(0, binaryBytes); !bytes) {
        return Unexpected(std::move(bytes).error());
    }
    const std::string json = MakeJson(scene, plan);
    if (IsStopped(stop)) {
        return Unexpected(StoppedError());
    }
    Result<std::uint32_t> fileBytes = GlbFileBytes(json.size(), binaryBytes);
    if (!fileBytes) {
        return Unexpected(std::move(fileBytes).error());
    }

    // Zeros everywhere, so the binary chunk is filled up with them already.
    std::vector<std::uint8_t> glb(*fileBytes, 0);
    ByteWriter writer(glb);
    writer.Put32(kGlbMagic);
    writer.Put32(2);
    writer.Put32(*fileBytes);
    const auto jsonChunkBytes = static_cast<std::uint32_t>(RoundUpTo4(json.size()));
    writer.Put32(jsonChunkBytes);
    writer.Put32(kJsonChunkType);
    writer.PutText(json);
    writer.PutText(std::string(jsonChunkBytes - json.size(), ' '));
    if (binaryBytes > 0) {
        writer.Put32(static_cast<std::uint32_t>(binaryBytes));
        writer.Put32(kBinaryChunkType);
        WriteBuffer(writer, scene, plan, stop);
        if (IsStopped(stop)) {
            return Unexpected(StoppedError());
        }
    }
    CITY_GRAMMAR_ASSERT(writer.At() == glb.size(), "the file is as long as its header says");
    return glb;
}

} // namespace

float LinearOfSrgb(std::uint8_t channel) noexcept {
    return kLinearOfSrgb[channel];
}

std::array<double, 4> RotationOf(const GlbFacing& facing) noexcept {
    CITY_GRAMMAR_ASSERT(std::isfinite(facing.mEast) && std::isfinite(facing.mNorth) &&
                            (facing.mEast != 0.0 || facing.mNorth != 0.0),
                        "a facing is finite and has a length");
    // Scaled first, so that its length neither overflows nor underflows.
    const double largest = std::max(std::abs(facing.mEast), std::abs(facing.mNorth));
    const double east = facing.mEast / largest;
    const double north = facing.mNorth / largest;
    const double length = std::sqrt((east * east) + (north * north));
    // The sine and cosine of the turn from south, about y: +z turns to (sine, 0, cosine).
    // An east of -0 is 0, so that neither half of the turn becomes -0 in the file.
    const double sine = east == 0.0 ? 0.0 : east / length;
    const double cosine = -north / length;
    // sin(t/2) and cos(t/2), whose product is sine / 2. The larger is the one far from zero.
    double y = 0.0;
    double w = 0.0;
    if (cosine >= 0.0) {
        w = std::sqrt((1.0 + cosine) / 2.0);
        y = sine / (2.0 * w);
    } else {
        y = std::sqrt((1.0 - cosine) / 2.0);
        if (sine < 0.0) {
            y = -y;
        }
        w = sine / (2.0 * y);
    }
    return {0.0, y, 0.0, w};
}

Result<std::uint32_t> GlbFileBytes(std::uint64_t jsonBytes, std::uint64_t binaryBytes) noexcept {
    // Neither sum can overflow, since each part is checked against the largest file first.
    if (jsonBytes > kMaxGlbBytes || binaryBytes > kMaxGlbBytes) {
        return Malformed("The GLB file would be larger than the 4 GB that GLB allows");
    }
    std::uint64_t total = kHeaderBytes + kChunkHeaderBytes + RoundUpTo4(jsonBytes);
    if (binaryBytes > 0) {
        total += kChunkHeaderBytes + RoundUpTo4(binaryBytes);
    }
    if (total > kMaxGlbBytes) {
        return Malformed(std::format("The GLB file would be {} bytes, more than the 4 GB that GLB "
                                     "allows",
                                     total));
    }
    return static_cast<std::uint32_t>(total);
}

Result<std::vector<std::uint8_t>> EncodeGlb(const GlbScene& scene,
                                            const std::atomic<bool>* stop) noexcept {
    try {
        return Encode(scene, stop);
    } catch (...) {
        return Unexpected(NotEnoughMemory("write the GLB file"));
    }
}

} // namespace CityGrammar::Detail
