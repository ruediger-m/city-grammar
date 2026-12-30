#include "Facades/Church.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/Facts.hpp"
#include "Rules/RuleFile.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Facades/FacadeChecks.hpp"
#include "unit/Objects/ObjectChecks.hpp"
#include "unit/Objects/WholeDistricts.hpp"
#include "unit/Placement/HandMadeDistricts.hpp"
#include "unit/Placement/HandMadeLots.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

// The buildings of Lots made by hand in 3D: churches, town halls, a court, sheds, garages and a
// Bay, the facts of a building at a corner, a fire wall, the way fronts face, and the Choices that
// Placement and the rules of `buildings` share.

using CityGrammar::ErrorCode;
using CityGrammar::Result;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::BuildingObject;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FactValues;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::KeptChoice;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::TowerTop;
using CityGrammar::Testing::RecordingLogSink;
using HandMadeLots::LotsSpec;
using ObjectChecks::HasColour;
using ObjectChecks::HighestOf;
using ObjectChecks::Objects;

namespace {

// `layout` with the Era of `file`, its one Phase as WholeDistricts has it, every Lot for
// `amenity`, placed by `file`; none after a mistake.
std::optional<Layout> Placed(Layout layout, const RuleFile& file,
                             std::optional<AmenityKind> amenity = std::nullopt,
                             std::uint64_t seed = WholeDistricts::kSeed) {
    WholeDistricts::SetEra(layout, file);
    for (CityGrammar::Detail::Lot& lot : layout.mLots) {
        lot.mAmenity = amenity;
    }
    CityGrammar::Detail::PlacementSettings settings = WholeDistricts::Settings();
    settings.mSeed = seed;
    for (std::uint32_t district = 0; district < layout.mDistricts.size(); ++district) {
        if (!CityGrammar::Detail::PlaceDistrict(layout, district, std::span(&file, 1), settings,
                                                nullptr)
                 .has_value()) {
            return std::nullopt;
        }
    }
    return layout;
}

// The objects of `layout` in `detail`, failing the test on a mistake.
std::vector<BuildingObject> MadeOf(const Layout& layout, const RuleFile& file, LevelOfDetail detail,
                                   std::uint64_t seed = WholeDistricts::kSeed) {
    Result<std::vector<BuildingObject>> made =
        Objects(layout, std::span(&file, 1), detail, nullptr, nullptr, seed);
    EXPECT_TRUE(made.has_value()) << (made.has_value() ? "" : made.error().mMessage);
    return made.has_value() ? std::move(made).value() : std::vector<BuildingObject>{};
}

// The shipped Rule File of `era`, or an empty one, which fails the test.
RuleFile Shipped(std::string_view era) {
    return RuleFileChecks::ReadBuiltInOfEra(era).value_or(RuleFile{});
}

// The text of the shipped Rule File of `era`, or none, which fails the test.
std::string ShippedText(std::string_view era) {
    const CityGrammar::BuiltInRuleFile* file = RuleFileChecks::BuiltInOfEra(era);
    return file != nullptr ? std::string(file->mText) : std::string();
}

// The Rule File of the text `text`, or an empty one, which fails the test.
RuleFile Read(const std::string& text) {
    Result<RuleFile> read = CityGrammar::Detail::ReadRuleFile(text);
    EXPECT_TRUE(read.has_value()) << (read.has_value() ? "" : read.error().mMessage);
    return read.has_value() ? std::move(read).value() : RuleFile{};
}

// Whether the front of `object` points to the street south of it, within 10°.
bool FacesSouth(const BuildingObject& object) {
    const auto east = static_cast<double>(object.mFacing.mEast);
    const auto north = static_cast<double>(object.mFacing.mNorth);
    return -north > 0.98 * std::sqrt((east * east) + (north * north));
}

// The area of the triangles of `mesh` of colour `colour` whose normal looks along +z, in its own
// frame.
double FrontArea(const FacadeMesh& mesh, std::string_view colour) {
    double area = 0.0;
    for (const CityGrammar::Detail::FacadePart& part : mesh.mParts) {
        if (part.mColour != ObjectChecks::Colour(colour)) {
            continue;
        }
        for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
             ++t) {
            const auto& triangle = mesh.mTriangles[t];
            if (static_cast<double>(mesh.mPoints[triangle[0]].mNormal[2]) < 0.99) {
                continue;
            }
            const auto& a = mesh.mPoints[triangle[0]].mPosition;
            const auto& b = mesh.mPoints[triangle[1]].mPosition;
            const auto& c = mesh.mPoints[triangle[2]].mPosition;
            area +=
                std::abs((static_cast<double>(b[0] - a[0]) * static_cast<double>(c[1] - a[1])) -
                         (static_cast<double>(c[0] - a[0]) * static_cast<double>(b[1] - a[1]))) /
                2.0;
        }
    }
    return area;
}

// The church's object of `layout`: the one whose Main Building is on a Lot for a church.
const BuildingObject* ChurchOf(const Layout& layout, const std::vector<BuildingObject>& objects) {
    for (const BuildingObject& object : objects) {
        const Footprint& main = layout.mFootprints[object.mFootprints.front()];
        if (layout.mLots[main.mLot].mAmenity == AmenityKind::Church &&
            object.mFootprints.size() > 1) {
            return &object;
        }
    }
    return nullptr;
}

// The top of the tower of the church `object` of `layout`: the one whose church, made by
// MakeChurch from the church's Footprints in the level WallsAndRoofs, is as high as `object`, to
// 1 mm.
std::optional<TowerTop> TopOf(const Layout& layout, const BuildingObject& object) {
    double objectHighestM = -1e9;
    for (const auto& point : object.mMesh.mPoints) {
        objectHighestM = std::max(objectHighestM, static_cast<double>(point.mPosition[1]));
    }
    const Footprint& nave = layout.mFootprints[object.mFootprints[0]];
    const Footprint& tower = layout.mFootprints[object.mFootprints[1]];
    for (const TowerTop top :
         {TowerTop::SaddleRoof, TowerTop::Pyramid, TowerTop::Onion, TowerTop::Spire}) {
        CityGrammar::Detail::Church church{.mTower = tower.mOutline,
                                           .mNaveAndChoir = nave.mOutline,
                                           .mArms = {},
                                           .mTowerHeightM = GuToMetres(tower.mEavesHeightGu),
                                           .mTop = top,
                                           .mLook = {},
                                           .mZero = object.mZero};
        for (std::size_t i = 2; i < object.mFootprints.size(); ++i) {
            church.mArms.push_back(layout.mFootprints[object.mFootprints[i]].mOutline);
        }
        double highest = -1e9;
        for (const auto& point :
             CityGrammar::Detail::MakeChurch(church, LevelOfDetail::WallsAndRoofs).mPoints) {
            highest = std::max(highest, static_cast<double>(point.mPosition[1]));
        }
        if (std::abs(highest - objectHighestM) < 0.001) {
            return top;
        }
    }
    return std::nullopt;
}

// A church on a Lot 40 m wide and 70 m deep of `kind` with `file`, in the level WallsAndRoofs.
struct MadeChurch {
    Layout mLayout;
    std::vector<BuildingObject> mObjects;
};

MadeChurch Church(const std::string& kind, const RuleFile& file) {
    std::optional<Layout> layout = Placed(
        HandMadeLots::MakeLots(
            {.mDistrictKind = kind, .mCount = 1, .mWidthM = 40, .mDepthM = 70, .mPartners = false}),
        file, AmenityKind::Church);
    EXPECT_TRUE(layout.has_value()) << kind;
    if (!layout.has_value()) {
        return {};
    }
    std::vector<BuildingObject> objects = MadeOf(*layout, file, LevelOfDetail::WallsAndRoofs);
    return {.mLayout = std::move(*layout), .mObjects = std::move(objects)};
}

} // namespace

TEST(HandMadeObjects, MakesAChurchOfEachEraWithTheHeightAndTopOfItsTower) {
    struct Expected {
        std::string mKind;
        std::string mEra;
        double mTowerM;
        std::set<TowerTop> mTops;
    };
    for (const Expected& expected :
         {Expected{.mKind = "village",
                   .mEra = "Pre-industrial",
                   .mTowerM = 14.5,
                   .mTops = {TowerTop::SaddleRoof, TowerTop::Pyramid, TowerTop::Onion}},
          Expected{.mKind = "grown_town",
                   .mEra = "Pre-industrial",
                   .mTowerM = 30.0,
                   .mTops = {TowerTop::Pyramid, TowerTop::Spire}},
          Expected{.mKind = "tenements",
                   .mEra = "Gründerzeit",
                   .mTowerM = 37.0,
                   .mTops = {TowerTop::Spire}}}) {
        const RuleFile file = Shipped(expected.mEra);
        const MadeChurch made = Church(expected.mKind, file);
        const BuildingObject* church = ChurchOf(made.mLayout, made.mObjects);
        ASSERT_NE(church, nullptr) << expected.mKind;
        const Footprint& tower = made.mLayout.mFootprints[church->mFootprints[1]];
        EXPECT_EQ(tower.mPart, BuildingPart::SideWing);
        EXPECT_NEAR(GuToMetres(tower.mEavesHeightGu), expected.mTowerM, 0.001) << expected.mKind;
        const std::optional<TowerTop> top = TopOf(made.mLayout, *church);
        ASSERT_TRUE(top.has_value()) << expected.mKind;
        EXPECT_TRUE(expected.mTops.contains(*top))
            << expected.mKind << ": " << static_cast<int>(*top);
        EXPECT_EQ(ObjectChecks::ClosedFaultOf(church->mMesh), "") << expected.mKind;
        EXPECT_EQ(ObjectChecks::WallsFaultOf(made.mLayout, *church, 0.01), "") << expected.mKind;
    }
}

TEST(HandMadeObjects, GivesAChurchWithoutTowerTopTheTopOfItsHeight) {
    for (const auto& [kind, era, top] :
         {std::tuple{"village", "Pre-industrial", TowerTop::SaddleRoof},
          std::tuple{"grown_town", "Pre-industrial", TowerTop::Pyramid},
          std::tuple{"tenements", "Gründerzeit", TowerTop::Spire}}) {
        RuleFile file = Shipped(era);
        for (CityGrammar::Detail::DistrictKind& districtKind : file.mDistrictKinds) {
            for (CityGrammar::Detail::AmenityDefinition& amenity : districtKind.mAmenities) {
                amenity.mTowerTop.clear();
            }
        }
        const MadeChurch made = Church(kind, file);
        const BuildingObject* church = ChurchOf(made.mLayout, made.mObjects);
        ASSERT_NE(church, nullptr) << kind;
        EXPECT_EQ(TopOf(made.mLayout, *church), top) << kind;
    }
}

TEST(HandMadeObjects, TurnsTheFrontOfAChurchToTheSideOfItsTowerAwayFromTheNave) {
    const RuleFile file = Shipped("Gründerzeit");
    const MadeChurch made = Church("tenements", file);
    const BuildingObject* church = ChurchOf(made.mLayout, made.mObjects);
    ASSERT_NE(church, nullptr);
    // The church runs along the Lot's longest side, its east side northwards, so its tower stands
    // at the street to the south.
    EXPECT_TRUE(FacesSouth(*church)) << church->mFacing.mEast << ", " << church->mFacing.mNorth;
    // Turned to its front, the tower, the highest of it, stands to the front of the nave.
    double highest = -1e9;
    double highestZ = 0.0;
    for (const auto& point : church->mMesh.mPoints) {
        if (static_cast<double>(point.mPosition[1]) > highest) {
            highest = static_cast<double>(point.mPosition[1]);
            highestZ = static_cast<double>(point.mPosition[2]);
        }
    }
    EXPECT_GT(highestZ, 10.0);
}

TEST(HandMadeObjects, PutsTheTurretOnAnOldTownHallAndNotOnOneOfTheGruenderzeit) {
    // Turret walls are white; no wall colour of either town hall is.
    const RuleFile old = Shipped("Pre-industrial");
    std::optional<Layout> small = Placed(HandMadeLots::MakeLots({.mDistrictKind = "grown_town",
                                                                 .mCount = 1,
                                                                 .mWidthM = 12,
                                                                 .mDepthM = 12,
                                                                 .mPartners = false}),
                                         old, AmenityKind::TownHall);
    ASSERT_TRUE(small.has_value());
    const std::vector<BuildingObject> smallObjects =
        MadeOf(*small, old, LevelOfDetail::WallsAndRoofs);
    ASSERT_EQ(smallObjects.size(), 1U);
    EXPECT_TRUE(HasColour(smallObjects[0].mMesh, "white"));
    EXPECT_EQ(ObjectChecks::ClosedFaultOf(smallObjects[0].mMesh), "");

    const RuleFile gruenderzeit = Shipped("Gründerzeit");
    std::optional<Layout> large = Placed(HandMadeLots::MakeLots({.mDistrictKind = "tenements",
                                                                 .mCount = 1,
                                                                 .mWidthM = 40,
                                                                 .mDepthM = 30,
                                                                 .mPartners = false}),
                                         gruenderzeit, AmenityKind::TownHall);
    ASSERT_TRUE(large.has_value());
    const std::vector<BuildingObject> largeObjects =
        MadeOf(*large, gruenderzeit, LevelOfDetail::WallsAndRoofs);
    ASSERT_EQ(largeObjects.size(), 1U);
    EXPECT_FALSE(HasColour(largeObjects[0].mMesh, "white"));
}

TEST(HandMadeObjects, MakesACourtWithItsWingsAsOneObject) {
    const RuleFile file = Shipped("Gründerzeit");
    std::optional<Layout> layout = Placed(HandMadeLots::MakeLots({.mDistrictKind = "tenements",
                                                                  .mCount = 1,
                                                                  .mWidthM = 50,
                                                                  .mDepthM = 60,
                                                                  .mPartners = false}),
                                          file, AmenityKind::Court);
    ASSERT_TRUE(layout.has_value());
    ASSERT_EQ(layout->mFootprints.size(), 4U);
    const std::vector<BuildingObject> objects = MadeOf(*layout, file, LevelOfDetail::WallsAndRoofs);
    ASSERT_EQ(objects.size(), 1U);
    EXPECT_EQ(objects[0].mFootprints, (std::vector<std::uint32_t>{0, 1, 2, 3}));
    EXPECT_EQ(layout->mFootprints[0].mPart, BuildingPart::MainBuilding);
    EXPECT_EQ(ObjectChecks::ClosedFaultOf(objects[0].mMesh), "");
    EXPECT_EQ(ObjectChecks::WallsFaultOf(*layout, objects[0], 0.01), "");
}

namespace {

// A Rule File of the Era "Test" with one District Kind, `test`, that places on each Lot a house of
// three storeys, 14 m wide, as `strip` says, with what `more` says.
RuleFile SmallBuildings(const std::string& strip, const std::string& more) {
    return Read("format = 1\nera = \"Test\"\n\n[test.placement]\nstoreys = 3\n"
                "ground_floor_height = 3.5\nstorey_height = 3\nroof = \"gabled\"\n"
                "Lot = \"across { 2: Green | 14: Strip | rest: Green }\"\n"
                "Strip = \"" +
                strip + "\"\n" + more + "\n");
}

// The objects of two Lots 18 m wide and 30 m deep placed by `file`, in `detail`. One Lot alone
// would be a whole Block, which Placement measures from its longest side.
std::pair<Layout, std::vector<BuildingObject>> SmallLots(const RuleFile& file,
                                                         LevelOfDetail detail) {
    std::optional<Layout> layout =
        Placed(HandMadeLots::MakeLots(
                   {.mDistrictKind = "test", .mCount = 2, .mWidthM = 18, .mDepthM = 30}),
               file);
    EXPECT_TRUE(layout.has_value());
    if (!layout.has_value()) {
        return {};
    }
    std::vector<BuildingObject> objects = MadeOf(*layout, file, detail);
    return {std::move(*layout), std::move(objects)};
}

} // namespace

TEST(HandMadeObjects, MakesAHouseWithItsShedOrGarageAsOneObject) {
    for (const auto& [shape, part] :
         {std::pair{"Shed", BuildingPart::Shed}, std::pair{"Garage", BuildingPart::Garage}}) {
        const RuleFile file = SmallBuildings(
            "back { 10: Front | 3: Green | 5: Yard | rest: Green }",
            std::string("Yard = \"across { 2: Green | 4: ") + shape + " | rest: Green }\"");
        const auto [layout, objects] = SmallLots(file, LevelOfDetail::Simpler);
        ASSERT_EQ(layout.mFootprints.size(), 4U) << shape;
        ASSERT_EQ(objects.size(), 2U) << shape;
        for (std::uint32_t lot = 0; lot < 2; ++lot) {
            const BuildingObject& object = objects[lot];
            EXPECT_EQ(object.mFootprints, (std::vector<std::uint32_t>{2 * lot, (2 * lot) + 1}));
            EXPECT_EQ(layout.mFootprints[(2 * lot) + 1].mPart, part);
            EXPECT_TRUE(HasColour(object.mMesh, "door")) << shape;
            EXPECT_EQ(FacadeChecks::FaultOf(object.mMesh), "");
        }
        const auto [plainLayout, plain] = SmallLots(file, LevelOfDetail::WallsAndRoofs);
        ASSERT_EQ(plain.size(), 2U);
        for (const BuildingObject& object : plain) {
            EXPECT_EQ(ObjectChecks::ClosedFaultOf(object.mMesh), "") << shape;
            EXPECT_EQ(ObjectChecks::WallsFaultOf(plainLayout, object, 0.01), "") << shape;
        }
    }
}

TEST(HandMadeObjects, LogsHowManyRoofsWereSimplerOnlyWhenSomeWere) {
    const RuleFile file = SmallBuildings("back { 10: Front | rest: Green }", "");
    std::optional<Layout> layout =
        Placed(HandMadeLots::MakeLots(
                   {.mDistrictKind = "test", .mCount = 2, .mWidthM = 18, .mDepthM = 30}),
               file);
    ASSERT_TRUE(layout.has_value());
    ASSERT_EQ(layout->mFootprints.size(), 2U);
    RecordingLogSink none;
    ASSERT_TRUE(Objects(*layout, std::span(&file, 1), LevelOfDetail::WallsAndRoofs, nullptr, &none)
                    .has_value());
    EXPECT_TRUE(none.Records().empty());
    // Shared walls all round leave the gabled roof of the first house no edge to slope, so it gets
    // a flat one.
    Footprint& first = layout->mFootprints[0];
    first.mSharedWalls.assign(first.mOutline.size(), true);
    RecordingLogSink one;
    ASSERT_TRUE(Objects(*layout, std::span(&file, 1), LevelOfDetail::WallsAndRoofs, nullptr, &one)
                    .has_value());
    ASSERT_EQ(one.Records().size(), 1U);
    EXPECT_EQ(one.Records()[0].mMessage.substr(0, 2), "1 ") << one.Records()[0].mMessage;
}

TEST(HandMadeObjects, ClosesABayOfPlacementFromBelowAtTheFloorOfTheSecondStorey) {
    const RuleFile file = SmallBuildings("back { 2: Bays | 10: Front | rest: Green }",
                                         "Bays = \"across { 5: Green | 4: Bay | rest: Green }\"");
    // The base is 0, so the second storey begins at the ground floor's height.
    constexpr double kSecondFloorM = 3.5;
    for (const LevelOfDetail detail :
         {LevelOfDetail::Full, LevelOfDetail::Simpler, LevelOfDetail::WallsAndRoofs}) {
        const auto [layout, objects] = SmallLots(file, detail);
        ASSERT_EQ(layout.mFootprints.size(), 4U);
        ASSERT_EQ(objects.size(), 2U);
        for (const BuildingObject& object : objects) {
            ASSERT_EQ(object.mFootprints.size(), 2U);
            const std::uint32_t bay = object.mFootprints[1];
            ASSERT_EQ(layout.mFootprints[bay].mPart, BuildingPart::Bay);
            EXPECT_EQ(FacadeChecks::FaultOf(object.mMesh), "");
            // Nothing of the Bay lies below its floor: every point below lies in the house, which
            // begins 2 m back from the street at north 0.
            for (const auto& point : object.mMesh.mPoints) {
                const WholeDistricts::Space at = WholeDistricts::InPlace(object, point.mPosition);
                if (at[1] < kSecondFloorM - 0.001) {
                    EXPECT_LE(at[2], -2.0 + 0.03) << at[0] << ", " << at[1] << ", " << at[2];
                }
            }
            if (detail != LevelOfDetail::WallsAndRoofs) {
                continue;
            }
            EXPECT_EQ(ObjectChecks::ClosedFaultOf(object.mMesh), "");
            EXPECT_EQ(ObjectChecks::WallsFaultOf(layout, object, 0.01, {{bay, kSecondFloorM}}), "");
            // A face underneath, looking down, at the floor of the second storey.
            const bool underneath =
                std::ranges::any_of(object.mMesh.mPoints, [](const auto& point) {
                    return static_cast<double>(point.mNormal[1]) < -0.999 &&
                           std::abs(static_cast<double>(point.mPosition[1]) - kSecondFloorM) <
                               0.001;
                });
            EXPECT_TRUE(underneath);
        }
    }
}

TEST(HandMadeObjects, GivesABuildingAtACornerTheFactAndOneBetweenNeighboursNot) {
    const RuleFile file = Shipped("Gründerzeit");
    const std::vector<HandMadeDistricts::KindSpec> kinds = {
        {.mDistrictKind = "tenements", .mWidthM = 18.0, .mDepthM = 40.0, .mCount = 4}};
    std::optional<Layout> layout = Placed(HandMadeDistricts::MakeDistricts(file.mEra, kinds), file);
    ASSERT_TRUE(layout.has_value());
    const CityGrammar::Detail::Rings reach =
        CityGrammar::Detail::StreetReach(*layout).value_or(CityGrammar::Detail::Rings{});
    // Lot 0 lies at the corner of the cross street to the west and the long street to the south,
    // Lot 1 between Lot 0 and Lot 2.
    std::optional<bool> atCorner;
    std::optional<bool> between;
    for (std::uint32_t i = 0; i < layout->mFootprints.size(); ++i) {
        const Footprint& footprint = layout->mFootprints[i];
        if (footprint.mPart != BuildingPart::MainBuilding || footprint.mLot > 1) {
            continue;
        }
        const FactValues facts =
            CityGrammar::Detail::FactsOfBuilding(*layout, i, CityGrammar::Region::North, reach);
        (footprint.mLot == 0 ? atCorner : between) = std::get<bool>(facts.Get("building.corner"));
    }
    EXPECT_EQ(atCorner, true);
    EXPECT_EQ(between, false);
}

TEST(HandMadeObjects, TakesTheStreetOfAChurchOnAGreenFromTheFrontThatPlacementTook) {
    // A churchyard on a green: the whole Block, 40 x 60 m, 30 m north of a side street. A Main
    // Street runs east of it. The middle of its longest side, its east one, lies nearer to the Main
    // Street, and its centroid nearer to the side street.
    Layout layout =
        HandMadeLots::MakeLots({.mCount = 1, .mWidthM = 40, .mDepthM = 90, .mPartners = false});
    layout.mStreets.push_back(
        {.mCentreLine = {HandMadeLots::AtM(90, -8), HandMadeLots::AtM(90, 120)},
         .mHalfWidthGu = CityGrammar::Detail::MetresToGu(8.0),
         .mIsMainStreet = true});
    layout.mBlocks[0].mArea = {HandMadeLots::RectangleM(0, 30, 40, 90)};
    layout.mLots[0].mArea = layout.mBlocks[0].mArea;
    layout.mFootprints.push_back({.mLot = 0,
                                  .mOutline = HandMadeLots::RectangleM(14, 40, 26, 70),
                                  .mSharedWalls = std::vector<bool>(4, false),
                                  .mPart = BuildingPart::MainBuilding,
                                  .mFaces = std::vector<CityGrammar::Detail::WallFace>(
                                      4, CityGrammar::Detail::WallFace::Courtyard)});
    const CityGrammar::Detail::Rings reach =
        CityGrammar::Detail::StreetReach(layout).value_or(CityGrammar::Detail::Rings{});
    const auto onMainStreet = [&] {
        return std::get<bool>(
            CityGrammar::Detail::FactsOfBuilding(layout, 0, CityGrammar::Region::North, reach)
                .Get("street.main"));
    };
    // Without its Amenity it has no front, so the facts come from its centroid.
    EXPECT_FALSE(onMainStreet());
    layout.mLots[0].mAmenity = AmenityKind::Church;
    EXPECT_TRUE(onMainStreet());
}

TEST(HandMadeObjects, MakesTheWallAboveALowerNeighbourABareFireWall) {
    const RuleFile file = Shipped("Gründerzeit");
    std::size_t checked = 0;
    for (std::uint64_t net = 1; net <= 3 && checked == 0; ++net) {
        const std::optional<Layout> layout = WholeDistricts::Built("tenements", net, file, nullptr);
        ASSERT_TRUE(layout.has_value());
        const std::vector<BuildingObject> objects = MadeOf(*layout, file, LevelOfDetail::Full);
        for (const BuildingObject& object : objects) {
            const Footprint& main = layout->mFootprints[object.mFootprints.front()];
            for (std::size_t edge = 0; edge < main.mOutline.size(); ++edge) {
                const std::optional<std::int64_t> neighbourGu = main.mNeighbourEavesGu[edge];
                if (!main.mSharedWalls[edge] || !neighbourGu.has_value() ||
                    *neighbourGu + CityGrammar::Detail::MetresToGu(1.0) > main.mEavesHeightGu) {
                    continue;
                }
                // Of the triangles of the mesh on that wall that face out of it, those between the
                // neighbour's eaves and its own are fire wall, and the fire wall reaches its own
                // eaves: nothing stands on it. The eaves may end on its line above.
                const auto& from = main.mOutline[edge];
                const auto& to = main.mOutline[(edge + 1) % main.mOutline.size()];
                const WholeDistricts::Space a{GuToMetres(from.mEast), 0.0,
                                              -GuToMetres(from.mNorth)};
                const WholeDistricts::Space b{GuToMetres(to.mEast), 0.0, -GuToMetres(to.mNorth)};
                // Out of a counter-clockwise outline: to the right of the edge, east and north, so
                // in x and z, where z is south, (a.z - b.z, b.x - a.x).
                const double outEast = a[2] - b[2];
                const double outSouth = b[0] - a[0];
                const double neighbourM = GuToMetres(*neighbourGu);
                const double eavesM = GuToMetres(main.mEavesHeightGu);
                std::size_t onWall = 0;
                for (const CityGrammar::Detail::FacadePart& part : object.mMesh.mParts) {
                    for (std::size_t t = part.mFirstTriangle;
                         t < part.mFirstTriangle + part.mTriangleCount; ++t) {
                        bool on = true;
                        bool between = false;
                        double highestM = -1e9;
                        for (const std::uint32_t index : object.mMesh.mTriangles[t]) {
                            const WholeDistricts::Space at = WholeDistricts::InPlace(
                                object, object.mMesh.mPoints[index].mPosition);
                            on = on && ObjectChecks::DistanceOnGround(at, a, b) < 0.005;
                            between = between || (at[1] > neighbourM + 0.1 && at[1] < eavesM - 0.3);
                            highestM = std::max(highestM, at[1]);
                        }
                        const WholeDistricts::Space normal = WholeDistricts::InPlace(
                            object, object.mMesh.mPoints[object.mMesh.mTriangles[t][0]].mNormal,
                            true);
                        const bool out = (normal[0] * outEast) + (normal[2] * outSouth) >
                                         0.99 * std::hypot(outEast, outSouth);
                        if (!on || !out) {
                            continue;
                        }
                        const bool fireWall = part.mColour == ObjectChecks::Colour("fire_wall");
                        if (between) {
                            EXPECT_TRUE(fireWall)
                                << "net " << net << ", building " << object.mFootprints.front();
                        }
                        if (fireWall && highestM > eavesM - 0.01) {
                            ++onWall;
                        }
                    }
                }
                EXPECT_GT(onWall, 0U)
                    << "net " << net << ", building " << object.mFootprints.front();
                if (onWall > 0) {
                    ++checked;
                }
            }
        }
    }
    EXPECT_GT(checked, 0U);
}

TEST(HandMadeObjects, TurnsTheFrontOfATenementAndAVillaToItsStreet) {
    const RuleFile file = Shipped("Gründerzeit");
    for (const std::string kind : {"tenements", "villas"}) {
        std::optional<Layout> layout =
            Placed(HandMadeLots::MakeLots(
                       {.mDistrictKind = kind, .mCount = 2, .mWidthM = 22, .mDepthM = 40}),
                   file);
        ASSERT_TRUE(layout.has_value());
        const std::vector<BuildingObject> objects = MadeOf(*layout, file, LevelOfDetail::Simpler);
        std::size_t checked = 0;
        for (const BuildingObject& object : objects) {
            const Footprint& main = layout->mFootprints[object.mFootprints.front()];
            if (main.mPart != BuildingPart::MainBuilding) {
                continue;
            }
            EXPECT_TRUE(FacesSouth(object))
                << kind << ": " << object.mFacing.mEast << ", " << object.mFacing.mNorth;
            // Its windows look along +z, the way of its front.
            EXPECT_GT(FrontArea(object.mMesh, "glass"), 4.0) << kind;
            ++checked;
        }
        EXPECT_GT(checked, 0U) << kind;
    }
}

namespace {

// A Rule File of the Era "Test" whose District Kind `test` asks a Choice per building, Lot, Pair
// and Block in both `placement` and `buildings`: `b` gives the width of each house, `l` its
// storeys, `p` the height of its ground floor and `k` ten times its base; the colours of its walls,
// ground floor and roof and the height of its plinth follow from the same Choices.
RuleFile ChoicesFile(const std::string& extraBuildings = {}) {
    return Read(
        "format = 1\nera = \"Test\"\n\n[test.choices]\n"
        "b = { per = \"building\", from = \"50%: 4 | 50%: 5\" }\n"
        "l = { per = \"lot\", from = \"50%: 2 | 50%: 3\" }\n"
        "p = { per = \"pair\", from = \"50%: 3 | 50%: 4\" }\n"
        "k = { per = \"block\", from = \"50%: 1 | 50%: 5\" }\n\n"
        "[test.placement]\n"
        "storeys = \"l\"\nground_floor_height = \"p\"\nbase_height = \"k / 10\"\n"
        "Lot = \"across { repeat 6: Strip }\"\n"
        "Strip = \"back { 10: House | rest: Green }\"\n"
        "House = \"across { b: Front | rest: Green }\"\n\n"
        "[test.buildings]\n"
        "wall_colour = [{ when = \"b < 4.5\", do = \"white\" }, { do = \"cream\" }]\n"
        "ground_floor_colour = [{ when = \"l < 2.5\", do = \"stone\" }, { do = \"brick\" }]\n"
        "roof_colour = [{ when = \"p < 3.5\", do = \"tar\" }, { do = \"gravel\" }]\n"
        "plinth_height = [{ when = \"k < 3\", do = 0.3 }, { do = 0.6 }]\n" +
        extraBuildings);
}

// The width of a house along the street to the south, in metres.
double WidthM(const Footprint& footprint) {
    std::int64_t west = footprint.mOutline.front().mEast;
    std::int64_t east = west;
    for (const auto& point : footprint.mOutline) {
        west = std::min(west, point.mEast);
        east = std::max(east, point.mEast);
    }
    return GuToMetres(east - west);
}

} // namespace

TEST(HandMadeObjects, GivesEachChoiceThatBothStepsAskTheSameResultInBoth) {
    const RuleFile file = ChoicesFile();
    std::map<std::string, std::set<bool>> seen;
    std::size_t checked = 0;
    for (std::uint64_t seed = 0; seed < 12; ++seed) {
        for (const bool kept : {false, true}) {
            Layout lots = HandMadeLots::MakeLots({.mDistrictKind = "test", .mCount = 4});
            if (kept) {
                // What the Lots step rolled before the Lots were cut, against the odds of a roll.
                lots.mLots[0].mKeptChoices = {KeptChoice{.mChoice = "l", .mResult = 3.0}};
                lots.mLots[1].mKeptChoices = {KeptChoice{.mChoice = "l", .mResult = 2.0}};
            }
            const std::optional<Layout> layout = Placed(lots, file, std::nullopt, seed);
            ASSERT_TRUE(layout.has_value());
            const std::vector<BuildingObject> objects =
                MadeOf(*layout, file, LevelOfDetail::Full, seed);
            ASSERT_EQ(objects.size(), layout->mFootprints.size());
            for (const BuildingObject& object : objects) {
                const Footprint& footprint = layout->mFootprints[object.mFootprints.front()];
                const bool b = WidthM(footprint) < 4.5;
                const bool l = footprint.mStoreys == 2;
                const bool p = GuToMetres(footprint.mGroundFloorHeightGu) < 3.5;
                const bool k = GuToMetres(footprint.mBaseHeightGu) < 0.3;
                EXPECT_EQ(HasColour(object.mMesh, "white"), b) << seed;
                EXPECT_EQ(HasColour(object.mMesh, "cream"), !b) << seed;
                EXPECT_EQ(HasColour(object.mMesh, "stone"), l) << seed;
                EXPECT_EQ(HasColour(object.mMesh, "tar"), p) << seed;
                const std::optional<double> plinthM = HighestOf(object.mMesh, "plinth");
                ASSERT_TRUE(plinthM.has_value());
                EXPECT_NEAR(*plinthM, k ? 0.3 : 0.6, 0.001) << seed;
                if (kept && footprint.mLot < 2) {
                    EXPECT_EQ(footprint.mStoreys, footprint.mLot == 0 ? 3 : 2);
                }
                seen["b"].insert(b);
                seen["l"].insert(l);
                seen["p"].insert(p);
                seen["k"].insert(k);
                ++checked;
            }
        }
    }
    EXPECT_GT(checked, 100U);
    for (const std::string choice : {"b", "l", "p", "k"}) {
        EXPECT_EQ(seen[choice].size(), 2U) << choice;
    }
}

TEST(HandMadeObjects, ChangesNoFootprintForAChangedRuleOfBuildings) {
    std::string text = ShippedText("Pre-industrial");
    const std::string from = "do = \"33%: cream | 25%: white | 17%: ochre | 17%: sand | 8%: rose\"";
    const std::size_t at = text.find(from);
    ASSERT_NE(at, std::string::npos);
    const RuleFile shipped = Read(text);
    text.replace(at, from.size(), "do = \"blue\"");
    const RuleFile changed = Read(text);
    const std::optional<Layout> before = WholeDistricts::Built("village", 1, shipped, nullptr);
    const std::optional<Layout> after = WholeDistricts::Built("village", 1, changed, nullptr);
    ASSERT_TRUE(before.has_value());
    ASSERT_TRUE(after.has_value());
    EXPECT_EQ(before->mFootprints, after->mFootprints);
    EXPECT_TRUE(*before == *after);
    const std::vector<BuildingObject> shippedObjects =
        MadeOf(*before, shipped, LevelOfDetail::WallsAndRoofs);
    const std::vector<BuildingObject> changedObjects =
        MadeOf(*after, changed, LevelOfDetail::WallsAndRoofs);
    const auto blue = [](const std::vector<BuildingObject>& objects) {
        return std::ranges::count_if(
            objects, [](const BuildingObject& object) { return HasColour(object.mMesh, "blue"); });
    };
    EXPECT_EQ(blue(shippedObjects), 0);
    EXPECT_GT(blue(changedObjects), 0);
}

TEST(HandMadeObjects, GivesTheMistakeOfARuleOfBuildingsWithItsLine) {
    // ChoicesFile has 22 lines, so `Ping`, whose rule loops, stands on line 24.
    const RuleFile file = ChoicesFile("StreetWall = \"Ping\"\nPing = \"Pong\"\nPong = \"Ping\"\n");
    const std::optional<Layout> layout =
        Placed(HandMadeLots::MakeLots({.mDistrictKind = "test", .mCount = 2}), file);
    ASSERT_TRUE(layout.has_value());
    const Result<std::vector<BuildingObject>> made =
        Objects(*layout, std::span(&file, 1), LevelOfDetail::Full);
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error().mCode, ErrorCode::RuleFileInvalid);
    EXPECT_EQ(made.error().mLine, 24);
    EXPECT_EQ(made.error().mKeyPath, "test.buildings.Ping");
}
