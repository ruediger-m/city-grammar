#include "Export/Glb.hpp"
#include "Export/SettlementGlb.hpp"
#include "Facades/Facade.hpp"
#include "Facades/Station.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/Passages.hpp"
#include "Layout/StreetLand.hpp"
#include "Objects/BuildingObjects.hpp"
#include "Objects/GroundObjects.hpp"
#include "Objects/LinesObjects.hpp"
#include "Objects/Platforms.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/FakeExecutors.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Export/GlbChecks.hpp"
#include "unit/Export/Json.hpp"
#include "unit/Objects/LinesChecks.hpp"
#include "unit/Placement/StationLayouts.hpp"

#include <CityGrammar/Buildings.hpp>
#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Ground.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// The station of a Layout in 3D (#384): its building, made by MakeStation, and its platforms on the
// railway, on the ground or on an embankment that is wider along them. The Layouts are the eight of
// StationLayouts, some with a street or a river across the railway under the platforms.

namespace {

using CityGrammar::Detail::BuildingObject;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GroundObjects;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::MakeBuildingObjects;
using CityGrammar::Detail::MakeGroundObjects;
using CityGrammar::Detail::Rings;
using CityGrammar::Testing::RecordingLogSink;
using CityGrammar::Testing::ShuffledExecutor;
using LinesChecks::Corner;
using LinesChecks::Triangle;
using LinesChecks::Triangles;
using StationLayouts::AllCases;
using StationLayouts::Case;
using StationLayouts::Made;
using StationLayouts::NameOf;

constexpr std::array<LevelOfDetail, 3> kLevels = {LevelOfDetail::Full, LevelOfDetail::Simpler,
                                                  LevelOfDetail::WallsAndRoofs};

// How far a point of the station's mesh may lie from where MakeStation puts it, in metres, after
// both are turned in `double`s and rounded to `float`.
constexpr double kTurnedWithinM = 1e-4;

// How far a corner at the bottom of a platform may lie beside what it stands on, in metres: the
// library cuts the platforms and the embankment in `double`s, to within 3 mm.
constexpr double kStandsWithinM = 0.004;

// How far below a platform what it stands on may lie, in metres: the land of the railway on the
// ground lies a layer below the bed (kDistrictsUpM).
constexpr double kStandsBelowM = 0.05;

// The heights a platform stands on: the bed or the top of the embankment.
double BaseM(bool embankment) {
    return embankment ? CityGrammar::Detail::kEmbankmentHighM : 0.0;
}

Made MadeOf(std::optional<Made> made) {
    EXPECT_TRUE(made.has_value());
    return std::move(made).value_or(Made{});
}

// The Layout of `one` with its station, and with a street across the railway under its platforms
// when `street` says so, and a river when `river` does.
Layout LayoutOf(const Case& one, bool street = false, bool river = false) {
    Layout layout = MadeOf(StationLayouts::WithStation(one)).mLayout;
    if (street) {
        StationLayouts::AddCrossingStreet(layout);
    }
    if (river) {
        StationLayouts::AddCrossingRiver(layout);
    }
    return layout;
}

// The index in Layout::mFootprints of the station's building.
std::uint32_t StationBuildingOf(const Layout& layout) {
    const auto found = std::ranges::find_if(layout.mFootprints, [&](const Footprint& footprint) {
        return footprint.mLot == layout.mStation->mLot;
    });
    return static_cast<std::uint32_t>(found - layout.mFootprints.begin());
}

// The ground of `layout`, with nothing logged and without a fault that LinesChecks finds.
GroundObjects CheckedGround(const Layout& layout) {
    RecordingLogSink sink;
    GroundObjects objects = MakeGroundObjects(layout, nullptr, &sink).value();
    for (const RecordingLogSink::Record& record : sink.Records()) {
        ADD_FAILURE() << record.mMessage;
    }
    LinesChecks::Measured measured;
    EXPECT_EQ(LinesChecks::FaultOf(layout, LinesChecks::WithoutLinesOf(layout), objects, measured),
              "");
    return objects;
}

// The buildings of `layout` in `detail`, without a Rule File, which the station doesn't need.
std::vector<BuildingObject> BuildingsOf(const Layout& layout, LevelOfDetail detail,
                                        CityGrammar::Executor* executor = nullptr) {
    RecordingLogSink sink;
    CityGrammar::Result<std::vector<BuildingObject>> made =
        MakeBuildingObjects(layout, {.mDetail = detail}, executor, &sink);
    EXPECT_TRUE(made.has_value()) << (made.has_value() ? "" : made.error().mMessage);
    // No line about simpler roofs.
    EXPECT_TRUE(sink.Records().empty());
    return made.has_value() ? std::move(made).value() : std::vector<BuildingObject>{};
}

// `mesh` turned about its zero point so that `facing` looks along +z, as BuildingObject says.
FacadeMesh Turned(FacadeMesh mesh, const CityGrammar::Detail::GridVector& facing) {
    const auto east = static_cast<double>(facing.mEast);
    const auto north = static_cast<double>(facing.mNorth);
    const double length = std::sqrt((east * east) + (north * north));
    const double cos = -north / length;
    const double sin = east / length;
    for (CityGrammar::MeshPoint& point : mesh.mPoints) {
        for (std::array<float, 3>* vector : {&point.mPosition, &point.mNormal}) {
            const auto x = static_cast<double>((*vector)[0]);
            const auto z = static_cast<double>((*vector)[2]);
            (*vector)[0] = static_cast<float>((x * cos) - (z * sin));
            (*vector)[2] = static_cast<float>((x * sin) + (z * cos));
        }
    }
    return mesh;
}

// What differs between `a` and `b`, or nothing: their parts and triangles, and their points to
// within kTurnedWithinM.
std::string DifferenceOf(const FacadeMesh& a, const FacadeMesh& b) {
    if (a.mTriangles != b.mTriangles || a.mPoints.size() != b.mPoints.size() ||
        a.mParts.size() != b.mParts.size()) {
        return "the triangles differ";
    }
    for (std::size_t i = 0; i < a.mParts.size(); ++i) {
        const auto& [colourA, firstA, countA, firstTriangleA, trianglesA] = a.mParts[i];
        const auto& [colourB, firstB, countB, firstTriangleB, trianglesB] = b.mParts[i];
        if (colourA != colourB || firstA != firstB || countA != countB ||
            firstTriangleA != firstTriangleB || trianglesA != trianglesB) {
            return std::format("part {} differs", i);
        }
    }
    for (std::size_t i = 0; i < a.mPoints.size(); ++i) {
        for (std::size_t k = 0; k < 3; ++k) {
            if (std::abs(static_cast<double>(a.mPoints[i].mPosition.at(k)) -
                         static_cast<double>(b.mPoints[i].mPosition.at(k))) > kTurnedWithinM) {
                return std::format("point {} differs", i);
            }
        }
    }
    return "";
}

// The triangles that look up and lie flat, from `baseM` - kStandsBelowM up to `baseM`, of
// `triangles`: what a platform may stand on.
Triangles FlatAt(const Triangles& triangles, double baseM) {
    Triangles flat;
    for (const Triangle& triangle : triangles) {
        const bool level = std::ranges::all_of(triangle.mCorners, [&](const Corner& corner) {
            return corner.mUp <= baseM + LinesChecks::kSameHeightM &&
                   corner.mUp >= baseM - kStandsBelowM;
        });
        if (level && LinesChecks::TwiceVectorArea(triangle).mUp > 0.0) {
            flat.push_back(triangle);
        }
    }
    return flat;
}

Rings Joined(const Triangles& triangles) {
    return LinesChecks::Combined(CityGrammar::Detail::BooleanOperation::Union,
                                 LinesChecks::RingsOf(triangles), {});
}

double SquareMetresOf(CityGrammar::Detail::BooleanOperation operation, const Rings& a,
                      const Rings& b) {
    return LinesChecks::SquareMetresOf(LinesChecks::Combined(operation, a, b));
}

// Expects the platforms of `objects`, seen from above, to lie wholly over the top of the
// embankment or a bridge, or over the ground, and returns how much of them lies over the top of a
// bridge of the railway, in square metres.
double ExpectPlatformsStand(const GroundObjects& objects, bool embankment) {
    using CityGrammar::Detail::BooleanOperation;
    const double baseM = BaseM(embankment);
    const Triangles railway = LinesChecks::TrianglesOf(objects.mRailway);
    const LinesChecks::RailwayParts parts = LinesChecks::RailwayPartsOf(railway, embankment);
    const Rings platforms = Joined(LinesChecks::At(parts.mPlatforms, "concrete", {baseM + 0.8}));
    EXPECT_GT(LinesChecks::SquareMetresOf(platforms), 100.0);
    Triangles under = FlatAt(LinesChecks::Of(railway, "gravel"), baseM);
    const Triangles bridges = FlatAt(parts.mBridges, baseM);
    under.insert(under.end(), bridges.begin(), bridges.end());
    if (!embankment) {
        const Triangles ground = FlatAt(LinesChecks::TrianglesOf(objects.mGround), baseM);
        under.insert(under.end(), ground.begin(), ground.end());
    }
    // Slivers along the edges, which are cut in `double`s, to within 3 mm.
    EXPECT_LT(SquareMetresOf(BooleanOperation::Difference, platforms, Joined(under)),
              kStandsWithinM * 2.0 * 140.0);
    return SquareMetresOf(BooleanOperation::Intersection, platforms, Joined(bridges));
}

// A hash of every bit of `mesh`.
std::uint64_t HashOf(std::uint64_t hash, const FacadeMesh& mesh) {
    const auto add = [&hash](std::uint32_t word) {
        for (int shift = 0; shift < 32; shift += 8) {
            hash = (hash ^ ((word >> shift) & 0xffU)) * 0x100000001b3U;
        }
    };
    for (const CityGrammar::MeshPoint& point : mesh.mPoints) {
        for (const float value : point.mPosition) {
            add(std::bit_cast<std::uint32_t>(value));
        }
        for (const float value : point.mNormal) {
            add(std::bit_cast<std::uint32_t>(value));
        }
    }
    for (const std::array<std::uint32_t, 3>& triangle : mesh.mTriangles) {
        for (const std::uint32_t index : triangle) {
            add(index);
        }
    }
    for (const CityGrammar::Detail::FacadePart& part : mesh.mParts) {
        add(static_cast<std::uint32_t>(part.mColour));
        add(static_cast<std::uint32_t>(part.mTriangleCount));
    }
    return hash;
}

std::uint64_t HashOf(std::uint64_t hash, const GroundObjects& objects) {
    return HashOf(HashOf(HashOf(HashOf(hash, objects.mGround), objects.mRiver), objects.mRailway),
                  objects.mWalls);
}

CityGrammar::ThreadPool& Pool() {
    static CityGrammar::ThreadPool sPool(8);
    return sPool;
}

} // namespace

// ---- The building

TEST(StationObjects, TheBuildingIsTheMeshOfMakeStationInEachLevelInEveryCase) {
    for (const Case& one : AllCases()) {
        SCOPED_TRACE(NameOf(one));
        const Layout layout = LayoutOf(one);
        const std::uint32_t building = StationBuildingOf(layout);
        const Footprint& footprint = layout.mFootprints.at(building);
        for (const LevelOfDetail level : kLevels) {
            SCOPED_TRACE(static_cast<int>(level));
            const std::vector<BuildingObject> objects = BuildingsOf(layout, level);
            ASSERT_EQ(objects.size(), 1U);
            const BuildingObject& object = objects.front();
            EXPECT_EQ(object.mFootprints, std::vector<std::uint32_t>{building});
            // Its front faces out of Station::mFront, away from the railway towards the street.
            const std::uint32_t front = layout.mStation->mFront;
            const CityGrammar::Detail::GridPoint& from = footprint.mOutline.at(front);
            const CityGrammar::Detail::GridPoint& to =
                footprint.mOutline.at((front + 1) % footprint.mOutline.size());
            EXPECT_EQ(object.mFacing.mEast, to.mNorth - from.mNorth);
            EXPECT_EQ(object.mFacing.mNorth, from.mEast - to.mEast);
            const FacadeMesh expected =
                Turned(CityGrammar::Detail::MakeStation({.mOutline = footprint.mOutline,
                                                         .mFront = front,
                                                         .mZero = object.mZero,
                                                         .mDetail = level}),
                       object.mFacing);
            EXPECT_EQ(DifferenceOf(object.mMesh, expected), "");
        }
    }
}

TEST(StationObjects, TheBuildingNeedsNoRuleFileWhichItWouldNeedWithoutTheStation) {
    // BuildingsOf passes no Rule File, and the station is made all the same.
    Layout layout = LayoutOf({});
    EXPECT_EQ(BuildingsOf(layout, LevelOfDetail::Full).size(), 1U);
    // Without the station, the same building is made by the rules of its District Kind, which no
    // file has.
    layout.mStation.reset();
    const CityGrammar::Result<std::vector<BuildingObject>> byRules =
        MakeBuildingObjects(layout, {.mDetail = LevelOfDetail::Full}, nullptr, nullptr);
    ASSERT_FALSE(byRules.has_value());
    EXPECT_EQ(byRules.error().mCode, CityGrammar::ErrorCode::OutOfRange);
}

// ---- The platforms and the embankment

TEST(StationObjects, ThePlatformsStandOnTheTopOfTheEmbankmentOrOnTheGroundInEveryCase) {
    for (const Case& one : AllCases()) {
        SCOPED_TRACE(NameOf(one));
        const Layout layout = LayoutOf(one);
        const GroundObjects objects = CheckedGround(layout);
        const LinesChecks::RailwayParts parts = LinesChecks::RailwayPartsOf(
            LinesChecks::TrianglesOf(objects.mRailway), one.mEmbankment);
        // Two platforms, each a body of its own.
        EXPECT_EQ(LinesChecks::BodiesOf(parts.mPlatforms).size(), 2U);
        ExpectPlatformsStand(objects, one.mEmbankment);
        // 140 m by 3.5 m, less or more on a bend.
        const Triangles tops =
            LinesChecks::At(parts.mPlatforms, "concrete", {BaseM(one.mEmbankment) + 0.8});
        EXPECT_NEAR(LinesChecks::AreaFromAbove(tops), 2.0 * 140.0 * 3.5, 1.0);
    }
}

TEST(StationObjects, TheTopOfTheEmbankmentIsWiderAlongThePlatformsAndItsBottomIsNot) {
    for (const bool bent : {false, true}) {
        SCOPED_TRACE(bent ? "bent" : "straight");
        const Case one{.mBent = bent, .mEmbankment = true};
        const GroundObjects before =
            CheckedGround(MadeOf(StationLayouts::WithoutStation(one)).mLayout);
        const GroundObjects after = CheckedGround(LayoutOf(one));
        const auto top = [](const GroundObjects& objects) {
            return LinesChecks::At(LinesChecks::TrianglesOf(objects.mRailway), "gravel", {5.5});
        };
        // The land it takes: its top and its slopes, seen from above.
        const auto land = [&top](const GroundObjects& objects) {
            Triangles triangles = top(objects);
            const Triangles slopes =
                LinesChecks::Of(LinesChecks::TrianglesOf(objects.mRailway), "park");
            triangles.insert(triangles.end(), slopes.begin(), slopes.end());
            return LinesChecks::SquareMetresOf(LinesChecks::Combined(
                CityGrammar::Detail::BooleanOperation::Union, LinesChecks::RingsOf(triangles), {}));
        };
        // 3.85 m wider on each side along the 140 m of the platforms, and half as much along the
        // 10 m beyond each end.
        EXPECT_NEAR(LinesChecks::AreaFromAbove(top(after)) -
                        LinesChecks::AreaFromAbove(top(before)),
                    2.0 * 3.85 * (140.0 + 10.0), 2.0);
        EXPECT_NEAR(land(after), land(before), 1.0);
    }
}

TEST(StationObjects, AStreetPassesUnderThePlatformsOnABridgeAsWideAsTheTop) {
    for (const bool bent : {false, true}) {
        SCOPED_TRACE(bent ? "bent" : "straight");
        const Layout layout = LayoutOf({.mBent = bent, .mEmbankment = true}, true);
        const GroundObjects objects = CheckedGround(layout);
        // The platforms go on over the bridge: corners of them stand on it.
        // Both platforms, 3.5 m wide, over the street, 12 m wide, or more where it crosses at an
        // angle.
        EXPECT_GT(ExpectPlatformsStand(objects, true), 2.0 * 3.5 * 12.0 - 1.0);
        const LinesChecks::RailwayParts parts =
            LinesChecks::RailwayPartsOf(LinesChecks::TrianglesOf(objects.mRailway), true);
        EXPECT_EQ(LinesChecks::BodiesOf(parts.mPlatforms).size(), 2U);
        // The bridge is as wide as the top there: 17.2 m in place of 9.5 m, over the same street.
        Layout before =
            MadeOf(StationLayouts::WithoutStation({.mBent = bent, .mEmbankment = true})).mLayout;
        StationLayouts::AddCrossingStreet(before);
        const auto bridgeTop = [](const GroundObjects& ground) {
            return LinesChecks::AreaFromAbove(
                FlatAt(LinesChecks::RailwayPartsOf(LinesChecks::TrianglesOf(ground.mRailway), true)
                           .mBridges,
                       BaseM(true)));
        };
        const double narrowSquareM = bridgeTop(CheckedGround(before));
        EXPECT_GT(narrowSquareM, 9.5 * 12.0 - 1.0);
        EXPECT_NEAR(bridgeTop(objects), narrowSquareM * 17.2 / 9.5, 1.0);
    }
}

TEST(StationObjects, TheRiverPassesUnderThePlatformsOnAnEmbankment) {
    for (const bool bent : {false, true}) {
        SCOPED_TRACE(bent ? "bent" : "straight");
        const Layout layout = LayoutOf({.mBent = bent, .mEmbankment = true}, true, true);
        const GroundObjects objects = CheckedGround(layout);
        // Over the street and the water, 16 m wide, whose Bank is a quay beside the embankment.
        EXPECT_GT(ExpectPlatformsStand(objects, true), 2.0 * 3.5 * (12.0 + 16.0) - 1.0);
        const LinesChecks::RailwayParts parts =
            LinesChecks::RailwayPartsOf(LinesChecks::TrianglesOf(objects.mRailway), true);
        EXPECT_EQ(LinesChecks::BodiesOf(parts.mPlatforms).size(), 2U);
    }
}

TEST(StationObjects, OnTheGroundThePlatformsLeaveOutTheLandOfAStreetAndTheRiver) {
    for (const bool bent : {false, true}) {
        SCOPED_TRACE(bent ? "bent" : "straight");
        for (const bool river : {false, true}) {
            SCOPED_TRACE(river ? "and a river" : "a street");
            const Layout layout = LayoutOf({.mBent = bent}, true, river);
            const GroundObjects objects = CheckedGround(layout);
            ExpectPlatformsStand(objects, false);
            const LinesChecks::RailwayParts parts =
                LinesChecks::RailwayPartsOf(LinesChecks::TrianglesOf(objects.mRailway), false);
            // Each platform is cut in two by the street, and in three with the river, each piece
            // closed at its ends.
            EXPECT_EQ(LinesChecks::BodiesOf(parts.mPlatforms).size(), river ? 6U : 4U);
            const std::optional<Rings> streets = CityGrammar::Detail::StreetLandOf(layout);
            ASSERT_TRUE(streets.has_value());
            const Rings platforms = LinesChecks::Combined(
                CityGrammar::Detail::BooleanOperation::Union,
                LinesChecks::RingsOf(LinesChecks::At(parts.mPlatforms, "concrete", {0.8})), {});
            EXPECT_LT(
                LinesChecks::SquareMetresOf(LinesChecks::Combined(
                    CityGrammar::Detail::BooleanOperation::Intersection, platforms, *streets)),
                0.01);
        }
    }
}

// ---- Everything

TEST(StationObjects, TheGlbFileHasOneObjectCalledStationAndNoMistake) {
    for (const bool embankment : {false, true}) {
        SCOPED_TRACE(embankment ? "on an embankment" : "on the ground");
        const Layout layout = LayoutOf({.mEmbankment = embankment}, true);
        const GroundObjects ground = CheckedGround(layout);
        const std::vector<BuildingObject> buildings = BuildingsOf(layout, LevelOfDetail::Full);
        const CityGrammar::Result<std::vector<std::uint8_t>> bytes = CityGrammar::Detail::EncodeGlb(
            CityGrammar::Detail::SettlementScene(layout, buildings, ground, {}));
        ASSERT_TRUE(bytes.has_value());
        std::vector<std::string> problems = GlbChecks::Problems(*bytes);
        for (const std::string& problem : problems) {
            ADD_FAILURE() << problem;
        }
        const std::optional<GlbChecks::GlbFile> file = GlbChecks::Split(*bytes, problems);
        ASSERT_TRUE(file.has_value());
        std::size_t stations = 0;
        for (const Json::Value& node : GlbChecks::ListOf(file->mJson, "nodes")) {
            const Json::Value* name = node.Find("name");
            ASSERT_NE(name, nullptr);
            if (!name->mText.starts_with("station")) {
                continue;
            }
            ++stations;
            EXPECT_EQ(name->mText, "station_00001");
            const Json::Value* extras = node.Find("extras");
            ASSERT_NE(extras, nullptr);
            const Json::Value* amenity = extras->Find("Amenity");
            ASSERT_NE(amenity, nullptr);
            EXPECT_EQ(amenity->mText, "station");
        }
        EXPECT_EQ(stations, 1U);
    }
}

TEST(StationObjects, MakeBuildingsAndMakeGroundHaveTheStationAndThePlatforms) {
    for (const bool embankment : {false, true}) {
        SCOPED_TRACE(embankment ? "on an embankment" : "on the ground");
        const Layout layout = LayoutOf({.mEmbankment = embankment});
        const std::uint32_t station = StationBuildingOf(layout);
        const CityGrammar::Settlement settlement =
            CityGrammar::Detail::SettlementAccess::Make(layout);
        const CityGrammar::Result<CityGrammar::BuildingsOfSettlement> buildings =
            CityGrammar::MakeBuildings(settlement, CityGrammar::GlbDetail::Full, &Pool(), nullptr);
        ASSERT_TRUE(buildings.has_value()) << buildings.error().mMessage;
        std::size_t triangles = 0;
        for (const CityGrammar::DistrictBuildings& district : buildings->mDistricts) {
            for (const CityGrammar::PartOfBuildings& part : district.mParts) {
                for (std::size_t t = 0; t < part.mTriangles.size(); ++t) {
                    EXPECT_EQ(CityGrammar::BuildingOfTriangle(part, t), station);
                    ++triangles;
                }
            }
        }
        EXPECT_GT(triangles, 100U);

        const CityGrammar::Result<CityGrammar::GroundOfSettlement> ground =
            CityGrammar::MakeGround(settlement, &Pool(), nullptr);
        ASSERT_TRUE(ground.has_value()) << ground.error().mMessage;
        // The tops of the platforms, in `concrete` at 0.8 m above the bed or the embankment.
        const auto concrete = std::ranges::find(ground->mColours, std::string("concrete"),
                                                &CityGrammar::MeshColour::mName);
        ASSERT_NE(concrete, ground->mColours.end());
        const auto colour = static_cast<std::size_t>(concrete - ground->mColours.begin());
        const auto topM = static_cast<float>(BaseM(embankment) + 0.8);
        std::size_t tops = 0;
        for (const CityGrammar::PartOfGround& part : ground->mRailway.mParts) {
            for (const CityGrammar::ColourTriangles& run : part.mColours) {
                if (run.mColour != colour) {
                    continue;
                }
                for (std::size_t t = run.mFirstTriangle;
                     t < run.mFirstTriangle + run.mTriangleCount; ++t) {
                    tops +=
                        std::ranges::all_of(part.mTriangles[t],
                                            [&](std::uint32_t index) {
                                                return std::abs(part.mPoints[index].mPosition[1] -
                                                                topM) < 1e-4F;
                                            })
                            ? 1U
                            : 0U;
                }
            }
        }
        EXPECT_GE(tops, 4U);
    }
}

TEST(StationObjects, GivesTheSameOnOneAndOnManyThreadsAndInAnyOrder) {
    for (const bool embankment : {false, true}) {
        SCOPED_TRACE(embankment ? "on an embankment" : "on the ground");
        const Layout layout = LayoutOf({.mBent = true, .mEmbankment = embankment}, true, true);
        const GroundObjects alone = MakeGroundObjects(layout, nullptr, nullptr).value();
        const std::vector<BuildingObject> buildings = BuildingsOf(layout, LevelOfDetail::Full);
        ShuffledExecutor shuffled(7);
        for (CityGrammar::Executor* executor :
             std::array<CityGrammar::Executor*, 2>{&Pool(), &shuffled}) {
            EXPECT_EQ(HashOf(0, MakeGroundObjects(layout, executor, nullptr).value()),
                      HashOf(0, alone));
            const std::vector<BuildingObject> many =
                BuildingsOf(layout, LevelOfDetail::Full, executor);
            ASSERT_EQ(many.size(), buildings.size());
            EXPECT_EQ(HashOf(0, many.front().mMesh), HashOf(0, buildings.front().mMesh));
        }
    }
}

TEST(StationObjects, EveryLayoutWithoutAStationGivesTheSameMeshesAsBefore) {
    // Pinned before the station came into 3D (#384), on Linux: the ground, the river, the railway
    // and the walls of each Layout of StationLayouts without its station, alone and with a street
    // and a river across the railway, bit for bit. Debug and Release, and Windows, must give the
    // same, as they do for the pinned ground of LinesObjectsTest.
    std::uint64_t hash = 0xcbf29ce484222325U;
    for (const Case& one : AllCases()) {
        for (const bool crossed : {false, true}) {
            Layout layout = MadeOf(StationLayouts::WithoutStation(one)).mLayout;
            if (crossed) {
                StationLayouts::AddCrossingStreet(layout);
                StationLayouts::AddCrossingRiver(layout);
            }
            hash = HashOf(hash, MakeGroundObjects(layout, nullptr, nullptr).value());
        }
    }
    EXPECT_EQ(hash, 0x69fcd19aa8daeac3U) << std::format("{:#x}", hash);
}

TEST(StationObjects, WithoutItsStationALayoutHasTheRailwayItHadBefore) {
    for (const bool embankment : {false, true}) {
        const Case one{.mBent = true, .mEmbankment = embankment};
        Layout layout = LayoutOf(one);
        const GroundObjects with = MakeGroundObjects(layout, nullptr, nullptr).value();
        layout.mStation.reset();
        const GroundObjects without = MakeGroundObjects(layout, nullptr, nullptr).value();
        const GroundObjects before =
            MakeGroundObjects(MadeOf(StationLayouts::WithoutStation(one)).mLayout, nullptr, nullptr)
                .value();
        EXPECT_EQ(HashOf(0, without.mRailway), HashOf(0, before.mRailway));
        EXPECT_NE(HashOf(0, with.mRailway), HashOf(0, before.mRailway));
    }
}
