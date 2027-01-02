#include "Settlement/GrowSurroundings.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Int128.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutHash.hpp"
#include "Layout/Surroundings.hpp"
#include "Objects/GroundObjects.hpp"
#include "Plan/DrawLayout.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/FakeExecutors.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Surroundings/SurroundingsLayouts.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Growing the Surroundings of a Borough (#382): one more Phase of the Gründerzeit beyond its edge,
// grown into a copy of its Layout, of which only what is drawn comes back.

namespace {

using CityGrammar::ErrorCode;
using CityGrammar::Executor;
using CityGrammar::PhaseSettings;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::SettlementSettings;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::Boolean;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GrowSurroundings;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::HashLayout;
using CityGrammar::Detail::Int128;
using CityGrammar::Detail::kSurroundingsDepthM;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Locate;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RingSide;
using CityGrammar::Detail::Surroundings;
using CityGrammar::Detail::SurroundingsMainBuildings;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using CityGrammar::Detail::WhatWasAdded;

// The three kinds of Borough that the tests grow the Surroundings of.
enum class Kind : std::uint8_t {
    // A village, then a Phase of the Gründerzeit.
    VillageAndGruenderzeit,
    // The same with a Contemporary Phase after it.
    WithContemporary,
    // A first Phase of the Gründerzeit.
    GruenderzeitStart,
};

constexpr std::array kKinds = {Kind::VillageAndGruenderzeit, Kind::WithContemporary,
                               Kind::GruenderzeitStart};

// The seeds of each kind.
constexpr std::array<std::uint64_t, 5> kSeeds = {1, 2, 3, 4, 5};

std::string_view NameOf(Kind kind) {
    switch (kind) {
    case Kind::VillageAndGruenderzeit:
        return "village and Gründerzeit";
    case Kind::WithContemporary:
        return "village, Gründerzeit and Contemporary";
    case Kind::GruenderzeitStart:
        return "Gründerzeit start";
    }
    return "";
}

SettlementSettings SettingsOf(Kind kind, std::uint64_t seed) {
    SettlementSettings settings{.mSeed = seed, .mBorough = true};
    switch (kind) {
    case Kind::VillageAndGruenderzeit:
        settings.mPhases = {PhaseSettings{.mEra = "Pre-industrial", .mMainBuildings = 150},
                            PhaseSettings{.mEra = "Gründerzeit", .mMainBuildings = 600}};
        break;
    case Kind::WithContemporary:
        settings.mPhases = {PhaseSettings{.mEra = "Pre-industrial", .mMainBuildings = 150},
                            PhaseSettings{.mEra = "Gründerzeit", .mMainBuildings = 400},
                            PhaseSettings{.mEra = "Contemporary", .mMainBuildings = 250}};
        break;
    case Kind::GruenderzeitStart:
        settings.mPhases = {PhaseSettings{.mEra = "Gründerzeit", .mMainBuildings = 700}};
        break;
    }
    return settings;
}

std::vector<std::string_view> BuiltInTexts() {
    std::vector<std::string_view> texts;
    for (const CityGrammar::BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        texts.push_back(file.mText);
    }
    return texts;
}

ThreadPool& Pool() {
    static ThreadPool sPool(8);
    return sPool;
}

// A Borough and its Surroundings.
struct Grown {
    Layout mBorough;
    SettlementSettings mSettings;
    std::uint64_t mHashBefore = 0;
    Surroundings mSurroundings;
    std::vector<CityGrammar::Testing::RecordingLogSink::Record> mLog;
};

// The Borough of `kind` with `seed` and its Surroundings, made once for all tests.
const Grown& GrownOf(Kind kind, std::uint64_t seed) {
    static std::map<std::pair<Kind, std::uint64_t>, Grown> sGrown;
    const auto key = std::pair(kind, seed);
    if (const auto found = sGrown.find(key); found != sGrown.end()) {
        return found->second;
    }
    Grown grown;
    grown.mSettings = SettingsOf(kind, seed);
    const Result<Settlement> made =
        CityGrammar::MakeSettlement(grown.mSettings, BuiltInTexts(), &Pool(), nullptr);
    EXPECT_TRUE(made.has_value()) << made.error().mMessage;
    if (made.has_value()) {
        grown.mBorough = CityGrammar::Detail::LayoutOf(*made);
        grown.mHashBefore = HashLayout(grown.mBorough);
        CityGrammar::Testing::RecordingLogSink log;
        Result<Surroundings> surroundings =
            GrowSurroundings(grown.mBorough, grown.mSettings, &Pool(), &log);
        EXPECT_TRUE(surroundings.has_value()) << surroundings.error().mMessage;
        if (surroundings.has_value()) {
            grown.mSurroundings = std::move(surroundings).value();
        }
        grown.mLog = log.Records();
    }
    return sGrown.emplace(key, std::move(grown)).first->second;
}

// Calls `check` with each Borough and its Surroundings, inside a trace that names them.
template <class Check>
void ForEachBorough(const Check& check) {
    for (const Kind kind : kKinds) {
        for (const std::uint64_t seed : kSeeds) {
            SCOPED_TRACE(std::format("{}, seed {}", NameOf(kind), seed));
            check(GrownOf(kind, seed));
        }
    }
}

// The area of `rings`, in square metres.
double SquareMetresOf(const Rings& rings) {
    Int128 twiceSquareGu = 0;
    for (const Ring& ring : rings) {
        twiceSquareGu = twiceSquareGu + TwiceSignedArea(ring);
    }
    return TwiceAreaToSquareMetres(twiceSquareGu);
}

// The outlines of the Districts of `layout`, joined.
Rings DistrictsOf(const Layout& layout) {
    return CityGrammar::Detail::DistrictLand(layout).value_or(Rings{});
}

// Whether `point` lies inside `rings`, rings that don't cross, such as canonical ones: inside an
// odd number of them.
bool Inside(const Rings& rings, const GridPoint& point) {
    bool inside = false;
    for (const Ring& ring : rings) {
        if (Locate(ring, point) != RingSide::Outside) {
            inside = !inside;
        }
    }
    return inside;
}

// A point on the way from `from` to `to`, at the share `share` of it.
GridPoint Between(const GridPoint& from, const GridPoint& to, double share) {
    return {.mEast = from.mEast + static_cast<std::int64_t>(std::floor(
                                      static_cast<double>(to.mEast - from.mEast) * share)),
            .mNorth = from.mNorth + static_cast<std::int64_t>(std::floor(
                                        static_cast<double>(to.mNorth - from.mNorth) * share))};
}

// The points every `stepM` metres along each outer ring of `rings`, counter-clockwise ones.
std::vector<GridPoint> PointsAlong(const Rings& rings, double stepM) {
    std::vector<GridPoint> points;
    for (const Ring& ring : rings) {
        if (TwiceSignedArea(ring) <= Int128(0)) {
            continue;
        }
        double leftM = 0.0;
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const GridPoint& from = ring[i];
            const GridPoint& to = ring[(i + 1) % ring.size()];
            const double eastM = GuToMetres(to.mEast - from.mEast);
            const double northM = GuToMetres(to.mNorth - from.mNorth);
            const double lengthM = std::sqrt((eastM * eastM) + (northM * northM));
            while (leftM < lengthM) {
                points.push_back(Between(from, to, leftM / lengthM));
                leftM += stepM;
            }
            leftM -= lengthM;
        }
    }
    return points;
}

// The sum of the areas where `rings` and `other` overlap, in square metres.
double OverlapSquareM(const Rings& rings, const Rings& other) {
    const std::optional<Rings> both = Boolean(BooleanOperation::Intersection, rings, other);
    EXPECT_TRUE(both.has_value());
    return both.has_value() ? SquareMetresOf(*both) : 0.0;
}

// The areas of the Blocks of `surroundings`, together.
Rings BlocksOf(const Surroundings& surroundings) {
    Rings areas;
    for (const CityGrammar::Detail::SurroundingsBlock& block : surroundings.mBlocks) {
        areas.insert(areas.end(), block.mArea.begin(), block.mArea.end());
    }
    return areas;
}

// The outlines of the buildings of `surroundings`, together.
Rings BuildingsOf(const Surroundings& surroundings) {
    Rings outlines;
    for (const CityGrammar::Detail::SurroundingsBuilding& building : surroundings.mBuildings) {
        outlines.push_back(building.mOutline);
    }
    return outlines;
}

// A Borough, and a copy of it with one District more: a house with a side wing, and a church with a
// nave, a tower and two arms, as Placement stores them.
struct WithChurch {
    Layout mBorough = SurroundingsLayouts::Borough();
    Layout mGrown = SurroundingsLayouts::Borough();
    std::uint32_t mDistrict = 0;
    // The parts of the church, and the house without its side wing.
    Ring mNave = SurroundingsLayouts::Rectangle(-300.0, 20.0, -290.0, 50.0);
    Ring mTower = SurroundingsLayouts::Rectangle(-300.0, 10.0, -290.0, 20.0);
    Ring mWestArm = SurroundingsLayouts::Rectangle(-306.0, 35.0, -300.0, 43.0);
    Ring mEastArm = SurroundingsLayouts::Rectangle(-290.0, 35.0, -284.0, 43.0);
    Ring mHouse = SurroundingsLayouts::Rectangle(-260.0, 10.0, -240.0, 22.0);
};

WithChurch LayoutWithChurch() {
    WithChurch made;
    Layout& grown = made.mGrown;
    made.mDistrict = static_cast<std::uint32_t>(grown.mDistricts.size());
    const Ring land = SurroundingsLayouts::Rectangle(-320.0, 0.0, -200.0, 100.0);
    grown.mDistricts.push_back(
        {.mOutline = {land}, .mEra = "Gründerzeit", .mDistrictKind = "tenements"});
    const auto block = static_cast<std::uint32_t>(grown.mBlocks.size());
    grown.mBlocks.push_back({.mDistrict = made.mDistrict, .mArea = {land}});
    const auto churchLot = static_cast<std::uint32_t>(grown.mLots.size());
    grown.mLots.push_back({.mBlock = block, .mArea = {land}, .mAmenity = AmenityKind::Church});
    grown.mLots.push_back({.mBlock = block, .mArea = {land}});
    const auto add = [&grown](std::uint32_t lot, const Ring& outline, std::int32_t storeys,
                              double eavesM, std::optional<std::uint32_t> of) {
        grown.mFootprints.push_back(
            {.mLot = lot,
             .mOutline = outline,
             .mSharedWalls = std::vector<bool>(4, false),
             .mStoreys = storeys,
             .mEavesHeightGu = MetresToGu(eavesM),
             .mPart = of.has_value() ? BuildingPart::SideWing : BuildingPart::MainBuilding,
             .mMainBuilding = of});
        return static_cast<std::uint32_t>(grown.mFootprints.size() - 1);
    };
    const std::uint32_t nave = add(churchLot, made.mNave, 1, 5.4, std::nullopt);
    add(churchLot, made.mTower, 1, 37.0, nave);
    add(churchLot, made.mWestArm, 1, 5.4, nave);
    add(churchLot, made.mEastArm, 1, 5.4, nave);
    const std::uint32_t house = add(churchLot + 1, made.mHouse, 5, 19.0, std::nullopt);
    add(churchLot + 1, SurroundingsLayouts::Rectangle(-260.0, 22.0, -254.0, 34.0), 4, 15.0, house);
    return made;
}

TEST(WhatWasAdded, KeepsTheTowerAndTheArmsOfAChurchButNoOtherSideWing) {
    const WithChurch made = LayoutWithChurch();
    const std::optional<Surroundings> added =
        WhatWasAdded(made.mBorough, made.mGrown, std::span(&made.mDistrict, 1));
    ASSERT_TRUE(added.has_value());
    EXPECT_EQ(BuildingsOf(*added),
              (Rings{made.mNave, made.mTower, made.mWestArm, made.mEastArm, made.mHouse}));
    ASSERT_EQ(added->mBuildings.size(), 5U);
    // 11 storeys give the tower a box 38.2 m high, the closest to its eaves at 37 m.
    EXPECT_EQ(added->mBuildings[0].mStoreys, 1);
    EXPECT_EQ(added->mBuildings[1].mStoreys, 11);
    EXPECT_EQ(added->mBuildings[2].mStoreys, 1);
    EXPECT_EQ(added->mBuildings[3].mStoreys, 1);
    // A house keeps its own storeys, whatever its eaves.
    EXPECT_EQ(added->mBuildings[4].mStoreys, 5);
}

TEST(WhatWasAdded, LeavesOutAWholeChurchWhenOnePartReachesIntoTheRiver) {
    WithChurch made = LayoutWithChurch();
    // Land that only the western arm reaches into.
    made.mGrown.mRiver->mLand = {SurroundingsLayouts::Rectangle(-340.0, -500.0, -303.0, 500.0)};
    const std::optional<Surroundings> added =
        WhatWasAdded(made.mBorough, made.mGrown, std::span(&made.mDistrict, 1));
    ASSERT_TRUE(added.has_value());
    EXPECT_EQ(BuildingsOf(*added), Rings{made.mHouse});
}

TEST(GrowSurroundings, AsksForTheMainBuildingsOfARing230MetresDeep) {
    // r = 100 m: pi (330² − 100²) / 10,000 × 15 = 466.04.
    EXPECT_EQ(SurroundingsMainBuildings(std::numbers::pi * 100.0 * 100.0), 466);
    // r = 0: pi 230² / 10,000 × 15 = 249.29.
    EXPECT_EQ(SurroundingsMainBuildings(0.0), 249);
    // r = 1,000 m: pi (1230² − 1000²) / 10,000 × 15 = 2,416.9.
    EXPECT_EQ(SurroundingsMainBuildings(std::numbers::pi * 1000.0 * 1000.0), 2417);
    // r = 5,000 m: pi (5230² − 5000²) / 10,000 × 15 = 11,087.7, more than the 10,000 that a
    // Settlement may ask for, which don't count here.
    EXPECT_EQ(SurroundingsMainBuildings(std::numbers::pi * 5000.0 * 5000.0), 11088);
}

TEST(GrowSurroundings, GrowsStreetsBlocksAndBuildingsRoundEachBorough) {
    ForEachBorough([](const Grown& grown) {
        const Surroundings& surroundings = grown.mSurroundings;
        EXPECT_FALSE(surroundings.mLand.empty());
        EXPECT_GT(surroundings.mStreets.size(), 20U);
        EXPECT_GT(surroundings.mBlocks.size(), 20U);
        EXPECT_GT(surroundings.mBuildings.size(), 200U);
        for (const CityGrammar::Detail::SurroundingsStreet& street : surroundings.mStreets) {
            EXPECT_GE(street.mCentreLine.size(), 2U);
            EXPECT_GT(street.mHalfWidthGu, 0);
        }
        for (const CityGrammar::Detail::SurroundingsBuilding& building : surroundings.mBuildings) {
            EXPECT_GE(building.mStoreys, 1);
            EXPECT_GT(TwiceSignedArea(building.mOutline), Int128(0)) << "counter-clockwise";
        }
        // Only the towers of churches are so high: tenements have at most 5 storeys.
        EXPECT_TRUE(std::ranges::any_of(
            surroundings.mBuildings, [](const CityGrammar::Detail::SurroundingsBuilding& building) {
                return building.mStoreys > 8;
            }));
    });
}

TEST(GrowSurroundings, LieAllRoundTheBorough) {
    ForEachBorough([](const Grown& grown) {
        const Rings districts = DistrictsOf(grown.mBorough);
        const std::optional<Rings> outside = CityGrammar::Detail::OffsetRings(
            districts, MetresToGu(15.0), CityGrammar::Detail::OffsetJoin::Square);
        ASSERT_TRUE(outside.has_value());
        const std::vector<GridPoint> points = PointsAlong(*outside, 5.0);
        ASSERT_GT(points.size(), 100U);
        std::size_t bare = 0;
        for (const GridPoint& point : points) {
            if (!Inside(grown.mSurroundings.mLand, point)) {
                ++bare;
            }
        }
        EXPECT_LE(static_cast<double>(bare), 0.05 * static_cast<double>(points.size()))
            << bare << " of " << points.size() << " points 15 m outside have no land";
        // The mean depth of a ring as large as their land round a circle as large as the Borough.
        const double boroughSquareM = SquareMetresOf(districts);
        const double landSquareM = SquareMetresOf(grown.mSurroundings.mLand);
        const double radiusM = std::sqrt(boroughSquareM / std::numbers::pi);
        const double depthM =
            std::sqrt((radiusM * radiusM) + (landSquareM / std::numbers::pi)) - radiusM;
        EXPECT_NEAR(depthM, kSurroundingsDepthM, 0.3 * kSurroundingsDepthM);
    });
}

// The Borough of `grown` with a river from the south to the north and a railway from the west to
// the east put in by hand, each crossing the land of its Surroundings beyond the Districts.
Layout WithRiverAndRailway(const Grown& grown) {
    Layout layout = grown.mBorough;
    std::int64_t east = 0;
    std::int64_t north = 0;
    for (const Ring& ring : DistrictsOf(layout)) {
        for (const GridPoint& point : ring) {
            east = std::max(east, point.mEast);
            north = std::max(north, point.mNorth);
        }
    }
    const double riverEastM = GuToMetres(east) + 90.0;
    const double railwayNorthM = GuToMetres(north) + 110.0;
    constexpr double kWaterM = 30.0;
    constexpr double kFarM = 3000.0;
    const CityGrammar::Detail::Path river{SurroundingsLayouts::At(riverEastM, -kFarM),
                                          SurroundingsLayouts::At(riverEastM, kFarM)};
    layout.mRiver = {.mCentreLine = river,
                     .mWaterWidthGu = MetresToGu(kWaterM),
                     .mWater = SurroundingsLayouts::Band(river, kWaterM / 2.0),
                     .mLand = SurroundingsLayouts::Band(
                         river, CityGrammar::Detail::RiverValues(true, kWaterM).mHalfLandM)};
    const CityGrammar::Detail::Path railway{SurroundingsLayouts::At(-kFarM, railwayNorthM),
                                            SurroundingsLayouts::At(kFarM, railwayNorthM)};
    layout.mRailway = {.mCentreLine = railway,
                       .mLand = SurroundingsLayouts::Band(
                           railway, CityGrammar::Detail::RailwayValues(true).mHalfLandM)};
    return layout;
}

// Whether `first` and `second` are the same Surroundings, point by point.
bool Same(const Surroundings& first, const Surroundings& second) {
    const auto sameStreets = [](const CityGrammar::Detail::SurroundingsStreet& a,
                                const CityGrammar::Detail::SurroundingsStreet& b) {
        return a.mCentreLine == b.mCentreLine && a.mHalfWidthGu == b.mHalfWidthGu;
    };
    const auto sameBlocks = [](const CityGrammar::Detail::SurroundingsBlock& a,
                               const CityGrammar::Detail::SurroundingsBlock& b) {
        return a.mArea == b.mArea && a.mOpenLand == b.mOpenLand;
    };
    const auto sameBuildings = [](const CityGrammar::Detail::SurroundingsBuilding& a,
                                  const CityGrammar::Detail::SurroundingsBuilding& b) {
        return a.mOutline == b.mOutline && a.mStoreys == b.mStoreys;
    };
    return first.mLand == second.mLand &&
           std::ranges::equal(first.mStreets, second.mStreets, sameStreets) &&
           std::ranges::equal(first.mBlocks, second.mBlocks, sameBlocks) &&
           std::ranges::equal(first.mBuildings, second.mBuildings, sameBuildings);
}

TEST(GrowSurroundings, NoBlockAndNoBuildingOverlapsTheBorough) {
    ForEachBorough([](const Grown& grown) {
        const Rings districts = DistrictsOf(grown.mBorough);
        // Together, so each of them overlaps by less than this too.
        EXPECT_LE(OverlapSquareM(BlocksOf(grown.mSurroundings), districts), 1.0);
        EXPECT_LE(OverlapSquareM(BuildingsOf(grown.mSurroundings), districts), 1.0);
    });
}

TEST(GrowSurroundings, KeepOffTheLandOfARiverAndARailway) {
    ForEachBorough([](const Grown& grown) {
        const Layout layout = WithRiverAndRailway(grown);
        const Result<Surroundings> surroundings =
            GrowSurroundings(layout, grown.mSettings, &Pool(), nullptr);
        ASSERT_TRUE(surroundings.has_value()) << surroundings.error().mMessage;
        Rings lines = layout.mRiver->mLand;
        lines.insert(lines.end(), layout.mRailway->mLand.begin(), layout.mRailway->mLand.end());
        // The lines cross the Surroundings: without them, Blocks and buildings stand on their land.
        EXPECT_GT(OverlapSquareM(BlocksOf(grown.mSurroundings), lines), 10'000.0);
        EXPECT_GT(OverlapSquareM(BuildingsOf(grown.mSurroundings), lines), 1'000.0);
        EXPECT_LE(OverlapSquareM(BlocksOf(*surroundings), lines), 1.0);
        EXPECT_LE(OverlapSquareM(BuildingsOf(*surroundings), lines), 1.0);
        EXPECT_LT(surroundings->mBuildings.size(), grown.mSurroundings.mBuildings.size());
        // Only the Blocks and buildings change: the streets and the land stay.
        EXPECT_EQ(surroundings->mLand, grown.mSurroundings.mLand);
        EXPECT_EQ(surroundings->mStreets.size(), grown.mSurroundings.mStreets.size());
        for (const CityGrammar::Detail::SurroundingsBlock& block : surroundings->mBlocks) {
            EXPECT_GT(SquareMetresOf(block.mArea), 0.0);
        }
    });
}

TEST(GrowSurroundings, LeaveTheLayoutOfTheBoroughAsItIs) {
    ForEachBorough(
        [](const Grown& grown) { EXPECT_EQ(HashLayout(grown.mBorough), grown.mHashBefore); });
}

TEST(GrowSurroundings, AreTheSameWithOneThreadOrManyAndInEveryCall) {
    const Grown& grown = GrownOf(Kind::WithContemporary, 2);
    const Result<Surroundings> alone = GrowSurroundings(grown.mBorough, grown.mSettings);
    ASSERT_TRUE(alone.has_value()) << alone.error().mMessage;
    EXPECT_TRUE(Same(*alone, grown.mSurroundings));
    CityGrammar::Testing::ShuffledExecutor shuffled(7);
    const Result<Surroundings> mixed = GrowSurroundings(grown.mBorough, grown.mSettings, &shuffled);
    ASSERT_TRUE(mixed.has_value()) << mixed.error().mMessage;
    EXPECT_TRUE(Same(*mixed, grown.mSurroundings));
    const Result<Surroundings> again =
        GrowSurroundings(grown.mBorough, grown.mSettings, &Pool(), nullptr);
    ASSERT_TRUE(again.has_value()) << again.error().mMessage;
    EXPECT_TRUE(Same(*again, grown.mSurroundings));
}

TEST(GrowSurroundings, LogsOneLineWithTheBlocksTheBuildingsAndTheTime) {
    ForEachBorough([](const Grown& grown) {
        std::size_t lines = 0;
        for (const CityGrammar::Testing::RecordingLogSink::Record& record : grown.mLog) {
            if (record.mMessage.find("Surroundings") == std::string::npos) {
                continue;
            }
            ++lines;
            EXPECT_EQ(record.mLevel, CityGrammar::LogLevel::Info);
            EXPECT_NE(record.mMessage.find(std::format("{} Blocks and {} buildings",
                                                       grown.mSurroundings.mBlocks.size(),
                                                       grown.mSurroundings.mBuildings.size())),
                      std::string::npos)
                << record.mMessage;
            EXPECT_NE(record.mMessage.find(" ms."), std::string::npos) << record.mMessage;
        }
        EXPECT_EQ(lines, 1U);
    });
}

TEST(GrowSurroundings, CanBeDrawnOnThePlanAndOnTheGround) {
    ForEachBorough([](const Grown& grown) {
        CityGrammar::Testing::RecordingLogSink log;
        const CityGrammar::Plan plan = CityGrammar::Detail::DrawLayout(
            grown.mBorough, &log, {.mStyle = CityGrammar::PlanStyle::Coloured}, nullptr,
            &grown.mSurroundings);
        EXPECT_FALSE(plan.mShapes.empty());
        const CityGrammar::Detail::GroundObjects ground =
            CityGrammar::Detail::MakeGroundObjects(grown.mBorough, &Pool(), &log, nullptr,
                                                   &grown.mSurroundings)
                .value();
        ASSERT_TRUE(ground.mSurroundings.has_value());
        EXPECT_FALSE(ground.mSurroundings->mTriangles.empty());
        for (const CityGrammar::Testing::RecordingLogSink::Record& record : log.Records()) {
            EXPECT_NE(record.mLevel, CityGrammar::LogLevel::Error) << record.mMessage;
        }
    });
}

TEST(GrowSurroundings, ReturnsStoppedWhenStoppedBeforeItStarts) {
    const Grown& grown = GrownOf(Kind::GruenderzeitStart, 1);
    const std::atomic<bool> stop = true;
    const Result<Surroundings> surroundings =
        GrowSurroundings(grown.mBorough, grown.mSettings, &Pool(), nullptr, &stop);
    ASSERT_FALSE(surroundings.has_value());
    EXPECT_EQ(surroundings.error().mCode, ErrorCode::Stopped);
}

// The flag set while an executor task runs, at several moments of the work.
TEST(GrowSurroundings, StopsSoonWhenTheFlagIsSetDuringATask) {
    using Clock = std::chrono::steady_clock;
    constexpr Clock::duration kStopWithin = std::chrono::milliseconds(100);
    constexpr int kStopTries = 3;
    const Grown& grown = GrownOf(Kind::GruenderzeitStart, 1);
    std::atomic<bool> never = false;
    CityGrammar::Testing::StoppingExecutor counting(never, static_cast<std::size_t>(-1));
    ASSERT_TRUE(GrowSurroundings(grown.mBorough, grown.mSettings, &counting).has_value());
    const std::size_t tasks = counting.Tasks();
    ASSERT_GT(tasks, 10U);
    std::size_t checked = 0;
    for (std::size_t stopAt = 0; stopAt < tasks; stopAt += tasks / 7) {
        SCOPED_TRACE(std::format("stopped at task {} of {}", stopAt, tasks));
        Clock::duration shortest = Clock::duration::max();
        for (int tries = 0; tries < kStopTries && shortest >= kStopWithin; ++tries) {
            std::atomic<bool> stop = false;
            CityGrammar::Testing::StoppingExecutor executor(stop, stopAt, &Pool());
            const Result<Surroundings> surroundings =
                GrowSurroundings(grown.mBorough, grown.mSettings, &executor, nullptr, &stop);
            const Clock::time_point returned = Clock::now();
            ASSERT_FALSE(surroundings.has_value());
            EXPECT_EQ(surroundings.error().mCode, ErrorCode::Stopped);
            const std::optional<Clock::time_point> stoppedAt = executor.StoppedAt();
            ASSERT_TRUE(stoppedAt.has_value());
            shortest = std::min(shortest, returned - *stoppedAt);
        }
        EXPECT_LT(shortest, kStopWithin);
        ++checked;
    }
    EXPECT_GE(checked, 7U);
}

} // namespace
