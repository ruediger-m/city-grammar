// Writes the buildings of a whole District into one GLB file: bent net 1 of BentNet as a District
// of a District Kind of the Rule Files that ship, cut into Lots and placed, with every Main
// Building made 3D by MakeBuildingObjects in the level `full`, one glTF object each, at its zero
// point and turned to its front. Its streets and Blocks lie under them as flat areas in plain
// colours. Not a test: run it by hand, with the file to write as its first argument, and the
// District Kind after it, `tenements` without one.
//
//     out/build/linux/tests/city-grammar-district-glb district.glb grown_town
//
// With `pictures` and a beginning of a path, it also draws the District at an angle from above,
// <beginning>-above.png, and from a street at the height of a person's eyes,
// <beginning>-street.png. With `stats`, it says for each level how many objects and triangles it
// makes, how long that takes on 1 and on 8 threads, and how many roofs were simpler.
//
//     out/build/linux/tests/city-grammar-district-glb district.glb villas pictures /tmp/villas

#include "Export/Glb.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Ground/FlatArea.hpp"
#include "Ground/GroundMesh.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Rules/Colours.hpp"
#include "Rules/RuleFile.hpp"
#include "tools/FacadeTools.hpp"
#include "unit/Objects/WholeDistricts.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Detail::BuildingObject;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::GlbMesh;
using CityGrammar::Detail::GlbScene;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RuleFile;
using FacadeTools::Camera;
using FacadeTools::Space;

constexpr std::string_view kProgram = "city-grammar-district-glb";
constexpr std::string_view kDefaultKind = "tenements";
constexpr std::uint64_t kNet = 1;
// The pixels along the longer side of each picture.
constexpr std::int32_t kPicturePx = 3200;
// How high a person's eyes are, in metres.
constexpr double kEyesM = 1.6;
// How far below the buildings the streets and the Blocks lie, in metres, so that they don't flicker
// where they meet.
constexpr double kStreetsDownM = 0.06;
constexpr double kBlocksDownM = 0.02;

const CityGrammar::Rgb8 kStreetColour{.mRed = 0x8C, .mGreen = 0x8C, .mBlue = 0x88};
const CityGrammar::Rgb8 kBlockColour{.mRed = 0xA9, .mGreen = 0xC2, .mBlue = 0x8E};

// Keeps the number of buildings that got a simpler roof, from the one record that
// MakeBuildingObjects logs then, which begins with it. Other records count for nothing.
class SimplerRoofsSink final : public CityGrammar::LogSink {
public:
    [[nodiscard]] CityGrammar::LogLevel HighestLevel() const noexcept override {
        return CityGrammar::LogLevel::Info;
    }
    void Write(const CityGrammar::LogRecord& record) noexcept override {
        const std::string_view message = record.mMessage;
        if (message.find("simpler roof") == std::string_view::npos) {
            return;
        }
        std::size_t count = 0;
        const auto [end, error] =
            std::from_chars(message.data(), message.data() + message.size(), count);
        if (error == std::errc{}) {
            mSimplerRoofs = count;
        }
    }
    // The number of the last such record, 0 without one.
    [[nodiscard]] std::size_t SimplerRoofs() const noexcept { return mSimplerRoofs; }

private:
    std::size_t mSimplerRoofs = 0;
};

// The District Kind's District, built, with its file.
struct District {
    RuleFile mFile;
    Layout mLayout;
};

District Build(std::string_view kind, CityGrammar::Executor* executor) {
    const std::optional<std::string_view> era = WholeDistricts::EraOf(kind);
    if (!era.has_value()) {
        throw std::runtime_error("no District Kind `" + std::string(kind) + "` is shown");
    }
    std::optional<RuleFile> file = WholeDistricts::ShippedFile(*era);
    if (!file.has_value()) {
        throw std::runtime_error("no Rule File ships for the Era " + std::string(*era));
    }
    std::optional<Layout> layout = WholeDistricts::Built(kind, kNet, *file, executor);
    if (!layout.has_value()) {
        throw std::runtime_error("the District can't be built");
    }
    return {.mFile = std::move(*file), .mLayout = std::move(*layout)};
}

std::vector<BuildingObject> Objects(const District& district, LevelOfDetail detail,
                                    CityGrammar::Executor* executor,
                                    CityGrammar::LogSink* sink = nullptr) {
    const CityGrammar::Detail::BuildingObjectsSettings settings{
        .mFiles = std::span(&district.mFile, 1),
        .mSeed = WholeDistricts::kSeed,
        .mRegion = CityGrammar::Region::North,
        .mDetail = detail};
    CityGrammar::Result<std::vector<BuildingObject>> objects =
        CityGrammar::Detail::MakeBuildingObjects(district.mLayout, settings, executor, sink);
    if (!objects.has_value()) {
        throw std::runtime_error("the buildings can't be made: " + objects.error().mMessage);
    }
    return std::move(objects).value();
}

// A point of the ground in metres, x to the east, y up and z to the south.
Space SpaceOf(const GridPoint& point, double upM) {
    return {GuToMetres(point.mEast), upM, -GuToMetres(point.mNorth)};
}

std::array<float, 3> NormalInPlace(const BuildingObject& object,
                                   const std::array<float, 3>& normal) {
    const Space turned = WholeDistricts::InPlace(object, normal, true);
    return {static_cast<float>(turned[0]), static_cast<float>(turned[1]),
            static_cast<float>(turned[2])};
}

// The ground: one mesh for the streets and one for the Blocks, measured from the grid's origin,
// with `material` and the next one.
std::vector<GlbMesh> GroundOf(const Layout& layout, std::size_t material) {
    std::vector<GlbMesh> meshes;
    const auto add = [&](const std::string& name, const std::vector<Rings>& areas, double upM,
                         std::size_t areaMaterial) {
        GlbMesh mesh{.mName = name};
        for (const Rings& area : areas) {
            if (area.empty()) {
                continue;
            }
            const std::optional<CityGrammar::Detail::GroundMesh> flat =
                CityGrammar::Detail::MakeFlatAreaMesh(area, upM, GridPoint{});
            if (!flat.has_value()) {
                std::cerr << "A flat area of " << name << " was left out\n";
                continue;
            }
            const auto first = static_cast<std::uint32_t>(mesh.mPoints.size());
            mesh.mPoints.insert(mesh.mPoints.end(), flat->mPoints.begin(), flat->mPoints.end());
            for (std::array<std::uint32_t, 3> triangle : flat->mTriangles) {
                for (std::uint32_t& index : triangle) {
                    index += first;
                }
                mesh.mTriangles.push_back(triangle);
            }
        }
        if (!mesh.mTriangles.empty()) {
            mesh.mPieces.push_back({.mFirstPoint = 0,
                                    .mPointCount = mesh.mPoints.size(),
                                    .mFirstTriangle = 0,
                                    .mTriangleCount = mesh.mTriangles.size(),
                                    .mMaterial = areaMaterial});
            meshes.push_back(std::move(mesh));
        }
    };
    std::vector<Rings> streets;
    if (const std::optional<Rings> land = CityGrammar::Detail::StreetLand(layout.mStreets)) {
        // Each piece by itself: its outer ring, then its holes.
        streets = CityGrammar::Detail::BooleanAreas(CityGrammar::Detail::BooleanOperation::Union,
                                                    *land, {})
                      .value_or(std::vector<Rings>{});
    }
    add("streets", streets, -kStreetsDownM, material);
    std::vector<Rings> blocks;
    for (const CityGrammar::Detail::Block& block : layout.mBlocks) {
        blocks.push_back(block.mArea);
    }
    add("blocks", blocks, -kBlocksDownM, material + 1);
    return meshes;
}

GlbScene SceneOf(std::string_view kind, const Layout& layout,
                 const std::vector<BuildingObject>& objects) {
    GlbScene scene;
    scene.mMaterials = FacadeTools::ColourMaterials();
    const std::size_t groundMaterial = scene.mMaterials.size();
    scene.mMaterials.push_back(
        {.mName = "street land", .mColour = kStreetColour, .mRoughness = 1.0});
    scene.mMaterials.push_back({.mName = "block land", .mColour = kBlockColour, .mRoughness = 1.0});
    scene.mObjects.push_back({.mName = "district"});
    scene.mExtras = {{.mName = "generator", .mValue = std::string(kProgram)},
                     {.mName = "district kind", .mValue = std::string(kind)}};
    for (GlbMesh& mesh : GroundOf(layout, groundMaterial)) {
        scene.mObjects.push_back(
            {.mName = mesh.mName, .mMesh = scene.mMeshes.size(), .mParent = std::size_t{0}});
        scene.mMeshes.push_back(std::move(mesh));
    }
    for (const BuildingObject& object : objects) {
        if (object.mMesh.mTriangles.empty()) {
            continue;
        }
        const std::string name = "building " + std::to_string(object.mFootprints.front());
        const Space zero = SpaceOf(object.mZero, 0.0);
        scene.mObjects.push_back(
            {.mName = name,
             .mMesh = scene.mMeshes.size(),
             .mParent = std::size_t{0},
             .mPositionM = {zero[0], 0.0, zero[2]},
             .mFacing =
                 CityGrammar::Detail::GlbFacing{.mEast = static_cast<double>(object.mFacing.mEast),
                                                .mNorth =
                                                    static_cast<double>(object.mFacing.mNorth)},
             .mExtras = {{.mName = "footprints",
                          .mValue = static_cast<std::int64_t>(object.mFootprints.size())}}});
        scene.mMeshes.push_back(FacadeTools::GlbMeshOf(name, object.mMesh));
    }
    return scene;
}

// Everything `camera` sees of the District: its streets, Blocks and buildings.
std::vector<FacadeTools::Seen> SeenFrom(const Camera& camera, const Layout& layout,
                                        const std::vector<BuildingObject>& objects) {
    std::vector<FacadeTools::Seen> seen;
    for (const GlbMesh& mesh : GroundOf(layout, 0)) {
        const CityGrammar::Rgb8 colour = mesh.mName == "streets" ? kStreetColour : kBlockColour;
        for (const auto& triangle : mesh.mTriangles) {
            std::array<Space, 3> corners{};
            for (std::size_t k = 0; k < 3; ++k) {
                const auto& position = mesh.mPoints[triangle.at(k)].mPosition;
                corners.at(k) = {static_cast<double>(position[0]), static_cast<double>(position[1]),
                                 static_cast<double>(position[2])};
            }
            FacadeTools::SeeFrom(camera, corners, mesh.mPoints[triangle[0]].mNormal, colour, seen);
        }
    }
    for (const BuildingObject& object : objects) {
        const FacadeMesh& mesh = object.mMesh;
        for (const CityGrammar::Detail::FacadePart& part : mesh.mParts) {
            for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
                 ++t) {
                const auto& triangle = mesh.mTriangles[t];
                std::array<Space, 3> corners{};
                for (std::size_t k = 0; k < 3; ++k) {
                    corners.at(k) =
                        WholeDistricts::InPlace(object, mesh.mPoints[triangle.at(k)].mPosition);
                }
                FacadeTools::SeeFrom(camera, corners,
                                     NormalInPlace(object, mesh.mPoints[triangle[0]].mNormal),
                                     CityGrammar::Detail::Colours()[part.mColour].mRgb, seen);
            }
        }
    }
    return seen;
}

// A picture of everything in `seen`, with a margin.
CityGrammar::PlanImage PictureOf(const std::vector<FacadeTools::Seen>& seen, double marginShare) {
    double left = std::numeric_limits<double>::infinity();
    double right = -left;
    double bottom = left;
    double top = -left;
    for (const FacadeTools::Seen& one : seen) {
        for (const CityGrammar::Point& corner : one.mCorners) {
            left = std::min(left, corner.mEast);
            right = std::max(right, corner.mEast);
            bottom = std::min(bottom, corner.mNorth);
            top = std::max(top, corner.mNorth);
        }
    }
    const double margin = marginShare * std::max(right - left, top - bottom);
    return FacadeTools::DrawSeen(seen, left - margin, bottom - margin,
                                 right - left + (2.0 * margin), top - bottom + (2.0 * margin),
                                 kPicturePx);
}

// The middle of the District's outline, on the ground.
Space MiddleOf(const Layout& layout) {
    std::int64_t west = std::numeric_limits<std::int64_t>::max();
    std::int64_t east = std::numeric_limits<std::int64_t>::min();
    std::int64_t south = west;
    std::int64_t north = east;
    for (const GridPoint& point : layout.mDistricts.at(0).mOutline.at(0)) {
        west = std::min(west, point.mEast);
        east = std::max(east, point.mEast);
        south = std::min(south, point.mNorth);
        north = std::max(north, point.mNorth);
    }
    return SpaceOf({.mEast = west + ((east - west) / 2), .mNorth = south + ((north - south) / 2)},
                   0.0);
}

// From the south-west, high above the District, looking down at it at an angle.
CityGrammar::PlanImage FromAbove(const Layout& layout, const std::vector<BuildingObject>& objects) {
    const Space middle = MiddleOf(layout);
    const Camera camera =
        FacadeTools::LookingAt({middle[0] - 400.0, 420.0, middle[2] + 400.0}, middle, false);
    return PictureOf(SeenFrom(camera, layout, objects), 0.02);
}

// From the middle of the street nearest the middle of the District, at the height of a person's
// eyes, looking along it. The picture shows what lies within a quarter turn ahead, wider than high.
CityGrammar::PlanImage FromStreet(const Layout& layout,
                                  const std::vector<BuildingObject>& objects) {
    const Space middle = MiddleOf(layout);
    const GridPoint centre{.mEast = CityGrammar::Detail::MetresToGu(middle[0]),
                           .mNorth = CityGrammar::Detail::MetresToGu(-middle[2])};
    const std::optional<std::size_t> street =
        CityGrammar::Detail::NearestStreet(layout.mStreets, centre);
    if (!street.has_value()) {
        throw std::runtime_error("the District has no street");
    }
    const CityGrammar::Detail::Path& line = layout.mStreets[*street].mCentreLine;
    // The segment whose middle lies nearest the middle of the District.
    std::size_t nearest = 0;
    double nearestM = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        const Space from = SpaceOf(line[i], kEyesM);
        const Space to = SpaceOf(line[i + 1], kEyesM);
        const double east = ((from[0] + to[0]) / 2.0) - middle[0];
        const double south = ((from[2] + to[2]) / 2.0) - middle[2];
        const double distanceM = std::sqrt((east * east) + (south * south));
        if (distanceM < nearestM) {
            nearest = i;
            nearestM = distanceM;
        }
    }
    const Space from = SpaceOf(line[nearest], kEyesM);
    const Space to = SpaceOf(line[nearest + 1], kEyesM);
    const Space eye{(3.0 * from[0] + to[0]) / 4.0, kEyesM, (3.0 * from[2] + to[2]) / 4.0};
    const Camera camera = FacadeTools::LookingAt(eye, {to[0], kEyesM + 2.0, to[2]}, true);
    const std::vector<FacadeTools::Seen> seen = SeenFrom(camera, layout, objects);
    // A quarter turn wide: tan 45° = 1 to either side, and half as high.
    return FacadeTools::DrawSeen(seen, -1.0, -0.35, 2.0, 1.0, kPicturePx);
}

std::size_t TrianglesOf(const std::vector<BuildingObject>& objects) {
    std::size_t triangles = 0;
    for (const BuildingObject& object : objects) {
        triangles += object.mMesh.mTriangles.size();
    }
    return triangles;
}

// Says for each level how many objects and triangles the District has, how long they take on 1 and
// on 8 threads, and how many roofs were simpler.
void Stats(const District& district) {
    for (const auto& [detail, name] :
         {std::pair{LevelOfDetail::Full, "full"}, std::pair{LevelOfDetail::Simpler, "simpler"},
          std::pair{LevelOfDetail::WallsAndRoofs, "walls_and_roofs"}}) {
        std::array<long long, 2> milliseconds{};
        std::size_t objects = 0;
        std::size_t triangles = 0;
        SimplerRoofsSink sink;
        for (std::size_t i = 0; i < 2; ++i) {
            CityGrammar::ThreadPool pool(i == 0 ? 1 : 8);
            const auto start = std::chrono::steady_clock::now();
            const std::vector<BuildingObject> made = Objects(district, detail, &pool, &sink);
            const auto end = std::chrono::steady_clock::now();
            milliseconds.at(i) =
                std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();
            objects = made.size();
            triangles = TrianglesOf(made);
        }
        std::cout << name << ": " << objects << " objects, " << triangles << " triangles, "
                  << milliseconds[0] << " ms on 1 thread, " << milliseconds[1]
                  << " ms on 8 threads, " << sink.SimplerRoofs() << " simpler roofs\n";
    }
}

int Run(const std::vector<std::string>& arguments) {
    std::size_t next = 2;
    std::string kind(kDefaultKind);
    if (next < arguments.size() && arguments[next] != "pictures" && arguments[next] != "stats") {
        kind = arguments[next++];
    }
    CityGrammar::ThreadPool pool(8);
    const District district = Build(kind, &pool);
    const std::vector<BuildingObject> objects = Objects(district, LevelOfDetail::Full, &pool);
    const GlbScene scene = SceneOf(kind, district.mLayout, objects);
    const std::size_t triangles = FacadeTools::WriteGlb(scene, arguments[1]);
    std::cout << "Wrote " << objects.size() << " buildings of "
              << district.mLayout.mFootprints.size() << " Footprints, " << triangles
              << " triangles with the ground, to " << arguments[1] << "\n";
    for (; next < arguments.size(); ++next) {
        if (arguments[next] == "pictures" && next + 1 < arguments.size()) {
            const std::string& beginning = arguments[++next];
            FacadeTools::WritePng(FromAbove(district.mLayout, objects), beginning + "-above.png");
            FacadeTools::WritePng(FromStreet(district.mLayout, objects), beginning + "-street.png");
        } else if (arguments[next] == "stats") {
            Stats(district);
        } else {
            std::cerr << "Unknown argument: " << arguments[next] << "\n";
            return 2;
        }
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    return FacadeTools::RunTool(kProgram, argc, argv, Run,
                                "[<district kind>] [pictures <beginning>] [stats]");
}
