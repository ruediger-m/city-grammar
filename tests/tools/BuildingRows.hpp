#pragma once

#include "Export/Glb.hpp"
#include "Facades/Facade.hpp"
#include "Rules/RuleFile.hpp"
#include "tools/FacadeTools.hpp"
#include "unit/Facades/EraBuildings.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// What the GLB tools of the buildings of an Era share, as tests/unit/Facades/EraBuildings.hpp makes
// them: each row of buildings side by side, the rows one behind the other, written into one GLB
// file and drawn from the street, looking north, and from the courtyard, looking south. A building
// behind another, such as a side wing, stands where its EraBuildings::Behind says.
namespace BuildingRows {

using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::GlbScene;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::RuleFile;
using EraBuildings::Shown;
using FacadeTools::View;

/// What a tool writes.
struct Settings {
    /// The name of the program, which the GLB file names as its generator.
    std::string_view mProgram;
    /// The name of the object that holds all buildings.
    std::string_view mObject;
    /// The rows, from south to north, by the groups of their buildings, which name their pictures.
    std::vector<std::string_view> mRows;
    /// How far apart the rows stand, north to south, in metres.
    double mRowsApartM = 50.0;
    /// The pixels along the longer side of each picture.
    std::int32_t mPicturePx = 3600;
};

/// A building made whole, in the level `full`, and where it stands in its row.
struct MadeBuilding {
    const Shown* mShown = nullptr;
    FacadeMesh mMesh;
    /// How far its mesh reaches west and east of its zero point, in metres.
    double mWestM = 0.0;
    double mEastM = 0.0;
    /// Where its zero point stands, east of the start of its row and north of the row's line, in
    /// metres.
    double mAtEastM = 0.0;
    double mAtNorthM = 0.0;
};

/// A row of buildings in their order, how far it reaches east with the gap after its last
/// building, and that gap, in metres.
struct Row {
    std::vector<const MadeBuilding*> mBuildings;
    double mEastM = 0.0;
    double mLastGapM = 0.0;
};

/// The buildings of `shown` made whole by the rules of `file`. Throws on a mistake.
inline std::vector<MadeBuilding> MakeAll(const RuleFile& file, const std::vector<Shown>& shown) {
    std::vector<MadeBuilding> made;
    for (const Shown& one : shown) {
        CityGrammar::Result<FacadeMesh> mesh = EraBuildings::MeshOf(file, one, LevelOfDetail::Full);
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

/// The buildings of `made` in the group `group`, placed side by side: each that takes room in the
/// row after the one before it and its gap, and each behind another where it says.
inline Row PlaceRow(std::vector<MadeBuilding>& made, std::string_view group) {
    Row row;
    double zeroM = 0.0;
    for (MadeBuilding& one : made) {
        if (one.mShown->mGroup != group) {
            continue;
        }
        if (const auto& behind = one.mShown->mBehind) {
            one.mAtEastM = zeroM + behind->mEastM;
            one.mAtNorthM = behind->mNorthM;
        } else {
            zeroM = row.mEastM - one.mWestM;
            one.mAtEastM = zeroM;
            row.mEastM += (one.mEastM - one.mWestM) + one.mShown->mGapAfterM;
            row.mLastGapM = one.mShown->mGapAfterM;
        }
        row.mBuildings.push_back(&one);
    }
    return row;
}

/// The rows of `settings`, with the buildings of `made` placed in them.
inline std::vector<Row> PlaceRows(std::vector<MadeBuilding>& made, const Settings& settings) {
    std::vector<Row> rows;
    for (const std::string_view group : settings.mRows) {
        rows.push_back(PlaceRow(made, group));
    }
    return rows;
}

/// The buildings of `rows` as a GLB scene, one object for each, in one object of all.
inline GlbScene SceneOf(const std::vector<Row>& rows, const Settings& settings) {
    GlbScene scene;
    scene.mMaterials = FacadeTools::ColourMaterials();
    scene.mObjects.push_back({.mName = std::string(settings.mObject)});
    scene.mExtras = {{.mName = "generator", .mValue = std::string(settings.mProgram)}};
    for (std::size_t r = 0; r < rows.size(); ++r) {
        const double rowNorthM = static_cast<double>(r) * settings.mRowsApartM;
        for (const MadeBuilding* one : rows[r].mBuildings) {
            scene.mObjects.push_back(
                {.mName = one->mShown->mName,
                 .mMesh = scene.mMeshes.size(),
                 .mParent = std::size_t{0},
                 .mPositionM = {one->mAtEastM, 0.0, -(rowNorthM + one->mAtNorthM)}});
            scene.mMeshes.push_back(FacadeTools::GlbMeshOf(one->mShown->mName, one->mMesh));
        }
    }
    return scene;
}

/// The buildings of `row` as `view` sees them, from the street or the courtyard, drawn as
/// FacadeTools::DrawSeen draws, with `longestPx` pixels along its longer side. From the courtyard,
/// the row is seen from behind, its last building on the left, and without the gap after it.
inline CityGrammar::PlanImage PictureOf(const Row& row, View view, std::int32_t longestPx) {
    std::vector<FacadeTools::Seen> seen;
    double highestM = 0.0;
    const double widthM = view == View::Back ? row.mEastM - row.mLastGapM : row.mEastM;
    for (const MadeBuilding* one : row.mBuildings) {
        const double offsetM = view == View::Back ? widthM - one->mAtEastM : one->mAtEastM;
        highestM = FacadeTools::SeeMesh(view, offsetM, one->mMesh, seen, highestM, -one->mAtNorthM);
    }
    return FacadeTools::DrawSeen(seen, -2.0, -1.0, widthM + 2.0, highestM + 2.0, longestPx);
}

/// What a tool does with its `arguments`: writes the buildings of `shown`, made by the rules of
/// `file`, into the GLB file of its first argument, and with `pictures` and a beginning of a path
/// after it, draws each row from the street and from the courtyard into PNG files:
/// <beginning>-<row>-street.png and <beginning>-<row>-courtyard.png. Returns its exit code. Throws
/// on a mistake.
inline int Run(const std::vector<std::string>& arguments, const RuleFile& file,
               const std::vector<Shown>& shown, const Settings& settings) {
    std::vector<MadeBuilding> made = MakeAll(file, shown);
    const std::vector<Row> rows = PlaceRows(made, settings);
    const GlbScene scene = SceneOf(rows, settings);
    const std::size_t triangles = FacadeTools::WriteGlb(scene, arguments[1]);
    std::cout << "Wrote " << scene.mMeshes.size() << " buildings, " << triangles
              << " triangles, to " << arguments[1] << "\n";
    for (std::size_t i = 2; i < arguments.size(); ++i) {
        if (arguments[i] == "pictures" && i + 1 < arguments.size()) {
            const std::string& beginning = arguments[++i];
            for (std::size_t r = 0; r < rows.size(); ++r) {
                const std::string name = beginning + "-" + std::string(settings.mRows[r]);
                FacadeTools::WritePng(PictureOf(rows[r], View::Front, settings.mPicturePx),
                                      name + "-street.png");
                FacadeTools::WritePng(PictureOf(rows[r], View::Back, settings.mPicturePx),
                                      name + "-courtyard.png");
            }
        } else {
            std::cerr << "Unknown argument: " << arguments[i] << "\n";
            return 2;
        }
    }
    return 0;
}

} // namespace BuildingRows
