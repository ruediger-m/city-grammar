#include "Export/SettlementGlb.hpp"

#include "Basics/Assert.hpp"
#include "Basics/Stop.hpp"
#include "Export/Glb.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Objects/GroundObjects.hpp"
#include "Rules/Colours.hpp"
#include "Rules/Facts.hpp"

#include <CityGrammar/Plan.hpp>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The roughness of every material but glass, and of glass.
constexpr double kRoughness = 0.85;
constexpr double kGlassRoughness = 0.2;

// The number of tree models, as GroundObjects has them.
constexpr std::size_t kTreeModelCount = std::tuple_size_v<decltype(GroundObjects::mTreeModels)>;

// The names of the tree models' meshes, in the order of TreeModel.
constexpr std::array<std::string_view, kTreeModelCount> kTreeModelNames = {"light_tree_01",
                                                                           "dark_tree_01"};

bool IsNameCharacter(char character) noexcept {
    return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
           (character >= '0' && character <= '9') || character == '_';
}

// Whether the byte continues a character of UTF-8 rather than starting one.
bool ContinuesCharacter(char character) noexcept {
    return (static_cast<unsigned char>(character) & 0xC0U) == 0x80U;
}

// A point of the ground in metres from `zero`: x to the east, y up and z to the south.
std::array<double, 3> PositionMOf(const GridPoint& point, const GridPoint& zero) {
    return {GuToMetres(point.mEast - zero.mEast), 0.0, -GuToMetres(point.mNorth - zero.mNorth)};
}

// Puts the scene together, one part after the other.
class SceneMaker {
public:
    SceneMaker(const Layout& layout, const GroundObjects& ground, const std::atomic<bool>* stop)
        : mLayout(layout), mGround(ground), mStop(stop) {}

    GlbScene Make(const std::vector<BuildingObject>& buildings,
                  std::span<const OriginValue> values) {
        for (const OriginValue& value : values) {
            mScene.mExtras.push_back({.mName = value.mName, .mValue = value.mValue});
        }
        UseColours(buildings);
        mScene.mObjects.push_back({.mName = "settlement_01"});
        const std::size_t firstDistrict = mScene.mObjects.size();
        for (std::size_t i = 0; i < mLayout.mDistricts.size(); ++i) {
            mScene.mObjects.push_back(
                {.mName = std::format("{}_district_{:02}",
                                      NamePart(mLayout.mDistricts[i].mDistrictKind), i + 1),
                 .mParent = std::size_t{0}});
        }
        for (std::size_t i = 0; i < buildings.size(); ++i) {
            if (IsStopped(mStop)) {
                return std::move(mScene);
            }
            AddBuilding(buildings[i], i + 1, firstDistrict);
        }
        AddObject("ground_01", mGround.mGround, 0);
        if (mGround.mSurroundings.has_value()) {
            AddObject("surroundings_01", *mGround.mSurroundings, 0);
        }
        if (mLayout.mRiver.has_value()) {
            AddObject("river_01", mGround.mRiver, 0);
        }
        if (mLayout.mRailway.has_value()) {
            AddObject("railway_01", mGround.mRailway, 0);
        }
        AddObject("walls_01", mGround.mWalls, 0);
        AddTrees();
        return std::move(mScene);
    }

private:
    // Marks the colours that a triangle of a mesh in the scene uses, and makes their materials.
    void UseColours(const std::vector<BuildingObject>& buildings) {
        const auto use = [this](const FacadeMesh& mesh) {
            for (const FacadePart& part : mesh.mParts) {
                if (part.mTriangleCount > 0) {
                    mUsed.at(part.mColour) = true;
                }
            }
        };
        for (const BuildingObject& building : buildings) {
            use(building.mMesh);
        }
        use(mGround.mGround);
        use(mGround.mRiver);
        use(mGround.mRailway);
        use(mGround.mWalls);
        if (mGround.mSurroundings.has_value()) {
            use(*mGround.mSurroundings);
        }
        for (const PlacedTree& tree : mGround.mTrees) {
            use(mGround.mTreeModels.at(static_cast<std::size_t>(tree.mModel)));
        }
        mMaterialOf.assign(Colours().size(), 0);
        for (std::size_t colour = 0; colour < Colours().size(); ++colour) {
            if (mUsed.at(colour)) {
                mMaterialOf[colour] = mScene.mMaterials.size();
                mScene.mMaterials.push_back({.mName = MaterialName(colour),
                                             .mColour = Colours()[colour].mRgb,
                                             .mRoughness = Colours()[colour].mName == "glass"
                                                               ? kGlassRoughness
                                                               : kRoughness});
            }
        }
    }

    // A mesh of the scene called `name`, with the triangles of `mesh`, or none when it has none.
    std::optional<std::size_t> AddMesh(const std::string& name, const FacadeMesh& mesh) {
        if (mesh.mTriangles.empty()) {
            return std::nullopt;
        }
        GlbMesh glb{.mName = name, .mPoints = mesh.mPoints, .mTriangles = mesh.mTriangles};
        for (const FacadePart& part : mesh.mParts) {
            // A part without triangles would name a material that nothing uses.
            if (part.mTriangleCount == 0) {
                continue;
            }
            glb.mPieces.push_back({.mFirstPoint = part.mFirstPoint,
                                   .mPointCount = part.mPointCount,
                                   .mFirstTriangle = part.mFirstTriangle,
                                   .mTriangleCount = part.mTriangleCount,
                                   .mMaterial = mMaterialOf.at(part.mColour)});
        }
        mScene.mMeshes.push_back(std::move(glb));
        return mScene.mMeshes.size() - 1;
    }

    void AddObject(const std::string& name, const FacadeMesh& mesh, std::size_t parent) {
        const std::optional<std::size_t> meshIndex = AddMesh(name, mesh);
        mScene.mObjects.push_back({.mName = name, .mMesh = meshIndex, .mParent = parent});
    }

    // Adds the building that is the `number`th of the Settlement, counted from 1.
    void AddBuilding(const BuildingObject& building, std::size_t number,
                     std::size_t firstDistrict) {
        CITY_GRAMMAR_ASSERT(!building.mFootprints.empty(), "a building has a Main Building");
        const std::uint32_t mainIndex = building.mFootprints.front();
        const Footprint& main = mLayout.mFootprints[mainIndex];
        const std::uint32_t districtIndex =
            mLayout.mBlocks[mLayout.mLots[main.mLot].mBlock].mDistrict;
        const District& district = mLayout.mDistricts[districtIndex];
        const std::optional<AmenityKind> amenity = AmenityOfBuilding(mLayout, mainIndex);
        const std::optional<std::string_view> amenityWord =
            amenity.has_value() ? std::optional(AmenityNames()[static_cast<std::size_t>(*amenity)])
                                : std::nullopt;
        std::string name = std::format("{}_{:05}", amenityWord.value_or("building"), number);
        GlbObject object{.mName = name,
                         .mMesh = AddMesh(name, building.mMesh),
                         .mParent = firstDistrict + districtIndex,
                         .mPositionM = PositionMOf(building.mZero, mGround.mZero),
                         .mFacing =
                             GlbFacing{.mEast = static_cast<double>(building.mFacing.mEast),
                                       .mNorth = static_cast<double>(building.mFacing.mNorth)},
                         .mExtras = {{.mName = "Era", .mValue = district.mEra},
                                     {.mName = "District Kind", .mValue = district.mDistrictKind},
                                     {.mName = "Storeys", .mValue = std::int64_t{main.mStoreys}}}};
        if (amenityWord.has_value()) {
            object.mExtras.push_back({.mName = "Amenity", .mValue = std::string(*amenityWord)});
        }
        mScene.mObjects.push_back(std::move(object));
    }

    void AddTrees() {
        const std::size_t treesObject = mScene.mObjects.size();
        mScene.mObjects.push_back({.mName = "trees_01", .mParent = std::size_t{0}});
        // Each model that a tree has, once.
        std::array<std::optional<std::size_t>, kTreeModelCount> models{};
        for (std::size_t i = 0; i < mGround.mTrees.size(); ++i) {
            const PlacedTree& tree = mGround.mTrees[i];
            const auto model = static_cast<std::size_t>(tree.mModel);
            if (!models.at(model).has_value()) {
                models.at(model) =
                    AddMesh(std::string(kTreeModelNames.at(model)), mGround.mTreeModels.at(model));
            }
            mScene.mObjects.push_back({.mName = std::format("tree_{:05}", i + 1),
                                       .mMesh = models.at(model),
                                       .mParent = treesObject,
                                       .mPositionM = tree.mPositionM,
                                       .mSize = tree.mSize});
        }
    }

    const Layout& mLayout;
    const GroundObjects& mGround;
    const std::atomic<bool>* mStop;
    GlbScene mScene;
    std::vector<bool> mUsed = std::vector<bool>(Colours().size(), false);
    std::vector<std::size_t> mMaterialOf;
};

} // namespace

std::string NamePart(std::string_view word) {
    std::string part;
    part.reserve(word.size());
    for (const char character : word) {
        if (IsNameCharacter(character)) {
            part += character;
        } else if (!ContinuesCharacter(character)) {
            part += '_';
        }
    }
    return part;
}

std::string MaterialName(std::size_t colour) {
    CITY_GRAMMAR_ASSERT(colour < Colours().size(), "the colour exists");
    return std::format("{}_colour", Colours()[colour].mName);
}

std::optional<AmenityKind> AmenityOfBuilding(const Layout& layout,
                                             std::uint32_t footprint) noexcept {
    CITY_GRAMMAR_ASSERT(footprint < layout.mFootprints.size(), "the Footprint exists");
    const Footprint& building = layout.mFootprints[footprint];
    if (building.mPart != BuildingPart::MainBuilding) {
        return std::nullopt;
    }
    return layout.mLots[building.mLot].mAmenity;
}

GlbScene SettlementScene(const Layout& layout, const std::vector<BuildingObject>& buildings,
                         const GroundObjects& ground, std::span<const OriginValue> values,
                         const std::atomic<bool>* stop) {
    return SceneMaker(layout, ground, stop).Make(buildings, values);
}

} // namespace CityGrammar::Detail
