#pragma once

#include "unit/Export/Json.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The tests' own check of a GLB file, apart from the writer's code: it reads the bytes back and
// lists what is wrong, by the rules of the glTF 2.0 specification
// (https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html) and the ticket's own. It checks the
// header and chunks; every index, size, offset and alignment; `min` and `max`; finite numbers;
// normals; unique names; no empty lists; no extensions; and that every node can be reached from
// the scene exactly once. It also reads accessors back, for the tests.
namespace GlbChecks {

using Bytes = std::vector<std::uint8_t>;
using Float3 = std::array<float, 3>;

inline constexpr std::uint32_t kMagic = 0x46546C67U;
inline constexpr std::uint32_t kJsonType = 0x4E4F534AU;
inline constexpr std::uint32_t kBinaryType = 0x004E4942U;
/// How far a normal's length may be from 1.
inline constexpr double kNormalTolerance = 0.0005;
/// How far a rotation's length may be from 1.
inline constexpr double kRotationTolerance = 0.000001;

inline std::uint32_t Read32(std::span<const std::uint8_t> bytes, std::size_t at) {
    return static_cast<std::uint32_t>(bytes[at]) |
           (static_cast<std::uint32_t>(bytes[at + 1]) << 8U) |
           (static_cast<std::uint32_t>(bytes[at + 2]) << 16U) |
           (static_cast<std::uint32_t>(bytes[at + 3]) << 24U);
}

inline void Put32(Bytes& bytes, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8) {
        bytes.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}

/// A GLB file split into its parts.
struct GlbFile {
    /// The JSON chunk's bytes, with its padding.
    std::string mJsonChunk;
    Json::Value mJson;
    bool mHasBinary = false;
    /// The binary chunk's bytes, with its padding.
    Bytes mBinary;
};

/// A GLB file of the JSON text and binary chunk, each filled up to a multiple of 4 bytes as the
/// specification says, for the check's own tests.
inline Bytes PackText(std::string json, const std::optional<Bytes>& binary) {
    json.resize((json.size() + 3) / 4 * 4, ' ');
    Bytes bytes;
    Put32(bytes, kMagic);
    Put32(bytes, 2);
    Put32(bytes, 0);
    Put32(bytes, static_cast<std::uint32_t>(json.size()));
    Put32(bytes, kJsonType);
    for (const char character : json) {
        bytes.push_back(static_cast<std::uint8_t>(character));
    }
    if (binary) {
        Bytes data = *binary;
        data.resize((data.size() + 3) / 4 * 4, 0);
        Put32(bytes, static_cast<std::uint32_t>(data.size()));
        Put32(bytes, kBinaryType);
        bytes.insert(bytes.end(), data.begin(), data.end());
    }
    const auto length = static_cast<std::uint32_t>(bytes.size());
    for (std::size_t i = 0; i < 4; ++i) {
        bytes[8 + i] = static_cast<std::uint8_t>(length >> (8U * i));
    }
    return bytes;
}

/// The same, from a JSON value.
inline Bytes Pack(const Json::Value& json, const std::optional<Bytes>& binary) {
    return PackText(Json::Write(json), binary);
}

/// Whether the text is valid UTF-8: no overlong forms, surrogates or values above U+10FFFF.
inline bool IsUtf8(std::string_view text) {
    std::size_t at = 0;
    while (at < text.size()) {
        const auto lead = static_cast<unsigned char>(text[at]);
        std::size_t length = 0;
        std::uint32_t code = 0;
        if (lead < 0x80U) {
            ++at;
            continue;
        }
        if (lead >= 0xC2U && lead < 0xE0U) {
            length = 2;
            code = lead & 0x1FU;
        } else if (lead >= 0xE0U && lead < 0xF0U) {
            length = 3;
            code = lead & 0x0FU;
        } else if (lead >= 0xF0U && lead < 0xF5U) {
            length = 4;
            code = lead & 0x07U;
        } else {
            return false;
        }
        if (at + length > text.size()) {
            return false;
        }
        for (std::size_t i = 1; i < length; ++i) {
            const auto next = static_cast<unsigned char>(text[at + i]);
            if ((next & 0xC0U) != 0x80U) {
                return false;
            }
            code = (code << 6U) | (next & 0x3FU);
        }
        const bool overlong = (length == 3 && code < 0x800U) || (length == 4 && code < 0x10000U);
        if (overlong || (code >= 0xD800U && code < 0xE000U) || code > 0x10FFFFU) {
            return false;
        }
        at += length;
    }
    return true;
}

/// Splits the bytes into the JSON and binary chunks and reads the JSON, or adds what is wrong to
/// `problems` and gives nothing.
inline std::optional<GlbFile> Split(std::span<const std::uint8_t> bytes,
                                    std::vector<std::string>& problems) {
    if (bytes.size() < 20) {
        problems.emplace_back("header: the file is shorter than a header and a chunk header");
        return std::nullopt;
    }
    if (Read32(bytes, 0) != kMagic) {
        problems.emplace_back("header: the magic isn't glTF");
    }
    if (Read32(bytes, 4) != 2) {
        problems.emplace_back("header: the version isn't 2");
    }
    if (Read32(bytes, 8) != bytes.size()) {
        problems.push_back("header: the length is " + std::to_string(Read32(bytes, 8)) +
                           ", but the file has " + std::to_string(bytes.size()) + " bytes");
    }
    GlbFile file;
    std::size_t at = 12;
    int chunk = 0;
    while (at < bytes.size()) {
        if (bytes.size() - at < 8) {
            problems.emplace_back("chunks: bytes after the last chunk");
            return std::nullopt;
        }
        const std::uint32_t length = Read32(bytes, at);
        const std::uint32_t type = Read32(bytes, at + 4);
        at += 8;
        if (length > bytes.size() - at) {
            problems.emplace_back("chunks: a chunk runs past the end of the file");
            return std::nullopt;
        }
        if (length % 4 != 0) {
            problems.emplace_back("chunks: a chunk's length isn't a multiple of 4");
        }
        const auto data = bytes.subspan(at, length);
        if (chunk == 0) {
            if (type != kJsonType) {
                problems.emplace_back("chunks: the first chunk isn't JSON");
                return std::nullopt;
            }
            for (const std::uint8_t byte : data) {
                file.mJsonChunk += static_cast<char>(byte);
            }
        } else if (chunk == 1 && type == kBinaryType) {
            file.mHasBinary = true;
            file.mBinary.assign(data.begin(), data.end());
        } else {
            problems.emplace_back("chunks: a chunk other than one JSON and one binary chunk");
        }
        at += length;
        ++chunk;
    }
    if (!IsUtf8(file.mJsonChunk)) {
        problems.emplace_back("json: isn't valid UTF-8");
        return std::nullopt;
    }
    Json::Parser parser(file.mJsonChunk);
    std::optional<Json::Value> json = parser.ParseValue();
    if (!json) {
        problems.push_back("json: " + parser.Error());
        return std::nullopt;
    }
    if (std::string_view(file.mJsonChunk).substr(parser.ValueEnd()).find_first_not_of(' ') !=
        std::string_view::npos) {
        problems.emplace_back("json: the chunk isn't filled up with spaces after the JSON");
    }
    if (json->mKind != Json::Value::Kind::Object) {
        problems.emplace_back("json: isn't an object");
        return std::nullopt;
    }
    file.mJson = std::move(*json);
    return file;
}

/// A whole number from 0 to 2^53, or nothing.
inline std::optional<std::uint64_t> WholeOf(const Json::Value* value) {
    if (value == nullptr || !value->IsWhole() || value->mNumber < 0.0 ||
        value->mNumber > 9007199254740992.0) {
        return std::nullopt;
    }
    return static_cast<std::uint64_t>(value->mNumber);
}

/// The list called `key` in `object`, or an empty one.
inline const std::vector<Json::Value>& ListOf(const Json::Value& object, std::string_view key) {
    static const std::vector<Json::Value> kNone;
    const Json::Value* list = object.Find(key);
    return list != nullptr && list->mKind == Json::Value::Kind::List ? list->mItems : kNone;
}

/// The bytes of one component of an accessor's type, or 0 for one glTF doesn't know.
inline std::uint64_t ComponentBytes(std::uint64_t componentType) {
    switch (componentType) {
    case 5120:
    case 5121:
        return 1;
    case 5122:
    case 5123:
        return 2;
    case 5125:
    case 5126:
        return 4;
    default:
        return 0;
    }
}

/// The components of an accessor's type, or 0 for one glTF doesn't know.
inline std::uint64_t ComponentCount(std::string_view type) {
    if (type == "SCALAR") {
        return 1;
    }
    if (type == "VEC2") {
        return 2;
    }
    if (type == "VEC3") {
        return 3;
    }
    if (type == "VEC4" || type == "MAT2") {
        return 4;
    }
    if (type == "MAT3") {
        return 9;
    }
    if (type == "MAT4") {
        return 16;
    }
    return 0;
}

/// An accessor whose bytes all lie in the binary chunk.
struct Accessor {
    bool mValid = false;
    std::uint64_t mView = 0;
    std::uint64_t mComponentType = 0;
    std::uint64_t mComponents = 0;
    std::uint64_t mCount = 0;
    /// Bytes from the start of the binary chunk to its first element.
    std::uint64_t mStart = 0;
    std::uint64_t mStride = 0;
};

/// The check, with what it has found so far.
class Checker {
public:
    explicit Checker(GlbFile file) : mFile(std::move(file)), mRoot(mFile.mJson) {}

    std::vector<std::string> Run() {
        CheckLists(mRoot, "");
        CheckAsset();
        CheckBuffers();
        CheckViews();
        CheckAccessors();
        CheckMeshes();
        CheckViewUses();
        CheckMaterials();
        CheckNodes();
        CheckNames("nodes");
        CheckNames("meshes");
        CheckNames("materials");
        return std::move(mProblems);
    }

    /// The accessor's elements of 3 floats. Precondition: Run found nothing wrong.
    [[nodiscard]] std::vector<Float3> Floats3(std::size_t index) const {
        std::vector<Float3> values;
        const Accessor& accessor = mAccessors.at(index);
        for (std::uint64_t i = 0; i < accessor.mCount; ++i) {
            values.push_back(FloatsAt(accessor, i));
        }
        return values;
    }

    /// The accessor's whole numbers. Precondition: Run found nothing wrong.
    [[nodiscard]] std::vector<std::uint32_t> Indices(std::size_t index) const {
        std::vector<std::uint32_t> values;
        const Accessor& accessor = mAccessors.at(index);
        for (std::uint64_t i = 0; i < accessor.mCount; ++i) {
            values.push_back(IndexAt(accessor, i));
        }
        return values;
    }

    [[nodiscard]] const Json::Value& Root() const { return mRoot; }
    [[nodiscard]] const GlbFile& File() const { return mFile; }

private:
    void Add(std::string problem) { mProblems.push_back(std::move(problem)); }

    static std::string At(std::string_view list, std::size_t index) {
        return std::string(list) + "[" + std::to_string(index) + "]";
    }

    // No empty lists, keys that are there twice, or extensions, anywhere. The keys of extras are
    // names that the scene chose, so they may start with "extensions".
    void CheckLists(const Json::Value& value, const std::string& path, bool inExtras = false) {
        if (value.mKind == Json::Value::Kind::List) {
            if (value.mItems.empty()) {
                Add(path + ": is an empty list");
            }
            for (std::size_t i = 0; i < value.mItems.size(); ++i) {
                CheckLists(value.mItems[i], At(path, i));
            }
        } else if (value.mKind == Json::Value::Kind::Object) {
            std::set<std::string_view> keys;
            for (const Json::Member& member : value.mMembers) {
                const std::string memberPath =
                    path.empty() ? member.mKey : path + "." + member.mKey;
                if (!keys.insert(member.mKey).second) {
                    Add(memberPath + ": is there twice");
                }
                if (!inExtras && member.mKey.starts_with("extensions")) {
                    Add(memberPath + ": is an extension");
                }
                CheckLists(member.mValue, memberPath, member.mKey == "extras");
            }
        }
    }

    void CheckAsset() {
        const Json::Value* asset = mRoot.Find("asset");
        const Json::Value* version = asset != nullptr ? asset->Find("version") : nullptr;
        if (version == nullptr || version->mKind != Json::Value::Kind::Text ||
            version->mText != "2.0") {
            Add("asset: the version isn't 2.0");
        }
    }

    // The index in `value` names one of `size` elements, or the problem is added.
    std::optional<std::uint64_t> IndexIn(const Json::Value* value, std::size_t size,
                                         const std::string& path) {
        const std::optional<std::uint64_t> index = WholeOf(value);
        if (!index || *index >= size) {
            Add(path + ": isn't an index into its list");
            return std::nullopt;
        }
        return index;
    }

    void CheckBuffers() {
        const auto& buffers = ListOf(mRoot, "buffers");
        if (buffers.size() > 1) {
            Add("buffers: more than one");
        }
        if (buffers.empty()) {
            if (mFile.mHasBinary) {
                Add("buffers: none, but the file has a binary chunk");
            }
            return;
        }
        const Json::Value& buffer = buffers[0];
        const std::optional<std::uint64_t> length = WholeOf(buffer.Find("byteLength"));
        if (buffer.Find("uri") != nullptr) {
            Add("buffers[0]: lies outside the file");
        } else if (!mFile.mHasBinary) {
            Add("buffers[0]: the file has no binary chunk");
        } else if (!length || *length < 1 || *length > mFile.mBinary.size() ||
                   mFile.mBinary.size() - *length > 3) {
            Add("buffers[0].byteLength: doesn't match the binary chunk");
        } else {
            mBufferBytes = *length;
        }
    }

    void CheckViews() {
        const auto& views = ListOf(mRoot, "bufferViews");
        mViews.assign(views.size(), {});
        for (std::size_t i = 0; i < views.size(); ++i) {
            const std::string path = At("bufferViews", i);
            const Json::Value& view = views[i];
            if (!IndexIn(view.Find("buffer"), ListOf(mRoot, "buffers").size(), path + ".buffer")) {
                continue;
            }
            const std::optional<std::uint64_t> offset = view.Find("byteOffset") != nullptr
                                                            ? WholeOf(view.Find("byteOffset"))
                                                            : std::uint64_t{0};
            const std::optional<std::uint64_t> length = WholeOf(view.Find("byteLength"));
            if (!offset || !length || *length < 1) {
                Add(path + ": needs a byteLength of 1 or more and a byteOffset of 0 or more");
                continue;
            }
            if (*offset + *length > mBufferBytes) {
                Add(path + ": runs past the end of its buffer");
                continue;
            }
            std::uint64_t stride = 0;
            if (const Json::Value* strideValue = view.Find("byteStride")) {
                const std::optional<std::uint64_t> given = WholeOf(strideValue);
                if (!given || *given < 4 || *given > 252 || *given % 4 != 0) {
                    Add(path + ".byteStride: isn't a multiple of 4 from 4 to 252");
                    continue;
                }
                stride = *given;
            }
            mViews[i] = {.mValid = true, .mOffset = *offset, .mLength = *length, .mStride = stride};
        }
    }

    void CheckAccessors() {
        const auto& accessors = ListOf(mRoot, "accessors");
        mAccessors.assign(accessors.size(), {});
        for (std::size_t i = 0; i < accessors.size(); ++i) {
            const std::string path = At("accessors", i);
            const Json::Value& json = accessors[i];
            const std::optional<std::uint64_t> viewIndex =
                IndexIn(json.Find("bufferView"), mViews.size(), path + ".bufferView");
            const std::optional<std::uint64_t> componentType = WholeOf(json.Find("componentType"));
            const Json::Value* type = json.Find("type");
            const std::uint64_t componentBytes = componentType ? ComponentBytes(*componentType) : 0;
            const std::uint64_t components =
                type != nullptr && type->mKind == Json::Value::Kind::Text
                    ? ComponentCount(type->mText)
                    : 0;
            if (componentBytes == 0 || components == 0) {
                Add(path + ": has an unknown componentType or type");
                continue;
            }
            const std::optional<std::uint64_t> count = WholeOf(json.Find("count"));
            if (!count || *count < 1) {
                Add(path + ".count: isn't 1 or more");
                continue;
            }
            const std::optional<std::uint64_t> offset = json.Find("byteOffset") != nullptr
                                                            ? WholeOf(json.Find("byteOffset"))
                                                            : std::uint64_t{0};
            if (!offset) {
                Add(path + ".byteOffset: isn't 0 or more");
                continue;
            }
            if (!viewIndex || !mViews[*viewIndex].mValid) {
                continue;
            }
            const View& view = mViews[*viewIndex];
            if (*offset % componentBytes != 0 || (view.mOffset + *offset) % componentBytes != 0) {
                Add(path + ".byteOffset: isn't aligned to its components");
                continue;
            }
            const std::uint64_t elementBytes = componentBytes * components;
            const std::uint64_t stride = view.mStride != 0 ? view.mStride : elementBytes;
            if (stride < elementBytes) {
                Add(path + ": its elements are longer than its view's byteStride");
                continue;
            }
            if (*offset + (stride * (*count - 1)) + elementBytes > view.mLength) {
                Add(path + ": runs past the end of its view");
                continue;
            }
            mAccessors[i] = {.mValid = true,
                             .mView = *viewIndex,
                             .mComponentType = *componentType,
                             .mComponents = components,
                             .mCount = *count,
                             .mStart = view.mOffset + *offset,
                             .mStride = stride};
        }
    }

    [[nodiscard]] Float3 FloatsAt(const Accessor& accessor, std::uint64_t element) const {
        Float3 values{};
        for (std::size_t axis = 0; axis < 3; ++axis) {
            values[axis] = std::bit_cast<float>(
                Read32(mFile.mBinary, accessor.mStart + (accessor.mStride * element) + (4 * axis)));
        }
        return values;
    }

    [[nodiscard]] std::uint32_t IndexAt(const Accessor& accessor, std::uint64_t element) const {
        const std::size_t at = accessor.mStart + (accessor.mStride * element);
        switch (accessor.mComponentType) {
        case 5121:
            return mFile.mBinary[at];
        case 5123:
            return static_cast<std::uint32_t>(mFile.mBinary[at]) |
                   (static_cast<std::uint32_t>(mFile.mBinary[at + 1]) << 8U);
        default:
            return Read32(mFile.mBinary, at);
        }
    }

    // The accessor of a primitive's attribute, checked to be 3 floats, or nothing.
    const Accessor* Vec3Floats(const Json::Value* index, const std::string& path) {
        const std::optional<std::uint64_t> at = IndexIn(index, mAccessors.size(), path);
        if (!at || !mAccessors[*at].mValid) {
            return nullptr;
        }
        const Accessor& accessor = mAccessors[*at];
        if (accessor.mComponentType != 5126 || accessor.mComponents != 3) {
            Add(path + ": isn't a VEC3 of floats");
            return nullptr;
        }
        ++mViews[accessor.mView].mVertexAccessors;
        return &accessor;
    }

    void CheckPositions(const Accessor& accessor, std::size_t index, const std::string& path) {
        const Json::Value& json = ListOf(mRoot, "accessors")[index];
        Float3 low{};
        Float3 high{};
        for (std::uint64_t i = 0; i < accessor.mCount; ++i) {
            const Float3 position = FloatsAt(accessor, i);
            if (!std::ranges::all_of(position, [](float value) { return std::isfinite(value); })) {
                Add(path + ": a position isn't finite");
                return;
            }
            for (std::size_t axis = 0; axis < 3; ++axis) {
                low[axis] = i == 0 ? position[axis] : std::min(low[axis], position[axis]);
                high[axis] = i == 0 ? position[axis] : std::max(high[axis], position[axis]);
            }
        }
        const auto matches = [&](std::string_view key, const Float3& expected) {
            const auto& list = ListOf(json, key);
            if (list.size() != 3) {
                return false;
            }
            for (std::size_t axis = 0; axis < 3; ++axis) {
                if (list[axis].mKind != Json::Value::Kind::Number ||
                    list[axis].mNumber != static_cast<double>(expected[axis])) {
                    return false;
                }
            }
            return true;
        };
        if (!matches("min", low) || !matches("max", high)) {
            Add(At("accessors", index) + ": its min and max aren't its positions' exactly");
        }
    }

    void CheckNormals(const Accessor& accessor, const std::string& path) {
        for (std::uint64_t i = 0; i < accessor.mCount; ++i) {
            const Float3 normal = FloatsAt(accessor, i);
            if (!std::ranges::all_of(normal, [](float value) { return std::isfinite(value); })) {
                Add(path + ": a normal isn't finite");
                return;
            }
            double square = 0.0;
            for (const float value : normal) {
                square += static_cast<double>(value) * static_cast<double>(value);
            }
            const double length = std::sqrt(square);
            if (std::abs(length - 1.0) > kNormalTolerance) {
                Add(path + ": a normal isn't 1 long");
                return;
            }
        }
    }

    void CheckIndices(const Json::Value* indexValue, std::uint64_t pointCount,
                      const std::string& path) {
        const std::optional<std::uint64_t> at = IndexIn(indexValue, mAccessors.size(), path);
        if (!at || !mAccessors[*at].mValid) {
            return;
        }
        const Accessor& accessor = mAccessors[*at];
        ++mViews[accessor.mView].mIndexAccessors;
        const std::uint64_t type = accessor.mComponentType;
        if ((type != 5121 && type != 5123 && type != 5125) || accessor.mComponents != 1) {
            Add(path + ": isn't a SCALAR of unsigned whole numbers");
            return;
        }
        if (accessor.mCount % 3 != 0) {
            Add(path + ": doesn't hold whole triangles");
        }
        const std::uint64_t restart = type == 5121 ? 0xFFU : type == 5123 ? 0xFFFFU : 0xFFFFFFFFU;
        for (std::uint64_t i = 0; i < accessor.mCount; ++i) {
            const std::uint32_t index = IndexAt(accessor, i);
            if (index == restart) {
                Add(path + ": holds the largest value of its type, which isn't allowed");
                return;
            }
            if (index >= pointCount) {
                Add(path + ": names a point its primitive doesn't have");
                return;
            }
        }
    }

    void CheckMeshes() {
        const auto& meshes = ListOf(mRoot, "meshes");
        const std::size_t materialCount = ListOf(mRoot, "materials").size();
        for (std::size_t m = 0; m < meshes.size(); ++m) {
            const auto& primitives = ListOf(meshes[m], "primitives");
            if (primitives.empty()) {
                Add(At("meshes", m) + ": has no primitives");
            }
            for (std::size_t p = 0; p < primitives.size(); ++p) {
                const std::string path = At(At("meshes", m) + ".primitives", p);
                const Json::Value& primitive = primitives[p];
                if (const Json::Value* mode = primitive.Find("mode");
                    mode != nullptr && WholeOf(mode) != 4U) {
                    Add(path + ".mode: isn't triangles");
                }
                if (primitive.Find("material") != nullptr) {
                    static_cast<void>(
                        IndexIn(primitive.Find("material"), materialCount, path + ".material"));
                }
                const Json::Value* attributes = primitive.Find("attributes");
                if (attributes == nullptr || attributes->Find("POSITION") == nullptr ||
                    attributes->Find("NORMAL") == nullptr) {
                    Add(path + ": needs a POSITION and a NORMAL");
                    continue;
                }
                const Accessor* positions =
                    Vec3Floats(attributes->Find("POSITION"), path + ".attributes.POSITION");
                const Accessor* normals =
                    Vec3Floats(attributes->Find("NORMAL"), path + ".attributes.NORMAL");
                if (positions == nullptr || normals == nullptr) {
                    continue;
                }
                if (positions->mCount != normals->mCount) {
                    Add(path + ": its POSITION and NORMAL have different counts");
                }
                CheckPositions(*positions, *WholeOf(attributes->Find("POSITION")),
                               path + ".attributes.POSITION");
                CheckNormals(*normals, path + ".attributes.NORMAL");
                if (primitive.Find("indices") == nullptr) {
                    Add(path + ": has no indices");
                } else {
                    CheckIndices(primitive.Find("indices"), positions->mCount, path + ".indices");
                }
            }
        }
    }

    void CheckViewUses() {
        const auto& views = ListOf(mRoot, "bufferViews");
        for (std::size_t i = 0; i < mViews.size(); ++i) {
            const View& view = mViews[i];
            const bool hasStride = views[i].Find("byteStride") != nullptr;
            if (view.mVertexAccessors > 1 && !hasStride) {
                Add(At("bufferViews", i) + ": holds points for several accessors without a "
                                           "byteStride");
            }
            if (view.mIndexAccessors > 0 && hasStride) {
                Add(At("bufferViews", i) + ": holds indices but has a byteStride");
            }
            if (view.mIndexAccessors > 0 && view.mVertexAccessors > 0) {
                Add(At("bufferViews", i) + ": holds both points and indices");
            }
        }
    }

    // Each value in the object's list called `key` is a number from 0 to 1.
    void CheckFactors(const Json::Value& object, std::string_view key, std::size_t count,
                      const std::string& path) {
        const Json::Value* value = object.Find(key);
        if (value == nullptr) {
            return;
        }
        const std::vector<Json::Value> single{*value};
        const auto& items = count == 1 ? single : value->mItems;
        const bool fits =
            items.size() == count && std::ranges::all_of(items, [](const Json::Value& item) {
                return item.mKind == Json::Value::Kind::Number && item.mNumber >= 0.0 &&
                       item.mNumber <= 1.0;
            });
        if (!fits) {
            Add(path + "." + std::string(key) + ": isn't from 0 to 1");
        }
    }

    void CheckMaterials() {
        const auto& materials = ListOf(mRoot, "materials");
        for (std::size_t i = 0; i < materials.size(); ++i) {
            const Json::Value* pbr = materials[i].Find("pbrMetallicRoughness");
            if (pbr == nullptr) {
                continue;
            }
            const std::string path = At("materials", i) + ".pbrMetallicRoughness";
            CheckFactors(*pbr, "baseColorFactor", 4, path);
            CheckFactors(*pbr, "metallicFactor", 1, path);
            CheckFactors(*pbr, "roughnessFactor", 1, path);
        }
    }

    // The node's translation, rotation and scale are lists of numbers, and its rotation unit.
    void CheckPlacement(const Json::Value& node, const std::string& path) {
        for (const auto& [key, count] :
             {std::pair<std::string_view, std::size_t>{"translation", 3U},
              {"rotation", 4U},
              {"scale", 3U}}) {
            const Json::Value* value = node.Find(key);
            if (value == nullptr) {
                continue;
            }
            const bool numbers = value->mItems.size() == count &&
                                 std::ranges::all_of(value->mItems, [](const Json::Value& item) {
                                     return item.mKind == Json::Value::Kind::Number;
                                 });
            if (!numbers) {
                Add(path + "." + std::string(key) + ": isn't " + std::to_string(count) +
                    " numbers");
            } else if (key == "rotation") {
                double square = 0.0;
                for (const Json::Value& item : value->mItems) {
                    square += item.mNumber * item.mNumber;
                }
                if (std::abs(std::sqrt(square) - 1.0) > kRotationTolerance) {
                    Add(path + ".rotation: isn't 1 long");
                }
            }
        }
    }

    void Visit(std::uint64_t node, std::vector<int>& visits) {
        if (++visits[node] > 1) {
            return;
        }
        const auto& nodes = ListOf(mRoot, "nodes");
        const auto& children = ListOf(nodes[node], "children");
        for (std::size_t c = 0; c < children.size(); ++c) {
            if (const std::optional<std::uint64_t> child =
                    IndexIn(&children[c], nodes.size(), At(At("nodes", node) + ".children", c))) {
                Visit(*child, visits);
            }
        }
    }

    void CheckNodes() {
        const auto& nodes = ListOf(mRoot, "nodes");
        const std::size_t meshCount = ListOf(mRoot, "meshes").size();
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            if (nodes[i].Find("mesh") != nullptr) {
                static_cast<void>(
                    IndexIn(nodes[i].Find("mesh"), meshCount, At("nodes", i) + ".mesh"));
            }
            CheckPlacement(nodes[i], At("nodes", i));
        }
        const auto& scenes = ListOf(mRoot, "scenes");
        if (scenes.empty()) {
            if (!nodes.empty()) {
                Add("scenes: none, but there are nodes");
            }
            return;
        }
        const std::optional<std::uint64_t> scene =
            IndexIn(mRoot.Find("scene"), scenes.size(), "scene");
        if (!scene) {
            return;
        }
        std::vector<int> visits(nodes.size(), 0);
        const auto& roots = ListOf(scenes[*scene], "nodes");
        for (std::size_t r = 0; r < roots.size(); ++r) {
            if (const std::optional<std::uint64_t> root =
                    IndexIn(&roots[r], nodes.size(), At(At("scenes", *scene) + ".nodes", r))) {
                Visit(*root, visits);
            }
        }
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            if (visits[i] != 1) {
                Add(At("nodes", i) + ": is reached from the scene " + std::to_string(visits[i]) +
                    " times, not once");
            }
        }
    }

    void CheckNames(std::string_view key) {
        std::set<std::string> seen;
        const auto& items = ListOf(mRoot, key);
        for (std::size_t i = 0; i < items.size(); ++i) {
            const Json::Value* name = items[i].Find("name");
            if (name != nullptr && !seen.insert(name->mText).second) {
                Add(At(key, i) + ".name: is the name of another one");
            }
        }
    }

    struct View {
        bool mValid = false;
        std::uint64_t mOffset = 0;
        std::uint64_t mLength = 0;
        std::uint64_t mStride = 0;
        int mVertexAccessors = 0;
        int mIndexAccessors = 0;
    };

    GlbFile mFile;
    const Json::Value& mRoot;
    std::uint64_t mBufferBytes = 0;
    std::vector<View> mViews;
    std::vector<Accessor> mAccessors;
    std::vector<std::string> mProblems;
};

/// What is wrong with the GLB file, or nothing.
inline std::vector<std::string> Problems(std::span<const std::uint8_t> bytes) {
    std::vector<std::string> problems;
    std::optional<GlbFile> file = Split(bytes, problems);
    if (!file) {
        return problems;
    }
    std::vector<std::string> more = Checker(std::move(*file)).Run();
    problems.insert(problems.end(), more.begin(), more.end());
    return problems;
}

} // namespace GlbChecks
