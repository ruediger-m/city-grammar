// Writes a whole Layout into one GLB file: the ground, the walls on open land and the trees, as
// MakeGroundObjects makes them, the trees as objects that share the two models, and every Main
// Building, as MakeBuildingObjects makes it in the level `full`. Not a test: run it by hand, with
// the file to write as its first argument, and the Settlement after it: `village`, a village of 150
// and the one without a name, `green_village` of 20, `grown_town` or `planned_town` of 130, each
// made by MakeSettlement with the seed 1; `village_with_lines` or `big_city_with_lines`, the
// village of 150 of LinesVillages with its river and its railway, its last Phase of the Rank
// village or big city; `railway_over_river` or `embankment_over_river`, the empty District of
// LinesLayouts where a railway crosses a river; `corner_land` or `corner_land_beside_river`, the
// pointed Block of CornerLandLayouts with its small square and cut-off corners; `station_on_ground`
// or `station_on_embankment`, the large square of StationLayouts beside the bent railway, with a
// street across the railway under the platforms, and `no_station_on_ground` or
// `no_station_on_embankment`, the same before the station came; or another District Kind of
// WholeDistricts, such as `tenements` or `apartments`, as bent net 1 of BentNet, cut into Lots and
// placed.
//
//     out/build/linux/tests/city-grammar-ground-of-layout-glb ground.glb grown_town
//
// With `pictures` and a beginning of a path, it also draws it at an angle from above,
// <beginning>-above.png, from a street at the height of a person's eyes, <beginning>-street.png,
// and its Plan, coloured, <beginning>-plan.png. With a river or a railway it also draws, each from
// the height of a person's eyes, the bridge of a street over the river nearest the Centre,
// <beginning>-bridge.png, the Passage of the railway nearest it, <beginning>-passage.png, and the
// first bridge of the railway over the river, <beginning>-railway-bridge.png, as far as there are
// any. With a station's place, it also draws the station from above, <beginning>-station-above.png,
// and from the street across the railway, <beginning>-station-street.png. With `stats`, it says how
// many triangles the ground, the walls, the river and the railway have, and how long they take on 1
// and on 8 threads, without the buildings.
//
//     out/build/linux/tests/city-grammar-ground-of-layout-glb ground.glb village pictures /tmp/v

#include "Export/Glb.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Ground/Trees.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Passages.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Objects/GroundObjects.hpp"
#include "Plan/DrawLayout.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "tools/FacadeTools.hpp"
#include "tools/LayoutTools.hpp"
#include "unit/Growth/LinesVillages.hpp"
#include "unit/Objects/CornerLandLayouts.hpp"
#include "unit/Objects/GroundLayouts.hpp"
#include "unit/Objects/LinesLayouts.hpp"
#include "unit/Objects/WholeDistricts.hpp"
#include "unit/Placement/StationLayouts.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Detail::BuildingObject;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::GlbScene;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GroundObjects;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LineKind;
using CityGrammar::Detail::Path;
using FacadeTools::Camera;
using FacadeTools::Space;
using LayoutTools::LayoutToShow;

constexpr std::string_view kProgram = "city-grammar-ground-of-layout-glb";
constexpr std::string_view kDefault = "village";
constexpr std::uint64_t kSeed = 1;

// The width of the water that the railway of `railway_over_river` crosses, in metres: wide enough
// for two piers.
constexpr double kCrossedWaterM = 40.0;

// How far beyond the Districts the picture from above reaches, in metres: with a river or a railway
// a little beyond the fields, so that it shows where they end.
constexpr double kMarginM = 30.0;
constexpr double kMarginWithLinesM = 170.0;

// The case of StationLayouts of the Layout called `name`, and whether it has its station, or none
// when it is none of them.
std::optional<std::pair<StationLayouts::Case, bool>> StationCaseCalled(std::string_view name) {
    const bool station = name.starts_with("station_");
    if (!station && !name.starts_with("no_station_")) {
        return std::nullopt;
    }
    const bool embankment = name.ends_with("_on_embankment");
    if (!embankment && !name.ends_with("_on_ground")) {
        return std::nullopt;
    }
    return std::pair{StationLayouts::Case{.mSquare = CityGrammar::Detail::StationSquare::Large,
                                          .mBent = true,
                                          .mEmbankment = embankment},
                     station};
}

// The Layout of StationLayouts called `name`, or none when it is none of them.
std::optional<Layout> StationLayoutCalled(std::string_view name) {
    const std::optional<std::pair<StationLayouts::Case, bool>> found = StationCaseCalled(name);
    if (!found.has_value()) {
        return std::nullopt;
    }
    std::optional<StationLayouts::Made> made = found->second
                                                   ? StationLayouts::WithStation(found->first)
                                                   : StationLayouts::WithoutStation(found->first);
    if (!made.has_value()) {
        throw std::runtime_error("the Layout with the station can't be made");
    }
    StationLayouts::AddCrossingStreet(made->mLayout);
    return std::move(made->mLayout);
}

// The middle of the station's place of the Layout called `name`, or none when it has none.
std::optional<GridPoint> StationMiddleCalled(std::string_view name) {
    const std::optional<std::pair<StationLayouts::Case, bool>> found = StationCaseCalled(name);
    if (!found.has_value()) {
        return std::nullopt;
    }
    const std::optional<StationLayouts::Made> made = StationLayouts::WithoutStation(found->first);
    return made.has_value() ? std::optional(made->mPlace.mMiddle) : std::nullopt;
}

// The Layout made by hand called `name`, with a river and a railway, with Corner land or with a
// station, or none when none is.
std::optional<Layout> LayoutMadeByHandCalled(std::string_view name) {
    if (std::optional<Layout> station = StationLayoutCalled(name)) {
        return station;
    }
    if (name == "village_with_lines") {
        return LinesVillages::VillageWithLines(LinesLayouts::kVillage);
    }
    if (name == "big_city_with_lines") {
        return LinesVillages::VillageWithLines(LinesLayouts::kBigCity);
    }
    if (name == "railway_over_river") {
        return LinesLayouts::RailwayOverRiver(LinesLayouts::kVillage, kCrossedWaterM);
    }
    if (name == "embankment_over_river") {
        return LinesLayouts::RailwayOverRiver(LinesLayouts::kBigCity, kCrossedWaterM);
    }
    if (name == "corner_land") {
        return CornerLandLayouts::Pointed();
    }
    if (name == "corner_land_beside_river") {
        return CornerLandLayouts::PointedBesideRiver();
    }
    return std::nullopt;
}

// The Layout called `name`: one of the four Settlements, one made by hand with a river and a
// railway or with Corner land, or a net of a District Kind.
LayoutToShow LayoutCalled(std::string_view name, CityGrammar::Executor* executor) {
    if (std::optional<Layout> layout = LayoutMadeByHandCalled(name)) {
        std::optional<CityGrammar::Detail::RuleFile> file =
            WholeDistricts::ShippedFile(GroundLayouts::kEra);
        if (!file.has_value()) {
            throw std::runtime_error("no Rule File ships for the Era " +
                                     std::string(GroundLayouts::kEra));
        }
        return {.mLayout = std::move(*layout),
                .mFile = std::move(*file),
                .mSeed = LinesVillages::kPictureSeed,
                .mRegion = CityGrammar::SettlementSettings{}.mRegion};
    }
    const std::optional<GroundLayouts::SettlementCase> settlement =
        GroundLayouts::FindSettlement(name);
    if (!settlement.has_value()) {
        return LayoutTools::NetToShow(name, executor);
    }
    std::optional<CityGrammar::Detail::RuleFile> file =
        WholeDistricts::ShippedFile(GroundLayouts::kEra);
    if (!file.has_value()) {
        throw std::runtime_error("no Rule File ships for the Era " +
                                 std::string(GroundLayouts::kEra));
    }
    const CityGrammar::Result<CityGrammar::Settlement> made =
        GroundLayouts::MakeOne(*settlement, kSeed, executor);
    if (!made.has_value()) {
        throw std::runtime_error("the Settlement can't be made: " + made.error().mMessage);
    }
    return {.mLayout = CityGrammar::Detail::LayoutOf(*made),
            .mFile = std::move(*file),
            .mSeed = kSeed,
            .mRegion = GroundLayouts::kRegion};
}

// The names of the tree models' meshes, in the order of TreeModel.
constexpr std::array<std::string_view, 2> kTreeModelNames = {"light tree", "dark tree"};

GlbScene SceneOf(std::string_view name, const GroundObjects& objects,
                 const std::vector<BuildingObject>& buildings) {
    GlbScene scene;
    scene.mMaterials = FacadeTools::ColourMaterials();
    scene.mObjects.push_back({.mName = "layout"});
    scene.mExtras = {{.mName = "generator", .mValue = std::string(kProgram)},
                     {.mName = "layout", .mValue = std::string(name)}};
    const auto add = [&](const std::string& meshName, const FacadeMesh& mesh) {
        if (mesh.mTriangles.empty()) {
            return;
        }
        scene.mObjects.push_back(
            {.mName = meshName, .mMesh = scene.mMeshes.size(), .mParent = std::size_t{0}});
        scene.mMeshes.push_back(FacadeTools::GlbMeshOf(meshName, mesh));
    };
    add("ground", objects.mGround);
    add("river", objects.mRiver);
    add("railway", objects.mRailway);
    add("walls", objects.mWalls);
    LayoutTools::AddBuildings(scene, buildings, objects.mZero);
    // Each model that a tree has, once.
    std::array<std::optional<std::size_t>, 2> models{};
    for (const auto& tree : objects.mTrees) {
        const auto model = static_cast<std::size_t>(tree.mModel);
        if (!models.at(model).has_value()) {
            models.at(model) = scene.mMeshes.size();
            scene.mMeshes.push_back(FacadeTools::GlbMeshOf(std::string(kTreeModelNames.at(model)),
                                                           objects.mTreeModels.at(model)));
        }
    }
    if (!objects.mTrees.empty()) {
        scene.mObjects.push_back({.mName = "trees", .mParent = std::size_t{0}});
    }
    const std::size_t trees = scene.mObjects.size() - 1;
    for (std::size_t i = 0; i < objects.mTrees.size(); ++i) {
        const auto& tree = objects.mTrees[i];
        scene.mObjects.push_back({.mName = "tree " + std::to_string(i),
                                  .mMesh = models.at(static_cast<std::size_t>(tree.mModel)),
                                  .mParent = trees,
                                  .mPositionM = tree.mPositionM,
                                  .mSize = tree.mSize});
    }
    return scene;
}

// Everything `camera` sees: the ground, the river, the railway, the walls, the trees and the
// buildings.
std::vector<FacadeTools::Seen> SeenFrom(const Camera& camera, const GroundObjects& objects,
                                        const std::vector<BuildingObject>& buildings) {
    std::vector<FacadeTools::Seen> seen;
    const auto see = [&](const FacadeMesh& mesh, double size, const Space& offset) {
        LayoutTools::SeeMeshFrom(
            camera, mesh,
            [&](const std::array<float, 3>& at) {
                const Space position = SpaceVectors::SpaceOf(at);
                return Space{offset[0] + (size * position[0]), offset[1] + (size * position[1]),
                             offset[2] + (size * position[2])};
            },
            [](const std::array<float, 3>& normal) { return normal; }, seen);
    };
    see(objects.mGround, 1.0, {});
    see(objects.mRiver, 1.0, {});
    see(objects.mRailway, 1.0, {});
    see(objects.mWalls, 1.0, {});
    for (const auto& tree : objects.mTrees) {
        see(objects.mTreeModels.at(static_cast<std::size_t>(tree.mModel)), tree.mSize,
            tree.mPositionM);
    }
    LayoutTools::SeeBuildings(camera, buildings, objects.mZero, seen);
    return seen;
}

// The direction of the segment of `line` nearest `point`, of unit length and level, with both in
// metres from `zero`.
Space AlongAt(const Path& line, const GridPoint& zero, const Space& point) {
    double nearestM = std::numeric_limits<double>::infinity();
    Space along{1.0, 0.0, 0.0};
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        const Space from = LayoutTools::SpaceOf(line[i], zero, 0.0);
        const Space to = LayoutTools::SpaceOf(line[i + 1], zero, 0.0);
        const Space segment = SpaceVectors::Minus(to, from);
        const double part =
            std::clamp(SpaceVectors::DotOf(SpaceVectors::Minus(point, from), segment) /
                           SpaceVectors::DotOf(segment, segment),
                       0.0, 1.0);
        const Space away = SpaceVectors::Minus(
            point, {from[0] + (part * segment[0]), 0.0, from[2] + (part * segment[2])});
        const double distanceM = std::sqrt(SpaceVectors::DotOf(away, away));
        if (distanceM < nearestM) {
            nearestM = distanceM;
            along = SpaceVectors::Unit(segment);
        }
    }
    return along;
}

// The middle of the first ring of `area`, the mean of its corners, on the ground, in metres from
// `zero`.
Space MiddleOfArea(const CityGrammar::Detail::Rings& area, const GridPoint& zero) {
    Space middle{};
    for (const GridPoint& corner : area.at(0)) {
        const Space at = LayoutTools::SpaceOf(corner, zero, 0.0);
        middle[0] += at[0] / static_cast<double>(area.at(0).size());
        middle[2] += at[2] / static_cast<double>(area.at(0).size());
    }
    return middle;
}

// A camera at the height of a person's eyes that looks at `target`, from `backM` before it along
// `along` and `asideM` to the right of that.
Camera EyesOn(const Space& target, const Space& along, double backM, double asideM) {
    return FacadeTools::LookingAt({target[0] - (backM * along[0]) - (asideM * along[2]),
                                   LayoutTools::kEyesM,
                                   target[2] - (backM * along[2]) + (asideM * along[0])},
                                  target, true);
}

// A picture of the river or the railway: how its file ends, and its camera.
struct LinesPicture {
    std::string mEnding;
    Camera mCamera;
};

// The pictures of `layout` where its river and its railway are crossed.
std::vector<LinesPicture> LinesPicturesOf(const Layout& layout, const GridPoint& zero) {
    std::vector<LinesPicture> pictures;
    const bool embankment = CityGrammar::Detail::LookOfLines(layout).mEmbankment;
    // How far a person stands back from the bridge over the river, along its Bank, and from a
    // Passage of the railway, along the street, and how high the camera looks there.
    constexpr double kBackOnBankM = 45.0;
    const double backOnStreetM = embankment ? 38.0 : 15.0;
    // From the edge of the water, beyond the slope.
    constexpr double kOnBankM = 9.0;
    const double streetUpM = embankment ? 3.0 : 0.0;
    // The Passage over `kind` nearest the Centre, or the end when there is none.
    const auto nearestOver = [&](LineKind kind) {
        auto nearest = layout.mPassages.end();
        double nearestSquareM = std::numeric_limits<double>::infinity();
        for (auto passage = layout.mPassages.begin(); passage != layout.mPassages.end();
             ++passage) {
            const Space middle = MiddleOfArea(passage->mArea, zero);
            const double squareM = SpaceVectors::DotOf(middle, middle);
            if (passage->mLine == kind && squareM < nearestSquareM) {
                nearestSquareM = squareM;
                nearest = passage;
            }
        }
        return nearest;
    };
    if (const auto passage = nearestOver(LineKind::River);
        passage != layout.mPassages.end() && layout.mRiver.has_value()) {
        const Space middle = MiddleOfArea(passage->mArea, zero);
        const double halfM = CityGrammar::Detail::GuToMetres(layout.mRiver->mWaterWidthGu) / 2.0;
        pictures.push_back({.mEnding = "bridge",
                            .mCamera = EyesOn({middle[0], -1.5, middle[2]},
                                              AlongAt(layout.mRiver->mCentreLine, zero, middle),
                                              kBackOnBankM, halfM + kOnBankM)});
    }
    if (const auto passage = nearestOver(LineKind::Railway); passage != layout.mPassages.end()) {
        const Space middle = MiddleOfArea(passage->mArea, zero);
        pictures.push_back(
            {.mEnding = "passage",
             .mCamera = EyesOn({middle[0], streetUpM, middle[2]},
                               AlongAt(layout.mStreets[passage->mStreet].mCentreLine, zero, middle),
                               backOnStreetM, 1.0)});
    }
    if (layout.mRiver.has_value() && layout.mRailway.has_value()) {
        const std::optional<CityGrammar::Detail::Rings> track =
            CityGrammar::Detail::VisibleRailway(layout);
        const std::optional<CityGrammar::Detail::Rings> over =
            track.has_value()
                ? CityGrammar::Detail::Boolean(CityGrammar::Detail::BooleanOperation::Intersection,
                                               *track, layout.mRiver->mWater)
                : std::nullopt;
        if (over.has_value() && !over->empty()) {
            const Space middle = MiddleOfArea(*over, zero);
            const double halfM =
                CityGrammar::Detail::GuToMetres(layout.mRiver->mWaterWidthGu) / 2.0;
            pictures.push_back({.mEnding = "railway-bridge",
                                .mCamera = EyesOn({middle[0], embankment ? 1.5 : -1.5, middle[2]},
                                                  AlongAt(layout.mRiver->mCentreLine, zero, middle),
                                                  kBackOnBankM + 10.0, halfM + kOnBankM)});
        }
    }
    return pictures;
}

// A picture of what `camera`, without perspective, sees of the square `sideM` wide round `middle`,
// on the ground, in metres from the zero point.
CityGrammar::PlanImage PictureAround(const std::vector<FacadeTools::Seen>& seen,
                                     const Camera& camera, const Space& middle, double sideM) {
    double left = std::numeric_limits<double>::infinity();
    double right = -left;
    double bottom = left;
    double top = -left;
    for (const double east : {-sideM / 2.0, sideM / 2.0}) {
        for (const double south : {-sideM / 2.0, sideM / 2.0}) {
            const Space relative =
                SpaceVectors::Minus({middle[0] + east, middle[1], middle[2] + south}, camera.mEye);
            const double across = SpaceVectors::DotOf(relative, camera.mRight);
            const double up = SpaceVectors::DotOf(relative, camera.mUp);
            left = std::min(left, across);
            right = std::max(right, across);
            bottom = std::min(bottom, up);
            top = std::max(top, up);
        }
    }
    return FacadeTools::DrawSeen(seen, left, bottom, right - left, top - bottom,
                                 LayoutTools::kPicturePx);
}

// Draws the station round `middle`, the middle of its place, from above and from the street across
// the railway of StationLayouts, into files that begin with `beginning`.
void DrawStation(const GroundObjects& objects, const std::vector<BuildingObject>& buildings,
                 const GridPoint& middle, const std::string& beginning) {
    // The picture from above shows the square, the building and the platforms.
    constexpr double kAroundM = 220.0;
    const Space place = LayoutTools::SpaceOf(middle, objects.mZero, 0.0);
    const Space railway{place[0], 0.0, place[2] - 20.0};
    const Camera above = LayoutTools::FromAbove(railway, 200.0, 180.0);
    FacadeTools::WritePng(
        PictureAround(SeenFrom(above, objects, buildings), above, railway, kAroundM),
        beginning + "-station-above.png");
    // From the street across the railway, 70 m south of it, towards the station's building and the
    // platforms behind it.
    const Space crossing = LayoutTools::SpaceOf(
        StationLayouts::At(StationLayouts::kCrossingEastM, 200.0), objects.mZero, 0.0);
    const Camera street =
        FacadeTools::LookingAt({crossing[0] + 3.0, LayoutTools::kEyesM, crossing[2] + 70.0},
                               {place[0] + 10.0, 4.0, place[2] - 10.0}, true);
    FacadeTools::WritePng(LayoutTools::StreetPicture(SeenFrom(street, objects, buildings)),
                          beginning + "-station-street.png");
}

// How long MakeGroundObjects takes for `layout` on 1 and on 8 threads, in milliseconds, the
// shortest of 20 tries.
std::array<double, 2> MillisecondsOf(const Layout& layout) {
    constexpr int kTries = 20;
    std::array<double, 2> milliseconds{};
    for (std::size_t i = 0; i < 2; ++i) {
        CityGrammar::ThreadPool pool(i == 0 ? 1 : 8);
        double shortest = std::numeric_limits<double>::infinity();
        for (int attempt = 0; attempt < kTries; ++attempt) {
            const auto start = std::chrono::steady_clock::now();
            const GroundObjects objects =
                CityGrammar::Detail::MakeGroundObjects(layout, &pool, nullptr).value();
            const std::chrono::duration<double, std::milli> taken =
                std::chrono::steady_clock::now() - start;
            shortest = std::min(shortest, taken.count());
        }
        milliseconds.at(i) = shortest;
    }
    return milliseconds;
}

// Says how many triangles the ground, the walls, the river and the railway have, and how long they
// take on 1 and on 8 threads, also without the river and the railway if there are any.
void Stats(const Layout& layout, const GroundObjects& objects) {
    std::cout << objects.mGround.mTriangles.size() << " ground triangles, "
              << objects.mWalls.mTriangles.size() << " wall triangles, "
              << objects.mRiver.mTriangles.size() << " river triangles, "
              << objects.mRailway.mTriangles.size() << " railway triangles\n";
    const auto say = [](const std::array<double, 2>& milliseconds, std::string_view what) {
        std::cout << milliseconds[0] << " ms on 1 thread, " << milliseconds[1] << " ms on 8 threads"
                  << what << "\n";
    };
    say(MillisecondsOf(layout), "");
    if (layout.mRiver.has_value() || layout.mRailway.has_value()) {
        Layout without = layout;
        without.mRiver = std::nullopt;
        without.mRailway = std::nullopt;
        without.mPassages.clear();
        say(MillisecondsOf(without), " without the river and the railway");
    }
}

int Run(const std::vector<std::string>& arguments) {
    std::size_t next = 2;
    std::string name(kDefault);
    if (next < arguments.size() && arguments[next] != "pictures" && arguments[next] != "stats") {
        name = arguments[next++];
    }
    CityGrammar::ThreadPool pool(8);
    const LayoutToShow shown = LayoutCalled(name, &pool);
    const Layout& layout = shown.mLayout;
    const GroundObjects objects =
        CityGrammar::Detail::MakeGroundObjects(layout, &pool, nullptr).value();
    const std::vector<BuildingObject> buildings =
        LayoutTools::BuildingsOf(shown, CityGrammar::Detail::LevelOfDetail::Full, &pool);
    const std::size_t triangles =
        FacadeTools::WriteGlb(SceneOf(name, objects, buildings), arguments[1]);
    std::cout << "Wrote the ground, the walls, " << objects.mTrees.size() << " trees and "
              << buildings.size() << " buildings of " << name << ", " << triangles
              << " triangles, to " << arguments[1] << "\n";
    for (; next < arguments.size(); ++next) {
        if (arguments[next] == "pictures" && next + 1 < arguments.size()) {
            const std::string& beginning = arguments[++next];
            const Space middle = LayoutTools::MiddleOf(layout, objects.mZero);
            const Camera above = LayoutTools::FromAbove(middle, 400.0, 420.0);
            FacadeTools::WritePng(LayoutTools::PictureOfDistricts(
                                      SeenFrom(above, objects, buildings), above, layout,
                                      objects.mZero,
                                      layout.mRiver.has_value() ? kMarginWithLinesM : kMarginM),
                                  beginning + "-above.png");
            FacadeTools::WritePng(
                LayoutTools::StreetPicture(SeenFrom(
                    LayoutTools::FromStreet(layout, objects.mZero, middle), objects, buildings)),
                beginning + "-street.png");
            FacadeTools::WritePng(
                CityGrammar::RasterisePlan(CityGrammar::Detail::DrawLayout(layout),
                                           LayoutTools::kPicturePx),
                beginning + "-plan.png");
            for (const LinesPicture& picture : LinesPicturesOf(layout, objects.mZero)) {
                std::string path = beginning;
                path += '-';
                path += picture.mEnding;
                path += ".png";
                FacadeTools::WritePng(
                    LayoutTools::StreetPicture(SeenFrom(picture.mCamera, objects, buildings)),
                    path);
            }
            if (const std::optional<GridPoint> station = StationMiddleCalled(name)) {
                DrawStation(objects, buildings, *station, beginning);
            }
        } else if (arguments[next] == "stats") {
            Stats(layout, objects);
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
                                "[<settlement>] [pictures <beginning>] [stats]");
}
