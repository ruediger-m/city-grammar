#include "unit/Facades/ContemporaryBuildings.hpp"

#include "Buildings/BuildingMesh.hpp"
#include "Facades/Facade.hpp"
#include "Rules/BuildingLook.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Buildings/MeshChecks.hpp"
#include "unit/Facades/FacadeChecks.hpp"
#include "unit/Facades/LookChecks.hpp"
#include "unit/Facades/WholeBuildings.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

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

// The look of the buildings of apartment estates, the inner city and the village edge, as the Rule
// File of the Contemporary Era that ships says it.

namespace {

using CityGrammar::Result;
using CityGrammar::Detail::BuildingLook;
using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::EdgeSide;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::RuleFile;
using ContemporaryBuildings::Asked;
using ContemporaryBuildings::PairSide;
using ContemporaryBuildings::Shown;
using LookChecks::Colour;
using LookChecks::DoorWidthsM;
using LookChecks::ExpectColours;
using LookChecks::ExpectShare;
using LookChecks::HasColour;
using LookChecks::kLevels;
using LookChecks::NameOf;
using LookChecks::Seen;
using LookChecks::SouthFacesOf;

// The shipped Rule File, or none after a mistake that the test reports.
std::optional<RuleFile> Shipped() {
    return RuleFileChecks::ReadBuiltInOfEra("Contemporary");
}

// The mesh of `shown` in `detail`, or none after a failure that the test reports.
std::optional<FacadeMesh> MeshOrFailure(const RuleFile& file, const Shown& shown,
                                        LevelOfDetail detail = LevelOfDetail::Simpler) {
    return LookChecks::MeshOrFailure(ContemporaryBuildings::MeshOf(file, shown, detail),
                                     shown.mName);
}

double Fact(const Shown& shown, std::string_view name) {
    return LookChecks::Fact(shown.mFacts, name);
}

std::vector<int> WindowsPerStorey(const FacadeMesh& simpler, const Shown& shown) {
    return LookChecks::WindowsPerStorey(simpler, shown.mFacts, shown.mBuilding.mEavesM);
}

// The number of balconies of `simpler`, a mesh of the level LevelOfDetail::Simpler, where each is
// one box of `railing`: five faces of two triangles each.
std::size_t Balconies(const FacadeMesh& simpler) {
    std::size_t triangles = 0;
    for (const FacadePart& part : simpler.mParts) {
        if (part.mColour == Colour("railing")) {
            triangles += part.mTriangleCount;
        }
    }
    return triangles / 10;
}

// Whether `mesh` reaches more than a metre above the eaves of `shown`, which has a flat roof: only
// a floor that is set back does.
bool HasSetBackFloor(const FacadeMesh& mesh, const Shown& shown) {
    return std::ranges::any_of(mesh.mPoints, [&](const auto& point) {
        return static_cast<double>(point.mPosition[1]) > shown.mBuilding.mEavesM + 1.0;
    });
}

// The building of ContemporaryBuildings::All called `name`.
const Shown* Find(const std::vector<Shown>& all, std::string_view name) {
    const auto found = std::ranges::find(all, name, &Shown::mName);
    return found != all.end() ? &*found : nullptr;
}

// The building of `asked`, at the place of the building numbered `number`, of `storeys`, with the
// heights `groundFloorM` and `storeyM` when they are above 0, and else those of its `placement`.
Shown WithStoreys(const RuleFile& file, Asked asked, std::size_t number, int storeys,
                  double groundFloorM = 0.0, double storeyM = 0.0) {
    asked.mStoreys = storeys;
    Shown shown = ContemporaryBuildings::Make(file, asked, 0);
    EXPECT_EQ(Fact(shown, "building.storeys"), storeys) << asked.mName;
    shown.mPlace = WholeBuildings::BuildingPlace(number);
    if (groundFloorM > 0.0) {
        const double baseM = Fact(shown, "building.base_height");
        const double eavesM = baseM + groundFloorM + (storeyM * static_cast<double>(storeys - 1));
        shown.mFacts.Set("building.ground_floor_height", groundFloorM);
        shown.mFacts.Set("building.storey_height", storeyM);
        shown.mFacts.Set("building.eaves_height", eavesM);
        shown.mBuilding.mEavesM = eavesM;
    }
    return shown;
}

// A building of apartments or of the inner city, `kind`, 22 m along the street and 14 m deep,
// free on all sides.
Asked FreeBuilding(const std::string& kind, int storeys) {
    return {.mName = kind,
            .mKind = kind,
            .mRank = ContemporaryBuildings::RankFor(kind, storeys),
            .mWidthM = 22.0,
            .mDepthM = 14.0};
}

// A house of the village edge, 12 m along the street and 10 m deep, in a village.
Asked VillageEdgeHouse() {
    return {.mName = "house",
            .mKind = "village_edge",
            .mRank = "village",
            .mWidthM = 12.0,
            .mDepthM = 10.0};
}

// The weights of the ticket for the walls and roofs of apartments and the inner city, and of every
// school and kindergarten.
const std::map<std::string, double> kApartmentWalls = {{"white", 6}, {"cream", 2}, {"sand", 2},
                                                       {"brick", 2}, {"grey", 2},  {"ochre", 1}};
const std::map<std::string, double> kApartmentRoofs = {{"planted", 4}, {"gravel", 1}};

// ---- Shares

TEST(ContemporaryBuildings, GivesTheSharesOfTheTicketOver2000BuildingsOfApartmentsAndInnerCity) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    constexpr std::size_t kBuildings = 2000;
    for (const std::string kind : {"apartments", "inner_city"}) {
        SCOPED_TRACE(kind);
        // Of 4 and 5 storeys, which can all have a floor that is set back.
        std::size_t dark = 0;
        std::size_t setBack = 0;
        std::map<std::size_t, std::size_t> walls;
        std::map<std::size_t, std::size_t> roofs;
        const Shown four = WithStoreys(*file, FreeBuilding(kind, 4), 0, 4);
        const Shown five = WithStoreys(*file, FreeBuilding(kind, 5), 0, 5);
        for (std::size_t number = 0; number < kBuildings; ++number) {
            Shown shown = number % 2 == 0 ? four : five;
            shown.mPlace = WholeBuildings::BuildingPlace(number);
            const std::optional<FacadeMesh> mesh = MeshOrFailure(*file, shown);
            ASSERT_TRUE(mesh.has_value());
            const BuildingLook look = ContemporaryBuildings::LookOf(*file, shown);
            ++walls[look.mWallColour];
            ++roofs[look.mRoofColour];
            dark += NameOf(look.mFrameColour) == "dark_frame" ? 1U : 0U;
            const bool raised = HasSetBackFloor(*mesh, shown);
            EXPECT_EQ(raised, look.mSetBackFloorM == 2.2) << number;
            setBack += raised ? 1U : 0U;
            // The frames are those of the look, and no other.
            EXPECT_TRUE(HasColour(*mesh, NameOf(look.mFrameColour))) << number;
            EXPECT_FALSE(HasColour(*mesh, look.mFrameColour == Colour("dark_frame")
                                              ? "white_frame"
                                              : "dark_frame") &&
                         !raised)
                << number;
        }
        ExpectShare(dark, kBuildings, 75.0, "dark frames");
        ExpectShare(setBack, kBuildings, 55.0, "floors that are set back");
        ExpectColours(walls, kBuildings, kApartmentWalls, "walls");
        ExpectColours(roofs, kBuildings, kApartmentRoofs, "roofs");
        // A building of 3 storeys never has one.
        const Shown three = WithStoreys(*file, FreeBuilding(kind, 3), 0, 3);
        for (std::size_t number = 0; number < 200; ++number) {
            Shown shown = three;
            shown.mPlace = WholeBuildings::BuildingPlace(number);
            const std::optional<FacadeMesh> mesh = MeshOrFailure(*file, shown);
            ASSERT_TRUE(mesh.has_value());
            EXPECT_FALSE(HasSetBackFloor(*mesh, shown)) << number;
        }
    }
}

TEST(ContemporaryBuildings, GivesTheSharesOfTheTicketOver2000HousesOfTheVillageEdge) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    constexpr std::size_t kHouses = 2000;
    const std::map<std::string, double> wallTable = {{"white", 12}, {"cream", 6}, {"grey", 2},
                                                     {"ochre", 2},  {"sand", 2},  {"brown_wood", 2},
                                                     {"blue", 1}};
    const std::map<std::string, double> roofTable = {{"anthracite", 4}, {"red", 4}, {"brown", 2}};
    std::size_t solar = 0;
    std::map<std::size_t, std::size_t> walls;
    std::map<std::size_t, std::size_t> roofs;
    const Shown house = WithStoreys(*file, VillageEdgeHouse(), 0, 2);
    for (std::size_t number = 0; number < kHouses; ++number) {
        Shown shown = house;
        shown.mPlace = WholeBuildings::BuildingPlace(number);
        // On a Lot of its own, because the colour of the roof is rolled once per Pair.
        shown.mPlace.mLot = number;
        const std::optional<FacadeMesh> mesh = MeshOrFailure(*file, shown);
        ASSERT_TRUE(mesh.has_value());
        const BuildingLook look = ContemporaryBuildings::LookOf(*file, shown);
        ++walls[look.mWallColour];
        ++roofs[look.mRoofColour];
        EXPECT_EQ(NameOf(look.mFrameColour), "white_frame") << number;
        solar += HasColour(*mesh, "solar") ? 1U : 0U;
    }
    ExpectShare(solar, kHouses, 50.0, "solar panels");
    ExpectColours(walls, kHouses, wallTable, "walls");
    ExpectColours(roofs, kHouses, roofTable, "roofs");
}

TEST(ContemporaryBuildings, NeverGivesASchoolOrAKindergartenBalconiesShopsOrAFloorThatIsSetBack) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    std::size_t checked = 0;
    for (const std::string kind : {"apartments", "inner_city", "village_edge"}) {
        for (const auto& [amenity, storeys] :
             {std::pair{"school", 3}, std::pair{"kindergarten", 2}}) {
            // The village edge has no school.
            if (kind == "village_edge" && std::string_view(amenity) == "school") {
                continue;
            }
            SCOPED_TRACE(std::format("{} of {}", amenity, kind));
            const Asked asked{.mName = amenity,
                              .mKind = kind,
                              .mRank = "big_city",
                              .mAmenity = amenity,
                              .mWidthM = 30.0,
                              .mDepthM = 18.0,
                              .mSides = {CityGrammar::Detail::EdgeSide::Street,
                                         CityGrammar::Detail::EdgeSide::Other,
                                         CityGrammar::Detail::EdgeSide::Other,
                                         CityGrammar::Detail::EdgeSide::Other},
                              .mLotWidthM = 54.0};
            // Even with more storeys than Placement gives, so that a floor could be set back.
            const Shown building = WithStoreys(*file, asked, 0, storeys);
            Shown taller = building;
            taller.mFacts.Set("building.storeys", 4.0);
            for (std::size_t number = 0; number < 50; ++number) {
                for (Shown shown : {building, taller}) {
                    shown.mPlace = WholeBuildings::BuildingPlace(number);
                    const std::optional<FacadeMesh> mesh = MeshOrFailure(*file, shown);
                    ASSERT_TRUE(mesh.has_value());
                    EXPECT_EQ(Balconies(*mesh), 0U) << number;
                    EXPECT_FALSE(HasSetBackFloor(*mesh, shown)) << number;
                    const BuildingLook look = ContemporaryBuildings::LookOf(*file, shown);
                    EXPECT_EQ(look.mSetBackFloorM, 0.0) << number;
                    EXPECT_EQ(NameOf(look.mFrameColour), "dark_frame") << number;
                    EXPECT_EQ(look.mEavesOverhangM, 0.0) << number;
                    EXPECT_EQ(look.mPlinthHeightM, 0.0) << number;
                    EXPECT_EQ(look.mWindowWidthM, 1.3) << number;
                    EXPECT_EQ(look.mWindowHeightM, 2.25) << number;
                    EXPECT_EQ(look.mWindowSillM, 0.15) << number;
                    EXPECT_TRUE(kApartmentWalls.contains(std::string(NameOf(look.mWallColour))));
                    EXPECT_TRUE(kApartmentRoofs.contains(std::string(NameOf(look.mRoofColour))));
                    // No shops: every pane at the street is as wide as a window's.
                    for (const Seen& pane : SouthFacesOf(*mesh, Colour("glass"))) {
                        EXPECT_LT(pane.mRightM - pane.mLeftM, 1.3) << number;
                    }
                    ++checked;
                }
            }
        }
    }
    EXPECT_EQ(checked, 500U);
}

// ---- One building of each row of the table

TEST(ContemporaryBuildings, GivesOneBuildingOfEachRowItsColoursWindowsInEachStoreyAndItsDoor) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::vector<Shown> all = ContemporaryBuildings::All(*file);
    struct Row {
        std::string_view mName;
        std::string_view mWalls;
        std::string_view mRoof;
        std::string_view mFrames;
        double mEavesM;
        double mWindowWidthM;
        double mWindowHeightM;
        double mWindowSillM;
        std::vector<int> mWindows;
        std::vector<double> mDoorsM;
        std::size_t mBalconies;
    };
    // 22 m at the street: 7 windows 3.1 m apart, the door in place of the middle one, or between
    // two shop windows. In each storey above the ground floor a balcony at every second window:
    // 4 of 7 in the yard and 2 of 3 on each side of 14 m. A house 14 m wide: its door between two
    // windows, 4 windows above, and no balconies. A garage: the gateway fills its wall but 0.35 m,
    // in its frame. A school 62 m long: 20 windows, and in the ground floor 9 on each side of the
    // door. The colours are those that the rolls of ShippedBuildings::kSeed give each building, one
    // of its row of the ticket. The ticket gives a garage no frames, so its frames go unchecked.
    const std::vector<Row> rows = {
        {"apartments, free, 22 m, 4 storeys, set back",
         "sand",
         "gravel",
         "white_frame",
         0.0,
         1.3,
         2.25,
         0.15,
         {6, 7, 7, 7},
         {1.6},
         24},
        {"inner city, free, 22 m, 4 storeys",
         "brick",
         "planted",
         "dark_frame",
         0.0,
         1.3,
         2.25,
         0.15,
         {2, 7, 7, 7},
         {1.6},
         24},
        {"village edge, house 14 x 12 m, 2 storeys",
         "white",
         "red",
         "white_frame",
         0.5,
         1.3,
         1.4,
         0.8,
         {2, 4},
         {1.6},
         0},
        {"village edge, garage 1",
         "white",
         "planted",
         "",
         0.0,
         0.0,
         0.0,
         0.0,
         {0},
         {2.93, 2.65},
         0},
        {"school", "ochre", "gravel", "dark_frame", 0.0, 1.3, 2.25, 0.15, {18, 20, 20}, {1.6}, 0},
        {"kindergarten", "sand", "gravel", "dark_frame", 0.0, 1.3, 2.25, 0.15, {8, 9}, {1.6}, 0},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.mName);
        const Shown* shown = Find(all, row.mName);
        ASSERT_NE(shown, nullptr);
        const BuildingLook look = ContemporaryBuildings::LookOf(*file, *shown);
        EXPECT_EQ(NameOf(look.mWallColour), row.mWalls);
        EXPECT_EQ(NameOf(look.mRoofColour), row.mRoof);
        if (!row.mFrames.empty()) {
            EXPECT_EQ(NameOf(look.mFrameColour), row.mFrames);
        }
        EXPECT_EQ(look.mGroundFloorColour, look.mWallColour);
        EXPECT_EQ(look.mEavesOverhangM, row.mEavesM);
        EXPECT_EQ(look.mPlinthHeightM, 0.0);
        if (row.mWindowWidthM > 0.0) {
            EXPECT_EQ(look.mWindowWidthM, row.mWindowWidthM);
            EXPECT_EQ(look.mWindowHeightM, row.mWindowHeightM);
            EXPECT_EQ(look.mWindowSillM, row.mWindowSillM);
        }
        const std::optional<FacadeMesh> mesh = MeshOrFailure(*file, *shown);
        ASSERT_TRUE(mesh.has_value());
        EXPECT_EQ(WindowsPerStorey(*mesh, *shown), row.mWindows);
        EXPECT_EQ(DoorWidthsM(*mesh), row.mDoorsM);
        EXPECT_TRUE(HasColour(*mesh, row.mWalls));
        EXPECT_TRUE(HasColour(*mesh, row.mRoof));
        EXPECT_EQ(Balconies(*mesh), row.mBalconies);
    }
}

// A garage at the village edge is white with a planted roof, whatever its rolls.
TEST(ContemporaryBuildings, GivesEveryGarageWhiteWallsAndAPlantedRoofWithoutEaves) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::vector<Shown> all = ContemporaryBuildings::All(*file);
    const Shown* garage = Find(all, "village edge, garage 1");
    ASSERT_NE(garage, nullptr);
    for (std::size_t number = 0; number < 100; ++number) {
        Shown shown = *garage;
        shown.mPlace = WholeBuildings::BuildingPlace(number);
        const BuildingLook look = ContemporaryBuildings::LookOf(*file, shown);
        EXPECT_EQ(NameOf(look.mWallColour), "white") << number;
        EXPECT_EQ(NameOf(look.mRoofColour), "planted") << number;
        EXPECT_EQ(look.mEavesOverhangM, 0.0) << number;
        EXPECT_EQ(look.mPlinthHeightM, 0.0) << number;
    }
}

// Both halves of a pair of semi-detached houses have one roof colour, and each its own walls.
TEST(ContemporaryBuildings, GivesBothHalvesOfAPairTheSameRoofColour) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::vector<Shown> all = ContemporaryBuildings::All(*file);
    const Shown* west = Find(all, "village edge, semi-detached house, west, 2 storeys");
    const Shown* east = Find(all, "village edge, semi-detached house, east, 2 storeys");
    ASSERT_NE(west, nullptr);
    ASSERT_NE(east, nullptr);
    EXPECT_EQ(ContemporaryBuildings::LookOf(*file, *west).mRoofColour,
              ContemporaryBuildings::LookOf(*file, *east).mRoofColour);
    std::set<std::size_t> roofs;
    std::size_t otherWalls = 0;
    for (std::size_t pair = 0; pair < 200; ++pair) {
        Shown first = *west;
        Shown second = *east;
        first.mPlace = ContemporaryBuildings::AttemptPlace(0, pair, PairSide::First);
        second.mPlace = ContemporaryBuildings::AttemptPlace(1, pair, PairSide::Second);
        const BuildingLook firstLook = ContemporaryBuildings::LookOf(*file, first);
        const BuildingLook secondLook = ContemporaryBuildings::LookOf(*file, second);
        EXPECT_EQ(firstLook.mRoofColour, secondLook.mRoofColour) << pair;
        roofs.insert(firstLook.mRoofColour);
        otherWalls += firstLook.mWallColour != secondLook.mWallColour ? 1U : 0U;
    }
    EXPECT_EQ(roofs.size(), 3U);
    EXPECT_GT(otherWalls, 50U);
}

// ---- Balconies

TEST(ContemporaryBuildings, GivesEachDistrictKindItsBalconies) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::vector<Shown> all = ContemporaryBuildings::All(*file);
    // In each storey above the ground floor a balcony at every second window. The yard side of
    // 16 m has 5 windows, of 19 m 6 and of 25 m 8, and a free side of 14 m 4. The corner of the
    // inner city has walls of 11 m and 8 m to its yard, and the 8 m one has none. A small
    // apartment building has 7 windows on its yard side of 21 m and 3 on its sides of 13 m.
    for (const auto& [name, balconies] :
         {std::tuple{"apartments, free, 16 m, 2 storeys", 3 + 2 + 2},
          std::tuple{"apartments, free, 25 m, 5 storeys, set back", 4 * (4 + 2 + 2)},
          std::tuple{"apartments, in a row, 19 m, 4 storeys", 3 * (3 + 2)},
          std::tuple{"inner city, in a row, 16 m, 4 storeys", 3 * 3},
          std::tuple{"inner city, corner to the west, 5 storeys", 4 * 2},
          std::tuple{"village edge, small apartment building, 3 storeys", 2 * (4 + 2 + 2)},
          std::tuple{"village edge, small apartment building, 2 storeys", 4 + 2 + 2},
          std::tuple{"village edge, house 14 x 12 m, 2 storeys", 0},
          std::tuple{"village edge, semi-detached house, west, 2 storeys", 0}}) {
        const Shown* shown = Find(all, name);
        ASSERT_NE(shown, nullptr) << name;
        const std::optional<FacadeMesh> mesh = MeshOrFailure(*file, *shown);
        ASSERT_TRUE(mesh.has_value());
        EXPECT_EQ(Balconies(*mesh), static_cast<std::size_t>(balconies)) << name;
    }
}

// The yard side has as many windows in each storey as the street side has above its ground floor,
// one for each 3.1 m, with a balcony at every second one, which leaves a gap to that of a
// neighbour.
TEST(ContemporaryBuildings, GivesTheYardSideTheWindowsOfTheStreetSideAndABalconyAtEverySecond) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    for (const std::string kind : {"apartments", "inner_city"}) {
        // The lengths of the buildings of Placement, one for each other number of windows, 9 m
        // without a balcony and 31 m, which is halved.
        for (const auto& [lengthM, windows, balconies] :
             {std::tuple{9.0, 2, 0}, std::tuple{11.0, 3, 2}, std::tuple{14.0, 4, 2},
              std::tuple{16.0, 5, 3}, std::tuple{19.0, 6, 3}, std::tuple{22.0, 7, 4},
              std::tuple{25.0, 8, 4}, std::tuple{28.0, 9, 5}, std::tuple{31.0, 10, 6}}) {
            SCOPED_TRACE(std::format("{}, {} m", kind, lengthM));
            Asked asked = FreeBuilding(kind, 4);
            asked.mWidthM = lengthM;
            // Between neighbours, so that only the side to the south has balconies.
            asked.mSides = {EdgeSide::Other, EdgeSide::SharedWall, EdgeSide::Street,
                            EdgeSide::SharedWall};
            const Shown back = WithStoreys(*file, asked, 0, 4);
            const std::optional<FacadeMesh> yard = MeshOrFailure(*file, back);
            ASSERT_TRUE(yard.has_value());
            EXPECT_EQ(WindowsPerStorey(*yard, back), std::vector<int>(4, windows));
            EXPECT_EQ(Balconies(*yard), static_cast<std::size_t>(3 * balconies));
            const std::vector<Seen> railings = SouthFacesOf(*yard, Colour("railing"));
            EXPECT_EQ(railings.size(), static_cast<std::size_t>(3 * balconies));
            for (const Seen& railing : railings) {
                EXPECT_GT(railing.mLeftM, 0.1);
                EXPECT_LT(railing.mRightM, lengthM - 0.1);
            }
            asked.mSides = {EdgeSide::Street, EdgeSide::SharedWall, EdgeSide::Other,
                            EdgeSide::SharedWall};
            const Shown front = WithStoreys(*file, asked, 0, 4);
            const std::optional<FacadeMesh> street = MeshOrFailure(*file, front);
            ASSERT_TRUE(street.has_value());
            const std::vector<int> atStreet = WindowsPerStorey(*street, front);
            EXPECT_EQ(std::vector<int>(atStreet.begin() + 1, atStreet.end()),
                      std::vector<int>(3, windows));
        }
    }
}

// The widest house that Placement gives at the village edge is 14 x 12 m: no more than 12.5 m
// deep, so it has no balconies, whatever its rolls. A small apartment building of 21 x 13 m has.
TEST(ContemporaryBuildings, GivesTheSmallApartmentBuildingBalconiesButNotTheWidestHouse) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    Asked widest = VillageEdgeHouse();
    widest.mWidthM = 14.0;
    widest.mDepthM = 12.0;
    Asked flats = VillageEdgeHouse();
    flats.mWidthM = 21.0;
    flats.mDepthM = 13.0;
    flats.mLotWidthM = 27.0;
    flats.mCutFor = "small_apartment_building";
    for (const auto& [storeys, rank] :
         {std::pair{1, "village"}, std::pair{2, "village"}, std::pair{3, "small_town"}}) {
        flats.mRank = rank;
        for (std::size_t number = 0; number < 20; ++number) {
            const Shown house = WithStoreys(*file, widest, number, std::min(storeys, 2));
            const std::optional<FacadeMesh> houseMesh = MeshOrFailure(*file, house);
            ASSERT_TRUE(houseMesh.has_value());
            EXPECT_EQ(Balconies(*houseMesh), 0U) << storeys << " " << number;
            if (storeys == 1) {
                continue;
            }
            const Shown small = WithStoreys(*file, flats, number, storeys);
            const std::optional<FacadeMesh> smallMesh = MeshOrFailure(*file, small);
            ASSERT_TRUE(smallMesh.has_value());
            EXPECT_GT(Balconies(*smallMesh), 0U) << storeys << " " << number;
        }
    }
}

// ---- Storeys

TEST(ContemporaryBuildings, GivesEveryBuildingAsManyRowsOfWindowsAsStoreysWhateverItsHeights) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    int checked = 0;
    for (const auto& [kind, storeyCounts] :
         {std::pair{std::string("apartments"), std::vector<int>{2, 3, 4, 5, 6}},
          std::pair{std::string("inner_city"), std::vector<int>{2, 3, 4, 5, 6}},
          std::pair{std::string("village_edge"), std::vector<int>{1, 2, 3}}}) {
        const Asked asked = kind == "village_edge" ? VillageEdgeHouse() : FreeBuilding(kind, 4);
        for (const int storeys : storeyCounts) {
            for (const auto& [groundFloorM, storeyM] :
                 {std::pair{3.1, 3.0}, std::pair{2.9, 2.8}, std::pair{4.2, 3.0},
                  std::pair{2.6, 2.5}, std::pair{4.5, 3.6}}) {
                // Several numbers, so that buildings with and without a floor that is set back,
                // and houses with and without solar panels, are among them.
                for (std::size_t number = 0; number < 4; ++number) {
                    const Shown shown = WithStoreys(
                        *file, asked, number, kind == "village_edge" ? std::min(storeys, 2) : 4,
                        groundFloorM, storeyM);
                    Shown building = shown;
                    const double eavesM = Fact(shown, "building.base_height") + groundFloorM +
                                          (storeyM * static_cast<double>(storeys - 1));
                    building.mFacts.Set("building.storeys", static_cast<double>(storeys));
                    building.mFacts.Set("building.eaves_height", eavesM);
                    building.mBuilding.mEavesM = eavesM;
                    const std::optional<FacadeMesh> mesh = MeshOrFailure(*file, building);
                    ASSERT_TRUE(mesh.has_value());
                    std::set<long> rows;
                    for (const Seen& pane : SouthFacesOf(*mesh, Colour("glass"))) {
                        if (pane.mTopM < eavesM) {
                            rows.insert(std::lround(pane.mBottomM * 100.0));
                        }
                    }
                    EXPECT_EQ(static_cast<int>(rows.size()), storeys)
                        << kind << ", " << storeys << " storeys, " << groundFloorM << " m and "
                        << storeyM << " m, " << number;
                    const std::vector<int> perStorey = WindowsPerStorey(*mesh, building);
                    EXPECT_EQ(std::ranges::count(perStorey, 0), 0) << kind << " " << number;
                    ++checked;
                }
            }
        }
    }
    EXPECT_EQ(checked, 260);
}

// ---- The buildings of the tool

// ContemporaryBuildings::Make keeps its last attempt when none gives what a building asks for, so
// this shows that each building of the tool has the storeys and the floor that is set back that it
// asks for.
TEST(ContemporaryBuildings, GivesEveryBuildingOfTheToolTheStoreysAndTheFloorThatIsSetBackItAsks) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::vector<Asked> asked = ContemporaryBuildings::AllAsked();
    const std::vector<Shown> all = ContemporaryBuildings::All(*file);
    ASSERT_EQ(all.size(), asked.size());
    std::size_t storeys = 0;
    std::size_t setBack = 0;
    for (std::size_t index = 0; index < all.size(); ++index) {
        SCOPED_TRACE(asked[index].mName);
        if (asked[index].mStoreys.has_value()) {
            EXPECT_EQ(Fact(all[index], "building.storeys"), *asked[index].mStoreys);
            ++storeys;
        }
        if (asked[index].mSetBack.has_value()) {
            const BuildingLook look = ContemporaryBuildings::LookOf(*file, all[index]);
            EXPECT_EQ(look.mSetBackFloorM > 0.0, *asked[index].mSetBack);
            ++setBack;
        }
    }
    // Every building but the three garages asks for its storeys, and every apartment building for
    // its floor that is set back or none.
    EXPECT_EQ(storeys, 35U);
    EXPECT_EQ(setBack, 9U);
}

// MakeBuildingMesh asserts a slope above 0 for a flat roof too, which only builds with the asserts
// on notice. This notices in every build.
TEST(ContemporaryBuildings, GivesEveryBuildingOfTheToolASlopeAlsoUnderAFlatRoof) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    std::size_t flat = 0;
    for (const Shown& shown : ContemporaryBuildings::All(*file)) {
        EXPECT_GT(shown.mBuilding.mSlope, 0.0) << shown.mName;
        flat += shown.mBuilding.mRoof == CityGrammar::Detail::RoofKind::Flat ? 1U : 0U;
    }
    // The apartments, the inner city, the garages, the school and the kindergarten.
    EXPECT_EQ(flat, 23U);
}

// ---- Meshes

TEST(ContemporaryBuildings, MakesEveryBuildingOfTheToolClosedWithOnlyGoodTrianglesInEveryLevel) {
    const std::optional<RuleFile> file = Shipped();
    ASSERT_TRUE(file.has_value());
    const std::vector<Shown> all = ContemporaryBuildings::All(*file);
    ASSERT_EQ(all.size(), 38U);
    int closed = 0;
    int setBack = 0;
    for (const Shown& shown : all) {
        for (const LevelOfDetail detail : kLevels) {
            const std::optional<FacadeMesh> mesh = MeshOrFailure(*file, shown, detail);
            ASSERT_TRUE(mesh.has_value());
            EXPECT_EQ(FacadeChecks::FaultOf(*mesh), "")
                << shown.mName << ", level " << static_cast<int>(detail);
        }
        // The walls and roof alone, which are closed but at the bottom of the walls: without the
        // floor that is set back, which no building of fewer than 4 storeys has.
        Shown alone = shown;
        alone.mFacts.Set("building.storeys", 3.0);
        const std::optional<FacadeMesh> walls =
            MeshOrFailure(*file, alone, LevelOfDetail::WallsAndRoofs);
        ASSERT_TRUE(walls.has_value());
        BuildingMesh asBuilding;
        asBuilding.mPoints = walls->mPoints;
        asBuilding.mTriangles = walls->mTriangles;
        EXPECT_EQ(MeshChecks::FaultOf(asBuilding, shown.mBuilding), "") << shown.mName;
        // The floor that is set back stands on the roof, in every level, where the look asks
        // for one and the outline has no corner that turns inwards.
        const BuildingLook look = ContemporaryBuildings::LookOf(*file, shown);
        const std::optional<FacadeMesh> whole =
            MeshOrFailure(*file, shown, LevelOfDetail::WallsAndRoofs);
        ASSERT_TRUE(whole.has_value());
        const bool raised = HasSetBackFloor(*whole, shown) &&
                            shown.mBuilding.mRoof == CityGrammar::Detail::RoofKind::Flat;
        EXPECT_EQ(raised, look.mSetBackFloorM > 0.0 && shown.mBuilding.mOutline.size() == 4)
            << shown.mName;
        setBack += raised ? 1 : 0;
        ++closed;
    }
    EXPECT_EQ(closed, 38);
    // The three apartment buildings that ask for one, and those that their rolls give one.
    EXPECT_GE(setBack, 3);
}

} // namespace
