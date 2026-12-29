#pragma once

#include "Export/Glb.hpp"
#include "Facades/Facade.hpp"
#include "tools/FacadeTools.hpp"
#include "unit/Facades/ShippedBuildings.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// What the GLB tools of the buildings of a Rule File that ships share: buildings made whole stand
// side by side in rows, which go into one GLB file and are drawn from the street and from the
// courtyard. A building behind another, such as a side wing, stands where its
// ShippedBuildings::Behind says. The tools beside the tests use it, never the library. A failure
// throws, and FacadeTools::RunTool ends the program with it.
namespace BuildingRows {

using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::GlbScene;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::RuleFile;
using FacadeTools::View;

/// What a GLB tool of buildings in rows calls itself, the object of its file, and its rows, in
/// their order.
struct Tool {
    std::string mProgram;
    std::string mObject;
    std::vector<std::string> mRowNames;
    /// How far the rows stand apart in the GLB file, north to south, in metres.
    double mRowsApartM = 50.0;
    /// The pixels along the longer side of each picture.
    std::int32_t mPicturePx = 3600;
};

/// A building made whole, in a row.
struct Made {
    std::string mName;
    /// Its row, counted from 0, the northernmost last.
    std::size_t mRow = 0;
    /// How far the next building of its row stands from it, in metres: 0 for a neighbour it shares
    /// a wall with.
    double mGapAfterM = 0.0;
    /// For a building behind another, where it stands; none for one that takes room in its row.
    std::optional<ShippedBuildings::Behind> mBehind = std::nullopt;
    FacadeMesh mMesh;
    /// How far its mesh reaches west and east of its zero point, in metres.
    double mWestM = 0.0;
    double mEastM = 0.0;
};

/// A building in its row, and where its zero point stands: east of the start of the row and north
/// of the row's line, in metres.
struct Placed {
    const Made* mMade = nullptr;
    double mEastM = 0.0;
    double mNorthM = 0.0;
};

/// The buildings of a row in their order, and how far it reaches from the first to the last, in
/// metres, with and without the gap after the last.
struct Row {
    std::vector<Placed> mBuildings;
    double mWidthM = 0.0;
    double mWidthWithoutGapM = 0.0;
};

/// `mesh` of the building called `name` in the row `row`, with `gapAfterM` to the next.
inline Made MadeOf(std::string name, std::size_t row, double gapAfterM, FacadeMesh mesh) {
    double westM = 1e30;
    double eastM = -1e30;
    for (const auto& point : mesh.mPoints) {
        westM = std::min(westM, static_cast<double>(point.mPosition[0]));
        eastM = std::max(eastM, static_cast<double>(point.mPosition[0]));
    }
    return {.mName = std::move(name),
            .mRow = row,
            .mGapAfterM = gapAfterM,
            .mMesh = std::move(mesh),
            .mWestM = westM,
            .mEastM = eastM};
}

/// The buildings of `made` in the row `row`, side by side: each that takes room in the row after
/// the one before it and its gap, and each behind another where it says.
inline Row RowOf(const std::vector<Made>& made, std::size_t row) {
    Row placed;
    double zeroM = 0.0;
    for (const Made& one : made) {
        if (one.mRow != row) {
            continue;
        }
        if (one.mBehind.has_value()) {
            placed.mBuildings.push_back({.mMade = &one,
                                         .mEastM = zeroM + one.mBehind->mEastM,
                                         .mNorthM = one.mBehind->mNorthM});
            continue;
        }
        zeroM = placed.mWidthM - one.mWestM;
        placed.mBuildings.push_back({.mMade = &one, .mEastM = zeroM, .mNorthM = 0.0});
        placed.mWidthWithoutGapM = placed.mWidthM + (one.mEastM - one.mWestM);
        placed.mWidthM += (one.mEastM - one.mWestM) + one.mGapAfterM;
    }
    return placed;
}

/// The scene of `rows`, in the GLB file of `tool`: its object with every building in it, each row
/// north of the one before.
inline GlbScene SceneOf(const std::vector<Row>& rows, const Tool& tool) {
    GlbScene scene;
    scene.mMaterials = FacadeTools::ColourMaterials();
    scene.mObjects.push_back({.mName = tool.mObject});
    scene.mExtras = {{.mName = "generator", .mValue = tool.mProgram}};
    for (std::size_t row = 0; row < rows.size(); ++row) {
        const double rowNorthM = static_cast<double>(row) * tool.mRowsApartM;
        for (const Placed& one : rows[row].mBuildings) {
            scene.mObjects.push_back({.mName = one.mMade->mName,
                                      .mMesh = scene.mMeshes.size(),
                                      .mParent = std::size_t{0},
                                      .mPositionM = {one.mEastM, 0.0, -(rowNorthM + one.mNorthM)}});
            scene.mMeshes.push_back(FacadeTools::GlbMeshOf(one.mMade->mName, one.mMade->mMesh));
        }
    }
    return scene;
}

/// The buildings of `row` as `view` sees them, from the street or the courtyard, drawn as
/// FacadeTools::DrawSeen draws, with `longestPx` pixels along its longer side. From the courtyard,
/// the row is seen from behind: its last building on the left, without the gap after it.
inline CityGrammar::PlanImage PictureOf(const Row& row, View view, std::int32_t longestPx) {
    std::vector<FacadeTools::Seen> seen;
    double highestM = 0.0;
    const double widthM = view == View::Back ? row.mWidthWithoutGapM : row.mWidthM;
    for (const Placed& one : row.mBuildings) {
        const double offsetM = view == View::Back ? widthM - one.mEastM : one.mEastM;
        highestM =
            FacadeTools::SeeMesh(view, offsetM, one.mMade->mMesh, seen, highestM, -one.mNorthM);
    }
    return FacadeTools::DrawSeen(seen, -2.0, -1.0, widthM + 2.0, highestM + 2.0, longestPx);
}

/// Writes each of `rows`, those of `tool`, as PNG files from the street and from the courtyard:
/// <beginning>-<name>-street.png and <beginning>-<name>-courtyard.png, with the name of the row.
inline void WritePictures(const std::vector<Row>& rows, const Tool& tool,
                          const std::string& beginning) {
    for (std::size_t row = 0; row < rows.size(); ++row) {
        const std::string name = beginning + "-" + tool.mRowNames[row];
        FacadeTools::WritePng(PictureOf(rows[row], View::Front, tool.mPicturePx),
                              name + "-street.png");
        FacadeTools::WritePng(PictureOf(rows[row], View::Back, tool.mPicturePx),
                              name + "-courtyard.png");
    }
}

/// `file`, the Rule File `path` that ships, read. Throws its mistake, with `path`.
inline RuleFile ShippedOrThrow(CityGrammar::Result<RuleFile> file, const std::string& path) {
    if (!file) {
        throw std::runtime_error(path + ": " + file.error().mMessage);
    }
    return std::move(file).value();
}

/// Each of `shown`, buildings to show with a name, a group and a gap after them, made whole in
/// LevelOfDetail::Full by `meshOf`, in the row of its group, and behind another where `shown` can
/// say so and does. Throws the mistake of the first that
/// can't be made, with its name.
template <typename Shown, typename MeshOf>
std::vector<Made> MakeAll(const std::vector<Shown>& shown, const MeshOf& meshOf) {
    std::vector<Made> made;
    for (const Shown& one : shown) {
        CityGrammar::Result<FacadeMesh> mesh = meshOf(one, LevelOfDetail::Full);
        if (!mesh) {
            throw std::runtime_error(one.mName + ": " + mesh.error().mMessage);
        }
        made.push_back(MadeOf(one.mName, static_cast<std::size_t>(one.mGroup), one.mGapAfterM,
                              std::move(mesh).value()));
        if constexpr (requires { one.mBehind; }) {
            made.back().mBehind = one.mBehind;
        }
    }
    return made;
}

/// Writes `made` as the GLB file `arguments[1]` of `tool`, and, with `pictures` and a beginning of
/// a path after it, the pictures of WritePictures. Returns the exit code: 2 for an unknown
/// argument.
inline int WriteAll(const std::vector<Made>& made, const Tool& tool,
                    const std::vector<std::string>& arguments) {
    std::vector<Row> rows;
    for (std::size_t row = 0; row < tool.mRowNames.size(); ++row) {
        rows.push_back(RowOf(made, row));
    }
    const GlbScene scene = SceneOf(rows, tool);
    const std::size_t triangles = FacadeTools::WriteGlb(scene, arguments[1]);
    std::cout << "Wrote " << scene.mMeshes.size() << " buildings, " << triangles
              << " triangles, to " << arguments[1] << "\n";
    for (std::size_t i = 2; i < arguments.size(); ++i) {
        if (arguments[i] == "pictures" && i + 1 < arguments.size()) {
            WritePictures(rows, tool, arguments[++i]);
        } else {
            std::cerr << "Unknown argument: " << arguments[i] << "\n";
            return 2;
        }
    }
    return 0;
}

} // namespace BuildingRows
