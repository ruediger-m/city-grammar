#include "Export/Glb.hpp"

#include "Buildings/BuildingMesh.hpp"
#include "unit/Buildings/ExampleBuildings.hpp"
#include "unit/Export/GlbChecks.hpp"
#include "unit/Export/Json.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using CityGrammar::ErrorCode;
using CityGrammar::Rgb8;
using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::EncodeGlb;
using CityGrammar::Detail::GlbExtra;
using CityGrammar::Detail::GlbFacing;
using CityGrammar::Detail::GlbFileBytes;
using CityGrammar::Detail::GlbMaterial;
using CityGrammar::Detail::GlbMesh;
using CityGrammar::Detail::GlbObject;
using CityGrammar::Detail::GlbPiece;
using CityGrammar::Detail::GlbScene;
using CityGrammar::Detail::kMaxGlbBytes;
using CityGrammar::Detail::LinearOfSrgb;
using CityGrammar::Detail::MakeBuildingMesh;
using CityGrammar::Detail::MeshPiece;
using CityGrammar::Detail::MeshPoint;
using CityGrammar::Detail::RotationOf;
using GlbChecks::Float3;
using Kind = Json::Value::Kind;

constexpr Rgb8 kCream{.mRed = 0xF0, .mGreen = 0xE2, .mBlue = 0xC0};
constexpr Rgb8 kRed{.mRed = 0xBF, .mGreen = 0x5F, .mBlue = 0x40};

// A triangle of its own points, facing up, at a height of `up` metres.
void AddTriangle(GlbMesh& mesh, std::size_t material, float up) {
    const std::size_t first = mesh.mPoints.size();
    for (const auto& [x, z] : {std::pair{0.0F, 0.0F}, {1.0F, 0.0F}, {0.0F, -1.0F}}) {
        mesh.mPoints.push_back({.mPosition = {x, up, z}, .mNormal = {0.0F, 1.0F, 0.0F}});
    }
    const auto index = static_cast<std::uint32_t>(first);
    mesh.mPieces.push_back({.mFirstPoint = first,
                            .mPointCount = 3,
                            .mFirstTriangle = mesh.mTriangles.size(),
                            .mTriangleCount = 1,
                            .mMaterial = material});
    mesh.mTriangles.push_back({index, index + 1, index + 2});
}

std::vector<GlbExtra> EveryKindOfExtra() {
    return {{.mName = "era", .mValue = std::string("Gründerzeit")},
            {.mName = "storeys", .mValue = std::int64_t{-42}},
            {.mName = "height_m", .mValue = 2.0},
            {.mName = "listed", .mValue = true},
            {.mName = "ruin", .mValue = false}};
}

// An object at the top with two below it that share a mesh of two materials, and every kind of
// extra value, on an object and on the file.
GlbScene ExampleScene() {
    GlbScene scene;
    scene.mMaterials = {{.mName = "cream_wall", .mColour = kCream, .mRoughness = 0.9},
                        {.mName = "red_roof", .mColour = kRed, .mRoughness = 0.6}};
    GlbMesh mesh{.mName = "house"};
    AddTriangle(mesh, 0, 0.0F);
    AddTriangle(mesh, 1, 3.0F);
    scene.mMeshes.push_back(std::move(mesh));
    scene.mObjects = {
        {.mName = "street", .mPositionM = {10.0, 0.0, -5.0}, .mExtras = EveryKindOfExtra()},
        {.mName = "house 1",
         .mMesh = 0,
         .mParent = 0,
         .mPositionM = {1.0, 0.0, 2.5},
         .mSize = 2.0,
         .mFacing = GlbFacing{.mEast = 1.0, .mNorth = 0.0}},
        {.mName = "house 2", .mMesh = 0, .mParent = 0, .mPositionM = {5.0, 0.25, 0.0}},
    };
    scene.mExtras = EveryKindOfExtra();
    return scene;
}

// The file read back by the tests' own check, which found nothing wrong.
struct ReadBack {
    std::unique_ptr<GlbChecks::Checker> mChecker;

    [[nodiscard]] const Json::Value& Root() const { return mChecker->Root(); }
    [[nodiscard]] const Json::Value& Node(std::size_t index) const {
        return GlbChecks::ListOf(Root(), "nodes").at(index);
    }
    [[nodiscard]] const Json::Value& Primitive(std::size_t mesh, std::size_t index) const {
        return GlbChecks::ListOf(GlbChecks::ListOf(Root(), "meshes").at(mesh), "primitives")
            .at(index);
    }
    [[nodiscard]] const Json::Value& Accessor(std::size_t index) const {
        return GlbChecks::ListOf(Root(), "accessors").at(index);
    }
    // The primitive's triangles, each as the positions of its corners.
    [[nodiscard]] std::vector<std::array<Float3, 3>> Triangles(std::size_t mesh,
                                                               std::size_t primitive) const {
        const Json::Value& json = Primitive(mesh, primitive);
        const std::vector<Float3> positions =
            mChecker->Floats3(*GlbChecks::WholeOf(json.Find("attributes")->Find("POSITION")));
        const std::vector<std::uint32_t> indices =
            mChecker->Indices(*GlbChecks::WholeOf(json.Find("indices")));
        std::vector<std::array<Float3, 3>> triangles;
        for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
            triangles.push_back({positions.at(indices[i]), positions.at(indices[i + 1]),
                                 positions.at(indices[i + 2])});
        }
        return triangles;
    }
};

void Read(const std::vector<std::uint8_t>& bytes, ReadBack& readBack) {
    std::vector<std::string> problems;
    std::optional<GlbChecks::GlbFile> file = GlbChecks::Split(bytes, problems);
    ASSERT_TRUE(file.has_value()) << problems.front();
    readBack.mChecker = std::make_unique<GlbChecks::Checker>(std::move(*file));
    problems = readBack.mChecker->Run();
    ASSERT_TRUE(problems.empty()) << problems.size() << " problems, the first: " << problems[0];
}

void EncodeAndRead(const GlbScene& scene, ReadBack& readBack) {
    const CityGrammar::Result<std::vector<std::uint8_t>> bytes = EncodeGlb(scene);
    ASSERT_TRUE(bytes.has_value()) << bytes.error().mMessage;
    ASSERT_NO_FATAL_FAILURE(Read(*bytes, readBack));
}

std::vector<double> NumbersOf(const Json::Value* list) {
    std::vector<double> numbers;
    if (list != nullptr) {
        for (const Json::Value& item : list->mItems) {
            numbers.push_back(item.mNumber);
        }
    }
    return numbers;
}

// The piece's triangles as the positions of their corners.
std::vector<std::array<Float3, 3>> TrianglesOf(const GlbMesh& mesh, const GlbPiece& piece) {
    std::vector<std::array<Float3, 3>> triangles;
    for (std::size_t t = piece.mFirstTriangle; t < piece.mFirstTriangle + piece.mTriangleCount;
         ++t) {
        const auto& triangle = mesh.mTriangles[t];
        triangles.push_back({mesh.mPoints[triangle[0]].mPosition,
                             mesh.mPoints[triangle[1]].mPosition,
                             mesh.mPoints[triangle[2]].mPosition});
    }
    return triangles;
}

void ExpectExtras(const Json::Value* extras) {
    ASSERT_NE(extras, nullptr);
    ASSERT_EQ(extras->mMembers.size(), 5U);
    EXPECT_EQ(extras->Find("era")->mText, "Gründerzeit");
    EXPECT_EQ(extras->Find("era")->mKind, Kind::Text);
    EXPECT_TRUE(extras->Find("storeys")->IsWhole());
    EXPECT_EQ(extras->Find("storeys")->mNumber, -42.0);
    EXPECT_EQ(extras->Find("height_m")->mKind, Kind::Number);
    EXPECT_FALSE(extras->Find("height_m")->IsWhole());
    EXPECT_EQ(extras->Find("height_m")->mNumber, 2.0);
    EXPECT_EQ(extras->Find("listed")->mKind, Kind::Bool);
    EXPECT_TRUE(extras->Find("listed")->mBool);
    EXPECT_FALSE(extras->Find("ruin")->mBool);
}

TEST(Glb, ComesBackWithTheSameTreeNamesPlacesPointsAndValues) {
    const GlbScene scene = ExampleScene();
    ReadBack file;
    ASSERT_NO_FATAL_FAILURE(EncodeAndRead(scene, file));
    const Json::Value& root = file.Root();

    EXPECT_EQ(NumbersOf(GlbChecks::ListOf(root, "scenes")[0].Find("nodes")),
              std::vector<double>{0});
    // The file's own values stand on the scene and in the asset.
    ASSERT_NO_FATAL_FAILURE(ExpectExtras(GlbChecks::ListOf(root, "scenes")[0].Find("extras")));
    ASSERT_NO_FATAL_FAILURE(ExpectExtras(root.Find("asset")->Find("extras")));
    ASSERT_EQ(GlbChecks::ListOf(root, "nodes").size(), 3U);
    const Json::Value& street = file.Node(0);
    EXPECT_EQ(street.Find("name")->mText, "street");
    EXPECT_EQ(NumbersOf(street.Find("children")), (std::vector<double>{1, 2}));
    EXPECT_EQ(NumbersOf(street.Find("translation")), (std::vector<double>{10, 0, -5}));
    EXPECT_EQ(street.Find("mesh"), nullptr);
    EXPECT_EQ(street.Find("scale"), nullptr);
    ASSERT_NO_FATAL_FAILURE(ExpectExtras(street.Find("extras")));

    const Json::Value& first = file.Node(1);
    EXPECT_EQ(first.Find("name")->mText, "house 1");
    EXPECT_EQ(first.Find("mesh")->mNumber, 0.0);
    EXPECT_EQ(NumbersOf(first.Find("translation")), (std::vector<double>{1, 0, 2.5}));
    EXPECT_EQ(NumbersOf(first.Find("scale")), (std::vector<double>{2, 2, 2}));
    EXPECT_NE(first.Find("rotation"), nullptr);
    EXPECT_EQ(first.Find("children"), nullptr);
    EXPECT_EQ(first.Find("extras"), nullptr);

    const Json::Value& second = file.Node(2);
    EXPECT_EQ(second.Find("name")->mText, "house 2");
    EXPECT_EQ(second.Find("mesh")->mNumber, 0.0);
    EXPECT_EQ(NumbersOf(second.Find("translation")), (std::vector<double>{5, 0.25, 0}));
    EXPECT_EQ(second.Find("rotation"), nullptr);
    EXPECT_EQ(second.Find("scale"), nullptr);

    const auto& meshes = GlbChecks::ListOf(root, "meshes");
    ASSERT_EQ(meshes.size(), 1U);
    EXPECT_EQ(meshes[0].Find("name")->mText, "house");
    ASSERT_EQ(GlbChecks::ListOf(meshes[0], "primitives").size(), 2U);
    const auto& materials = GlbChecks::ListOf(root, "materials");
    ASSERT_EQ(materials.size(), 2U);
    EXPECT_EQ(materials[0].Find("name")->mText, "cream_wall");
    EXPECT_EQ(materials[1].Find("name")->mText, "red_roof");
    for (std::size_t p = 0; p < 2; ++p) {
        const GlbMesh& mesh = scene.mMeshes[0];
        EXPECT_EQ(file.Primitive(0, p).Find("material")->mNumber, static_cast<double>(p));
        EXPECT_EQ(file.Triangles(0, p), TrianglesOf(mesh, mesh.mPieces[p]));
        const std::vector<Float3> normals = file.mChecker->Floats3(
            *GlbChecks::WholeOf(file.Primitive(0, p).Find("attributes")->Find("NORMAL")));
        EXPECT_EQ(normals, std::vector<Float3>(3, Float3{0.0F, 1.0F, 0.0F}));
    }
    const Json::Value* pbr = materials[1].Find("pbrMetallicRoughness");
    EXPECT_EQ(pbr->Find("metallicFactor")->mNumber, 0.0);
    EXPECT_EQ(pbr->Find("roughnessFactor")->mNumber, 0.6);
}

TEST(Glb, GivesTheSameBytesForTheSameScene) {
    const CityGrammar::Result<std::vector<std::uint8_t>> first = EncodeGlb(ExampleScene());
    const CityGrammar::Result<std::vector<std::uint8_t>> second = EncodeGlb(ExampleScene());
    ASSERT_TRUE(first.has_value() && second.has_value());
    EXPECT_EQ(*first, *second);
}

TEST(Glb, WritesJsonWithoutSpacesOrDefaults) {
    GlbScene scene;
    scene.mMaterials = {{.mName = "white", .mColour = {255, 255, 255}, .mRoughness = 1.0}};
    GlbMesh mesh{.mName = "m"};
    AddTriangle(mesh, 0, 0.0F);
    scene.mMeshes.push_back(std::move(mesh));
    scene.mObjects = {{.mName = "o", .mMesh = 0, .mFacing = GlbFacing{}}};
    const CityGrammar::Result<std::vector<std::uint8_t>> bytes = EncodeGlb(scene);
    ASSERT_TRUE(bytes.has_value()) << bytes.error().mMessage;
    std::vector<std::string> problems;
    const std::optional<GlbChecks::GlbFile> file = GlbChecks::Split(*bytes, problems);
    ASSERT_TRUE(file.has_value());
    EXPECT_EQ(
        file->mJsonChunk,
        R"({"asset":{"generator":"City Grammar","version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
        R"("nodes":[{"name":"o","mesh":0}],)"
        R"("materials":[{"name":"white","pbrMetallicRoughness":{"metallicFactor":0}}],)"
        R"("meshes":[{"name":"m","primitives":[{"attributes":{"POSITION":0,"NORMAL":1},)"
        R"("indices":2,"material":0}]}],)"
        R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3",)"
        R"("max":[1,0,0],"min":[0,0,-1]},)"
        R"({"bufferView":0,"byteOffset":12,"componentType":5126,"count":3,"type":"VEC3"},)"
        R"({"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],)"
        R"("bufferViews":[{"buffer":0,"byteLength":72,"byteStride":24,"target":34962},)"
        R"({"buffer":0,"byteOffset":72,"byteLength":8,"target":34963}],)"
        R"("buffers":[{"byteLength":80}]}   )");
    // The binary chunk: three points of 24 bytes, three indices of 2 and two zeros.
    ASSERT_EQ(file->mBinary.size(), 80U);
    EXPECT_EQ(file->mBinary[72], 0);
    EXPECT_EQ(file->mBinary[74], 1);
    EXPECT_EQ(file->mBinary[76], 2);
    EXPECT_EQ(file->mBinary[78], 0);
    EXPECT_EQ(file->mBinary[79], 0);
}

TEST(Glb, TurnsSrgbIntoLinearColours) {
    EXPECT_NEAR(LinearOfSrgb(0xF0), 0.8713671, 5e-7);
    EXPECT_NEAR(LinearOfSrgb(0xE2), 0.7605245, 5e-7);
    EXPECT_NEAR(LinearOfSrgb(0xC0), 0.5271151, 5e-7);
    EXPECT_NEAR(LinearOfSrgb(10), 0.0030353, 5e-8);
    EXPECT_NEAR(LinearOfSrgb(11), 0.0033465, 5e-8);
    EXPECT_NEAR(LinearOfSrgb(128), 0.2158605, 5e-7);
    EXPECT_EQ(LinearOfSrgb(0), 0.0F);
    EXPECT_EQ(LinearOfSrgb(255), 1.0F);
    for (int channel = 1; channel < 256; ++channel) {
        EXPECT_LT(LinearOfSrgb(static_cast<std::uint8_t>(channel - 1)),
                  LinearOfSrgb(static_cast<std::uint8_t>(channel)));
    }

    GlbScene scene = ExampleScene();
    scene.mMaterials.push_back({.mName = "white", .mColour = {255, 255, 255}});
    scene.mMaterials.push_back({.mName = "dark", .mColour = {10, 11, 128}});
    ReadBack file;
    ASSERT_NO_FATAL_FAILURE(EncodeAndRead(scene, file));
    const auto& materials = GlbChecks::ListOf(file.Root(), "materials");
    const auto colour = [&](std::size_t material) {
        const Json::Value* pbr = materials.at(material).Find("pbrMetallicRoughness");
        if (pbr == nullptr) {
            return std::vector<double>{};
        }
        const Json::Value* factor = pbr->Find("baseColorFactor");
        // Without a factor, glTF's colour is white.
        return factor == nullptr ? std::vector<double>{1, 1, 1, 1} : NumbersOf(factor);
    };
    const std::vector<double> cream = colour(0);
    ASSERT_EQ(cream.size(), 4U);
    EXPECT_NEAR(cream[0], 0.8713671, 5e-7);
    EXPECT_NEAR(cream[1], 0.7605245, 5e-7);
    EXPECT_NEAR(cream[2], 0.5271151, 5e-7);
    EXPECT_EQ(cream[3], 1.0);
    EXPECT_EQ(colour(2), (std::vector<double>{1, 1, 1, 1}));
    const std::vector<double> dark = colour(3);
    ASSERT_EQ(dark.size(), 4U);
    EXPECT_NEAR(dark[0], 0.0030353, 5e-8);
    EXPECT_NEAR(dark[1], 0.0033465, 5e-8);
    EXPECT_NEAR(dark[2], 0.2158605, 5e-7);
    // The roughness of 1 is glTF's default, so it is left out.
    EXPECT_EQ(materials[2].Find("pbrMetallicRoughness")->Find("roughnessFactor"), nullptr);
}

// +z turned by the quaternion (x, y, z, w): v + 2w(q × v) + 2q × (q × v), with q = (x, y, z).
std::array<double, 3> TurnFront(const std::array<double, 4>& rotation) {
    const auto cross = [](const std::array<double, 3>& a, const std::array<double, 3>& b) {
        return std::array<double, 3>{(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]),
                                     (a[0] * b[1]) - (a[1] * b[0])};
    };
    const std::array<double, 3> q{rotation[0], rotation[1], rotation[2]};
    const std::array<double, 3> front{0.0, 0.0, 1.0};
    const std::array<double, 3> once = cross(q, front);
    const std::array<double, 3> twice = cross(q, once);
    std::array<double, 3> turned{};
    for (std::size_t axis = 0; axis < 3; ++axis) {
        turned[axis] = front[axis] + (2.0 * rotation[3] * once[axis]) + (2.0 * twice[axis]);
    }
    return turned;
}

// The rotation of a node that faces the way given, as the file has it.
std::vector<double> RotationInFile(GlbFacing facing) {
    GlbScene scene;
    scene.mObjects = {{.mName = "o", .mFacing = facing}};
    ReadBack file;
    EncodeAndRead(scene, file);
    if (file.mChecker == nullptr) {
        return {};
    }
    const Json::Value* rotation = file.Node(0).Find("rotation");
    return rotation == nullptr ? std::vector<double>{0, 0, 0, 1} : NumbersOf(rotation);
}

TEST(Glb, TurnsAnObjectToFaceItsDirection) {
    const std::array<double, 4> east = RotationOf({.mEast = 1.0, .mNorth = 0.0});
    EXPECT_NEAR(east[1], 0.7071068, 5e-8);
    EXPECT_NEAR(east[3], 0.7071068, 5e-8);
    const std::array<double, 4> southEast = RotationOf({.mEast = 0.6, .mNorth = -0.8});
    EXPECT_NEAR(southEast[1], 0.3162278, 5e-8);
    EXPECT_NEAR(southEast[3], 0.9486833, 5e-8);
    for (const GlbFacing facing :
         {GlbFacing{.mEast = 1.0, .mNorth = 0.0}, GlbFacing{.mEast = 0.6, .mNorth = -0.8},
          GlbFacing{.mEast = -3.0, .mNorth = 4.0}, GlbFacing{.mEast = -2.0, .mNorth = -0.5}}) {
        const std::array<double, 4> rotation = RotationOf(facing);
        EXPECT_EQ(rotation[0], 0.0);
        EXPECT_EQ(rotation[2], 0.0);
        const double length =
            std::sqrt((facing.mEast * facing.mEast) + (facing.mNorth * facing.mNorth));
        const std::array<double, 3> turned = TurnFront(rotation);
        EXPECT_NEAR(turned[0], facing.mEast / length, 1e-15) << facing.mEast;
        EXPECT_NEAR(turned[1], 0.0, 1e-15);
        EXPECT_NEAR(turned[2], -facing.mNorth / length, 1e-15) << facing.mNorth;
        // The file has the same numbers.
        const std::vector<double> inFile = RotationInFile(facing);
        EXPECT_EQ(inFile, std::vector<double>(rotation.begin(), rotation.end()));
    }
    EXPECT_EQ(RotationOf({.mEast = 0.0, .mNorth = -1.0}), (std::array<double, 4>{0, 0, 0, 1}));
    EXPECT_EQ(RotationOf({.mEast = 0.0, .mNorth = 2.0}), (std::array<double, 4>{0, 1, 0, 0}));
    EXPECT_EQ(RotationInFile({.mEast = 0.0, .mNorth = -5.0}), (std::vector<double>{0, 0, 0, 1}));
    EXPECT_EQ(RotationInFile({.mEast = 0.0, .mNorth = 1.0}), (std::vector<double>{0, 1, 0, 0}));
    // An east of -0 turns the same way, without a -0 in the file.
    const std::array<double, 4> north = RotationOf({.mEast = -0.0, .mNorth = 1.0});
    EXPECT_FALSE(std::signbit(north[3]));
    EXPECT_EQ(RotationInFile({.mEast = -0.0, .mNorth = 1.0}), (std::vector<double>{0, 1, 0, 0}));
}

TEST(Glb, TurnsBySmallAnglesExactly) {
    // Half of the angle atan(0.000001), whose sine is 5e-7 to 16 digits.
    const std::array<double, 4> rotation = RotationOf({.mEast = 0.000001, .mNorth = -1.0});
    EXPECT_NEAR(rotation[1], 5e-7, 5e-7 * 1e-12);
    EXPECT_NEAR(rotation[3], 1.0, 1e-12);
    const std::array<double, 4> other = RotationOf({.mEast = -1e-300, .mNorth = -1e-294});
    EXPECT_NEAR(other[1], -5e-7, 5e-7 * 1e-12);
    const std::array<double, 3> turned = TurnFront(rotation);
    EXPECT_NEAR(turned[0], 0.000001, 1e-18);
    // The file has the same numbers.
    const std::vector<double> inFile = RotationInFile({.mEast = 0.000001, .mNorth = -1.0});
    EXPECT_EQ(inFile, std::vector<double>(rotation.begin(), rotation.end()));
}

TEST(Glb, JoinsPiecesOfOneMaterialIntoOnePrimitive) {
    GlbScene scene;
    scene.mMaterials = {{.mName = "a"}, {.mName = "b"}};
    GlbMesh mesh{.mName = "m"};
    AddTriangle(mesh, 1, 0.0F);
    AddTriangle(mesh, 0, 1.0F);
    AddTriangle(mesh, 1, 2.0F);
    // A fourth piece of two triangles, whose points come in another order.
    mesh.mPoints.push_back({.mPosition = {5, 0, 0}, .mNormal = {0, 0, 1}});
    mesh.mPoints.push_back({.mPosition = {6, 1, 0}, .mNormal = {0, 0, 1}});
    mesh.mPoints.push_back({.mPosition = {5, 1, 0}, .mNormal = {0, 0, 1}});
    mesh.mPoints.push_back({.mPosition = {6, 0, 0}, .mNormal = {0, 0, 1}});
    mesh.mTriangles.push_back({9, 12, 10});
    mesh.mTriangles.push_back({9, 11, 10});
    mesh.mPieces.push_back({.mFirstPoint = 9,
                            .mPointCount = 4,
                            .mFirstTriangle = 3,
                            .mTriangleCount = 2,
                            .mMaterial = 1});
    scene.mMeshes.push_back(mesh);
    scene.mObjects = {{.mName = "o", .mMesh = 0}};
    ReadBack file;
    ASSERT_NO_FATAL_FAILURE(EncodeAndRead(scene, file));
    ASSERT_EQ(GlbChecks::ListOf(GlbChecks::ListOf(file.Root(), "meshes")[0], "primitives").size(),
              2U);
    EXPECT_EQ(file.Primitive(0, 0).Find("material")->mNumber, 0.0);
    EXPECT_EQ(file.Triangles(0, 0), TrianglesOf(mesh, mesh.mPieces[1]));
    EXPECT_EQ(file.Primitive(0, 1).Find("material")->mNumber, 1.0);
    std::vector<std::array<Float3, 3>> joined = TrianglesOf(mesh, mesh.mPieces[0]);
    for (const std::size_t piece : {2U, 3U}) {
        for (const auto& triangle : TrianglesOf(mesh, mesh.mPieces[piece])) {
            joined.push_back(triangle);
        }
    }
    EXPECT_EQ(file.Triangles(0, 1), joined);
    // Each primitive's accessors cover its own points only.
    EXPECT_EQ(file.Accessor(0).Find("count")->mNumber, 3.0);
    EXPECT_EQ(file.Accessor(3).Find("count")->mNumber, 10.0);
}

// Godot copies a whole buffer view for each accessor, so one view for all meshes would make a large
// file take it many minutes to read.
TEST(Glb, GivesEachMeshBufferViewsOfItsOwn) {
    GlbScene scene = ExampleScene();
    GlbMesh small{.mName = "small"};
    AddTriangle(small, 1, 7.0F);
    scene.mMeshes.push_back(std::move(small));
    scene.mObjects[2].mMesh = 1;
    ReadBack file;
    ASSERT_NO_FATAL_FAILURE(EncodeAndRead(scene, file));
    const auto& views = GlbChecks::ListOf(file.Root(), "bufferViews");
    ASSERT_EQ(views.size(), 4U);
    std::vector<double> viewOfEachAccessor;
    for (const Json::Value& accessor : GlbChecks::ListOf(file.Root(), "accessors")) {
        viewOfEachAccessor.push_back(accessor.Find("bufferView")->mNumber);
    }
    // Two primitives of the first mesh, then one of the second: points, normals and indices each.
    EXPECT_EQ(viewOfEachAccessor, (std::vector<double>{0, 0, 1, 0, 0, 1, 2, 2, 3}));
    // Six points and two padded runs of indices, then three points and one run.
    std::vector<double> bytesOfEachView;
    for (const Json::Value& view : views) {
        bytesOfEachView.push_back(view.Find("byteLength")->mNumber);
    }
    EXPECT_EQ(bytesOfEachView, (std::vector<double>{144, 16, 72, 8}));
    EXPECT_EQ(file.Triangles(1, 0), TrianglesOf(scene.mMeshes[1], scene.mMeshes[1].mPieces[0]));
}

// A mesh of `count` points in one piece, with two triangles that use its first and last points.
GlbMesh MeshOfPoints(std::uint32_t count) {
    GlbMesh mesh{.mName = "many"};
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint32_t row = i / 256;
        mesh.mPoints.push_back(
            {.mPosition = {static_cast<float>(i % 256), static_cast<float>(row), 0.0F},
             .mNormal = {0.0F, 0.0F, 1.0F}});
    }
    mesh.mTriangles = {{0, 1, 256}, {count - 1, count - 257, count - 2}};
    mesh.mPieces = {
        {.mFirstPoint = 0, .mPointCount = count, .mFirstTriangle = 0, .mTriangleCount = 2}};
    return mesh;
}

TEST(Glb, TakesTwoBytesForAnIndexUpTo65535PointsElseFour) {
    for (const auto& [count, componentType] :
         {std::pair<std::uint32_t, double>{65535, 5123}, {65536, 5125}}) {
        GlbScene scene;
        scene.mMaterials = {{.mName = "a"}};
        scene.mMeshes.push_back(MeshOfPoints(count));
        scene.mObjects = {{.mName = "o", .mMesh = 0}};
        ReadBack file;
        ASSERT_NO_FATAL_FAILURE(EncodeAndRead(scene, file));
        EXPECT_EQ(file.Accessor(0).Find("count")->mNumber, static_cast<double>(count));
        EXPECT_EQ(file.Accessor(2).Find("componentType")->mNumber, componentType) << count;
        EXPECT_EQ(file.mChecker->Indices(2),
                  (std::vector<std::uint32_t>{0, 1, 256, count - 1, count - 257, count - 2}));
    }
}

TEST(Glb, KeepsNamesWithQuotesBackslashesLineEndsAndUmlauts) {
    const std::string name = "\"Quote\" back\\slash\nline \tGründerzeit\x01";
    GlbScene scene = ExampleScene();
    scene.mObjects[0].mName = name;
    scene.mMeshes[0].mName = name;
    scene.mMaterials[0].mName = name;
    scene.mObjects[0].mExtras = {{.mName = name, .mValue = name}};
    ReadBack file;
    ASSERT_NO_FATAL_FAILURE(EncodeAndRead(scene, file));
    EXPECT_EQ(file.Node(0).Find("name")->mText, name);
    EXPECT_EQ(GlbChecks::ListOf(file.Root(), "meshes")[0].Find("name")->mText, name);
    EXPECT_EQ(GlbChecks::ListOf(file.Root(), "materials")[0].Find("name")->mText, name);
    const Json::Value* extras = file.Node(0).Find("extras");
    ASSERT_NE(extras, nullptr);
    ASSERT_EQ(extras->mMembers.size(), 1U);
    EXPECT_EQ(extras->mMembers[0].mKey, name);
    EXPECT_EQ(extras->mMembers[0].mValue.mText, name);
}

TEST(Glb, WritesMinAndMaxExactly) {
    GlbScene scene;
    scene.mMaterials = {{.mName = "a"}};
    GlbMesh mesh{.mName = "m"};
    // 0.1F is 0.100000001490116…, so the short text "0.1" would lie below every point.
    AddTriangle(mesh, 0, 0.1F);
    scene.mMeshes.push_back(std::move(mesh));
    scene.mObjects = {{.mName = "o", .mMesh = 0}};
    ReadBack file;
    ASSERT_NO_FATAL_FAILURE(EncodeAndRead(scene, file));
    const auto up = static_cast<double>(0.1F);
    EXPECT_EQ(NumbersOf(file.Accessor(0).Find("min")), (std::vector<double>{0.0, up, -1.0}));
    EXPECT_EQ(NumbersOf(file.Accessor(0).Find("max")), (std::vector<double>{1.0, up, 0.0}));
}

// Real buildings have positions that a decimal of a few digits can't give exactly.
TEST(Glb, WritesEveryExampleBuildingWithoutAProblem) {
    GlbScene scene;
    scene.mMaterials = {{.mName = "a"}};
    for (const auto& [name, building] : ExampleBuildings::All()) {
        const BuildingMesh built = MakeBuildingMesh(building);
        GlbMesh mesh{.mName = name, .mPoints = built.mPoints, .mTriangles = built.mTriangles};
        for (const MeshPiece& piece : built.mPieces) {
            mesh.mPieces.push_back({.mFirstPoint = piece.mFirstPoint,
                                    .mPointCount = piece.mPointCount,
                                    .mFirstTriangle = piece.mFirstTriangle,
                                    .mTriangleCount = piece.mTriangleCount});
        }
        scene.mObjects.push_back({.mName = name, .mMesh = scene.mMeshes.size()});
        scene.mMeshes.push_back(std::move(mesh));
    }
    EXPECT_GT(scene.mMeshes.size(), 30U);
    ReadBack file;
    ASSERT_NO_FATAL_FAILURE(EncodeAndRead(scene, file));
}

TEST(Glb, WritesAnEmptySceneAndOneWithoutMeshes) {
    ReadBack empty;
    ASSERT_NO_FATAL_FAILURE(EncodeAndRead(GlbScene{}, empty));
    EXPECT_FALSE(empty.mChecker->File().mHasBinary);
    EXPECT_EQ(empty.Root().Find("nodes"), nullptr);
    EXPECT_EQ(empty.Root().Find("buffers"), nullptr);

    GlbScene scene;
    scene.mObjects = {{.mName = "a"}, {.mName = "b", .mParent = 0}, {.mName = "c"}};
    scene.mMaterials = {{.mName = "unused"}};
    scene.mExtras = {{.mName = "seed", .mValue = std::int64_t{7}}};
    ReadBack noMesh;
    ASSERT_NO_FATAL_FAILURE(EncodeAndRead(scene, noMesh));
    EXPECT_FALSE(noMesh.mChecker->File().mHasBinary);
    EXPECT_EQ(noMesh.Root().Find("buffers"), nullptr);
    EXPECT_EQ(noMesh.Root().Find("accessors"), nullptr);
    EXPECT_EQ(noMesh.Root().Find("meshes"), nullptr);
    EXPECT_EQ(GlbChecks::ListOf(noMesh.Root(), "nodes").size(), 3U);
}

// A change to the example scene that makes it wrong, and words the error must have.
struct Mistake {
    std::string_view mName;
    std::function<void(GlbScene&)> mMake;
    std::string_view mMessage;
};

TEST(Glb, FailsOnEveryMistakeInTheScene) {
    using S = GlbScene;
    constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
    constexpr double kNanDouble = std::numeric_limits<double>::quiet_NaN();
    constexpr double kInfinity = std::numeric_limits<double>::infinity();
    const std::string bad = "bad \xff";
    const std::vector<Mistake> mistakes{
        // Numbers.
        {"a position of a point", [](S& s) { s.mMeshes[0].mPoints[1].mPosition[2] = kNan; },
         R"(A point of the mesh "house" isn't finite)"},
        {"a normal that isn't finite",
         [](S& s) { s.mMeshes[0].mPoints[1].mNormal[1] = std::numeric_limits<float>::infinity(); },
         R"(A point of the mesh "house" isn't finite)"},
        {"a normal too long", [](S& s) { s.mMeshes[0].mPoints[4].mNormal[1] = 1.00011F; },
         R"(A normal of the mesh "house" is 1.000)"},
        {"a normal too short", [](S& s) { s.mMeshes[0].mPoints[4].mNormal[1] = 0.99989F; },
         R"(A normal of the mesh "house" is 0.999)"},
        {"a normal of zero", [](S& s) { s.mMeshes[0].mPoints[4].mNormal[1] = 0.0F; },
         R"(A normal of the mesh "house" is 0 long)"},
        {"a position of an object", [](S& s) { s.mObjects[1].mPositionM[0] = kInfinity; },
         R"(The position of the object "house 1" isn't finite)"},
        {"a position too large for a float", [](S& s) { s.mObjects[1].mPositionM[2] = -3.5e38; },
         R"(The position of the object "house 1" is too large for a float)"},
        {"a size too large for a float", [](S& s) { s.mObjects[1].mSize = 3.5e38; },
         R"(The object "house 1" has a size of 3.5e+38, which is too large or too small)"},
        {"a size too small for a float", [](S& s) { s.mObjects[1].mSize = 1e-38; },
         R"(The object "house 1" has a size of 1e-38, which is too large or too small)"},
        {"a size of 0", [](S& s) { s.mObjects[1].mSize = 0.0; },
         R"(The object "house 1" has a size of 0)"},
        {"a size below 0", [](S& s) { s.mObjects[1].mSize = -2.0; },
         R"(The object "house 1" has a size of -2)"},
        {"a size that isn't finite", [](S& s) { s.mObjects[1].mSize = kInfinity; },
         R"(The object "house 1" has a size of inf)"},
        {"a direction without length",
         [](S& s) { s.mObjects[1].mFacing = GlbFacing{.mEast = 0.0, .mNorth = -0.0}; },
         R"(The direction of the object "house 1" has no length)"},
        {"a direction that isn't finite",
         [](S& s) { s.mObjects[1].mFacing = GlbFacing{.mEast = kNanDouble, .mNorth = 1.0}; },
         R"(The direction of the object "house 1" isn't finite)"},
        {"a roughness above 1", [](S& s) { s.mMaterials[1].mRoughness = 1.5; },
         R"(The material "red_roof" has a roughness of 1.5)"},
        {"a roughness that isn't a number", [](S& s) { s.mMaterials[1].mRoughness = kNanDouble; },
         R"(The material "red_roof" has a roughness of nan)"},
        {"an extra number that isn't finite",
         [](S& s) { s.mObjects[0].mExtras[2].mValue = -kInfinity; },
         R"(The extra value "height_m" of the object "street" is -inf, not a finite number)"},
        // Runs and indices.
        {"a run of points", [](S& s) { s.mMeshes[0].mPieces[1].mPointCount = 4; },
         R"(A piece of the mesh "house" has points outside its list)"},
        {"a run of points that wraps round",
         [](S& s) { s.mMeshes[0].mPieces[1].mPointCount = static_cast<std::size_t>(-1); },
         R"(A piece of the mesh "house" has points outside its list)"},
        {"a run of triangles", [](S& s) { s.mMeshes[0].mPieces[0].mFirstTriangle = 2; },
         R"(A piece of the mesh "house" has triangles outside its list)"},
        {"a material", [](S& s) { s.mMeshes[0].mPieces[1].mMaterial = 2; },
         R"(A piece of the mesh "house" has the material at index 2, but there are 2 materials)"},
        {"a point after the piece's", [](S& s) { s.mMeshes[0].mTriangles[0][2] = 3; },
         R"(A triangle of the mesh "house" names the point 3, which lies outside its piece)"},
        {"a point before the piece's", [](S& s) { s.mMeshes[0].mTriangles[1][0] = 2; },
         R"(A triangle of the mesh "house" names the point 2, which lies outside its piece)"},
        {"a mesh", [](S& s) { s.mObjects[2].mMesh = 1; },
         R"(The object "house 2" has the mesh at index 1, but there are 1 meshes)"},
        {"a parent of its own", [](S& s) { s.mObjects[1].mParent = 1; },
         R"(The object "house 1" has its parent at index 1, but it has to come before)"},
        {"a parent later", [](S& s) { s.mObjects[1].mParent = 2; },
         R"(The object "house 1" has its parent at index 2)"},
        // Meshes without triangles.
        {"a mesh without pieces", [](S& s) { s.mMeshes[0].mPieces.clear(); },
         R"(The mesh "house" has no triangles)"},
        {"a mesh of empty pieces",
         [](S& s) {
             for (GlbPiece& piece : s.mMeshes[0].mPieces) {
                 piece.mTriangleCount = 0;
             }
         },
         R"(The mesh "house" has no triangles)"},
        // Names.
        {"an object without a name", [](S& s) { s.mObjects[2].mName.clear(); },
         "The object at index 2 has no name"},
        {"a mesh without a name", [](S& s) { s.mMeshes[0].mName.clear(); },
         "The mesh at index 0 has no name"},
        {"a material without a name", [](S& s) { s.mMaterials[1].mName.clear(); },
         "The material at index 1 has no name"},
        {"two objects of one name", [](S& s) { s.mObjects[2].mName = "street"; },
         R"(Two objects are called "street")"},
        {"two meshes of one name", [](S& s) { s.mMeshes.push_back(s.mMeshes[0]); },
         R"(Two meshes are called "house")"},
        {"two materials of one name", [](S& s) { s.mMaterials[1].mName = "cream_wall"; },
         R"(Two materials are called "cream_wall")"},
        {"an object's name", [&](S& s) { s.mObjects[1].mName = bad; },
         "The name of the object at index 1 isn't valid UTF-8"},
        {"a mesh's name", [&](S& s) { s.mMeshes[0].mName = bad; },
         "The name of the mesh at index 0 isn't valid UTF-8"},
        {"a material's name", [&](S& s) { s.mMaterials[0].mName = bad; },
         "The name of the material at index 0 isn't valid UTF-8"},
        {"an extra value's name", [&](S& s) { s.mObjects[0].mExtras[1].mName = bad; },
         R"(An extra value of the object "street" has a name that isn't valid UTF-8)"},
        {"an extra value's text", [&](S& s) { s.mObjects[0].mExtras[0].mValue = bad; },
         R"(The extra value "era" of the object "street" isn't valid UTF-8)"},
        {"a file's extra value", [&](S& s) { s.mExtras[0].mValue = bad; },
         R"(The extra value "era" of the file isn't valid UTF-8)"},
        {"two extra values of one name", [](S& s) { s.mExtras[1].mName = "era"; },
         R"(Two extra values of the file are called "era")"},
    };
    for (const Mistake& mistake : mistakes) {
        GlbScene scene = ExampleScene();
        mistake.mMake(scene);
        const CityGrammar::Result<std::vector<std::uint8_t>> bytes = EncodeGlb(scene);
        ASSERT_FALSE(bytes.has_value()) << mistake.mName;
        EXPECT_EQ(bytes.error().mCode, ErrorCode::FileWriteFailed) << mistake.mName;
        EXPECT_NE(bytes.error().mMessage.find(mistake.mMessage), std::string::npos)
            << mistake.mName << ": " << bytes.error().mMessage;
    }
}

TEST(Glb, AcceptsPositionsAndSizesUpToTheEdgesOfAFloat) {
    for (const double size : {3.4e38, 1.2e-38}) {
        GlbScene scene = ExampleScene();
        scene.mObjects[1].mPositionM = {3.4e38, 0.0, -3.4e38};
        scene.mObjects[1].mSize = size;
        EXPECT_TRUE(EncodeGlb(scene).has_value()) << size;
    }
}

TEST(Glb, AcceptsNormalsWithinTheirTolerance) {
    for (const float up : {1.00009F, 0.99991F}) {
        GlbScene scene = ExampleScene();
        scene.mMeshes[0].mPoints[4].mNormal[1] = up;
        EXPECT_TRUE(EncodeGlb(scene).has_value()) << up;
    }
}

TEST(Glb, AddsUpTheSizeOfTheFileUpTo4Gb) {
    // A header of 12 bytes, and 8 for each chunk's header.
    EXPECT_EQ(GlbFileBytes(0, 0).value(), 20U);
    EXPECT_EQ(GlbFileBytes(1, 0).value(), 24U);
    EXPECT_EQ(GlbFileBytes(4, 1).value(), 36U);
    EXPECT_EQ(GlbFileBytes(5, 8).value(), 44U);
    // The largest file is a multiple of 4 bytes below 2^32.
    constexpr std::uint64_t kLargest = kMaxGlbBytes - 3;
    EXPECT_EQ(GlbFileBytes(kLargest - 20, 0).value(), kLargest);
    EXPECT_EQ(GlbFileBytes(kLargest - 32, 1).value(), kLargest);
    for (const auto& [json, binary] : {std::pair<std::uint64_t, std::uint64_t>{kLargest - 19, 0},
                                       {kLargest - 31, 1},
                                       {4, kLargest - 23},
                                       {kMaxGlbBytes + 1, 0},
                                       {0, std::uint64_t{1} << 63U},
                                       {~std::uint64_t{0}, ~std::uint64_t{0}}}) {
        const CityGrammar::Result<std::uint32_t> bytes = GlbFileBytes(json, binary);
        ASSERT_FALSE(bytes.has_value()) << json << " " << binary;
        EXPECT_EQ(bytes.error().mCode, ErrorCode::FileWriteFailed);
        EXPECT_NE(bytes.error().mMessage.find("4 GB"), std::string::npos) << bytes.error().mMessage;
    }
}

TEST(Glb, StopsWhenTheFlagIsSet) {
    const GlbScene scene = ExampleScene();
    const std::atomic<bool> stop = true;
    const CityGrammar::Result<std::vector<std::uint8_t>> stopped = EncodeGlb(scene, &stop);
    ASSERT_FALSE(stopped.has_value());
    EXPECT_EQ(stopped.error().mCode, ErrorCode::Stopped);
    const std::atomic<bool> going = false;
    EXPECT_TRUE(EncodeGlb(scene, &going).has_value());
}

} // namespace
