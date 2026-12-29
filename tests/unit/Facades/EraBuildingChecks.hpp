#pragma once

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Church.hpp"
#include "Facades/Facade.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Buildings/MeshChecks.hpp"
#include "unit/Facades/ChurchChecks.hpp"
#include "unit/Facades/EraBuildings.hpp"
#include "unit/Facades/FacadeChecks.hpp"
#include "unit/Facades/LookChecks.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <set>
#include <string_view>
#include <vector>

// What the tests of the look of the buildings of each Era share: making meshes, finding windows and
// doors in them, and checking shares. Most of it is LookChecks, here for EraBuildings::Shown.
namespace EraBuildingChecks {

using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::ChurchBody;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::RuleFile;
using EraBuildings::Shown;
using LookChecks::Colour;
using LookChecks::DoorWidthsM;
using LookChecks::ExpectColours;
using LookChecks::ExpectShare;
using LookChecks::HasColour;
using LookChecks::kLevels;
using LookChecks::NameOf;
using LookChecks::Seen;
using LookChecks::SouthFacesOf;

/// The mesh of `shown` in `detail`, or none after a failure that the test reports.
inline std::optional<FacadeMesh> Made(const RuleFile& file, const Shown& shown,
                                      LevelOfDetail detail) {
    return LookChecks::MeshOrFailure(EraBuildings::MeshOf(file, shown, detail), shown.mName);
}

/// The number fact `name` of `shown`.
inline double Fact(const Shown& shown, std::string_view name) {
    return LookChecks::Fact(shown.mFacts, name);
}

/// The number of windows in each storey of the wall that looks south, from the ground floor up, as
/// the panes of the level `simpler` show them: one pane for each window there.
inline std::vector<int> WindowsPerStorey(const FacadeMesh& simpler, const Shown& shown) {
    return LookChecks::WindowsPerStorey(simpler, shown.mFacts, shown.mBuilding.mEavesM);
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

/// The building of `all` called `name`, or null.
inline const Shown* Find(const std::vector<Shown>& all, std::string_view name) {
    const auto found = std::ranges::find(all, name, &Shown::mName);
    return found != all.end() ? &*found : nullptr;
}

} // namespace EraBuildingChecks
