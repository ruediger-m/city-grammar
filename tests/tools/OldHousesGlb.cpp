// Writes the buildings of villages and old town centres of
// tests/unit/Facades/PreIndustrialBuildings.hpp into one GLB file, as the Rule File of the
// Pre-industrial Era that ships says they look, with the heights and slopes of its `placement`: the
// village houses in a row, the town houses in a row behind it, then the barns, stables and sheds,
// and last the old town hall and the two churches. Not a test: run it by hand, with the file to
// write as its first argument.
//
//     out/build/linux/tests/city-grammar-old-houses-glb old-houses.glb
//
// With `pictures` and a beginning of a path after the file, it also draws each row from the street,
// looking north, and from the courtyard, looking south, with metres to the right and up, into PNG
// files: <beginning>-village-street.png, <beginning>-village-courtyard.png, and the same with
// `town`, `outbuildings` and `public` in place of `village`.
//
//     out/build/linux/tests/city-grammar-old-houses-glb old-houses.glb pictures /tmp/old-houses

#include "Export/Glb.hpp"
#include "Facades/Facade.hpp"
#include "Rules/RuleFile.hpp"
#include "tools/FacadeTools.hpp"
#include "unit/Facades/PreIndustrialBuildings.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::GlbScene;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::RuleFile;
using FacadeTools::View;
using PreIndustrialBuildings::Group;
using PreIndustrialBuildings::Shown;

// How far apart the rows stand in the GLB file, north to south, in metres.
constexpr double kRowsApartM = 50.0;
// The pixels along the longer side of each picture.
constexpr std::int32_t kPicturePx = 3600;

// The rows, in the order of Group, with the names of their pictures.
constexpr std::array<std::pair<Group, const char*>, 4> kRows = {
    {{Group::VillageHouses, "village"},
     {Group::TownHouses, "town"},
     {Group::Outbuildings, "outbuildings"},
     {Group::Public, "public"}}};

// A building made whole, in the level `full`, and how far its mesh reaches east, in metres.
struct Made {
    const Shown* mShown = nullptr;
    FacadeMesh mMesh;
    double mWestM = 0.0;
    double mEastM = 0.0;
};

RuleFile Shipped() {
    CityGrammar::Result<RuleFile> file = PreIndustrialBuildings::ReadShipped();
    if (!file) {
        throw std::runtime_error("rules/pre_industrial.toml: " + file.error().mMessage);
    }
    return std::move(file).value();
}

std::vector<Made> MakeAll(const RuleFile& file, const std::vector<Shown>& shown) {
    std::vector<Made> made;
    for (const Shown& one : shown) {
        CityGrammar::Result<FacadeMesh> mesh =
            PreIndustrialBuildings::MeshOf(file, one, LevelOfDetail::Full);
        if (!mesh) {
            throw std::runtime_error(one.mName + ": " + mesh.error().mMessage);
        }
        double westM = 1e30;
        double eastM = -1e30;
        for (const auto& point : mesh->mPoints) {
            westM = std::min(westM, static_cast<double>(point.mPosition[0]));
            eastM = std::max(eastM, static_cast<double>(point.mPosition[0]));
        }
        made.push_back(
            {.mShown = &one, .mMesh = std::move(mesh).value(), .mWestM = westM, .mEastM = eastM});
    }
    return made;
}

GlbScene SceneOf(const std::vector<Made>& made) {
    GlbScene scene;
    scene.mMaterials = FacadeTools::ColourMaterials();
    scene.mObjects.push_back({.mName = "old houses"});
    scene.mExtras = {{.mName = "generator", .mValue = std::string("city-grammar-old-houses-glb")}};
    for (std::size_t row = 0; row < kRows.size(); ++row) {
        double eastM = 0.0;
        for (const Made& one : made) {
            if (one.mShown->mGroup != kRows.at(row).first) {
                continue;
            }
            scene.mObjects.push_back(
                {.mName = one.mShown->mName,
                 .mMesh = scene.mMeshes.size(),
                 .mParent = std::size_t{0},
                 .mPositionM = {eastM - one.mWestM, 0.0, -static_cast<double>(row) * kRowsApartM}});
            scene.mMeshes.push_back(FacadeTools::GlbMeshOf(one.mShown->mName, one.mMesh));
            eastM += (one.mEastM - one.mWestM) + one.mShown->mGapAfterM;
        }
    }
    return scene;
}

// The buildings of `group` side by side, as `view` sees them, from the street or the courtyard,
// drawn as FacadeTools::DrawSeen draws.
CityGrammar::PlanImage PictureOf(const std::vector<Made>& made, Group group, View view) {
    std::vector<FacadeTools::Seen> seen;
    double rightM = 0.0;
    double highestM = 0.0;
    // From the courtyard, the row is seen from behind: its last building on the left.
    std::vector<const Made*> row;
    for (const Made& one : made) {
        if (one.mShown->mGroup == group) {
            row.push_back(&one);
        }
    }
    if (view == View::Back) {
        std::ranges::reverse(row);
    }
    for (std::size_t i = 0; i < row.size(); ++i) {
        const Made& one = *row[i];
        const double offsetM = view == View::Back ? rightM + one.mEastM : rightM - one.mWestM;
        highestM = FacadeTools::SeeMesh(view, offsetM, one.mMesh, seen, highestM);
        // From the courtyard, the gap after a building is the one before it in the row.
        const double gapM = view == View::Back
                                ? (i + 1 < row.size() ? row[i + 1]->mShown->mGapAfterM : 0.0)
                                : one.mShown->mGapAfterM;
        rightM += (one.mEastM - one.mWestM) + gapM;
    }
    return FacadeTools::DrawSeen(seen, -2.0, -1.0, rightM + 2.0, highestM + 2.0, kPicturePx);
}

int Run(const std::vector<std::string>& arguments) {
    const RuleFile file = Shipped();
    const std::vector<Shown> shown = PreIndustrialBuildings::All(file);
    const std::vector<Made> made = MakeAll(file, shown);
    const GlbScene scene = SceneOf(made);
    const std::size_t triangles = FacadeTools::WriteGlb(scene, arguments[1]);
    std::cout << "Wrote " << scene.mMeshes.size() << " buildings, " << triangles
              << " triangles, to " << arguments[1] << "\n";
    for (std::size_t i = 2; i < arguments.size(); ++i) {
        if (arguments[i] == "pictures" && i + 1 < arguments.size()) {
            const std::string& beginning = arguments[++i];
            for (const auto& [group, name] : kRows) {
                FacadeTools::WritePng(PictureOf(made, group, View::Front),
                                      beginning + "-" + name + "-street.png");
                FacadeTools::WritePng(PictureOf(made, group, View::Back),
                                      beginning + "-" + name + "-courtyard.png");
            }
        } else {
            std::cerr << "Unknown argument: " << arguments[i] << "\n";
            return 2;
        }
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    return FacadeTools::RunTool("city-grammar-old-houses-glb", argc, argv, Run,
                                "[pictures <beginning>]");
}
