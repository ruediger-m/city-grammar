#include "Facades/Station.hpp"

#include "Basics/Hash.hpp"
#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"
#include "Geometry/Grid.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Colours.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Buildings/MeshChecks.hpp"
#include "unit/Facades/EraBuildings.hpp"
#include "unit/Facades/FacadeChecks.hpp"
#include "unit/Facades/GruenderzeitBuildings.hpp"
#include "unit/Facades/LookChecks.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::kStationBaseM;
using CityGrammar::Detail::kStationEavesOverhangM;
using CityGrammar::Detail::kStationGroundFloorM;
using CityGrammar::Detail::kStationPlinthM;
using CityGrammar::Detail::kStationSlope;
using CityGrammar::Detail::kStationStoreyM;
using CityGrammar::Detail::kStationWindowHeightM;
using CityGrammar::Detail::kStationWindowSillM;
using CityGrammar::Detail::kStationWindowWidthM;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::MakeStation;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::RoofKind;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::StationBuilding;
using CityGrammar::Detail::StationInput;
using LookChecks::Colour;
using LookChecks::kLevels;
using LookChecks::Seen;
using LookChecks::SouthFacesOf;

// The station of a Settlement, 45 x 14 m.
constexpr double kLongM = 45.0;
constexpr double kDeepM = 14.0;
// Its eaves and its ridge, by the table of the ticket: base, ground floor and upper storey, and
// half the depth at a slope of 0.8 above them.
constexpr double kEavesM = 9.6;
constexpr double kRidgeM = 15.2;
// How near a height must be to the one the ticket gives, in metres: meshes only have to match to
// about a millimetre (ADR 0001).
constexpr double kNearM = 0.001;

// The station turned by `turns`, a direction (cos, sin), about its south-west corner at
// (`eastM`, `northM`) from the zero point, the front first, at the south before it is turned.
StationInput Station(LevelOfDetail detail, double cos = 1.0, double sin = 0.0, double eastM = 0.0,
                     double northM = 0.0) {
    Ring outline;
    for (const auto& [east, north] : std::array<std::array<double, 2>, 4>{
             {{0.0, 0.0}, {kLongM, 0.0}, {kLongM, kDeepM}, {0.0, kDeepM}}}) {
        outline.push_back({.mEast = MetresToGu(eastM + (cos * east) - (sin * north)),
                           .mNorth = MetresToGu(northM + (sin * east) + (cos * north))});
    }
    return StationInput{.mOutline = outline, .mFront = 0, .mZero = GridPoint{}, .mDetail = detail};
}

// The mesh of `input`, its triangles checked.
FacadeMesh Checked(const StationInput& input) {
    FacadeMesh mesh = MakeStation(input);
    EXPECT_EQ(FacadeChecks::FaultOf(mesh), "") << "level " << static_cast<int>(input.mDetail);
    return mesh;
}

// The highest position of the part of `colour`, in metres above the ground, or none.
std::optional<double> TopOf(const FacadeMesh& mesh, std::size_t colour) {
    std::optional<double> top;
    for (const FacadePart& part : mesh.mParts) {
        if (part.mColour != colour) {
            continue;
        }
        for (std::size_t p = part.mFirstPoint; p < part.mFirstPoint + part.mPointCount; ++p) {
            top = std::max(top.value_or(-1e9), static_cast<double>(mesh.mPoints[p].mPosition[1]));
        }
    }
    return top;
}

// How many triangles of `colour` `mesh` has.
std::size_t TrianglesOfColour(const FacadeMesh& mesh, std::size_t colour) {
    std::size_t count = 0;
    for (const FacadePart& part : mesh.mParts) {
        count += part.mColour == colour ? part.mTriangleCount : 0;
    }
    return count;
}

// The windows and doors of one side of the station.
struct SideCounts {
    std::vector<int> mWindows;
    std::vector<double> mDoorsM;

    friend bool operator==(const SideCounts&, const SideCounts&) = default;
};

// What the side of `simpler` that looks in the direction (cos, sin) has: the panes below and above
// the top of the ground floor, one for each window in that level, and the width of each door.
SideCounts CountsOf(const FacadeMesh& simpler, double cos, double sin) {
    // Turned so that this side looks south: by the angle from that direction to the south.
    const FacadeMesh turned = FacadeChecks::Turned(simpler, -sin, -cos, 0.0, 0.0);
    SideCounts counts{.mWindows = {0, 0}, .mDoorsM = {}};
    for (const Seen& pane : SouthFacesOf(turned, Colour("glass"))) {
        const double middleM = (pane.mBottomM + pane.mTopM) / 2.0;
        ++counts.mWindows.at(middleM < kStationBaseM + kStationGroundFloorM ? 0 : 1);
    }
    counts.mDoorsM = LookChecks::DoorWidthsM(turned);
    return counts;
}

// The positions of the triangles of `mesh`, each a key to a micrometre, for telling whether one
// mesh holds the triangles of another.
std::multiset<std::array<std::int64_t, 9>> TrianglesOf(const FacadeMesh& mesh) {
    std::multiset<std::array<std::int64_t, 9>> triangles;
    for (const auto& triangle : mesh.mTriangles) {
        std::array<std::int64_t, 9> key{};
        for (std::size_t k = 0; k < 3; ++k) {
            for (std::size_t axis = 0; axis < 3; ++axis) {
                key.at((3 * k) + axis) = std::llround(
                    static_cast<double>(mesh.mPoints[triangle.at(k)].mPosition.at(axis)) * 1e6);
            }
        }
        triangles.insert(key);
    }
    return triangles;
}

// The mesh's positions to a millimetre, its triangles and its parts, as one number: the same on
// every system, where meshes have to match to about a millimetre (ADR 0001).
std::uint64_t HashOf(const FacadeMesh& mesh) {
    std::string text;
    for (const auto& point : mesh.mPoints) {
        for (const float value : point.mPosition) {
            text += std::format("{},", std::llround(static_cast<double>(value) * 1000.0));
        }
    }
    for (const auto& triangle : mesh.mTriangles) {
        text += std::format("{},{},{};", triangle[0], triangle[1], triangle[2]);
    }
    for (const FacadePart& part : mesh.mParts) {
        text += std::format("{},{},{},{},{};", part.mColour, part.mFirstPoint, part.mPointCount,
                            part.mFirstTriangle, part.mTriangleCount);
    }
    return CityGrammar::Detail::HashText(text);
}

TEST(Station, GivesEachSideItsWindowsAndTheFrontAndThePlatformsSideAWideDoor) {
    const FacadeMesh simpler = Checked(Station(LevelOfDetail::Simpler));
    // 45 m: 20.7 m on each side of the door hold six windows each, and the whole wall 15 above.
    // The short sides, 14 m, hold four in each storey. Each leaf of the door is 1.45 m wide in its
    // piece of 1.8 m, as on the town hall.
    const SideCounts door{.mWindows = {12, 15}, .mDoorsM = {1.45, 1.45}};
    const SideCounts plain{.mWindows = {4, 4}, .mDoorsM = {}};
    EXPECT_EQ(CountsOf(simpler, 0.0, -1.0), door) << "front, to the south";
    EXPECT_EQ(CountsOf(simpler, 1.0, 0.0), plain) << "short side, to the east";
    EXPECT_EQ(CountsOf(simpler, 0.0, 1.0), door) << "towards the platforms, to the north";
    EXPECT_EQ(CountsOf(simpler, -1.0, 0.0), plain) << "short side, to the west";
}

TEST(Station, GivesItsWindowsTheSizesOfASchool) {
    const FacadeMesh simpler = Checked(Station(LevelOfDetail::Simpler));
    std::set<long> bottoms;
    int panes = 0;
    for (const Seen& pane : SouthFacesOf(simpler, Colour("glass"))) {
        // One pane for each window away from the street; at the street, in its frame, smaller.
        EXPECT_LT(pane.mRightM - pane.mLeftM, kStationWindowWidthM + kNearM);
        EXPECT_LT(pane.mTopM - pane.mBottomM, kStationWindowHeightM + kNearM);
        bottoms.insert(std::lround(pane.mBottomM * 100.0));
        ++panes;
    }
    EXPECT_EQ(panes, 27);
    // Two rows: the sill above the floor of each storey, the pane inside its frame.
    ASSERT_EQ(bottoms.size(), 2U);
    EXPECT_NEAR(static_cast<double>(*bottoms.begin()) / 100.0, kStationBaseM + kStationWindowSillM,
                0.1);
    EXPECT_NEAR(static_cast<double>(*bottoms.rbegin()) / 100.0,
                kStationBaseM + kStationGroundFloorM + kStationWindowSillM, 0.1);
}

// The faces of `light_trim` of `mesh` that look south and reach along the whole wall: a band or a
// cornice, not the frame of a door.
std::vector<Seen> SouthTrimOf(const FacadeMesh& mesh) {
    std::vector<Seen> trim;
    for (const Seen& face : SouthFacesOf(mesh, Colour("light_trim"))) {
        if (face.mRightM - face.mLeftM > kDeepM) {
            trim.push_back(face);
        }
    }
    std::ranges::sort(trim, {}, &Seen::mBottomM);
    return trim;
}

TEST(Station, PutsTheBandAndTheCorniceOnlyOnTheFront) {
    const FacadeMesh full = Checked(Station(LevelOfDetail::Full));
    const std::vector<Seen> south = SouthTrimOf(full);
    ASSERT_EQ(south.size(), 2U);
    EXPECT_NEAR(south[0].mBottomM, 5.2, kNearM);
    EXPECT_NEAR(south[0].mTopM, 5.4, kNearM);
    EXPECT_NEAR(south[1].mBottomM, kEavesM - 0.5, kNearM);
    EXPECT_NEAR(south[1].mTopM, kEavesM, kNearM);
    // The short sides are too short to tell, so any trim there would count.
    for (const auto& [cos, sin] :
         std::array<std::array<double, 2>, 3>{{{1.0, 0.0}, {0.0, 1.0}, {-1.0, 0.0}}}) {
        const FacadeMesh turned = FacadeChecks::Turned(full, -sin, -cos, 0.0, 0.0);
        std::size_t wide = 0;
        for (const Seen& face : SouthFacesOf(turned, Colour("light_trim"))) {
            wide += face.mRightM - face.mLeftM > 2.0 ? 1U : 0U;
        }
        EXPECT_EQ(wide, 0U) << cos << ", " << sin;
    }
}

TEST(Station, TakesItsFrontFromItsInput) {
    StationInput input = Station(LevelOfDetail::Full);
    input.mFront = 2;
    const FacadeMesh full = Checked(input);
    EXPECT_TRUE(SouthTrimOf(full).empty());
    EXPECT_EQ(SouthTrimOf(FacadeChecks::Turned(full, -1.0, 0.0, 0.0, 0.0)).size(), 2U);
}

TEST(Station, PutsItsEavesAndItsRidgeAtTheHeightsOfTheTable) {
    EXPECT_NEAR(kStationBaseM + kStationGroundFloorM + kStationStoreyM, kEavesM, 1e-9);
    EXPECT_NEAR(StationBuilding(Station(LevelOfDetail::Full)).mEavesM, kEavesM, 1e-9);
    for (const LevelOfDetail detail : kLevels) {
        const FacadeMesh mesh = Checked(Station(detail));
        SCOPED_TRACE(static_cast<int>(detail));
        const std::optional<double> walls = TopOf(mesh, Colour("brick"));
        const std::optional<double> roof = TopOf(mesh, Colour("slate"));
        ASSERT_TRUE(walls.has_value() && roof.has_value());
        EXPECT_NEAR(*walls, kEavesM, kNearM);
        EXPECT_NEAR(*roof, kRidgeM, kNearM);
    }
}

TEST(Station, HasItsWallsAndRoofClosedButAtTheBottomInEveryLevel) {
    const StationInput input = Station(LevelOfDetail::WallsAndRoofs);
    const FacadeMesh walls = Checked(input);
    BuildingMesh asBuilding;
    asBuilding.mPoints = walls.mPoints;
    asBuilding.mTriangles = walls.mTriangles;
    EXPECT_EQ(MeshChecks::FaultOf(asBuilding, StationBuilding(input)), "");
    // Only the walls and the roof.
    std::set<std::size_t> colours;
    for (const FacadePart& part : walls.mParts) {
        colours.insert(part.mColour);
    }
    EXPECT_EQ(colours, (std::set<std::size_t>{Colour("brick"), Colour("slate")}));

    // Every other level holds them as they are, and adds to them.
    const auto closed = TrianglesOf(walls);
    for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
        const auto all = TrianglesOf(Checked(Station(detail)));
        EXPECT_TRUE(std::ranges::includes(all, closed)) << static_cast<int>(detail);
        EXPECT_GT(all.size(), closed.size());
    }
}

TEST(Station, GivesSimplerFewerPiecesAndARoofWithoutThickness) {
    const FacadeMesh full = Checked(Station(LevelOfDetail::Full));
    const FacadeMesh simpler = Checked(Station(LevelOfDetail::Simpler));
    // The eaves of Full have a rim in `roof_edge`; those of Simpler only an underside.
    EXPECT_LT(TrianglesOfColour(simpler, Colour("roof_edge")),
              TrianglesOfColour(full, Colour("roof_edge")));
    EXPECT_TRUE(LookChecks::HasColour(simpler, "plinth"));
    EXPECT_LT(simpler.mTriangles.size(), full.mTriangles.size());
    // Away from the street a window is only its pane: no frames on the other three sides.
    const FacadeMesh north = FacadeChecks::Turned(simpler, -1.0, 0.0, 0.0, 0.0);
    EXPECT_TRUE(SouthFacesOf(north, Colour("white_frame")).empty());
    EXPECT_FALSE(SouthFacesOf(simpler, Colour("white_frame")).empty());
}

TEST(Station, HasAsManyTrianglesTurnedByThirtyAndNinetyDegrees) {
    const double halfRoot3 = std::sqrt(3.0) / 2.0;
    for (const LevelOfDetail detail : kLevels) {
        SCOPED_TRACE(static_cast<int>(detail));
        const FacadeMesh along = Checked(Station(detail, 1.0, 0.0, 100.0, 50.0));
        for (const auto& [cos, sin] :
             std::array<std::array<double, 2>, 2>{{{halfRoot3, 0.5}, {0.0, 1.0}}}) {
            const FacadeMesh turned = Checked(Station(detail, cos, sin, 100.0, 50.0));
            EXPECT_EQ(turned.mTriangles.size(), along.mTriangles.size()) << cos;
            for (std::size_t colour = 0; colour < CityGrammar::Detail::Colours().size(); ++colour) {
                EXPECT_EQ(TrianglesOfColour(turned, colour), TrianglesOfColour(along, colour))
                    << cos << ", colour " << colour;
            }
        }
    }
}

TEST(Station, TakesTheValuesOfASchoolFromTheRuleFileThatShips) {
    const CityGrammar::Result<RuleFile> file = GruenderzeitBuildings::ReadShipped();
    ASSERT_TRUE(file.has_value());
    const BuildingLook station = CityGrammar::Detail::StationLook();
    std::set<std::string> walls;
    for (const std::string_view kind : {"tenements", "rows"}) {
        SCOPED_TRACE(kind);
        for (std::size_t index = 0; index < 20; ++index) {
            const EraBuildings::Shown school = EraBuildings::Make(
                *file,
                {.mName = "school",
                 .mKind = std::string(kind),
                 .mAmenity = "school",
                 .mWidthM = kLongM,
                 .mDepthM = kDeepM,
                 .mSides = {GruenderzeitBuildings::kStreet, GruenderzeitBuildings::kFree,
                            GruenderzeitBuildings::kFree, GruenderzeitBuildings::kFree},
                 .mRank = "big_city"},
                index);
            EXPECT_EQ(LookChecks::Fact(school.mFacts, "building.base_height"), kStationBaseM);
            EXPECT_EQ(LookChecks::Fact(school.mFacts, "building.ground_floor_height"),
                      kStationGroundFloorM);
            EXPECT_EQ(LookChecks::Fact(school.mFacts, "building.storey_height"), kStationStoreyM);
            EXPECT_EQ(school.mBuilding.mRoof, RoofKind::Hipped);
            EXPECT_EQ(school.mBuilding.mSlope, kStationSlope);
            const BuildingLook look = EraBuildings::LookOf(*file, school);
            EXPECT_EQ(look.mRoofColour, station.mRoofColour);
            EXPECT_EQ(look.mFrameColour, station.mFrameColour);
            EXPECT_EQ(look.mGroundFloorColour, look.mWallColour);
            EXPECT_EQ(look.mEavesOverhangM, kStationEavesOverhangM);
            EXPECT_EQ(look.mPlinthHeightM, kStationPlinthM);
            EXPECT_EQ(look.mWindowWidthM, kStationWindowWidthM);
            EXPECT_EQ(look.mWindowHeightM, kStationWindowHeightM);
            EXPECT_EQ(look.mWindowSillM, kStationWindowSillM);
            walls.insert(std::string(LookChecks::NameOf(look.mWallColour)));
        }
    }
    // A school has brick walls two times in three, and the station always.
    EXPECT_TRUE(walls.contains("brick"));
    EXPECT_EQ(LookChecks::NameOf(station.mWallColour), "brick");
}

TEST(Station, GivesTheSameMeshOnEverySystem) {
    // Pinned on Linux; Debug and Release, and Windows, must give the same. Positions count to a
    // millimetre, because meshes only have to match to about that on every system (ADR 0001).
    const double halfRoot3 = std::sqrt(3.0) / 2.0;
    std::vector<std::uint64_t> hashes;
    for (const LevelOfDetail detail : kLevels) {
        hashes.push_back(HashOf(MakeStation(Station(detail, halfRoot3, 0.5, 100.0, 50.0))));
    }
    const std::vector<std::uint64_t> pinned = {0x52de2f834b6e05b8U, 0x37585038d9b645dfU,
                                               0xfd8c8a45d0d92bffU};
    EXPECT_EQ(hashes, pinned) << std::format("{:#x} {:#x} {:#x}", hashes[0], hashes[1], hashes[2]);
}

} // namespace
