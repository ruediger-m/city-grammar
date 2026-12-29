#include "unit/Facades/PreIndustrialBuildings.hpp"

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Church.hpp"
#include "Facades/Facade.hpp"
#include "Facades/Turret.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/Colours.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Buildings/ExampleBuildings.hpp"
#include "unit/Buildings/MeshChecks.hpp"
#include "unit/Facades/ChurchChecks.hpp"
#include "unit/Facades/FacadeChecks.hpp"
#include "unit/Roofs/SkeletonOutlines.hpp"

#include <CityGrammar/Result.hpp>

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
#include <tuple>
#include <utility>
#include <vector>

// The look of the buildings of villages and old town centres, as the Rule File of the
// Pre-industrial Era that ships says it.

namespace {

using CityGrammar::Result;
using CityGrammar::Detail::Building;
using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::ChurchBody;
using CityGrammar::Detail::DistrictKind;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::RuleFile;
using PreIndustrialBuildings::Asked;
using PreIndustrialBuildings::Shown;

constexpr std::array kLevels{LevelOfDetail::Full, LevelOfDetail::Simpler,
                             LevelOfDetail::WallsAndRoofs};

std::size_t Colour(std::string_view name) {
    return CityGrammar::Detail::FindColour(name).value_or(0);
}

std::string_view NameOf(std::size_t colour) {
    return CityGrammar::Detail::Colours()[colour].mName;
}

// The shipped Rule File, or none after a mistake that the test reports.
std::optional<RuleFile> Shipped() {
    Result<RuleFile> file = PreIndustrialBuildings::ReadShipped();
    if (!file.has_value()) {
        ADD_FAILURE() << file.error().mMessage << " at " << file.error().mKeyPath;
        return std::nullopt;
    }
    return std::move(file).value();
}

// The mesh of `shown` in `detail`, or none after a failure that the test reports.
std::optional<FacadeMesh> Made(const RuleFile& file, const Shown& shown, LevelOfDetail detail) {
    Result<FacadeMesh> mesh = PreIndustrialBuildings::MeshOf(file, shown, detail);
    if (!mesh.has_value()) {
        ADD_FAILURE() << shown.mName << ": " << mesh.error().mMessage;
        return std::nullopt;
    }
    return std::move(mesh).value();
}

// A flat face of a mesh seen from the front: from its left to its right and its bottom to its top,
// in metres, x and y of its positions.
struct Seen {
    double mLeftM = 0.0;
    double mRightM = 0.0;
    double mBottomM = 0.0;
    double mTopM = 0.0;
};

// The faces of `colour` in `mesh` that look south, each the triangles that share points, as every
// flat face has points of its own.
std::vector<Seen> SouthFacesOf(const FacadeMesh& mesh, std::size_t colour) {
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

double Fact(const Shown& shown, std::string_view name) {
    return std::get<double>(shown.mFacts.Get(name));
}

// The number of windows in each storey of the wall that looks south, from the ground floor up, as
// the panes of the level `simpler` show them: one pane for each window there.
std::vector<int> WindowsPerStorey(const FacadeMesh& simpler, const Shown& shown) {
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

// The doors and gateways of the wall that looks south: the width of each, in metres, as the
// level `simpler` shows them.
std::vector<double> DoorWidthsM(const FacadeMesh& simpler) {
    std::vector<double> widthsM;
    for (const Seen& door : SouthFacesOf(simpler, Colour("door"))) {
        widthsM.push_back(std::round((door.mRightM - door.mLeftM) * 100.0) / 100.0);
    }
    return widthsM;
}

// The building of PreIndustrialBuildings::All called `name`.
const Shown* Find(const std::vector<Shown>& all, std::string_view name) {
    const auto found = std::ranges::find(all, name, &Shown::mName);
    return found != all.end() ? &*found : nullptr;
}

// A Main Building of `kind` that is no Amenity, numbered `number`, of `storeys`, 10 m along the
// street and 8 m deep, with its eaves to the street and the heights `groundFloorM` and `storeyM`.
Shown MainBuilding(const RuleFile& file, const std::string& kind, std::size_t number,
                   int storeys = 2, double groundFloorM = 2.6, double storeyM = 2.5) {
    const Asked asked{.mName = "house", .mKind = kind, .mWidthM = 10.0, .mDepthM = 8.0};
    Shown house = PreIndustrialBuildings::Make(file, asked, 0);
    house.mPlace = PreIndustrialBuildings::BuildingPlace(number);
    const double baseM = Fact(house, "building.base_height");
    const double eavesM = baseM + groundFloorM + (storeyM * static_cast<double>(storeys - 1));
    house.mFacts.Set("building.storeys", static_cast<double>(storeys));
    house.mFacts.Set("building.ground_floor_height", groundFloorM);
    house.mFacts.Set("building.storey_height", storeyM);
    house.mFacts.Set("building.eaves_height", eavesM);
    house.mBuilding.mEavesM = eavesM;
    return house;
}

// Expects `count` of `total` to be `percent` to 4 percentage points.
void ExpectShare(std::size_t count, std::size_t total, double percent, const std::string& what) {
    const double share = 100.0 * static_cast<double>(count) / static_cast<double>(total);
    EXPECT_NEAR(share, percent, 4.0) << what << ": " << count << " of " << total;
}

// The shares of the colours of `counts`, of `total`, by the table of the ticket: `table` holds each
// colour's weight, and no other colour may turn up.
void ExpectColours(const std::map<std::size_t, std::size_t>& counts, std::size_t total,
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

// ---- Reading

TEST(PreIndustrialBuildings, PlannedTownsAndGreenVillagesLookAsTheTownsAndVillagesTheyAreBasedOn) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    for (const auto& [kind, basedOn] :
         {std::pair{"planned_town", "grown_town"}, std::pair{"green_village", "village"}}) {
        const DistrictKind& one =
            file->mDistrictKinds.at(PreIndustrialBuildings::KindIndex(*file, kind));
        const DistrictKind& other =
            file->mDistrictKinds.at(PreIndustrialBuildings::KindIndex(*file, basedOn));
        EXPECT_FALSE(other.mBuildingsRules.empty()) << basedOn;
        EXPECT_EQ(one.mBuildingsRules.size(), other.mBuildingsRules.size()) << kind;
        EXPECT_EQ(one.mWallColour.size(), other.mWallColour.size()) << kind;
        EXPECT_EQ(one.mRoofColour.size(), other.mRoofColour.size()) << kind;
        // The same building looks the same in both.
        for (std::size_t number = 0; number < 50; ++number) {
            Shown house = MainBuilding(*file, basedOn, number);
            const BuildingLook look = PreIndustrialBuildings::LookOf(*file, house);
            house.mKind = kind;
            const BuildingLook taken = PreIndustrialBuildings::LookOf(*file, house);
            EXPECT_EQ(taken.mWallColour, look.mWallColour) << kind << " " << number;
            EXPECT_EQ(taken.mGroundFloorColour, look.mGroundFloorColour) << kind << " " << number;
            EXPECT_EQ(taken.mRoofColour, look.mRoofColour) << kind << " " << number;
        }
    }
}

// ---- Shares

TEST(PreIndustrialBuildings, GivesTheSharesOfTheTicketOver2000HousesOfEachDistrictKind) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::map<std::string, double> houses = {
        {"cream", 4}, {"white", 3}, {"ochre", 2}, {"sand", 2}, {"rose", 1}};
    const std::map<std::string, double> fields = {{"white", 4}, {"cream", 4}, {"ochre", 2}};
    const std::map<std::string, double> roofs = {{"red", 5}, {"red_brown", 4}, {"brown", 2}};
    constexpr std::size_t kHouses = 2000;
    for (const auto& [kind, timberShare, dormerShare] :
         {std::tuple{"village", 50.0, 0.0}, std::tuple{"green_village", 50.0, 0.0},
          std::tuple{"grown_town", 60.0, 40.0}, std::tuple{"planned_town", 60.0, 40.0}}) {
        SCOPED_TRACE(kind);
        std::size_t timber = 0;
        std::size_t withoutTimber = 0;
        std::size_t shutters = 0;
        std::size_t dormers = 0;
        std::map<std::size_t, std::size_t> groundFloors;
        std::map<std::size_t, std::size_t> timberFields;
        std::map<std::size_t, std::size_t> roofColours;
        for (std::size_t number = 0; number < kHouses; ++number) {
            const Shown house = MainBuilding(*file, kind, number);
            const std::optional<FacadeMesh> mesh = Made(*file, house, LevelOfDetail::Simpler);
            ASSERT_TRUE(mesh.has_value());
            std::set<std::size_t> colours;
            for (const FacadePart& part : mesh->mParts) {
                colours.insert(part.mColour);
            }
            const BuildingLook look = PreIndustrialBuildings::LookOf(*file, house);
            ++groundFloors[look.mGroundFloorColour];
            ++roofColours[look.mRoofColour];
            if (colours.contains(Colour("timber"))) {
                ++timber;
                ++timberFields[look.mWallColour];
            } else {
                // The walls of a house of two storeys are one colour without timber framing.
                EXPECT_EQ(look.mWallColour, look.mGroundFloorColour) << number;
                ++withoutTimber;
                shutters += colours.contains(Colour("shutter")) ? 1U : 0U;
            }
            // A dormer's window looks to the street above the eaves; the gables look east and
            // west.
            for (const Seen& pane : SouthFacesOf(*mesh, Colour("glass"))) {
                if (pane.mBottomM > house.mBuilding.mEavesM) {
                    ++dormers;
                    break;
                }
            }
        }
        ExpectShare(timber, kHouses, timberShare, "timber framing");
        // Shutters hang only on walls without timber framing, and are rolled on their own.
        ExpectShare(shutters, withoutTimber, 45.0, "shutters");
        ExpectShare(dormers, kHouses, dormerShare, "dormers");
        ExpectColours(groundFloors, kHouses, houses, "ground floors");
        ExpectColours(timberFields, timber, fields, "fields between the timbers");
        ExpectColours(roofColours, kHouses, roofs, "roofs");
    }
}

// ---- One building of each row of the table

TEST(PreIndustrialBuildings, GivesAHouseItsColoursWindowsInEachStoreyAndItsDoor) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::vector<Shown> all = PreIndustrialBuildings::All(*file);
    // 17 m at the street: the door in the middle with three windows about 1.9 m apart on each
    // side, and above it as many as fit between the two braces of its timber framing.
    const Shown* house = Find(all, "village farmhouse, eaves to the street, 2 storeys");
    ASSERT_NE(house, nullptr);
    const BuildingLook look = PreIndustrialBuildings::LookOf(*file, *house);
    EXPECT_EQ(NameOf(look.mGroundFloorColour), "cream");
    EXPECT_EQ(NameOf(look.mWallColour), "cream");
    EXPECT_EQ(NameOf(look.mRoofColour), "red");
    EXPECT_EQ(look.mWindowWidthM, 0.9);
    EXPECT_EQ(look.mWindowHeightM, 1.25);
    EXPECT_EQ(look.mWindowSillM, 0.75);
    EXPECT_EQ(look.mEavesOverhangM, 0.35);
    EXPECT_EQ(look.mPlinthHeightM, 0.55);
    const std::optional<FacadeMesh> mesh = Made(*file, *house, LevelOfDetail::Simpler);
    ASSERT_TRUE(mesh.has_value());
    EXPECT_TRUE(std::ranges::any_of(
        mesh->mParts, [](const FacadePart& part) { return part.mColour == Colour("timber"); }));
    EXPECT_EQ(WindowsPerStorey(*mesh, *house), (std::vector<int>{6, 7}));
    EXPECT_EQ(DoorWidthsM(*mesh), (std::vector<double>{1.55}));
}

TEST(PreIndustrialBuildings, GivesABarnAndAStableTheirColoursWindowsAndAGatewayOrADoor) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::vector<Shown> all = PreIndustrialBuildings::All(*file);
    // A barn 32 m long: three windows about 4 m apart on each side of the gateway in its middle.
    // A stable 17 m long: one window on each side of the door in its middle.
    for (const auto& [name, walls, windows, doorM] :
         {std::tuple{"barn of a farm", "stone", 6, 3.2},
          std::tuple{"stable along the courtyard", "sand", 2, 1.6}}) {
        SCOPED_TRACE(name);
        const Shown* building = Find(all, name);
        ASSERT_NE(building, nullptr);
        const BuildingLook look = PreIndustrialBuildings::LookOf(*file, *building);
        EXPECT_EQ(NameOf(look.mWallColour), walls);
        EXPECT_EQ(look.mGroundFloorColour, look.mWallColour);
        EXPECT_EQ(look.mWindowWidthM, 0.7);
        EXPECT_EQ(look.mWindowHeightM, 0.6);
        EXPECT_EQ(look.mWindowSillM, 1.2);
        const std::optional<FacadeMesh> mesh = Made(*file, *building, LevelOfDetail::Simpler);
        ASSERT_TRUE(mesh.has_value());
        EXPECT_EQ(WindowsPerStorey(*mesh, *building), (std::vector<int>{windows}));
        EXPECT_EQ(DoorWidthsM(*mesh), (std::vector<double>{doorM}));
    }
}

// On the narrow Lots of old town centres, the parts beside a gateway or a door are too short for
// windows 4 m apart. Each has one window in its middle, and only a barn under 8 m has no gateway.
TEST(PreIndustrialBuildings, GivesTheBarnsAndStablesOfNarrowTownLotsAWindowOnEachSideOfTheirDoor) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    for (const auto& [part, widthM, depthM, windows, doorsM] :
         {std::tuple{"rear_building", 7.9, 7.5, 1, std::vector<double>{}},
          std::tuple{"rear_building", 8.0, 7.5, 2, std::vector<double>{3.2}},
          std::tuple{"rear_building", 8.7, 7.5, 2, std::vector<double>{3.2}},
          std::tuple{"rear_building", 11.9, 7.5, 2, std::vector<double>{3.2}},
          std::tuple{"rear_building", 12.0, 7.5, 2, std::vector<double>{3.2}},
          std::tuple{"side_wing", 7.0, 4.0, 2, std::vector<double>{1.6}}}) {
        SCOPED_TRACE(std::format("{} {} x {} m", part, widthM, depthM));
        const Asked asked{.mName = part,
                          .mKind = "grown_town",
                          .mPart = part,
                          .mWidthM = widthM,
                          .mDepthM = depthM,
                          .mSides = std::vector<EdgeSide>(4, EdgeSide::Other)};
        const Shown building = PreIndustrialBuildings::Make(*file, asked, 0);
        const std::optional<FacadeMesh> mesh = Made(*file, building, LevelOfDetail::Simpler);
        ASSERT_TRUE(mesh.has_value());
        EXPECT_EQ(WindowsPerStorey(*mesh, building), (std::vector<int>{windows}));
        EXPECT_EQ(DoorWidthsM(*mesh), doorsM);
    }
}

// A shed has no door: Placement makes its walls 2.3 m high, and a door 0.75 of that is lower than
// the lowest door that MakeWholeBuilding makes, 1.8 m.
TEST(PreIndustrialBuildings,
     GivesAShedWoodenWallsNoWindowsNoPlinthNoEavesAndNoDoorAt2Point3Metres) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::vector<Shown> all = PreIndustrialBuildings::All(*file);
    const Shown* shed = Find(all, "shed in a garden");
    ASSERT_NE(shed, nullptr);
    const BuildingLook look = PreIndustrialBuildings::LookOf(*file, *shed);
    EXPECT_EQ(NameOf(look.mWallColour), "grey_wood");
    EXPECT_EQ(NameOf(look.mRoofColour), "brown");
    EXPECT_EQ(look.mEavesOverhangM, 0.0);
    EXPECT_EQ(look.mPlinthHeightM, 0.0);
    const std::optional<FacadeMesh> mesh = Made(*file, *shed, LevelOfDetail::Simpler);
    ASSERT_TRUE(mesh.has_value());
    EXPECT_EQ(WindowsPerStorey(*mesh, *shed), (std::vector<int>{0}));
    EXPECT_EQ(Fact(*shed, "building.ground_floor_height"), 2.3);
    EXPECT_EQ(DoorWidthsM(*mesh), (std::vector<double>{}));
}

TEST(PreIndustrialBuildings, GivesTheTownHallRoseWallsLargerWindowsAndADoorButNoTimberOrShutters) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::vector<Shown> all = PreIndustrialBuildings::All(*file);
    const Shown* hall = Find(all, "old town hall");
    ASSERT_NE(hall, nullptr);
    const BuildingLook look = PreIndustrialBuildings::LookOf(*file, *hall);
    EXPECT_EQ(NameOf(look.mWallColour), "rose");
    EXPECT_EQ(NameOf(look.mGroundFloorColour), "rose");
    EXPECT_EQ(look.mWindowWidthM, 1.1);
    EXPECT_EQ(look.mWindowHeightM, 1.9);
    EXPECT_EQ(look.mWindowSillM, 0.75);
    const std::optional<FacadeMesh> mesh = Made(*file, *hall, LevelOfDetail::Simpler);
    ASSERT_TRUE(mesh.has_value());
    // 12 m: two windows on each side of the door, and six above.
    EXPECT_EQ(WindowsPerStorey(*mesh, *hall), (std::vector<int>{4, 6}));
    EXPECT_EQ(DoorWidthsM(*mesh), (std::vector<double>{1.55}));
    for (const FacadePart& part : mesh->mParts) {
        EXPECT_NE(part.mColour, Colour("timber"));
        EXPECT_NE(part.mColour, Colour("shutter"));
    }
    // Neither with other rolls, as another number gives them.
    for (std::size_t number = 0; number < 40; ++number) {
        Shown other = *hall;
        other.mPlace = PreIndustrialBuildings::BuildingPlace(1000 + number);
        const std::optional<FacadeMesh> made = Made(*file, other, LevelOfDetail::Simpler);
        ASSERT_TRUE(made.has_value());
        for (const FacadePart& part : made->mParts) {
            EXPECT_NE(part.mColour, Colour("timber")) << number;
            EXPECT_NE(part.mColour, Colour("shutter")) << number;
        }
    }
}

TEST(PreIndustrialBuildings, GivesTheChurchesOfVillagesAndTownCentresTheirColours) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::vector<Shown> all = PreIndustrialBuildings::All(*file);
    for (const auto& [name, walls, roof, top] :
         {std::tuple{"church of a village", "white", "red", "red"},
          std::tuple{"church of an old town centre", "cream", "red_brown", "slate"}}) {
        const Shown* church = Find(all, name);
        ASSERT_NE(church, nullptr);
        const BuildingLook look = PreIndustrialBuildings::LookOf(*file, *church);
        EXPECT_EQ(NameOf(look.mWallColour), walls) << name;
        EXPECT_EQ(NameOf(look.mRoofColour), roof) << name;
        EXPECT_EQ(NameOf(look.mUpperRoofColour), top) << name;
    }
}

// ---- Storeys

TEST(PreIndustrialBuildings, GivesAHouseAsManyRowsOfWindowsAsStoreysWhateverItsHeights) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    int checked = 0;
    for (const std::string kind : {"village", "grown_town"}) {
        for (const int storeys : {1, 2, 3, 4}) {
            for (const auto& [groundFloorM, storeyM] :
                 {std::pair{2.6, 2.5}, std::pair{3.4, 2.5}, std::pair{2.6, 3.2},
                  std::pair{2.2, 2.2}, std::pair{4.0, 3.6}}) {
                // Several numbers, so that houses with and without timber framing are among them.
                for (std::size_t number = 0; number < 6; ++number) {
                    const Shown house =
                        MainBuilding(*file, kind, number, storeys, groundFloorM, storeyM);
                    const std::optional<FacadeMesh> mesh =
                        Made(*file, house, LevelOfDetail::Simpler);
                    ASSERT_TRUE(mesh.has_value());
                    std::set<long> rows;
                    for (const Seen& pane : SouthFacesOf(*mesh, Colour("glass"))) {
                        if (pane.mTopM < house.mBuilding.mEavesM) {
                            rows.insert(std::lround(pane.mBottomM * 100.0));
                        }
                    }
                    EXPECT_EQ(static_cast<int>(rows.size()), storeys)
                        << kind << ", " << storeys << " storeys, " << groundFloorM << " m and "
                        << storeyM << " m, " << number;
                    const std::vector<int> perStorey = WindowsPerStorey(*mesh, house);
                    EXPECT_EQ(std::ranges::count(perStorey, 0), 0) << kind << " " << number;
                    ++checked;
                }
            }
        }
    }
    EXPECT_EQ(checked, 240);
}

// ---- Meshes

TEST(PreIndustrialBuildings, MakesEveryBuildingOfTheToolClosedWithOnlyGoodTrianglesInEveryLevel) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::vector<Shown> all = PreIndustrialBuildings::All(*file);
    ASSERT_EQ(all.size(), 36U);
    int closed = 0;
    for (const Shown& shown : all) {
        for (const LevelOfDetail detail : kLevels) {
            const std::optional<FacadeMesh> mesh = Made(*file, shown, detail);
            ASSERT_TRUE(mesh.has_value());
            EXPECT_EQ(FacadeChecks::FaultOf(*mesh), "")
                << shown.mName << ", level " << static_cast<int>(detail);
            if (detail != LevelOfDetail::WallsAndRoofs) {
                continue;
            }
            if (shown.mChurch.has_value()) {
                // Only the bodies that MakeChurchBodies calls closed have to be; each church has
                // some.
                int closedBodies = 0;
                for (const ChurchBody& body : CityGrammar::Detail::MakeChurchBodies(
                         PreIndustrialBuildings::ChurchOf(*file, shown), detail)) {
                    if (body.mClosed) {
                        EXPECT_EQ(ChurchChecks::ClosedFaultOf(body), "") << shown.mName;
                        ++closedBodies;
                    }
                }
                EXPECT_GT(closedBodies, 0) << shown.mName;
            } else {
                // The walls and roof alone, which are closed but at the bottom of the walls, and
                // the turret on its own, closed but at its bottom.
                Shown alone = shown;
                alone.mTurret = false;
                const std::optional<FacadeMesh> walls = Made(*file, alone, detail);
                ASSERT_TRUE(walls.has_value());
                BuildingMesh asBuilding;
                asBuilding.mPoints = walls->mPoints;
                asBuilding.mTriangles = walls->mTriangles;
                EXPECT_EQ(MeshChecks::FaultOf(asBuilding, shown.mBuilding), "") << shown.mName;
                if (shown.mTurret) {
                    const FacadeMesh turret = CityGrammar::Detail::MakeTownHallTurret(
                        shown.mBuilding, CityGrammar::Detail::MakeBuildingMesh(shown.mBuilding));
                    EXPECT_FALSE(turret.mTriangles.empty());
                    EXPECT_EQ(ChurchChecks::ClosedFaultOf(ChurchChecks::BodyOfMesh(turret)), "");
                    EXPECT_EQ(walls->mTriangles.size() + turret.mTriangles.size(),
                              mesh->mTriangles.size());
                }
            }
            ++closed;
        }
    }
    EXPECT_EQ(closed, 36);
}

} // namespace
