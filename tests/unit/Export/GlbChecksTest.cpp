#include "unit/Export/GlbChecks.hpp"

#include "unit/Export/Json.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using GlbChecks::Bytes;
using GlbChecks::Problems;

// A file that is right: a node at the top with a child that has a mesh of one triangle, one
// material, and extras whose name starts with "extensions", which is allowed there.
constexpr std::string_view kGoodJson =
    R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0],"extras":{"extensions_of":"x"}}],)"
    R"("nodes":[{"name":"top","children":[1]},{"name":"house","mesh":0,"translation":[1,2,3],)"
    R"("rotation":[0,1,0,0],"scale":[2,2,2]}],)"
    R"("materials":[{"name":"wall","pbrMetallicRoughness":{"baseColorFactor":[1,0.5,0.25,1],)"
    R"("metallicFactor":0,"roughnessFactor":0.5}}],)"
    R"("meshes":[{"name":"m","primitives":[{"attributes":{"POSITION":0,"NORMAL":1},"indices":2,)"
    R"("material":0}]}],)"
    R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3",)"
    R"("min":[0,0,0],"max":[1,1,0]},)"
    R"({"bufferView":0,"byteOffset":12,"componentType":5126,"count":3,"type":"VEC3"},)"
    R"({"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],)"
    R"("bufferViews":[{"buffer":0,"byteLength":72,"byteStride":24},)"
    R"({"buffer":0,"byteOffset":72,"byteLength":6}],"buffers":[{"byteLength":78}]})";

Json::Value Parse(std::string_view text) {
    Json::Parser parser(text);
    std::optional<Json::Value> value = parser.ParseValue();
    EXPECT_TRUE(value.has_value()) << parser.Error();
    return value.value_or(Json::Value{});
}

void PutFloat(Bytes& bytes, std::size_t at, float value) {
    const auto bits = std::bit_cast<std::uint32_t>(value);
    for (std::size_t i = 0; i < 4; ++i) {
        bytes[at + i] = static_cast<std::uint8_t>(bits >> (8U * i));
    }
}

void PutShort(Bytes& bytes, std::size_t at, std::uint16_t value) {
    bytes[at] = static_cast<std::uint8_t>(value);
    bytes[at + 1] = static_cast<std::uint8_t>(value >> 8U);
}

// The points (0, 0, 0), (1, 0, 0) and (0, 1, 0), each facing +z, then the indices 0, 1, 2.
Bytes GoodBinary() {
    Bytes binary(78, 0);
    const std::array<GlbChecks::Float3, 3> positions{{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}};
    for (std::size_t point = 0; point < 3; ++point) {
        for (std::size_t axis = 0; axis < 3; ++axis) {
            PutFloat(binary, (24 * point) + (4 * axis), positions[point][axis]);
        }
        PutFloat(binary, (24 * point) + 20, 1.0F);
        PutShort(binary, 72 + (2 * point), static_cast<std::uint16_t>(point));
    }
    return binary;
}

Json::Value& Get(Json::Value& value, std::string_view key) {
    Json::Value* member = value.Find(key);
    EXPECT_NE(member, nullptr) << key;
    static Json::Value sNone;
    return member != nullptr ? *member : sNone;
}

Json::Value& Item(Json::Value& value, std::string_view key, std::size_t index) {
    return Get(value, key).mItems.at(index);
}

void Set(Json::Value& object, std::string_view key, std::string_view json) {
    if (Json::Value* member = object.Find(key)) {
        *member = Parse(json);
    } else {
        object.mMembers.push_back({.mKey = std::string(key), .mValue = Parse(json)});
    }
}

void Remove(Json::Value& object, std::string_view key) {
    std::erase_if(object.mMembers, [&](const Json::Member& member) { return member.mKey == key; });
}

bool Mentions(const std::vector<std::string>& problems, std::string_view text) {
    return std::ranges::any_of(problems, [&](const std::string& problem) {
        return problem.find(text) != std::string::npos;
    });
}

// One mistake in the JSON or the binary chunk, and words of the problem the check must find.
struct Mistake {
    std::string_view mName;
    std::function<void(Json::Value&, std::optional<Bytes>&)> mMake;
    std::string_view mProblem;
};

TEST(GlbChecks, PassesAGoodFile) {
    const std::vector<std::string> problems =
        Problems(GlbChecks::PackText(std::string(kGoodJson), GoodBinary()));
    EXPECT_TRUE(problems.empty()) << problems.front();
}

// The other side of the edges that "a normal too long", "a normal too short" and "a rotation that
// isn't 1 long" pin below.
TEST(GlbChecks, AcceptsNormalsAndRotationsWithinTheirTolerance) {
    for (const float normalZ : {1.0004F, 0.9996F}) {
        Bytes binary = GoodBinary();
        PutFloat(binary, 20, normalZ);
        const std::vector<std::string> problems =
            Problems(GlbChecks::PackText(std::string(kGoodJson), binary));
        EXPECT_TRUE(problems.empty()) << normalZ << ": " << problems.front();
    }
    // 1 + 0.0014² is 1 + 9.8e-7 long, and 1 + 0.0015² would be 1 + 1.1e-6.
    for (const std::string_view rotation : {"[0,1,0,0.0014]", "[0,1,0,0.0015]"}) {
        Json::Value json = Parse(kGoodJson);
        Set(Item(json, "nodes", 1), "rotation", rotation);
        const std::vector<std::string> problems = Problems(GlbChecks::Pack(json, GoodBinary()));
        EXPECT_EQ(Mentions(problems, "nodes[1].rotation: isn't 1 long"),
                  rotation == "[0,1,0,0.0015]")
            << rotation;
    }
}

TEST(GlbChecks, FindsEachMistakeInTheJsonOrTheBuffer) {
    using Bin = std::optional<Bytes>;
    using V = Json::Value;
    const std::vector<Mistake> mistakes{
        {"an empty list", [](V& j, Bin&) { Set(Item(j, "nodes", 0), "children", "[]"); },
         "nodes[0].children: is an empty list"},
        {"an extension", [](V& j, Bin&) { Set(j, "extensionsUsed", R"(["X"])"); },
         "extensionsUsed: is an extension"},
        {"a key twice",
         [](V& j, Bin&) { j.mMembers.push_back({.mKey = "scene", .mValue = Parse("0")}); },
         "scene: is there twice"},
        {"another version", [](V& j, Bin&) { Set(Get(j, "asset"), "version", R"("1.0")"); },
         "asset: the version isn't 2.0"},
        {"a buffer outside", [](V& j, Bin&) { Set(Item(j, "buffers", 0), "uri", R"("a.bin")"); },
         "buffers[0]: lies outside the file"},
        {"two buffers",
         [](V& j, Bin&) { Get(j, "buffers").mItems.push_back(Parse(R"({"byteLength":4})")); },
         "buffers: more than one"},
        {"a buffer too long", [](V& j, Bin&) { Set(Item(j, "buffers", 0), "byteLength", "84"); },
         "buffers[0].byteLength: doesn't match"},
        {"a buffer too short", [](V& j, Bin&) { Set(Item(j, "buffers", 0), "byteLength", "76"); },
         "buffers[0].byteLength: doesn't match"},
        {"a buffer without a chunk", [](V&, Bin& b) { b.reset(); },
         "buffers[0]: the file has no binary chunk"},
        {"a chunk without a buffer", [](V& j, Bin&) { Remove(j, "buffers"); },
         "buffers: none, but the file has a binary chunk"},
        {"a view's buffer", [](V& j, Bin&) { Set(Item(j, "bufferViews", 0), "buffer", "1"); },
         "bufferViews[0].buffer: isn't an index"},
        {"a view past its buffer",
         [](V& j, Bin&) { Set(Item(j, "bufferViews", 1), "byteLength", "7"); },
         "bufferViews[1]: runs past the end of its buffer"},
        {"an empty view", [](V& j, Bin&) { Set(Item(j, "bufferViews", 1), "byteLength", "0"); },
         "bufferViews[1]: needs a byteLength of 1 or more"},
        {"an odd stride", [](V& j, Bin&) { Set(Item(j, "bufferViews", 0), "byteStride", "26"); },
         "bufferViews[0].byteStride: isn't a multiple of 4"},
        {"an accessor's view", [](V& j, Bin&) { Set(Item(j, "accessors", 0), "bufferView", "5"); },
         "accessors[0].bufferView: isn't an index"},
        {"an unknown component",
         [](V& j, Bin&) { Set(Item(j, "accessors", 0), "componentType", "5124"); },
         "accessors[0]: has an unknown componentType or type"},
        {"an unknown type", [](V& j, Bin&) { Set(Item(j, "accessors", 0), "type", R"("VEC5")"); },
         "accessors[0]: has an unknown componentType or type"},
        {"no elements", [](V& j, Bin&) { Set(Item(j, "accessors", 0), "count", "0"); },
         "accessors[0].count: isn't 1 or more"},
        {"an unaligned accessor",
         [](V& j, Bin&) { Set(Item(j, "accessors", 1), "byteOffset", "10"); },
         "accessors[1].byteOffset: isn't aligned"},
        {"an offset below 0", [](V& j, Bin&) { Set(Item(j, "accessors", 1), "byteOffset", "-4"); },
         "accessors[1].byteOffset: isn't 0 or more"},
        {"an accessor past its view",
         [](V& j, Bin&) { Set(Item(j, "accessors", 0), "count", "4"); },
         "accessors[0]: runs past the end of its view"},
        {"a stride shorter than an element",
         [](V& j, Bin&) { Set(Item(j, "bufferViews", 0), "byteStride", "8"); },
         "its elements are longer than its view's byteStride"},
        {"a wrong max", [](V& j, Bin&) { Set(Item(j, "accessors", 0), "max", "[1,1,1e-7]"); },
         "accessors[0]: its min and max aren't its positions' exactly"},
        {"a missing min", [](V& j, Bin&) { Remove(Item(j, "accessors", 0), "min"); },
         "accessors[0]: its min and max aren't its positions' exactly"},
        {"a position that isn't finite",
         [](V&, Bin& b) { PutFloat(*b, 4, std::numeric_limits<float>::infinity()); },
         "a position isn't finite"},
        {"a normal that isn't finite",
         [](V&, Bin& b) { PutFloat(*b, 12, std::numeric_limits<float>::quiet_NaN()); },
         "a normal isn't finite"},
        {"a normal too long", [](V&, Bin& b) { PutFloat(*b, 20, 1.0006F); },
         "a normal isn't 1 long"},
        {"a normal too short", [](V&, Bin& b) { PutFloat(*b, 20, 0.9994F); },
         "a normal isn't 1 long"},
        {"a position that isn't a VEC3",
         [](V& j, Bin&) {
             Set(Get(Item(Item(j, "meshes", 0), "primitives", 0), "attributes"), "POSITION", "2");
         },
         "attributes.POSITION: isn't a VEC3 of floats"},
        {"no normals",
         [](V& j, Bin&) {
             Remove(Get(Item(Item(j, "meshes", 0), "primitives", 0), "attributes"), "NORMAL");
         },
         "needs a POSITION and a NORMAL"},
        {"different counts", [](V& j, Bin&) { Set(Item(j, "accessors", 1), "count", "2"); },
         "its POSITION and NORMAL have different counts"},
        {"no whole triangles", [](V& j, Bin&) { Set(Item(j, "accessors", 2), "count", "2"); },
         "doesn't hold whole triangles"},
        {"an index past the points", [](V&, Bin& b) { PutShort(*b, 76, 3); },
         "names a point its primitive doesn't have"},
        {"the index 65,535 in 2 bytes", [](V&, Bin& b) { PutShort(*b, 76, 0xFFFF); },
         "holds the largest value of its type"},
        {"indices that are signed",
         [](V& j, Bin&) { Set(Item(j, "accessors", 2), "componentType", "5122"); },
         "isn't a SCALAR of unsigned whole numbers"},
        {"no indices",
         [](V& j, Bin&) { Remove(Item(Item(j, "meshes", 0), "primitives", 0), "indices"); },
         "has no indices"},
        {"lines", [](V& j, Bin&) { Set(Item(Item(j, "meshes", 0), "primitives", 0), "mode", "1"); },
         "mode: isn't triangles"},
        {"a primitive's material",
         [](V& j, Bin&) { Set(Item(Item(j, "meshes", 0), "primitives", 0), "material", "3"); },
         "primitives[0].material: isn't an index"},
        {"a mesh without primitives",
         [](V& j, Bin&) { Remove(Item(j, "meshes", 0), "primitives"); },
         "meshes[0]: has no primitives"},
        {"points for two accessors without a stride",
         [](V& j, Bin&) { Remove(Item(j, "bufferViews", 0), "byteStride"); },
         "holds points for several accessors without a byteStride"},
        {"indices in a view with a stride",
         [](V& j, Bin&) { Set(Item(j, "accessors", 2), "bufferView", "0"); },
         "holds indices but has a byteStride"},
        {"indices among the points",
         [](V& j, Bin&) { Set(Item(j, "accessors", 2), "bufferView", "0"); },
         "holds both points and indices"},
        {"a colour above 1",
         [](V& j, Bin&) {
             Set(Get(Item(j, "materials", 0), "pbrMetallicRoughness"), "baseColorFactor",
                 "[1.5,0,0,1]");
         },
         "baseColorFactor: isn't from 0 to 1"},
        {"a roughness above 1",
         [](V& j, Bin&) {
             Set(Get(Item(j, "materials", 0), "pbrMetallicRoughness"), "roughnessFactor", "2");
         },
         "roughnessFactor: isn't from 0 to 1"},
        {"a metallic factor below 0",
         [](V& j, Bin&) {
             Set(Get(Item(j, "materials", 0), "pbrMetallicRoughness"), "metallicFactor", "-1");
         },
         "metallicFactor: isn't from 0 to 1"},
        {"a rotation that isn't 1 long",
         [](V& j, Bin&) { Set(Item(j, "nodes", 1), "rotation", "[0,1,0,0.01]"); },
         "nodes[1].rotation: isn't 1 long"},
        {"a short translation",
         [](V& j, Bin&) { Set(Item(j, "nodes", 1), "translation", "[1,2]"); },
         "nodes[1].translation: isn't 3 numbers"},
        {"a node's mesh", [](V& j, Bin&) { Set(Item(j, "nodes", 1), "mesh", "4"); },
         "nodes[1].mesh: isn't an index"},
        {"a node's child", [](V& j, Bin&) { Set(Item(j, "nodes", 0), "children", "[9]"); },
         "nodes[0].children[0]: isn't an index"},
        {"a node reached twice", [](V& j, Bin&) { Set(Item(j, "scenes", 0), "nodes", "[0,1]"); },
         "nodes[1]: is reached from the scene 2 times"},
        {"nodes not reached", [](V& j, Bin&) { Remove(Item(j, "scenes", 0), "nodes"); },
         "nodes[0]: is reached from the scene 0 times"},
        {"a circle", [](V& j, Bin&) { Set(Item(j, "nodes", 1), "children", "[0]"); },
         "nodes[0]: is reached from the scene 2 times"},
        {"the scene", [](V& j, Bin&) { Set(j, "scene", "2"); }, "scene: isn't an index"},
        {"nodes without a scene", [](V& j, Bin&) { Remove(j, "scenes"); },
         "scenes: none, but there are nodes"},
        {"two nodes of one name", [](V& j, Bin&) { Set(Item(j, "nodes", 1), "name", R"("top")"); },
         "nodes[1].name: is the name of another one"},
        {"two meshes of one name",
         [](V& j, Bin&) { Get(j, "meshes").mItems.push_back(Item(j, "meshes", 0)); },
         "meshes[1].name: is the name of another one"},
        {"two materials of one name",
         [](V& j, Bin&) { Get(j, "materials").mItems.push_back(Item(j, "materials", 0)); },
         "materials[1].name: is the name of another one"},
    };
    for (const Mistake& mistake : mistakes) {
        Json::Value json = Parse(kGoodJson);
        std::optional<Bytes> binary = GoodBinary();
        mistake.mMake(json, binary);
        const std::vector<std::string> problems = Problems(GlbChecks::Pack(json, binary));
        EXPECT_TRUE(Mentions(problems, mistake.mProblem))
            << mistake.mName << ": " << (problems.empty() ? "nothing found" : problems.front());
    }
}

// A file of raw chunks, each with its type and bytes as they are, unpadded.
Bytes Raw(std::uint32_t version, const std::vector<std::pair<std::uint32_t, std::string>>& chunks) {
    Bytes bytes;
    GlbChecks::Put32(bytes, GlbChecks::kMagic);
    GlbChecks::Put32(bytes, version);
    GlbChecks::Put32(bytes, 0);
    for (const auto& [type, data] : chunks) {
        GlbChecks::Put32(bytes, static_cast<std::uint32_t>(data.size()));
        GlbChecks::Put32(bytes, type);
        for (const char character : data) {
            bytes.push_back(static_cast<std::uint8_t>(character));
        }
    }
    const auto length = static_cast<std::uint32_t>(bytes.size());
    for (std::size_t i = 0; i < 4; ++i) {
        bytes[8 + i] = static_cast<std::uint8_t>(length >> (8U * i));
    }
    return bytes;
}

TEST(GlbChecks, FindsEachMistakeInTheHeaderAndChunks) {
    // {"asset":{"version":"2.0"}} is 28 bytes, a multiple of 4.
    const std::string json = R"({"asset":{"version":"2.0"}} )";
    ASSERT_EQ(json.size() % 4, 0U);
    ASSERT_TRUE(Problems(Raw(2, {{GlbChecks::kJsonType, json}})).empty());

    Bytes badMagic = Raw(2, {{GlbChecks::kJsonType, json}});
    badMagic[0] = 'x';
    Bytes badLength = Raw(2, {{GlbChecks::kJsonType, json}});
    badLength[8] = static_cast<std::uint8_t>(badLength[8] + 4);
    Bytes pastTheEnd = Raw(2, {{GlbChecks::kJsonType, json}});
    pastTheEnd[12] = static_cast<std::uint8_t>(pastTheEnd[12] + 4);
    Bytes trailing = Raw(2, {{GlbChecks::kJsonType, json}});
    trailing.insert(trailing.end(), {0, 0, 0, 0});
    const std::vector<std::pair<Bytes, std::string_view>> mistakes{
        {Bytes(16, 0), "shorter than a header"},
        {badMagic, "the magic isn't glTF"},
        {Raw(1, {{GlbChecks::kJsonType, json}}), "the version isn't 2"},
        {badLength, "header: the length is"},
        {pastTheEnd, "runs past the end of the file"},
        {trailing, "bytes after the last chunk"},
        {Raw(2, {{GlbChecks::kJsonType, json + "{"}}), "isn't a multiple of 4"},
        {Raw(2, {{GlbChecks::kBinaryType, json}}), "the first chunk isn't JSON"},
        {Raw(2, {{GlbChecks::kJsonType, json}, {GlbChecks::kJsonType, json}}),
         "other than one JSON and one binary chunk"},
        {Raw(2, {{GlbChecks::kJsonType, R"({"asset":{"version":"2.0"}}   )"
                                        "\n"}}),
         "isn't filled up with spaces"},
        {Raw(2, {{GlbChecks::kJsonType, R"({"asset":{"version":"2.0"}}{  )"
                                        "\n"}}),
         "isn't filled up with spaces"},
        {Raw(2, {{GlbChecks::kJsonType, "{\"a\":\"\xff\"}   "}}), "json: isn't valid UTF-8"},
        {Raw(2, {{GlbChecks::kJsonType, R"({"asset":{"version":2.0"}}  )"}}), "json: "},
        {Raw(2, {{GlbChecks::kJsonType, "[1]   "
                                        "\x20\x20"}}),
         "json: isn't an object"},
    };
    for (const auto& [bytes, problem] : mistakes) {
        const std::vector<std::string> problems = Problems(bytes);
        EXPECT_TRUE(Mentions(problems, problem))
            << problem << ": " << (problems.empty() ? "nothing found" : problems.front());
    }
}

TEST(GlbChecks, ReadsUtf8AsTheStandardSaysIt) {
    EXPECT_TRUE(GlbChecks::IsUtf8("Gr\xc3\xbcnderzeit \xf0\x9f\x8f\xa0"));
    EXPECT_FALSE(GlbChecks::IsUtf8("\xc0\xaf"));         // overlong
    EXPECT_FALSE(GlbChecks::IsUtf8("\xed\xa0\x80"));     // a surrogate
    EXPECT_FALSE(GlbChecks::IsUtf8("\xf4\x90\x80\x80")); // above U+10FFFF
    EXPECT_FALSE(GlbChecks::IsUtf8("\xc3"));             // cut short
}

TEST(Json, ReadsEscapesAndKeepsTheTextOfNumbers) {
    const Json::Value value = Parse(R"({"a":"q\"b\\n\nu\u00fc\ud83c\udfe0","b":[2,2.0,-1e3]})");
    EXPECT_EQ(value.Find("a")->mText, "q\"b\\n\nu\xc3\xbc\xf0\x9f\x8f\xa0");
    const auto& numbers = value.Find("b")->mItems;
    EXPECT_TRUE(numbers[0].IsWhole());
    EXPECT_FALSE(numbers[1].IsWhole());
    EXPECT_EQ(numbers[2].mNumber, -1000.0);
    EXPECT_EQ(Json::Write(value), R"({"a":"q\"b\\n\u000au)"
                                  "\xc3\xbc\xf0\x9f\x8f\xa0"
                                  R"(","b":[2,2.0,-1e3]})");
}

TEST(Json, RejectsWhatIsNotJson) {
    for (const std::string_view text :
         {"{", R"({"a"})", "[1,]", "01", "1.", "-", "\"\x01\"", R"("\ud800")", "nope", "{1:2}"}) {
        Json::Parser parser(text);
        const std::optional<Json::Value> value = parser.ParseValue();
        EXPECT_TRUE(!value || parser.At() != text.size()) << text;
    }
}

} // namespace
