#pragma once

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Church.hpp"
#include "Facades/Facade.hpp"
#include "Rules/Colours.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Buildings/MeshChecks.hpp"
#include "unit/Facades/ChurchChecks.hpp"
#include "unit/Facades/EraBuildings.hpp"
#include "unit/Facades/FacadeChecks.hpp"

#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// What the tests of the look of the buildings of each Era share: making meshes, finding windows and
// doors in them, and checking shares.
namespace EraBuildingChecks {

using CityGrammar::Result;
using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::ChurchBody;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::RuleFile;
using EraBuildings::Shown;

/// Every level of detail, in which each building of a tool is made.
inline constexpr std::array kLevels{LevelOfDetail::Full, LevelOfDetail::Simpler,
                                    LevelOfDetail::WallsAndRoofs};

/// The index in Colours() of the colour `name`, or 0 when there is none.
inline std::size_t Colour(std::string_view name) {
    return CityGrammar::Detail::FindColour(name).value_or(0);
}

/// The name of the colour at `colour` in Colours().
inline std::string_view NameOf(std::size_t colour) {
    return CityGrammar::Detail::Colours()[colour].mName;
}

/// The mesh of `shown` in `detail`, or none after a failure that the test reports.
inline std::optional<FacadeMesh> Made(const RuleFile& file, const Shown& shown,
                                      LevelOfDetail detail) {
    Result<FacadeMesh> mesh = EraBuildings::MeshOf(file, shown, detail);
    if (!mesh.has_value()) {
        ADD_FAILURE() << shown.mName << ": " << mesh.error().mMessage;
        return std::nullopt;
    }
    return std::move(mesh).value();
}

/// A flat face of a mesh seen from the front: from its left to its right and its bottom to its top,
/// in metres, x and y of its positions.
struct Seen {
    double mLeftM = 0.0;
    double mRightM = 0.0;
    double mBottomM = 0.0;
    double mTopM = 0.0;
};

/// The faces of `colour` in `mesh` that look south, each the triangles that share points, as every
/// flat face has points of its own.
inline std::vector<Seen> SouthFacesOf(const FacadeMesh& mesh, std::size_t colour) {
    std::vector<Seen> faces;
    for (const FacadePart& part : mesh.mParts) {
        if (part.mColour != colour) {
            continue;
        }
        std::map<std::uint32_t, std::size_t> faceOfPoint;
        for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
             ++t) {
            const auto& triangle = mesh.mTriangles[t];
            if (mesh.mPoints[triangle[0]].mNormal[2] < 0.99F) {
                continue;
            }
            std::optional<std::size_t> face;
            for (const std::uint32_t index : triangle) {
                if (const auto found = faceOfPoint.find(index); found != faceOfPoint.end()) {
                    face = found->second;
                }
            }
            if (!face.has_value()) {
                face = faces.size();
                faces.push_back({1e9, -1e9, 1e9, -1e9});
            }
            for (const std::uint32_t index : triangle) {
                faceOfPoint[index] = *face;
                const auto& position = mesh.mPoints[index].mPosition;
                Seen& seen = faces[*face];
                seen.mLeftM = std::min(seen.mLeftM, static_cast<double>(position[0]));
                seen.mRightM = std::max(seen.mRightM, static_cast<double>(position[0]));
                seen.mBottomM = std::min(seen.mBottomM, static_cast<double>(position[1]));
                seen.mTopM = std::max(seen.mTopM, static_cast<double>(position[1]));
            }
        }
    }
    return faces;
}

/// The number fact `name` of `shown`.
inline double Fact(const Shown& shown, std::string_view name) {
    return std::get<double>(shown.mFacts.Get(name));
}

/// The number of windows in each storey of the wall that looks south, from the ground floor up, as
/// the panes of the level `simpler` show them: one pane for each window there.
inline std::vector<int> WindowsPerStorey(const FacadeMesh& simpler, const Shown& shown) {
    const auto storeys = static_cast<std::size_t>(Fact(shown, "building.storeys"));
    const double groundTopM =
        Fact(shown, "building.base_height") + Fact(shown, "building.ground_floor_height");
    const double storeyM = Fact(shown, "building.storey_height");
    std::vector<int> counts(storeys, 0);
    for (const Seen& pane : SouthFacesOf(simpler, Colour("glass"))) {
        const double middleM = (pane.mBottomM + pane.mTopM) / 2.0;
        if (middleM > shown.mBuilding.mEavesM) {
            continue;
        }
        const std::size_t storey =
            middleM < groundTopM
                ? 0
                : 1 + static_cast<std::size_t>(std::floor((middleM - groundTopM) / storeyM));
        ++counts.at(std::min(storey, storeys - 1));
    }
    return counts;
}

/// The rows of windows of the wall that looks south, below the eaves, as the level `simpler`
/// shows them: the bottom of each pane, in centimetres. A pane taller than `tallestM`, such as the
/// window of a balcony's door, makes no row.
inline std::set<long> RowsOfWindows(const FacadeMesh& simpler, const Shown& shown,
                                    double tallestM = std::numeric_limits<double>::infinity()) {
    std::set<long> rows;
    for (const Seen& pane : SouthFacesOf(simpler, Colour("glass"))) {
        if (pane.mTopM < shown.mBuilding.mEavesM && pane.mTopM - pane.mBottomM <= tallestM) {
            rows.insert(std::lround(pane.mBottomM * 100.0));
        }
    }
    return rows;
}

/// Expects `mesh`, `shown` in `detail`, to have only good triangles, and in the level
/// `WallsAndRoofs` to be closed: for a church, each body that MakeChurchBodies calls closed, of
/// which it has some; for any other building `walls`, its walls and roof without what stands
/// apart from them, closed but at the bottom of the walls.
inline void ExpectClosed(const RuleFile& file, const Shown& shown, LevelOfDetail detail,
                         const FacadeMesh& mesh, const FacadeMesh& walls) {
    EXPECT_EQ(FacadeChecks::FaultOf(mesh), "")
        << shown.mName << ", level " << static_cast<int>(detail);
    if (detail != LevelOfDetail::WallsAndRoofs) {
        return;
    }
    if (shown.mChurch.has_value()) {
        int closedBodies = 0;
        for (const ChurchBody& body :
             CityGrammar::Detail::MakeChurchBodies(EraBuildings::ChurchOf(file, shown), detail)) {
            if (body.mClosed) {
                EXPECT_EQ(ChurchChecks::ClosedFaultOf(body), "") << shown.mName;
                ++closedBodies;
            }
        }
        EXPECT_GT(closedBodies, 0) << shown.mName;
        return;
    }
    BuildingMesh asBuilding;
    asBuilding.mPoints = walls.mPoints;
    asBuilding.mTriangles = walls.mTriangles;
    EXPECT_EQ(MeshChecks::FaultOf(asBuilding, shown.mBuilding), "") << shown.mName;
}

/// The doors and gateways of the wall that looks south: the width of each, in metres, as the
/// level `simpler` shows them.
inline std::vector<double> DoorWidthsM(const FacadeMesh& simpler) {
    std::vector<double> widthsM;
    for (const Seen& door : SouthFacesOf(simpler, Colour("door"))) {
        widthsM.push_back(std::round((door.mRightM - door.mLeftM) * 100.0) / 100.0);
    }
    return widthsM;
}

/// The building of `all` called `name`, or null.
inline const Shown* Find(const std::vector<Shown>& all, std::string_view name) {
    const auto found = std::ranges::find(all, name, &Shown::mName);
    return found != all.end() ? &*found : nullptr;
}

/// Expects `count` of `total` to be `percent` to 4 percentage points.
inline void ExpectShare(std::size_t count, std::size_t total, double percent,
                        const std::string& what) {
    const double share = 100.0 * static_cast<double>(count) / static_cast<double>(total);
    EXPECT_NEAR(share, percent, 4.0) << what << ": " << count << " of " << total;
}

/// The shares of the colours of `counts`, of `total`, by the table of the ticket: `table` holds
/// each colour's weight, and no other colour may turn up.
inline void ExpectColours(const std::map<std::size_t, std::size_t>& counts, std::size_t total,
                          const std::map<std::string, double>& table, const std::string& what) {
    double weights = 0.0;
    for (const auto& [name, weight] : table) {
        weights += weight;
    }
    for (const auto& [name, weight] : table) {
        const auto found = counts.find(Colour(name));
        ExpectShare(found == counts.end() ? 0 : found->second, total, 100.0 * weight / weights,
                    std::format("{}, {}", what, name));
    }
    for (const auto& [colour, count] : counts) {
        EXPECT_TRUE(table.contains(std::string(NameOf(colour))))
            << what << ": " << NameOf(colour) << " " << count << " times";
    }
}

} // namespace EraBuildingChecks
