#include "unit/Facades/GruenderzeitBuildings.hpp"

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Church.hpp"
#include "Facades/Facade.hpp"
#include "Roofs/RoofProfiles.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Buildings/MeshChecks.hpp"
#include "unit/Facades/ChurchChecks.hpp"
#include "unit/Facades/EraBuildingChecks.hpp"
#include "unit/Facades/EraBuildings.hpp"
#include "unit/Facades/FacadeChecks.hpp"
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
#include <vector>

// The look of the buildings of the Gründerzeit, as the Rule File that ships says it.

namespace {

using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::ChurchBody;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::RoofKind;
using CityGrammar::Detail::RuleFile;
using EraBuildingChecks::Colour;
using EraBuildingChecks::DoorWidthsM;
using EraBuildingChecks::ExpectColours;
using EraBuildingChecks::ExpectShare;
using EraBuildingChecks::Fact;
using EraBuildingChecks::Find;
using EraBuildingChecks::Made;
using EraBuildingChecks::NameOf;
using EraBuildingChecks::Seen;
using EraBuildingChecks::SouthFacesOf;
using EraBuildingChecks::WindowsPerStorey;
using EraBuildings::Asked;
using EraBuildings::Shown;

constexpr std::array kLevels{LevelOfDetail::Full, LevelOfDetail::Simpler,
                             LevelOfDetail::WallsAndRoofs};

// The shipped Rule File, or none after a mistake that the test reports.
std::optional<RuleFile> Shipped() {
    return RuleFileChecks::ReadBuiltInOfEra("Gründerzeit");
}

// The width of the fronts of each District Kind that the tests make: a tenement, and a row house
// at a corner, with a wall at the street long enough for two bays or the balconies, and a villa
// long enough for one bay.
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
    const double baseM = Fact(house, "building.base_height");
    const double atticM =
        house.mBuilding.mEavesM - baseM - Fact(house, "building.ground_floor_height") -
        (Fact(house, "building.storey_height") * (Fact(house, "building.storeys") - 1.0));
    const auto [groundFloorM, storeyM] = heightsM.value_or(std::pair{
        Fact(house, "building.ground_floor_height"), Fact(house, "building.storey_height")});
    const double eavesM =
        baseM + groundFloorM + (storeyM * static_cast<double>(storeys - 1)) + atticM;
    house.mFacts.Set("building.storeys", static_cast<double>(storeys));
    house.mFacts.Set("building.ground_floor_height", groundFloorM);
    house.mFacts.Set("building.storey_height", storeyM);
    house.mFacts.Set("building.eaves_height", eavesM);
    house.mBuilding.mEavesM = eavesM;
    return house;
}

bool Has(const FacadeMesh& mesh, std::string_view colour) {
    return std::ranges::any_of(
        mesh.mParts, [&](const FacadePart& part) { return part.mColour == Colour(colour); });
}

// Whether a window of `mesh` stands in front of the wall that looks south, as only those of a bay
// do: a balcony's window lies on the wall.
bool HasBay(const FacadeMesh& mesh) {
    for (const FacadePart& part : mesh.mParts) {
        if (part.mColour != Colour("glass")) {
            continue;
        }
        for (std::size_t p = part.mFirstPoint; p < part.mFirstPoint + part.mPointCount; ++p) {
            if (mesh.mPoints[p].mPosition[2] > 0.5F) {
                return true;
            }
        }
    }
    return false;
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
                balconies += Has(*mesh, "railing") ? 1U : 0U;
            } else {
                EXPECT_FALSE(Has(*mesh, "railing")) << number;
            }
            // Tin on top exactly of a mansard in slate, and tar exactly of a roof steep to the
            // street.
            const RoofKind roof = front.mBuilding.mRoof;
            const bool slateMansard =
                roof == RoofKind::Mansard && NameOf(look.mRoofColour) == "slate";
            EXPECT_EQ(Has(*mesh, "tin"), slateMansard) << number;
            EXPECT_EQ(Has(*mesh, "tar"), roof == RoofKind::SteepToStreet) << number;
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
                EXPECT_FALSE(Has(*mesh, "railing")) << number << ", " << storeys;
            } else {
                withBalconies += Has(*mesh, "railing") ? 1U : 0U;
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
        EXPECT_FALSE(Has(*mesh, "railing")) << number;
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

// Two chimneys on every front and public building, none on a side wing or rear building; dormers
// at the street on a mansard and a gabled or hipped roof, and at the courtyard but on a villa.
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
            // The ridge of a roof steep to the street on a front 12.5 m deep lies lower than the
            // ridge of a dormer would, so it has none; see the pull request.
            EXPECT_EQ(courtyard, 0U);
        } else {
            EXPECT_GT(street, 0U);
            EXPECT_EQ(courtyard > 0, shown.mKind != "villas");
        }
        ++checked;
    }
    EXPECT_EQ(checked, all.size() - 1);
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
                    std::set<long> rows;
                    for (const Seen& pane : SouthFacesOf(*mesh, Colour("glass"))) {
                        const bool tall = pane.mTopM - pane.mBottomM > windowM;
                        if (pane.mTopM < front.mBuilding.mEavesM && !tall) {
                            rows.insert(std::lround(pane.mBottomM * 100.0));
                        }
                    }
                    EXPECT_EQ(static_cast<int>(rows.size()), storeys);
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
    std::size_t closed = 0;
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
                // Only the bodies that MakeChurchBodies calls closed have to be.
                int closedBodies = 0;
                for (const ChurchBody& body : CityGrammar::Detail::MakeChurchBodies(
                         EraBuildings::ChurchOf(*file, shown), detail)) {
                    if (body.mClosed) {
                        EXPECT_EQ(ChurchChecks::ClosedFaultOf(body), "") << shown.mName;
                        ++closedBodies;
                    }
                }
                EXPECT_GT(closedBodies, 0) << shown.mName;
            } else {
                // The walls and roof, closed but at the bottom of the walls.
                BuildingMesh asBuilding;
                asBuilding.mPoints = mesh->mPoints;
                asBuilding.mTriangles = mesh->mTriangles;
                EXPECT_EQ(MeshChecks::FaultOf(asBuilding, shown.mBuilding), "") << shown.mName;
            }
            ++closed;
        }
    }
    EXPECT_EQ(closed, all.size());
}

} // namespace
