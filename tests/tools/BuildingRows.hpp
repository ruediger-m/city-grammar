#pragma once

#include "Export/Glb.hpp"
#include "Facades/Facade.hpp"
#include "tools/FacadeTools.hpp"

#include <CityGrammar/Plan.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// What the GLB tools of the buildings of a Rule File that ships share: buildings made whole stand
// side by side in rows, which go into one GLB file and are drawn from the street and from the
// courtyard. The tools beside the tests use it, never the library.
namespace BuildingRows {

using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::GlbScene;
using FacadeTools::View;

/// How far the rows stand apart in the GLB file, north to south, in metres.
inline constexpr double kRowsApartM = 50.0;
/// The pixels along the longer side of each picture.
inline constexpr std::int32_t kPicturePx = 3600;

/// A building made whole, in a row.
struct Made {
    std::string mName;
    /// Its row, counted from 0, the northernmost last.
    std::size_t mRow = 0;
    /// How far the next building of its row stands from it, in metres: 0 for a neighbour it shares
    /// a wall with.
    double mGapAfterM = 0.0;
    FacadeMesh mMesh;
    /// How far its mesh reaches west and east, in metres.
    double mWestM = 0.0;
    double mEastM = 0.0;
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

/// The scene of `made`, in the GLB file of the tool called `generator`: an object called `name`
/// with every building in it, side by side in its row, each row kRowsApartM north of the one
/// before.
inline GlbScene SceneOf(const std::vector<Made>& made, const std::string& name,
                        const std::string& generator) {
    GlbScene scene;
    scene.mMaterials = FacadeTools::ColourMaterials();
    scene.mObjects.push_back({.mName = name});
    scene.mExtras = {{.mName = "generator", .mValue = generator}};
    std::size_t rows = 0;
    for (const Made& one : made) {
        rows = std::max(rows, one.mRow + 1);
    }
    for (std::size_t row = 0; row < rows; ++row) {
        double eastM = 0.0;
        for (const Made& one : made) {
            if (one.mRow != row) {
                continue;
            }
            scene.mObjects.push_back(
                {.mName = one.mName,
                 .mMesh = scene.mMeshes.size(),
                 .mParent = std::size_t{0},
                 .mPositionM = {eastM - one.mWestM, 0.0, -static_cast<double>(row) * kRowsApartM}});
            scene.mMeshes.push_back(FacadeTools::GlbMeshOf(one.mName, one.mMesh));
            eastM += (one.mEastM - one.mWestM) + one.mGapAfterM;
        }
    }
    return scene;
}

/// The buildings of the row `row` side by side, as `view` sees them, from the street or the
/// courtyard, drawn as FacadeTools::DrawSeen draws.
inline CityGrammar::PlanImage PictureOf(const std::vector<Made>& made, std::size_t row, View view) {
    std::vector<FacadeTools::Seen> seen;
    double rightM = 0.0;
    double highestM = 0.0;
    // From the courtyard, the row is seen from behind: its last building on the left.
    std::vector<const Made*> inRow;
    for (const Made& one : made) {
        if (one.mRow == row) {
            inRow.push_back(&one);
        }
    }
    if (view == View::Back) {
        std::ranges::reverse(inRow);
    }
    for (std::size_t i = 0; i < inRow.size(); ++i) {
        const Made& one = *inRow[i];
        const double offsetM = view == View::Back ? rightM + one.mEastM : rightM - one.mWestM;
        highestM = FacadeTools::SeeMesh(view, offsetM, one.mMesh, seen, highestM);
        // From the courtyard, the gap after a building is the one before it in the row.
        const double gapM = view == View::Back
                                ? (i + 1 < inRow.size() ? inRow[i + 1]->mGapAfterM : 0.0)
                                : one.mGapAfterM;
        rightM += (one.mEastM - one.mWestM) + gapM;
    }
    return FacadeTools::DrawSeen(seen, -2.0, -1.0, rightM + 2.0, highestM + 2.0, kPicturePx);
}

/// Writes every row of `made` as PNG files from the street and from the courtyard:
/// <beginning>-<name>-street.png and <beginning>-<name>-courtyard.png, where `names` holds the name
/// of each row in its order.
inline void WritePictures(const std::vector<Made>& made, const std::vector<std::string>& names,
                          const std::string& beginning) {
    for (std::size_t row = 0; row < names.size(); ++row) {
        FacadeTools::WritePng(PictureOf(made, row, View::Front),
                              beginning + "-" + names[row] + "-street.png");
        FacadeTools::WritePng(PictureOf(made, row, View::Back),
                              beginning + "-" + names[row] + "-courtyard.png");
    }
}

} // namespace BuildingRows
