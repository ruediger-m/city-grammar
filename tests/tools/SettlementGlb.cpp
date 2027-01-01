// Writes a whole Settlement into one GLB file by the public function MakeGlb alone: a village of 60
// with the seed 1, in the detail `simpler`, made by MakeSettlement with the Rule Files that ship.
// tools/check_glb.py runs it with only the file, so the official glTF checker reads what MakeGlb
// writes. Not a test: run it by hand, with the file to write as its first argument.
//
//     out/build/linux/tests/city-grammar-settlement-glb village.glb
//
// With `stats`, it says for a grown_town of 200 and a village of 350, the most that their Rule File
// allows, each with the seed 1, in each detail, how large the file is, how many triangles it has
// and how long MakeGlb takes on 1 and on 8 threads, the shortest of 3 tries, and how long MakeGlb
// takes to come back after the flag to stop is set at 40 moments spread over its work, at most and
// on average. With `pictures` and a beginning of a path, it draws the village of 60 and the town of
// 200 from the same objects that MakeGlb puts into the file, at an angle from above:
// <beginning>-village.png and <beginning>-town.png.
//
//     out/build/linux/tests/city-grammar-settlement-glb village.glb stats pictures /tmp/glb

#include "Facades/Facade.hpp"
#include "Layout/Layout.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Objects/GroundObjects.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "tools/FacadeTools.hpp"
#include "tools/LayoutTools.hpp"
#include "unit/Export/GlbChecks.hpp"
#include "unit/Export/Json.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Export.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using CityGrammar::GlbDetail;
using CityGrammar::Settlement;
using CityGrammar::Detail::BuildingObject;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::GroundObjects;
using CityGrammar::Detail::Layout;
using Bytes = std::vector<std::uint8_t>;
using Clock = std::chrono::steady_clock;
using FacadeTools::Camera;
using FacadeTools::Space;

constexpr std::string_view kProgram = "city-grammar-settlement-glb";
constexpr std::uint64_t kSeed = 1;

constexpr std::array<std::pair<GlbDetail, std::string_view>, 3> kDetails = {
    std::pair{GlbDetail::Simpler, "simpler"},
    std::pair{GlbDetail::WallsAndRoofs, "walls_and_roofs"}, std::pair{GlbDetail::Full, "full"}};

// A Settlement of the one Pre-industrial Phase of `kind` with `mainBuildings`.
Settlement Make(std::string_view kind, std::int64_t mainBuildings,
                CityGrammar::Executor* executor) {
    std::vector<std::string_view> texts;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }
    const CityGrammar::SettlementSettings settings{
        .mSeed = kSeed,
        .mBorough = false,
        .mRegion = CityGrammar::Region::CentreAndSouth,
        .mPhases = {CityGrammar::PhaseSettings{.mEra = "Pre-industrial",
                                               .mMainBuildings = mainBuildings,
                                               .mDistrictKind = std::string(kind)}}};
    CityGrammar::Result<Settlement> made =
        CityGrammar::MakeSettlement(settings, texts, executor, nullptr);
    if (!made.has_value()) {
        throw std::runtime_error("the Settlement can't be made: " + made.error().mMessage);
    }
    return std::move(made).value();
}

Bytes Glb(const Settlement& settlement, GlbDetail detail, CityGrammar::Executor* executor,
          const std::atomic<bool>* stop = nullptr) {
    CityGrammar::Result<Bytes> bytes =
        CityGrammar::MakeGlb(settlement, {.mDetail = detail}, executor, nullptr, {}, stop);
    if (!bytes.has_value()) {
        throw std::runtime_error("the GLB file can't be made: " + bytes.error().mMessage);
    }
    return std::move(bytes).value();
}

// The triangles of the file's meshes, and those drawn, with each mesh as often as objects use it.
std::pair<std::uint64_t, std::uint64_t> TrianglesOf(const Bytes& bytes) {
    std::vector<std::string> problems;
    const std::optional<GlbChecks::GlbFile> file = GlbChecks::Split(bytes, problems);
    if (!file.has_value()) {
        throw std::runtime_error("the GLB file can't be read");
    }
    const std::vector<Json::Value>& accessors = GlbChecks::ListOf(file->mJson, "accessors");
    std::vector<std::uint64_t> ofMesh;
    for (const Json::Value& mesh : GlbChecks::ListOf(file->mJson, "meshes")) {
        std::uint64_t triangles = 0;
        for (const Json::Value& primitive : GlbChecks::ListOf(mesh, "primitives")) {
            const std::optional<std::uint64_t> indices =
                GlbChecks::WholeOf(primitive.Find("indices"));
            if (indices.has_value() && *indices < accessors.size()) {
                triangles += GlbChecks::WholeOf(accessors[*indices].Find("count")).value_or(0) / 3;
            }
        }
        ofMesh.push_back(triangles);
    }
    std::uint64_t inFile = 0;
    for (const std::uint64_t triangles : ofMesh) {
        inFile += triangles;
    }
    std::uint64_t drawn = 0;
    for (const Json::Value& node : GlbChecks::ListOf(file->mJson, "nodes")) {
        if (const std::optional<std::uint64_t> mesh = GlbChecks::WholeOf(node.Find("mesh"))) {
            drawn += ofMesh.at(*mesh);
        }
    }
    return {inFile, drawn};
}

double Ms(Clock::duration duration) {
    return std::chrono::duration<double, std::milli>(duration).count();
}

// How long MakeGlb takes to come back after another thread sets the flag, at 40 moments spread
// over `whole`, the time it takes when it isn't stopped: the longest and the mean, in ms.
std::pair<double, double> StopTimes(const Settlement& settlement, GlbDetail detail,
                                    CityGrammar::Executor* executor, Clock::duration whole) {
    constexpr int kMoments = 40;
    double longest = 0.0;
    double sum = 0.0;
    int counted = 0;
    for (int moment = 0; moment < kMoments; ++moment) {
        std::atomic<bool> stop = false;
        std::optional<Clock::time_point> setAt;
        const Clock::duration after = whole * moment / kMoments;
        std::thread setter([&stop, &setAt, after] {
            std::this_thread::sleep_for(after);
            setAt = Clock::now();
            stop.store(true);
        });
        const CityGrammar::Result<Bytes> bytes =
            CityGrammar::MakeGlb(settlement, {.mDetail = detail}, executor, nullptr, {}, &stop);
        const Clock::time_point returned = Clock::now();
        setter.join();
        // A run that finished before the flag was set says nothing about stopping.
        if (!bytes.has_value() && setAt.has_value()) {
            const double taken = Ms(returned - *setAt);
            longest = std::max(longest, taken);
            sum += taken;
            ++counted;
        }
    }
    return {longest, counted > 0 ? sum / counted : 0.0};
}

void Stats(std::string_view kind, std::int64_t mainBuildings) {
    CityGrammar::ThreadPool eight(8);
    CityGrammar::ThreadPool one(1);
    const Settlement town = Make(kind, mainBuildings, &eight);
    std::cout << kind << " of " << mainBuildings << ", seed " << kSeed << ", "
              << town.Phases()[0].mMainBuildingsMade << " Main Buildings made, "
              << CityGrammar::Detail::LayoutOf(town).mTrees.size() << " trees, "
              << std::thread::hardware_concurrency() << " hardware threads\n";
    for (const auto& [detail, name] : kDetails) {
        std::array<Clock::duration, 2> shortest = {Clock::duration::max(), Clock::duration::max()};
        Bytes bytes;
        for (std::size_t pool = 0; pool < 2; ++pool) {
            for (int attempt = 0; attempt < 3; ++attempt) {
                const Clock::time_point start = Clock::now();
                bytes = Glb(town, detail,
                            pool == 0 ? static_cast<CityGrammar::Executor*>(&one)
                                      : static_cast<CityGrammar::Executor*>(&eight));
                shortest.at(pool) = std::min(shortest.at(pool), Clock::now() - start);
            }
        }
        const auto [inFile, drawn] = TrianglesOf(bytes);
        const auto [longestOne, meanOne] = StopTimes(town, detail, &one, shortest[0]);
        const auto [longestEight, meanEight] = StopTimes(town, detail, &eight, shortest[1]);
        std::cout << name << ": " << bytes.size() << " bytes, " << inFile
                  << " triangles in the file, " << drawn << " drawn, " << Ms(shortest[0])
                  << " ms on 1 thread, " << Ms(shortest[1]) << " ms on 8 threads; stopped in at "
                  << "most " << longestOne << " ms (mean " << meanOne << ") on 1 thread, "
                  << longestEight << " ms (mean " << meanEight << ") on 8\n";
    }
}

// Everything `camera` sees of the objects: the ground, the walls, the trees and the buildings.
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
    see(objects.mWalls, 1.0, {});
    for (const auto& tree : objects.mTrees) {
        see(objects.mTreeModels.at(static_cast<std::size_t>(tree.mModel)), tree.mSize,
            tree.mPositionM);
    }
    LayoutTools::SeeBuildings(camera, buildings, objects.mZero, seen);
    return seen;
}

// Draws `settlement` from above into `path`, from the objects that MakeGlb makes in `simpler`.
void Picture(const Settlement& settlement, double distanceM, const std::string& path,
             CityGrammar::Executor* executor) {
    const Layout& layout = CityGrammar::Detail::LayoutOf(settlement);
    const CityGrammar::Detail::SettlementOrigin& origin =
        CityGrammar::Detail::SettlementAccess::OriginOf(settlement);
    const GroundObjects objects =
        CityGrammar::Detail::MakeGroundObjects(layout, executor, nullptr).value();
    CityGrammar::Result<std::vector<BuildingObject>> buildings =
        CityGrammar::Detail::MakeBuildingObjects(
            layout,
            {.mFiles = origin.mRuleFiles,
             .mSeed = origin.mSettings.mSeed,
             .mRegion = origin.mSettings.mRegion,
             .mDetail = CityGrammar::Detail::LevelOfDetail::Simpler},
            executor, nullptr);
    if (!buildings.has_value()) {
        throw std::runtime_error("the buildings can't be made: " + buildings.error().mMessage);
    }
    const Space middle = LayoutTools::MiddleOf(layout, objects.mZero);
    const Camera above = LayoutTools::FromAbove(middle, distanceM, distanceM * 1.05);
    FacadeTools::WritePng(LayoutTools::PictureOfDistricts(SeenFrom(above, objects, *buildings),
                                                          above, layout, objects.mZero, 30.0),
                          path);
}

int Run(const std::vector<std::string>& arguments) {
    CityGrammar::ThreadPool pool(8);
    const Settlement village = Make("village", 60, &pool);
    const Bytes bytes = Glb(village, GlbDetail::Simpler, &pool);
    FacadeTools::WriteBytes(bytes, arguments[1]);
    std::cout << "Wrote a village of 60, " << bytes.size() << " bytes, to " << arguments[1] << "\n";
    for (std::size_t next = 2; next < arguments.size(); ++next) {
        if (arguments[next] == "stats") {
            Stats("grown_town", 200);
            Stats("village", 350);
        } else if (arguments[next] == "pictures" && next + 1 < arguments.size()) {
            const std::string& beginning = arguments[++next];
            Picture(village, 250.0, beginning + "-village.png", &pool);
            Picture(Make("grown_town", 200, &pool), 300.0, beginning + "-town.png", &pool);
        } else {
            std::cerr << "Unknown argument: " << arguments[next] << "\n";
            return 2;
        }
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    return FacadeTools::RunTool(kProgram, argc, argv, Run, "[stats] [pictures <beginning>]");
}
