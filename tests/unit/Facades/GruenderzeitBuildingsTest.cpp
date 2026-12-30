#include "unit/Facades/GruenderzeitBuildings.hpp"

#include "Facades/Church.hpp"
#include "Facades/Facade.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Facades/EraBuildingChecks.hpp"
#include "unit/Facades/EraBuildings.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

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
#include <variant>
#include <vector>

// The look of the buildings of the Gründerzeit, as the Rule File that ships says it.

namespace {

using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::RoofKind;
using CityGrammar::Detail::RuleFile;
using EraBuildingChecks::Colour;
using EraBuildingChecks::DoorWidthsM;
using EraBuildingChecks::ExpectClosed;
using EraBuildingChecks::ExpectColours;
using EraBuildingChecks::ExpectShare;
using EraBuildingChecks::Fact;
using EraBuildingChecks::Find;
using EraBuildingChecks::HasColour;
using EraBuildingChecks::kLevels;
using EraBuildingChecks::Made;
using EraBuildingChecks::NameOf;
using EraBuildingChecks::RowsOfWindows;
using EraBuildingChecks::SouthFacesOf;
using EraBuildingChecks::WindowsPerStorey;
using EraBuildings::Asked;
using EraBuildings::Shown;

// The shipped Rule File, or none after a mistake that the test reports.
std::optional<RuleFile> Shipped() {
    return RuleFileChecks::ReadBuiltInOfEra("Gründerzeit");
}

// The width of the fronts of each District Kind that the tests make: a tenement, and a row house
// at a corner, with a wall at the street long enough for the balconies and for two bays or one, and
// a villa long enough for one bay.
double WidthOf(std::string_view kind) {
    return kind == "tenements" ? 18.0 : (kind == "rows" ? 15.0 : 13.5);
}

// The roofs that the fronts numbered 0, 1, 2 and 3 of `kind` get, in turn.
RoofKind RoofOf(std::string_view kind, std::size_t number) {
    if (kind == "tenements") {
        constexpr std::array kRoofs{RoofKind::Mansard, RoofKind::Mansard, RoofKind::SteepToStreet,
                                    RoofKind::Gabled};
        return kRoofs.at(number % 4);
    }
    if (kind == "rows") {
        return number % 2 == 0 ? RoofKind::Mansard : RoofKind::Gabled;
    }
    return number % 2 == 0 ? RoofKind::Mansard : RoofKind::Hipped;
}

// A Main Building of `kind` that is no Amenity, numbered `number`, of `storeys`, as wide as WidthOf
// says along the street and 12.5 m deep, between neighbours but for a villa, with the roof of
// RoofOf, and with the heights `groundFloorM` and `storeyM`. Its other heights are those of
// Placement.
Shown Front(const RuleFile& file, const std::string& kind, std::size_t number, int storeys,
            std::optional<std::pair<double, double>> heightsM = std::nullopt) {
    const Asked asked{.mName = std::format("{} {}", kind, number),
                      .mKind = kind,
                      .mWidthM = WidthOf(kind),
                      .mDepthM = 12.5,
                      .mSides = kind == "villas" ? ExampleBuildings::StreetFirst(4)
                                                 : ExampleBuildings::kRowHouse,
                      .mRoof = RoofOf(kind, number),
                      .mRank = "big_city"};
    Shown house = GruenderzeitBuildings::MakeOnLot(file, asked, number);
    house.mPlace = EraBuildings::BuildingPlace(number);
    const double atticM =
        house.mBuilding.mEavesM - Fact(house, "building.base_height") -
        Fact(house, "building.ground_floor_height") -
        (Fact(house, "building.storey_height") * (Fact(house, "building.storeys") - 1.0));
    const auto [groundFloorM, storeyM] = heightsM.value_or(std::pair{
        Fact(house, "building.ground_floor_height"), Fact(house, "building.storey_height")});
    EraBuildings::SetStoreys(house, storeys, groundFloorM, storeyM, atticM);
    return house;
}

// The number of bays on the wall of `mesh` that looks south. Only the windows of a bay stand in
// front of the wall, as a balcony's window lies on it, and those of one bay stand above each other.
std::size_t BaysOf(const FacadeMesh& mesh) {
    std::set<long> leftCm;
    for (const FacadePart& part : mesh.mParts) {
        if (part.mColour != Colour("glass")) {
            continue;
        }
        for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
             ++t) {
            const auto& triangle = mesh.mTriangles[t];
            const auto& first = mesh.mPoints[triangle[0]];
            if (first.mNormal[2] < 0.99F || first.mPosition[2] <= 0.5F) {
                continue;
            }
            // Each half of a pane has a corner at its left edge.
            float leftM = first.mPosition[0];
            for (const std::uint32_t index : triangle) {
                leftM = std::min(leftM, mesh.mPoints[index].mPosition[0]);
            }
            leftCm.insert(std::lround(leftM * 100.0F));
        }
    }
    return leftCm.size();
}

// The windows in the fronts of the bays on the wall of `mesh` that looks south: for the left edge
// of each bay's front window, in centimetres, the bottoms of its panes, one for each storey that
// has a window there.
std::map<long, std::set<long>> BayWindowsOf(const FacadeMesh& mesh) {
    std::map<long, std::set<long>> windows;
    for (const FacadePart& part : mesh.mParts) {
        if (part.mColour != Colour("glass")) {
            continue;
        }
        for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
             ++t) {
            const auto& triangle = mesh.mTriangles[t];
            const auto& first = mesh.mPoints[triangle[0]];
            if (first.mNormal[2] < 0.99F || first.mPosition[2] <= 0.5F) {
                continue;
            }
            float leftM = first.mPosition[0];
            float bottomM = first.mPosition[1];
            for (const std::uint32_t index : triangle) {
                leftM = std::min(leftM, mesh.mPoints[index].mPosition[0]);
                bottomM = std::min(bottomM, mesh.mPoints[index].mPosition[1]);
            }
            windows[std::lround(leftM * 100.0F)].insert(std::lround(bottomM * 100.0F));
        }
    }
    return windows;
}

bool HasBay(const FacadeMesh& mesh) {
    return BaysOf(mesh) > 0;
}

// The number of chimneys of `mesh`: each has one face of `chimney` that looks south.
std::size_t ChimneysOf(const FacadeMesh& mesh) {
    return SouthFacesOf(mesh, Colour("chimney")).size();
}

// The number of dormers on the roof of `shown`: each has one window above the eaves that looks
// south, at the street, or north, at the courtyard. A gable looks east or west.
std::pair<std::size_t, std::size_t> DormersOf(const FacadeMesh& mesh, const Shown& shown) {
    std::size_t street = 0;
    std::size_t courtyard = 0;
    for (const FacadePart& part : mesh.mParts) {
        if (part.mColour != Colour("glass")) {
            continue;
        }
        for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
             t += 2) {
            const auto& point = mesh.mPoints[mesh.mTriangles[t][0]];
            if (static_cast<double>(point.mPosition[1]) <= shown.mBuilding.mEavesM) {
                continue;
            }
            street += point.mNormal[2] > 0.99F ? 1U : 0U;
            courtyard += point.mNormal[2] < -0.99F ? 1U : 0U;
        }
    }
    return {street, courtyard};
}

// The length of the cornice of `heightM` whose top lies at `topM`, over its pieces on the wall
// that looks south. A face no longer than the cornice is deep is the end of a piece on a side wall.
double CorniceLengthM(const FacadeMesh& mesh, double heightM, double topM) {
    constexpr double kToleranceM = 0.01;
    double lengthM = 0.0;
    for (const EraBuildingChecks::Seen& face : SouthFacesOf(mesh, Colour("light_trim"))) {
        const double faceM = face.mRightM - face.mLeftM;
        if (faceM > heightM + kToleranceM && std::abs(face.mTopM - topM) < kToleranceM &&
            std::abs(face.mTopM - face.mBottomM - heightM) < kToleranceM) {
            lengthM += faceM;
        }
    }
    return lengthM;
}

// The colours of the tables of the ticket, each with its weight.
using Table = std::map<std::string, double>;
const Table kTenementWalls = {{"ochre", 4}, {"sand", 4}, {"cream", 3}, {"brick", 3},
                              {"rose", 2},  {"grey", 2}, {"green", 1}};
const Table kRowWalls = {{"cream", 3}, {"brick", 3}, {"white", 2}, {"ochre", 2},
                         {"rose", 2},  {"blue", 1},  {"green", 1}};
const Table kRoofs = {{"slate", 3}, {"red_brown", 3}, {"red", 2}, {"brown", 1}};

// ---- Shares

// Each front has three storeys, so that it can have balconies, and its wall at the street is long
// enough for a bay, or for two and the balconies.
TEST(GruenderzeitBuildings, GivesTheSharesOfTheTicketOver2000FrontsOfEachDistrictKind) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    constexpr std::size_t kFronts = 2000;
    for (const auto& [kind, walls, bayShare, stoneShare, balconyShare] :
         {std::tuple{"tenements", kTenementWalls, 35.0, 50.0, 45.0},
          std::tuple{"rows", kRowWalls, 30.0, 0.0, 45.0},
          std::tuple{"villas", kTenementWalls, 100.0, 0.0, 0.0}}) {
        SCOPED_TRACE(kind);
        std::size_t bays = 0;
        std::size_t stone = 0;
        std::size_t withoutBay = 0;
        std::size_t balconies = 0;
        std::size_t tin = 0;
        std::size_t tar = 0;
        std::map<std::size_t, std::size_t> wallColours;
        std::map<std::size_t, std::size_t> roofColours;
        for (std::size_t number = 0; number < kFronts; ++number) {
            const Shown front = Front(*file, kind, number, 3);
            const std::optional<FacadeMesh> mesh = Made(*file, front, LevelOfDetail::Simpler);
            ASSERT_TRUE(mesh.has_value());
            const BuildingLook look = EraBuildings::LookOf(*file, front);
            ++wallColours[look.mWallColour];
            ++roofColours[look.mRoofColour];
            const std::string_view ground = NameOf(look.mGroundFloorColour);
            if (ground == "stone" || ground == "light_stone") {
                ++stone;
                // Light stone under brick, stone under any other colour.
                EXPECT_EQ(ground == "light_stone", NameOf(look.mWallColour) == "brick") << number;
            } else {
                EXPECT_EQ(look.mGroundFloorColour, look.mWallColour) << number;
            }
            const bool bay = HasBay(*mesh);
            bays += bay ? 1U : 0U;
            if (!bay) {
                ++withoutBay;
                balconies += HasColour(*mesh, "railing") ? 1U : 0U;
            } else {
                EXPECT_FALSE(HasColour(*mesh, "railing")) << number;
            }
            // Tin on top exactly of a mansard in slate, and tar exactly of a roof steep to the
            // street.
            const RoofKind roof = front.mBuilding.mRoof;
            const bool slateMansard =
                roof == RoofKind::Mansard && NameOf(look.mRoofColour) == "slate";
            EXPECT_EQ(HasColour(*mesh, "tin"), slateMansard) << number;
            EXPECT_EQ(HasColour(*mesh, "tar"), roof == RoofKind::SteepToStreet) << number;
            tin += slateMansard ? 1U : 0U;
            tar += roof == RoofKind::SteepToStreet ? 1U : 0U;
        }
        ExpectShare(bays, kFronts, bayShare, "bays");
        ExpectShare(stone, kFronts, stoneShare, "ground floors in stone");
        if (balconyShare > 0.0) {
            ExpectShare(balconies, withoutBay, balconyShare, "balconies");
        } else {
            EXPECT_EQ(balconies, 0U);
        }
        ExpectColours(wallColours, kFronts, walls, "walls");
        ExpectColours(roofColours, kFronts, kRoofs, "roofs");
        // Both checks of the roofs ran on many fronts.
        EXPECT_GT(tin, kFronts / 20);
        EXPECT_EQ(tar > 0, std::string_view(kind) == "tenements");
    }
}

// A house of one or two storeys, and a wall at the street of 14 m or less, has no balconies; a
// house of one storey and a wall too short has no bay.
TEST(GruenderzeitBuildings, GivesNoBalconiesToLowHousesOrShortWallsAndNoBayToHousesOfOneStorey) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    std::size_t withBalconies = 0;
    for (std::size_t index = 0; index < 400; ++index) {
        // Tenements and rows take turns, each with numbers of its own.
        const std::string kind = index % 2 == 0 ? "tenements" : "rows";
        const std::size_t number = index / 2;
        SCOPED_TRACE(kind);
        for (const int storeys : {1, 2, 3}) {
            Shown front = Front(*file, kind, number, storeys);
            const std::optional<FacadeMesh> mesh = Made(*file, front, LevelOfDetail::Simpler);
            ASSERT_TRUE(mesh.has_value());
            if (storeys < 3) {
                EXPECT_FALSE(HasColour(*mesh, "railing")) << number << ", " << storeys;
            } else {
                withBalconies += HasColour(*mesh, "railing") ? 1U : 0U;
            }
            if (storeys == 1) {
                EXPECT_FALSE(HasBay(*mesh)) << number;
            }
        }
        // 14 m at the street: too short for balconies, long enough for one bay.
        Asked narrow{.mName = "narrow",
                     .mKind = kind,
                     .mWidthM = 14.0,
                     .mDepthM = 12.5,
                     .mSides = ExampleBuildings::kRowHouse,
                     .mStoreys = 3,
                     .mRank = "middle_sized_town"};
        Shown front = GruenderzeitBuildings::MakeOnLot(*file, narrow, number);
        front.mPlace = EraBuildings::BuildingPlace(number);
        const std::optional<FacadeMesh> mesh = Made(*file, front, LevelOfDetail::Simpler);
        ASSERT_TRUE(mesh.has_value());
        EXPECT_FALSE(HasColour(*mesh, "railing")) << number;
        // 6.8 m: too short for a bay.
        narrow.mWidthM = 6.8;
        front = GruenderzeitBuildings::MakeOnLot(*file, narrow, number);
        front.mPlace = EraBuildings::BuildingPlace(number);
        const std::optional<FacadeMesh> tooShort = Made(*file, front, LevelOfDetail::Simpler);
        ASSERT_TRUE(tooShort.has_value());
        EXPECT_FALSE(HasBay(*tooShort)) << number;
    }
    EXPECT_GT(withBalconies, 40U);
}

// A wall longer than 15 m has two bays, and one of exactly 15 m, as every fourth villa has, one.
TEST(GruenderzeitBuildings, GivesTwoBaysOnlyToAWallLongerThan15M) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    for (const std::string kind : {"tenements", "rows", "villas"}) {
        for (const auto& [widthM, bays] : {std::pair{15.0, 1U}, std::pair{15.1, 2U}}) {
            std::size_t withBays = 0;
            for (std::size_t number = 0; number < 40; ++number) {
                Shown front =
                    GruenderzeitBuildings::MakeOnLot(*file,
                                                     {.mName = "front",
                                                      .mKind = kind,
                                                      .mWidthM = widthM,
                                                      .mDepthM = 12.5,
                                                      .mSides = ExampleBuildings::kRowHouse,
                                                      .mStoreys = 3,
                                                      .mRank = "middle_sized_town"},
                                                     number);
                front.mPlace = EraBuildings::BuildingPlace(number);
                const std::optional<FacadeMesh> mesh = Made(*file, front, LevelOfDetail::Simpler);
                ASSERT_TRUE(mesh.has_value());
                if (HasBay(*mesh)) {
                    EXPECT_EQ(BaysOf(*mesh), bays) << kind << ", " << widthM << " m, " << number;
                    ++withBays;
                }
            }
            EXPECT_GT(withBays, 5U) << kind;
        }
    }
}

// ---- One building of each row of the table

struct Expected {
    std::string mName;
    std::string mWalls;
    std::string mGroundFloor;
    std::string mRoof;
    std::string mUpperRoof;
    double mWindowWidthM = 0.0;
    double mWindowHeightM = 0.0;
    double mWindowSillM = 0.0;
    double mEavesOverhangM = 0.0;
    double mPlinthHeightM = 0.0;
    std::vector<int> mWindows;
    std::vector<double> mDoorsM;
};

void ExpectBuilding(const RuleFile& file, const std::vector<Shown>& all, const Expected& expected) {
    SCOPED_TRACE(expected.mName);
    const Shown* shown = Find(all, expected.mName);
    ASSERT_NE(shown, nullptr);
    const BuildingLook look = EraBuildings::LookOf(file, *shown);
    EXPECT_EQ(NameOf(look.mWallColour), expected.mWalls);
    EXPECT_EQ(NameOf(look.mGroundFloorColour), expected.mGroundFloor);
    EXPECT_EQ(NameOf(look.mRoofColour), expected.mRoof);
    EXPECT_EQ(NameOf(look.mUpperRoofColour), expected.mUpperRoof);
    EXPECT_EQ(look.mWindowWidthM, expected.mWindowWidthM);
    EXPECT_EQ(look.mWindowHeightM, expected.mWindowHeightM);
    EXPECT_EQ(look.mWindowSillM, expected.mWindowSillM);
    EXPECT_EQ(look.mEavesOverhangM, expected.mEavesOverhangM);
    EXPECT_EQ(look.mPlinthHeightM, expected.mPlinthHeightM);
    const std::optional<FacadeMesh> mesh = Made(file, *shown, LevelOfDetail::Simpler);
    ASSERT_TRUE(mesh.has_value());
    EXPECT_EQ(WindowsPerStorey(*mesh, *shown), expected.mWindows);
    EXPECT_EQ(DoorWidthsM(*mesh), expected.mDoorsM);
}

// 18 m at the street: the ground floor has the door of 1.6 m and the gateway of 3.2 m, in a frame
// of 3.48 m of the gateway's colour, near the middle, and two windows on each side; above it six
// windows 3 m apart, or on a house with bays, a window at each end, two between the bays and one in
// each storey of each bay.
TEST(GruenderzeitBuildings, GivesAFrontOfATenementItsColoursWindowsInEachStoreyDoorAndGateway) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::vector<Shown> all = GruenderzeitBuildings::All(*file);
    ExpectBuilding(*file, all,
                   {.mName = "tenement 7, 4 storeys, mansard",
                    .mWalls = "sand",
                    .mGroundFloor = "stone",
                    .mRoof = "red",
                    .mUpperRoof = "red",
                    .mWindowWidthM = 1.15,
                    .mWindowHeightM = 2.1,
                    .mWindowSillM = 0.75,
                    .mEavesOverhangM = 0.12,
                    .mPlinthHeightM = 0.9,
                    .mWindows = {4, 6, 6, 6},
                    .mDoorsM = {1.6, 3.48, 3.2}});
}

TEST(GruenderzeitBuildings, GivesAFrontOfRowsAndAVillaTheirColoursWindowsInEachStoreyAndADoor) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::vector<Shown> all = GruenderzeitBuildings::All(*file);
    // 8 m at the street: a window on each side of the door, three above, 2.5 m apart.
    ExpectBuilding(*file, all,
                   {.mName = "row house 4, 2 storeys, gabled",
                    .mWalls = "brick",
                    .mGroundFloor = "brick",
                    .mRoof = "red",
                    .mUpperRoof = "red",
                    .mWindowWidthM = 1.1,
                    .mWindowHeightM = 2.0,
                    .mWindowSillM = 0.75,
                    .mEavesOverhangM = 0.3,
                    .mPlinthHeightM = 0.9,
                    .mWindows = {2, 3},
                    .mDoorsM = {1.6}});
    // 12 m at the street: two windows on each side of the door, and above one at each end and
    // one in the bay.
    ExpectBuilding(*file, all,
                   {.mName = "villa 12 x 11 m, 2 storeys, hipped",
                    .mWalls = "ochre",
                    .mGroundFloor = "ochre",
                    .mRoof = "red_brown",
                    .mUpperRoof = "red_brown",
                    .mWindowWidthM = 1.15,
                    .mWindowHeightM = 2.1,
                    .mWindowSillM = 0.75,
                    .mEavesOverhangM = 0.5,
                    .mPlinthHeightM = 0.9,
                    .mWindows = {2, 3},
                    .mDoorsM = {1.6}});
}

// A side wing and a rear building of tenements are plain: windows 2.7 m apart, and a door in the
// middle of a long wall.
TEST(GruenderzeitBuildings, GivesARearBuildingItsColoursWindowsInEachStoreyAndADoor) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::vector<Shown> all = GruenderzeitBuildings::All(*file);
    // Its wall to the south, 18 m, looks into the courtyard: three windows on each side of the
    // door, six above.
    ExpectBuilding(*file, all,
                   {.mName = "tenement 3, 2 storeys, gabled, rear building",
                    .mWalls = "sand",
                    .mGroundFloor = "sand",
                    .mRoof = "tar",
                    .mUpperRoof = "tar",
                    .mWindowWidthM = 1.0,
                    .mWindowHeightM = 1.8,
                    .mWindowSillM = 0.75,
                    .mEavesOverhangM = 0.15,
                    .mPlinthHeightM = 0.5,
                    .mWindows = {4, 6},
                    .mDoorsM = {1.6}});
}

// The school, the court and the town hall: windows 3 m apart, and a wide door of two leaves in the
// middle at the street. The wings and the rear building of the court look like the court.
TEST(GruenderzeitBuildings, GivesThePublicBuildingsTheirColoursWindowsInEachStoreyAndWideDoors) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::vector<Shown> all = GruenderzeitBuildings::All(*file);
    // 40 m at the street: six windows on each side of the door, 13 above.
    ExpectBuilding(*file, all,
                   {.mName = "town hall",
                    .mWalls = "sand",
                    .mGroundFloor = "sand",
                    .mRoof = "slate",
                    .mUpperRoof = "tin",
                    .mWindowWidthM = 1.5,
                    .mWindowHeightM = 2.6,
                    .mWindowSillM = 0.75,
                    .mEavesOverhangM = 0.3,
                    .mPlinthHeightM = 1.0,
                    .mWindows = {12, 13, 13},
                    .mDoorsM = {1.45, 1.45}});
    for (const std::string_view part : {"court, west wing", "court, rear building"}) {
        const Shown* shown = Find(all, part);
        ASSERT_NE(shown, nullptr);
        const BuildingLook look = EraBuildings::LookOf(*file, *shown);
        EXPECT_EQ(NameOf(look.mRoofColour), "slate") << part;
        EXPECT_EQ(look.mWindowWidthM, 1.5) << part;
        EXPECT_EQ(look.mEavesOverhangM, 0.3) << part;
        EXPECT_EQ(look.mPlinthHeightM, 1.0) << part;
    }
    // 52 m at the street, one high hall: five windows 4.5 m apart on each side of the gateway in
    // its frame.
    ExpectBuilding(*file, all,
                   {.mName = "market hall",
                    .mWalls = "brick",
                    .mGroundFloor = "brick",
                    .mRoof = "slate",
                    .mUpperRoof = "tin",
                    .mWindowWidthM = 2.4,
                    .mWindowHeightM = 4.5,
                    .mWindowSillM = 2.5,
                    .mEavesOverhangM = 0.3,
                    .mPlinthHeightM = 1.0,
                    .mWindows = {10},
                    .mDoorsM = {3.48, 3.2}});
}

TEST(GruenderzeitBuildings, GivesTheChurchBrickWallsASlateRoofAndACopperSpire) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::vector<Shown> all = GruenderzeitBuildings::All(*file);
    const Shown* church = Find(all, "church");
    ASSERT_NE(church, nullptr);
    const BuildingLook look = EraBuildings::LookOf(*file, *church);
    EXPECT_EQ(NameOf(look.mWallColour), "brick");
    EXPECT_EQ(NameOf(look.mRoofColour), "slate");
    EXPECT_EQ(NameOf(look.mUpperRoofColour), "copper");
}

// ---- Roofs

// Expects the front `shown`, whose roof is steep to the street, to have a row of dormers at the
// street, `simpler` its mesh: one in line with each window of its top storey, those of its bays
// among them, and none at the courtyard. At a corner, where the roof slopes down to the other
// street too, the window next to the corner may have none.
void ExpectSteepRoofDormers(const FacadeMesh& simpler, const Shown& shown) {
    const double eavesM = shown.mBuilding.mEavesM;
    const double storeyM = Fact(shown, "building.storey_height");
    std::vector<double> dormersM;
    std::vector<double> windowsM;
    for (const EraBuildingChecks::Seen& pane : SouthFacesOf(simpler, Colour("glass"))) {
        const double middleM = (pane.mLeftM + pane.mRightM) / 2.0;
        if (pane.mBottomM > eavesM) {
            dormersM.push_back(middleM);
        } else if (pane.mTopM > eavesM - storeyM) {
            windowsM.push_back(middleM);
        }
    }
    const bool corner = std::get<bool>(shown.mFacts.Get("building.corner"));
    EXPECT_GE(dormersM.size() + (corner ? 1U : 0U), windowsM.size());
    EXPECT_GT(dormersM.size(), 0U);
    for (const double dormerM : dormersM) {
        EXPECT_EQ(std::ranges::count_if(
                      windowsM, [&](double windowM) { return std::abs(windowM - dormerM) < 0.01; }),
                  1)
            << "a dormer at " << dormerM << " m";
    }
    EXPECT_EQ(DormersOf(simpler, shown).second, 0U);
}

// Two chimneys on every front and public building, none on a side wing or rear building; dormers
// at the street on a mansard and a gabled or hipped roof, and at the courtyard but on a villa or a
// roof steep to the street. A tenement with a roof steep to the street has them also when it is
// 12 m to 30 m wide, the widths of its Slider, between neighbours, or at a corner from 13.8 m, as
// a corner Lot is 1.15 times as wide, and with and without bays.
TEST(GruenderzeitBuildings, GivesFrontsTwoChimneysAndRowsOfDormersAndSideWingsNeither) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::vector<Shown> all = GruenderzeitBuildings::All(*file);
    std::size_t checked = 0;
    for (const Shown& shown : all) {
        if (shown.mChurch.has_value()) {
            continue;
        }
        SCOPED_TRACE(shown.mName);
        const std::optional<FacadeMesh> mesh = Made(*file, shown, LevelOfDetail::Simpler);
        ASSERT_TRUE(mesh.has_value());
        const auto& part = std::get<std::string>(shown.mFacts.Get("building.part"));
        const auto& amenity = std::get<std::string>(shown.mFacts.Get("building.amenity"));
        const auto [street, courtyard] = DormersOf(*mesh, shown);
        if (part != "main_building" && amenity == "none") {
            EXPECT_EQ(ChimneysOf(*mesh), 0U);
            EXPECT_EQ(street + courtyard, 0U);
            ++checked;
            continue;
        }
        EXPECT_EQ(ChimneysOf(*mesh), 2U);
        const RoofKind roof = shown.mBuilding.mRoof;
        if (amenity != "none") {
            EXPECT_EQ(street + courtyard, 0U);
        } else if (roof == RoofKind::SteepToStreet) {
            ExpectSteepRoofDormers(*mesh, shown);
        } else {
            EXPECT_GT(street, 0U);
            EXPECT_EQ(courtyard > 0, shown.mKind != "villas");
        }
        ++checked;
    }
    EXPECT_EQ(checked, all.size() - 1);

    std::size_t steep = 0;
    std::size_t withBays = 0;
    std::size_t withBalconies = 0;
    for (const double widthM : {12.0, 13.0, 13.8, 14.5, 16.2, 18.0, 21.0, 24.0, 27.5, 30.0}) {
        for (const bool corner : {false, true}) {
            if (corner && widthM < 13.8) {
                continue;
            }
            for (std::size_t number = 0; number < 6; ++number) {
                const Asked asked{
                    .mName = std::format("tenement {} m{}, {}", widthM, corner ? ", corner" : "",
                                         number),
                    .mKind = "tenements",
                    .mWidthM = widthM,
                    .mDepthM = 12.5,
                    .mSides = corner ? std::vector<EdgeSide>{EdgeSide::Street, EdgeSide::SharedWall,
                                                             EdgeSide::Other, EdgeSide::Street}
                                     : ExampleBuildings::kRowHouse,
                    .mStoreys = 4,
                    .mRoof = RoofKind::SteepToStreet,
                    .mRank = "middle_sized_town",
                    .mCorner = corner};
                const Shown shown = GruenderzeitBuildings::MakeOnLot(*file, asked, number);
                SCOPED_TRACE(shown.mName);
                ASSERT_EQ(shown.mBuilding.mRoof, RoofKind::SteepToStreet);
                const std::optional<FacadeMesh> mesh = Made(*file, shown, LevelOfDetail::Simpler);
                ASSERT_TRUE(mesh.has_value());
                ExpectSteepRoofDormers(*mesh, shown);
                EXPECT_EQ(ChimneysOf(*mesh), 2U);
                withBays += HasBay(*mesh) ? 1U : 0U;
                withBalconies += HasColour(*mesh, "railing") ? 1U : 0U;
                ++steep;
            }
        }
    }
    EXPECT_EQ(steep, (10U + 8U) * 6U);
    EXPECT_GT(withBays, 10U);
    EXPECT_GT(withBalconies, 10U);
}

// A corner tenement stands along both streets, as an L. The side at the south has its dormers in
// line with the windows too, and the two sides at the courtyard have the chimneys: 17.5 m have room
// for two, 8.2 m for one.
TEST(GruenderzeitBuildings, GivesACornerTenementAlongBothStreetsDormersAboveItsWindows) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    for (std::size_t number = 0; number < 12; ++number) {
        const Asked asked{.mName = std::format("corner tenement {}", number),
                          .mKind = "tenements",
                          .mWidthM = 20.7,
                          .mDepthM = 30.0,
                          .mStoreys = 4,
                          .mRoof = RoofKind::SteepToStreet,
                          .mRank = "middle_sized_town",
                          .mCorner = true};
        Shown shown = GruenderzeitBuildings::MakeOnLot(*file, asked, number);
        SCOPED_TRACE(shown.mName);
        using SkeletonOutlines::At;
        shown.mBuilding.mOutline = {At(0.0, 0.0),   At(20.7, 0.0),  At(20.7, 12.5),
                                    At(12.5, 12.5), At(12.5, 30.0), At(0.0, 30.0)};
        shown.mBuilding.mSides = {EdgeSide::Street, EdgeSide::SharedWall, EdgeSide::Other,
                                  EdgeSide::Other,  EdgeSide::SharedWall, EdgeSide::Street};
        const std::optional<FacadeMesh> mesh = Made(*file, shown, LevelOfDetail::Simpler);
        ASSERT_TRUE(mesh.has_value());
        ExpectSteepRoofDormers(*mesh, shown);
        EXPECT_EQ(ChimneysOf(*mesh), 3U);
    }
}

// The wings of a court stand between its Main Building and its rear building, so only the two
// short sides of their roof are free, and each gets a chimney, in each District Kind.
TEST(GruenderzeitBuildings, GivesTheWingsOfACourtTwoChimneysInEachDistrictKind) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    for (const std::string kind : {"tenements", "rows", "villas"}) {
        const Asked wing{.mName = kind + " court wing",
                         .mKind = kind,
                         .mPart = "side_wing",
                         .mAmenity = "court",
                         .mWidthM = 14.0,
                         .mDepthM = 7.0,
                         .mSides = {EdgeSide::SharedWall, EdgeSide::Other, EdgeSide::SharedWall,
                                    EdgeSide::Other},
                         .mRank = "big_city"};
        Shown shown = GruenderzeitBuildings::MakeOnLot(*file, wing, 0);
        shown.mPlace = EraBuildings::BuildingPlace(0);
        const std::optional<FacadeMesh> mesh = Made(*file, shown, LevelOfDetail::Simpler);
        ASSERT_TRUE(mesh.has_value());
        EXPECT_EQ(ChimneysOf(*mesh), 2U) << kind;
    }
}

// A villa has two chimneys whatever its width and its depth, also where they differ by only 0.5 m
// and its ridge is as short.
TEST(GruenderzeitBuildings, GivesAFreeVillaOfEveryWidthAndDepthTwoChimneys) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    for (const double widthM : {12.0, 13.5, 15.0, 17.0}) {
        for (const double depthM : {11.0, 12.5, 14.0, 16.0}) {
            for (const RoofKind roof : {RoofKind::Hipped, RoofKind::Mansard}) {
                const Shown villa =
                    GruenderzeitBuildings::MakeOnLot(*file,
                                                     {.mName = "villa",
                                                      .mKind = "villas",
                                                      .mWidthM = widthM,
                                                      .mDepthM = depthM,
                                                      .mSides = ExampleBuildings::StreetFirst(4),
                                                      .mRoof = roof,
                                                      .mRank = "small_town"},
                                                     0);
                const std::optional<FacadeMesh> mesh = Made(*file, villa, LevelOfDetail::Simpler);
                ASSERT_TRUE(mesh.has_value());
                EXPECT_EQ(ChimneysOf(*mesh), 2U)
                    << widthM << " x " << depthM << " m, "
                    << (roof == RoofKind::Hipped ? "hipped" : "mansard");
            }
        }
    }
}

// ---- Cornices

// The cornice of a tenement runs along the whole wall at the street, also above its bays.
TEST(GruenderzeitBuildings, RunsTheCorniceOfATenementAlongTheWholeFrontAboveItsBays) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    std::size_t withBays = 0;
    for (std::size_t number = 0; number < 40; ++number) {
        const Shown front = Front(*file, "tenements", number, 4);
        const std::optional<FacadeMesh> mesh = Made(*file, front, LevelOfDetail::Simpler);
        ASSERT_TRUE(mesh.has_value());
        withBays += HasBay(*mesh) ? 1U : 0U;
        EXPECT_NEAR(CorniceLengthM(*mesh, 0.45, front.mBuilding.mEavesM), WidthOf("tenements"),
                    0.01)
            << number;
    }
    EXPECT_GT(withBays, 5U);
}

// The cornice of a row house, and of a villa with a mansard, runs along the whole wall at the
// street, also above its bays, which end flat under it and keep the window of each storey above
// the ground floor.
TEST(GruenderzeitBuildings, RunsTheCorniceOfRowsAndOfAVillaWithAMansardOnAboveTheirBays) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    std::size_t bays = 0;
    std::size_t checked = 0;
    for (const auto& [kind, corniceM] : {std::pair{"rows", 0.45}, std::pair{"villas", 0.3}}) {
        for (const int storeys : {2, 3}) {
            for (std::size_t number = 0; number < 40; ++number) {
                if (RoofOf(kind, number) != RoofKind::Mansard && kind == std::string("villas")) {
                    continue;
                }
                SCOPED_TRACE(std::format("{}, {} storeys, {}", kind, storeys, number));
                const Shown front = Front(*file, kind, number, storeys);
                const std::optional<FacadeMesh> mesh = Made(*file, front, LevelOfDetail::Simpler);
                ASSERT_TRUE(mesh.has_value());
                EXPECT_NEAR(CorniceLengthM(*mesh, corniceM, front.mBuilding.mEavesM), WidthOf(kind),
                            0.01);
                for (const auto& [leftCm, rows] : BayWindowsOf(*mesh)) {
                    EXPECT_EQ(rows.size(), static_cast<std::size_t>(storeys - 1)) << leftCm;
                    ++bays;
                }
                ++checked;
            }
        }
    }
    EXPECT_EQ(checked, 2U * 40U + (2U * 20U));
    EXPECT_GT(bays, 40U);
}

// The cornice of a villa lies right under the eaves of a mansard, and under the hipped roof, which
// hangs down past the wall, rather than in it. Under a hipped roof the bay takes its place, and
// under a mansard the cornice runs on above it.
TEST(GruenderzeitBuildings, KeepsTheCorniceOfAVillaBelowItsHippedRoof) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    constexpr double kBayM = 2.9;
    for (std::size_t number = 0; number < 4; ++number) {
        SCOPED_TRACE(number);
        const Shown villa = Front(*file, "villas", number, 2);
        const std::optional<FacadeMesh> mesh = Made(*file, villa, LevelOfDetail::Simpler);
        ASSERT_TRUE(mesh.has_value());
        const double eavesM = villa.mBuilding.mEavesM;
        const bool hipped = villa.mBuilding.mRoof == RoofKind::Hipped;
        const double lengthM = WidthOf("villas") - kBayM;
        EXPECT_NEAR(CorniceLengthM(*mesh, 0.3, eavesM), hipped ? 0.0 : WidthOf("villas"), 0.01);
        EXPECT_NEAR(CorniceLengthM(*mesh, 0.3, eavesM - 0.3), hipped ? lengthM : 0.0, 0.01);
    }
}

// ---- Storeys

// The windows of a storey stand in one row, but for the tall window of a balcony, so a front has
// as many rows as it has storeys.
TEST(GruenderzeitBuildings, GivesAFrontAsManyRowsOfWindowsAsStoreysWhateverItsHeights) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    int checked = 0;
    for (const std::string kind : {"tenements", "rows", "villas"}) {
        for (const int storeys : {1, 2, 3, 4, 5}) {
            for (const auto& heightsM :
                 {std::pair{3.9, 3.5}, std::pair{3.6, 3.4}, std::pair{4.4, 3.2},
                  std::pair{3.4, 3.4}, std::pair{4.2, 4.0}}) {
                // Several numbers, so that fronts with and without bays and balconies are among
                // them.
                for (std::size_t number = 0; number < 6; ++number) {
                    const Shown front = Front(*file, kind, number, storeys, heightsM);
                    SCOPED_TRACE(std::format("{}, {} storeys, {} m and {} m, {}", kind, storeys,
                                             heightsM.first, heightsM.second, number));
                    const std::optional<FacadeMesh> mesh =
                        Made(*file, front, LevelOfDetail::Simpler);
                    ASSERT_TRUE(mesh.has_value());
                    const double windowM = EraBuildings::LookOf(*file, front).mWindowHeightM;
                    EXPECT_EQ(static_cast<int>(RowsOfWindows(*mesh, front, windowM).size()),
                              storeys);
                    const std::vector<int> perStorey = WindowsPerStorey(*mesh, front);
                    EXPECT_EQ(std::ranges::count(perStorey, 0), 0);
                    ++checked;
                }
            }
        }
    }
    EXPECT_EQ(checked, 450);
}

// ---- Meshes

TEST(GruenderzeitBuildings, MakesEveryBuildingOfTheToolClosedWithOnlyGoodTrianglesInEveryLevel) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::vector<Shown> all = GruenderzeitBuildings::All(*file);
    ASSERT_EQ(all.size(), 47U);
    std::size_t made = 0;
    for (const Shown& shown : all) {
        for (const LevelOfDetail detail : kLevels) {
            const std::optional<FacadeMesh> mesh = Made(*file, shown, detail);
            ASSERT_TRUE(mesh.has_value());
            ExpectClosed(*file, shown, detail, *mesh, *mesh);
            ++made;
        }
    }
    EXPECT_EQ(made, all.size() * kLevels.size());
}

} // namespace
