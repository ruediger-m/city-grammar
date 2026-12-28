#include "Placement/DistrictPlacement.hpp"

#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "HandMadeDistricts.hpp"
#include "HandMadeLots.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/LayoutHash.hpp"
#include "Placement/Placement.hpp"
#include "Plan/DrawLayout.hpp"
#include "Rules/RuleFile.hpp"
#include "fakes/FakeExecutors.hpp"
#include "unit/Rules/RuleFileChecks.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using CityGrammar::EncodePng;
using CityGrammar::ErrorCode;
using CityGrammar::Executor;
using CityGrammar::PlanImage;
using CityGrammar::RasterisePlan;
using CityGrammar::Result;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::DrawLayout;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::HashLayout;
using CityGrammar::Detail::kRoundingGu;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::Locate;
using CityGrammar::Detail::OffsetJoin;
using CityGrammar::Detail::OffsetRings;
using CityGrammar::Detail::PlaceDistrict;
using CityGrammar::Detail::PlacementSettings;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RingSide;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::WallFace;
using CityGrammar::Detail::WallLine;
using CityGrammar::Testing::RecordingExecutor;
using CityGrammar::Testing::ReverseExecutor;
using CityGrammar::Testing::ShuffledExecutor;
using HandMadeDistricts::KindSpec;
using HandMadeDistricts::MakeDistricts;
using HandMadeLots::AtM;
using RuleFileChecks::ReadTestRules;

namespace {

// One of the four Rule Files, with Lots that suit each of its District Kinds with Placement rules.
struct EraCase {
    std::string_view mFile;
    std::vector<KindSpec> mKinds;
    // HashLayout of the Layout once every District is placed with Settings().
    std::uint64_t mHash = 0;
};

const std::vector<EraCase>& EraCases() {
    static const std::vector<EraCase> kCases = {
        {.mFile = "pre_industrial.toml",
         .mKinds = {{.mDistrictKind = "village", .mWidthM = 32, .mDepthM = 62, .mCount = 3},
                    {.mDistrictKind = "grown_town", .mWidthM = 14, .mDepthM = 32, .mCount = 5},
                    {.mDistrictKind = "planned_town", .mWidthM = 9, .mDepthM = 32, .mCount = 6}},
         .mHash = 0x72E3A775A0D5411BULL},
        {.mFile = "gruenderzeit.toml",
         .mKinds = {{.mDistrictKind = "tenements", .mWidthM = 18, .mDepthM = 40, .mCount = 5},
                    {.mDistrictKind = "rows", .mWidthM = 8, .mDepthM = 35, .mCount = 6},
                    {.mDistrictKind = "villas", .mWidthM = 20, .mDepthM = 45, .mCount = 4}},
         .mHash = 0xEA15949A4D5FDF80ULL},
        {.mFile = "contemporary.toml",
         .mKinds = {{.mDistrictKind = "apartments",
                     .mWidthM = 30,
                     .mDepthM = 40,
                     .mCount = 3,
                     .mWholeWidthM = 140,
                     .mWholeDepthM = 100},
                    {.mDistrictKind = "inner_city",
                     .mWidthM = 30,
                     .mDepthM = 40,
                     .mCount = 3,
                     .mWholeWidthM = 100,
                     .mWholeDepthM = 76},
                    {.mDistrictKind = "village_edge", .mWidthM = 18, .mDepthM = 28, .mCount = 4}},
         .mHash = 0x880612C3BA058C74ULL},
        {.mFile = "example.toml",
         .mKinds = {{.mDistrictKind = "tenements", .mWidthM = 18, .mDepthM = 60, .mCount = 5},
                    {.mDistrictKind = "rows", .mWidthM = 8, .mDepthM = 35, .mCount = 6}},
         .mHash = 0x8D23BF6A76867A88ULL},
    };
    return kCases;
}

// Reads a Rule File of tests/rules, failing the test on a mistake.
std::optional<RuleFile> ReadRules(std::string_view name) {
    const Result<RuleFile> read = ReadRuleFile(ReadTestRules(name));
    if (!read.has_value()) {
        ADD_FAILURE() << name << ": " << read.error().mMessage;
        return std::nullopt;
    }
    return read.value();
}

// A Rule File with one District Kind, `test`, of the Era `Test`, whose placement holds
// `placement`.
std::optional<RuleFile> WithPlacement(std::string_view placement) {
    const Result<RuleFile> read = ReadRuleFile("format = 1\nera = \"Test\"\n\n[test.placement]\n" +
                                               std::string(placement) + "\n");
    if (!read.has_value()) {
        ADD_FAILURE() << read.error().mMessage;
        return std::nullopt;
    }
    return read.value();
}

PlacementSettings Settings() {
    return PlacementSettings{.mSeed = 7,
                             .mPhase = 0,
                             .mRank = "small_town",
                             .mRegion = "north",
                             .mCentre = AtM(0.0, 0.0),
                             .mPhaseMainBuildings = 400.0,
                             .mParkBlocks = {}};
}

// Places every District of `layout`, in their order, with `file`. Whether every one was placed;
// it adds a failure to the test for the first that wasn't.
[[nodiscard]] bool PlaceAll(Layout& layout, const RuleFile& file, Executor* executor) {
    for (std::uint32_t district = 0; district < layout.mDistricts.size(); ++district) {
        const Result<void> placed =
            PlaceDistrict(layout, district, std::span(&file, 1), Settings(), executor);
        if (!placed.has_value()) {
            ADD_FAILURE() << district << ": " << placed.error().mMessage;
            return false;
        }
    }
    return true;
}

// The Layout of `each` with every District placed on `executor`, or std::nullopt when that fails.
std::optional<Layout> PlacedEra(const EraCase& each, Executor* executor) {
    const std::optional<RuleFile> file = ReadRules(each.mFile);
    if (!file.has_value()) {
        return std::nullopt;
    }
    Layout layout = MakeDistricts(file->mEra, each.mKinds);
    if (!PlaceAll(layout, *file, executor)) {
        return std::nullopt;
    }
    return layout;
}

// The Footprints of `layout` on Lot `lot` that are `part`, with their indices.
std::vector<std::size_t> OnLot(const Layout& layout, std::uint32_t lot, BuildingPart part) {
    std::vector<std::size_t> found;
    for (std::size_t i = 0; i < layout.mFootprints.size(); ++i) {
        if (layout.mFootprints[i].mLot == lot && layout.mFootprints[i].mPart == part) {
            found.push_back(i);
        }
    }
    return found;
}

// The index of the edge of `footprint` whose middle lies nearest the point `eastM`, `northM`.
std::size_t EdgeNear(const Footprint& footprint, double eastM, double northM) {
    const GridPoint target = AtM(eastM, northM);
    std::size_t best = 0;
    std::int64_t bestGu = -1;
    const Ring& outline = footprint.mOutline;
    for (std::size_t edge = 0; edge < outline.size(); ++edge) {
        const GridPoint& from = outline[edge];
        const GridPoint& to = outline[(edge + 1) % outline.size()];
        const std::int64_t eastGu = from.mEast + to.mEast - (2 * target.mEast);
        const std::int64_t northGu = from.mNorth + to.mNorth - (2 * target.mNorth);
        const std::int64_t distanceGu = std::abs(eastGu) + std::abs(northGu);
        if (bestGu < 0 || distanceGu < bestGu) {
            best = edge;
            bestGu = distanceGu;
        }
    }
    return best;
}

} // namespace

TEST(DistrictPlacement, PlacesEveryDistrictKindOfTheFourRuleFilesSoThatTheLayoutPassesTheCheck) {
    for (const EraCase& each : EraCases()) {
        SCOPED_TRACE(each.mFile);
        const std::optional<Layout> layout = PlacedEra(each, nullptr);
        ASSERT_TRUE(layout.has_value());
        for (const LayoutMistake& mistake : CheckLayout(*layout)) {
            ADD_FAILURE() << Describe(mistake);
        }
        // Every District, on its row and on its whole Block, has Main Buildings.
        for (std::uint32_t lot = 0; lot < layout->mLots.size(); ++lot) {
            if (layout->mLots[lot].mArea == layout->mBlocks[layout->mLots[lot].mBlock].mArea) {
                EXPECT_FALSE(OnLot(*layout, lot, BuildingPart::MainBuilding).empty())
                    << "the whole Block of Lot " << lot;
            }
        }
        std::vector<bool> built(layout->mDistricts.size(), false);
        for (const Footprint& footprint : layout->mFootprints) {
            built[layout->mBlocks[layout->mLots[footprint.mLot].mBlock].mDistrict] = true;
        }
        EXPECT_EQ(std::ranges::count(built, true), std::ssize(each.mKinds));
        EXPECT_EQ(HashLayout(*layout), each.mHash) << std::format("{:#018x}", HashLayout(*layout));
    }
}

TEST(DistrictPlacement, GivesTheSameLayoutWithEveryExecutorAndAnyNumberOfThreads) {
    ThreadPool one(1);
    ThreadPool four(4);
    ReverseExecutor reverse;
    ShuffledExecutor shuffled(3);
    RecordingExecutor recording(four);
    const std::array<std::pair<std::string_view, Executor*>, 6> executors = {{
        {"none", nullptr},
        {"ThreadPool(1)", &one},
        {"ThreadPool(4)", &four},
        {"reverse", &reverse},
        {"shuffled", &shuffled},
        {"recording", &recording},
    }};
    for (const EraCase& each : EraCases()) {
        for (const auto& [name, executor] : executors) {
            SCOPED_TRACE(std::string(each.mFile) + " on " + std::string(name));
            const std::optional<Layout> layout = PlacedEra(each, executor);
            ASSERT_TRUE(layout.has_value());
            EXPECT_EQ(HashLayout(*layout), each.mHash);
        }
    }
    // Each District ran three batches: one task per Lot, one per new Footprint or older one near
    // it, and one per new Footprint. None came from inside a task, and the Lots of a District are
    // always its row and its whole Block.
    const std::vector<RecordingExecutor::Batch> batches = recording.Batches();
    std::size_t districts = 0;
    for (const EraCase& each : EraCases()) {
        districts += each.mKinds.size();
    }
    ASSERT_EQ(batches.size(), 3 * districts);
    std::size_t batch = 0;
    for (const EraCase& each : EraCases()) {
        for (const KindSpec& kind : each.mKinds) {
            EXPECT_EQ(batches[batch].mTaskCount, static_cast<std::size_t>(kind.mCount) + 1);
            batch += 3;
        }
    }
    for (const RecordingExecutor::Batch& each : batches) {
        EXPECT_TRUE(each.mEveryTaskRanOnce);
        EXPECT_FALSE(each.mFromInsideATask);
    }
}

TEST(DistrictPlacement, LeavesTheFootprintsOfAnOlderDistrictAsTheyWere) {
    const std::optional<RuleFile> file = ReadRules("gruenderzeit.toml");
    ASSERT_TRUE(file.has_value());
    const std::array<KindSpec, 2> kinds = {
        KindSpec{.mDistrictKind = "rows", .mWidthM = 8, .mDepthM = 35, .mCount = 6},
        KindSpec{.mDistrictKind = "tenements", .mWidthM = 18, .mDepthM = 40, .mCount = 5}};
    Layout layout = MakeDistricts(file->mEra, kinds);
    ASSERT_TRUE(PlaceDistrict(layout, 0, std::span(&*file, 1), Settings(), nullptr).has_value());
    const Layout first = layout;
    ASSERT_FALSE(first.mFootprints.empty());
    ASSERT_TRUE(PlaceDistrict(layout, 1, std::span(&*file, 1), Settings(), nullptr).has_value());
    ASSERT_GT(layout.mFootprints.size(), first.mFootprints.size());
    EXPECT_TRUE(
        std::equal(first.mFootprints.begin(), first.mFootprints.end(), layout.mFootprints.begin()));
    EXPECT_TRUE(
        std::equal(first.mOpenLand.begin(), first.mOpenLand.end(), layout.mOpenLand.begin()));
    EXPECT_TRUE(std::equal(first.mWalls.begin(), first.mWalls.end(), layout.mWalls.begin()));
    // The second District's Lots are all new.
    for (std::size_t i = first.mFootprints.size(); i < layout.mFootprints.size(); ++i) {
        const std::uint32_t block = layout.mLots[layout.mFootprints[i].mLot].mBlock;
        EXPECT_EQ(layout.mBlocks[block].mDistrict, 1U);
    }
}

TEST(DistrictPlacement, GivesRowHousesOnNeighbouringLotsSharedWallsWithTheNeighboursEaves) {
    const std::optional<RuleFile> file = ReadRules("gruenderzeit.toml");
    ASSERT_TRUE(file.has_value());
    const std::array<KindSpec, 1> kinds = {
        KindSpec{.mDistrictKind = "rows", .mWidthM = 8, .mDepthM = 35, .mCount = 6}};
    Layout layout = MakeDistricts(file->mEra, kinds);
    ASSERT_TRUE(PlaceAll(layout, *file, nullptr));
    // Lots 1 to 4 are rectangles, from east 6 + 8 i, between north 8 and 43. Each row house is
    // 12.5 m deep, behind 3 m of green.
    std::size_t checked = 0;
    for (std::uint32_t lot = 1; lot <= 3; ++lot) {
        const std::vector<std::size_t> own = OnLot(layout, lot, BuildingPart::MainBuilding);
        const std::vector<std::size_t> next = OnLot(layout, lot + 1, BuildingPart::MainBuilding);
        ASSERT_EQ(own.size(), 1U);
        ASSERT_EQ(next.size(), 1U);
        const Footprint& house = layout.mFootprints[own[0]];
        const Footprint& neighbour = layout.mFootprints[next[0]];
        const double eastM = 6.0 + (8.0 * (lot + 1));
        const std::size_t shared = EdgeNear(house, eastM, 17.25);
        const std::size_t sharedBack = EdgeNear(neighbour, eastM, 17.25);
        EXPECT_TRUE(house.mSharedWalls[shared]);
        EXPECT_EQ(house.mNeighbourEavesGu[shared], neighbour.mEavesHeightGu);
        EXPECT_EQ(house.mFaces[shared], WallFace::Neighbour);
        EXPECT_TRUE(neighbour.mSharedWalls[sharedBack]);
        EXPECT_EQ(neighbour.mNeighbourEavesGu[sharedBack], house.mEavesHeightGu);
        // Its front faces the street across the 3 m of green, and its back the garden.
        for (const auto& [northM, face] :
             {std::pair{11.0, WallFace::Street}, std::pair{23.5, WallFace::Courtyard}}) {
            const std::size_t edge = EdgeNear(house, eastM - 4.0, northM);
            EXPECT_FALSE(house.mSharedWalls[edge]);
            EXPECT_EQ(house.mNeighbourEavesGu[edge], std::nullopt);
            EXPECT_EQ(house.mFaces[edge], face);
        }
        ++checked;
    }
    EXPECT_EQ(checked, 3U);
}

TEST(DistrictPlacement, GivesEveryMainBuildingOfARowAWallToTheStreetAcrossItsFrontGarden) {
    // Cottages stand 1 m behind the street, row houses 3 m, villas 7.5 m, and houses at the edge of
    // a village up to 6.5 m. What stands behind them faces the street only past them.
    std::size_t checked = 0;
    for (const EraCase& each : EraCases()) {
        SCOPED_TRACE(each.mFile);
        const std::optional<Layout> layout = PlacedEra(each, nullptr);
        ASSERT_TRUE(layout.has_value());
        for (const Footprint& footprint : layout->mFootprints) {
            const CityGrammar::Detail::Lot& lot = layout->mLots[footprint.mLot];
            const bool isWholeBlock = lot.mArea == layout->mBlocks[lot.mBlock].mArea;
            if (footprint.mPart != BuildingPart::MainBuilding || isWholeBlock) {
                continue;
            }
            EXPECT_GT(std::ranges::count(footprint.mFaces, WallFace::Street), 0)
                << "on Lot " << footprint.mLot;
            ++checked;
        }
    }
    EXPECT_GE(checked, 40U);
}

TEST(DistrictPlacement, SharesAWallWithABuildingUpToRoundingAway) {
    const std::optional<RuleFile> file = ReadRules("gruenderzeit.toml");
    ASSERT_TRUE(file.has_value());
    const std::array<KindSpec, 1> kinds = {
        KindSpec{.mDistrictKind = "tenements", .mWidthM = 18, .mDepthM = 40, .mCount = 5}};
    const Layout empty = MakeDistricts(file->mEra, kinds);
    // The back of the front building on Lot 2, at north 20.5, faces the courtyard on its own.
    Layout alone = empty;
    ASSERT_TRUE(PlaceAll(alone, *file, nullptr));
    const std::vector<std::size_t> fronts = OnLot(alone, 2, BuildingPart::MainBuilding);
    ASSERT_EQ(fronts.size(), 1U);
    const Footprint& front = alone.mFootprints[fronts[0]];
    const std::size_t back = EdgeNear(front, 51, 20.5);
    const GridPoint& from = front.mOutline[back];
    const GridPoint& to = front.mOutline[(back + 1) % front.mOutline.size()];
    ASSERT_EQ(from.mNorth, to.mNorth);
    ASSERT_EQ((from.mEast + to.mEast) % 2, 0);
    const std::int64_t middleEastGu = (from.mEast + to.mEast) / 2;
    ASSERT_EQ(front.mFaces[back], WallFace::Courtyard);
    // An older building north of it, its south side kRoundingGu away, which still touches, and one
    // unit more, which doesn't. A Bay counts only when it stands on another Lot.
    constexpr std::int64_t kOlderEavesGu = 12'345;
    struct OlderBuilding {
        std::int64_t mGapGu = 0;
        BuildingPart mPart = BuildingPart::MainBuilding;
        std::uint32_t mLot = 2;
        bool mShared = false;
    };
    const std::array<OlderBuilding, 4> cases = {{
        {.mGapGu = kRoundingGu, .mShared = true},
        {.mGapGu = kRoundingGu + 1, .mShared = false},
        {.mGapGu = 0, .mPart = BuildingPart::Bay, .mLot = 2, .mShared = false},
        {.mGapGu = 0, .mPart = BuildingPart::Bay, .mLot = 1, .mShared = true},
    }};
    for (std::size_t i = 0; i < cases.size(); ++i) {
        SCOPED_TRACE(i);
        const auto& [gapGu, part, lot, shared] = cases[i];
        const std::int64_t southGu = from.mNorth + gapGu;
        Layout layout = empty;
        layout.mFootprints.push_back(Footprint{
            .mLot = lot,
            .mOutline = {GridPoint{.mEast = middleEastGu - 1000, .mNorth = southGu},
                         GridPoint{.mEast = middleEastGu + 1000, .mNorth = southGu},
                         GridPoint{.mEast = middleEastGu + 1000, .mNorth = southGu + 2000},
                         GridPoint{.mEast = middleEastGu - 1000, .mNorth = southGu + 2000}},
            .mEavesHeightGu = kOlderEavesGu,
            .mPart = part});
        ASSERT_TRUE(PlaceAll(layout, *file, nullptr));
        const Footprint& placed = layout.mFootprints[fronts[0] + 1];
        ASSERT_EQ(placed.mOutline, front.mOutline);
        EXPECT_EQ(placed.mSharedWalls[back], shared);
        EXPECT_EQ(placed.mNeighbourEavesGu[back],
                  shared ? std::optional<std::int64_t>(kOlderEavesGu) : std::nullopt);
        EXPECT_EQ(placed.mFaces[back], shared ? WallFace::Neighbour : WallFace::Courtyard);
    }
}

TEST(DistrictPlacement, KeepsTheFrontWithABayInItsMiddleFreeAndFacingTheStreet) {
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"back { 2: Strip | 12: Front | rest: Green }\"\n"
                      "Strip = \"across { rest: Green | 6: Bay | rest: Green }\"");
    ASSERT_TRUE(file.has_value());
    const std::array<KindSpec, 1> kinds = {
        KindSpec{.mDistrictKind = "test", .mWidthM = 16, .mDepthM = 40, .mCount = 3}};
    Layout layout = MakeDistricts("Test", kinds);
    ASSERT_TRUE(PlaceAll(layout, *file, nullptr));
    // Lot 1 reaches from east 22 to 38. Its house starts at north 10, and its Bay reaches from
    // there to the street at north 8.
    const std::vector<std::size_t> houses = OnLot(layout, 1, BuildingPart::MainBuilding);
    const std::vector<std::size_t> bays = OnLot(layout, 1, BuildingPart::Bay);
    ASSERT_EQ(houses.size(), 1U);
    ASSERT_EQ(bays.size(), 1U);
    const Footprint& house = layout.mFootprints[houses[0]];
    const Footprint& bay = layout.mFootprints[bays[0]];
    const std::size_t front = EdgeNear(house, 30, 10);
    EXPECT_FALSE(house.mSharedWalls[front]);
    EXPECT_EQ(house.mNeighbourEavesGu[front], std::nullopt);
    EXPECT_EQ(house.mFaces[front], WallFace::Street);
    // The Bay looks at the street in front, and stands against the house behind.
    EXPECT_EQ(bay.mFaces[EdgeNear(bay, 30, 8)], WallFace::Street);
    const std::size_t behind = EdgeNear(bay, 30, 10);
    EXPECT_TRUE(bay.mSharedWalls[behind]);
    EXPECT_EQ(bay.mNeighbourEavesGu[behind], house.mEavesHeightGu);
    EXPECT_EQ(bay.mFaces[behind], WallFace::Neighbour);
}

TEST(DistrictPlacement, TurnsTheFrontOfATenementAtTheStreetToTheStreetAndItsSidesToTheNeighbours) {
    const std::optional<RuleFile> file = ReadRules("gruenderzeit.toml");
    ASSERT_TRUE(file.has_value());
    const std::array<KindSpec, 1> kinds = {
        KindSpec{.mDistrictKind = "tenements", .mWidthM = 18, .mDepthM = 40, .mCount = 5}};
    Layout layout = MakeDistricts(file->mEra, kinds);
    ASSERT_TRUE(PlaceAll(layout, *file, nullptr));
    // Lot 2 reaches from east 42 to 60, its front building from north 8 to 20.5.
    const std::vector<std::size_t> fronts = OnLot(layout, 2, BuildingPart::MainBuilding);
    ASSERT_EQ(fronts.size(), 1U);
    const Footprint& front = layout.mFootprints[fronts[0]];
    EXPECT_EQ(front.mFaces[EdgeNear(front, 51, 8)], WallFace::Street);
    EXPECT_FALSE(front.mSharedWalls[EdgeNear(front, 51, 8)]);
    for (const double eastM : {42.0, 60.0}) {
        const std::size_t side = EdgeNear(front, eastM, 14.25);
        EXPECT_EQ(front.mFaces[side], WallFace::Neighbour);
        EXPECT_TRUE(front.mSharedWalls[side]);
        EXPECT_TRUE(front.mNeighbourEavesGu[side].has_value());
    }
    // Its back faces the courtyard: a side wing stands against no more than a third of it.
    const std::size_t back = EdgeNear(front, 51, 20.5);
    EXPECT_EQ(front.mFaces[back], WallFace::Courtyard);
    EXPECT_FALSE(front.mSharedWalls[back]);
}

TEST(DistrictPlacement, TakesTheRuleFileOfTheDistrictsEra) {
    const std::optional<RuleFile> test =
        WithPlacement("Lot = \"back { 10: Front | rest: Green }\"");
    const std::optional<RuleFile> other =
        WithPlacement("Lot = \"back { 10: Green | rest: Green }\"");
    ASSERT_TRUE(test.has_value());
    ASSERT_TRUE(other.has_value());
    RuleFile otherEra = *other;
    otherEra.mEra = "Other";
    const std::array<KindSpec, 1> kinds = {KindSpec{.mDistrictKind = "test"}};
    Layout layout = MakeDistricts("Test", kinds);
    const std::array<RuleFile, 2> files = {otherEra, *test};
    ASSERT_TRUE(PlaceDistrict(layout, 0, files, Settings(), nullptr).has_value());
    EXPECT_FALSE(layout.mFootprints.empty());
}

TEST(DistrictPlacement, ReportsADistrictWhoseEraOrDistrictKindHasNoRulesAndChangesNothing) {
    const std::optional<RuleFile> file = WithPlacement("Lot = \"Front\"");
    ASSERT_TRUE(file.has_value());
    const std::array<KindSpec, 1> otherKind = {KindSpec{.mDistrictKind = "other"}};
    const std::array<KindSpec, 1> testKind = {KindSpec{.mDistrictKind = "test"}};
    for (const Layout& before :
         {MakeDistricts("Other", testKind), MakeDistricts("Test", otherKind)}) {
        Layout layout = before;
        const Result<void> placed =
            PlaceDistrict(layout, 0, std::span(&*file, 1), Settings(), nullptr);
        ASSERT_FALSE(placed.has_value());
        EXPECT_EQ(placed.error().mCode, ErrorCode::OutOfRange);
        EXPECT_EQ(layout, before);
    }
}

TEST(DistrictPlacement, ReturnsTheMistakeOfTheFirstLotThatHasOneAndChangesNothing) {
    // Only the first Lot of the row and the whole Block are corner Lots.
    const std::optional<RuleFile> file =
        WithPlacement("Lot = [{ when = \"lot.corner\", do = \"First\" }, { do = \"Second\" }]\n"
                      "First = \"First\"\nSecond = \"Second\"");
    ASSERT_TRUE(file.has_value());
    const std::array<KindSpec, 1> kinds = {KindSpec{.mDistrictKind = "test"}};
    const Layout before = MakeDistricts("Test", kinds);
    ReverseExecutor reverse;
    for (Executor* executor : {static_cast<Executor*>(nullptr), static_cast<Executor*>(&reverse)}) {
        Layout layout = before;
        const Result<void> placed =
            PlaceDistrict(layout, 0, std::span(&*file, 1), Settings(), executor);
        ASSERT_FALSE(placed.has_value());
        EXPECT_EQ(placed.error().mCode, ErrorCode::RuleFileInvalid);
        EXPECT_EQ(placed.error().mKeyPath, "test.placement.First");
        EXPECT_EQ(layout, before);
    }
}

TEST(DistrictPlacement, CutsAWallOnAWedgeShapedLotToTheLot) {
    // The wall runs across the wedge 32 m from the street, where its leaning side is 2 m further
    // in than at the street: the line across the whole piece would reach 2 m beyond it.
    const std::optional<RuleFile> file =
        WithPlacement("Lot = \"back { 31.8: Green | 0.4: Wall | rest: Courtyard }\"");
    ASSERT_TRUE(file.has_value());
    const std::array<KindSpec, 1> kinds = {
        KindSpec{.mDistrictKind = "test", .mWidthM = 16, .mDepthM = 64, .mCount = 3}};
    Layout layout = MakeDistricts("Test", kinds);
    ASSERT_TRUE(PlaceAll(layout, *file, nullptr));
    for (const LayoutMistake& mistake : CheckLayout(layout)) {
        ADD_FAILURE() << Describe(mistake);
    }
    // The wedge is Lot 2, from east 38 to 54 at the street, 52 at its back, between north 8 and 72.
    std::vector<WallLine> onWedge;
    std::ranges::copy_if(layout.mWalls, std::back_inserter(onWedge),
                         [](const WallLine& wall) { return wall.mLot == 2U; });
    ASSERT_EQ(onWedge.size(), 2U);
    const std::optional<Rings> grown =
        OffsetRings(layout.mLots[2].mArea, kRoundingGu, OffsetJoin::Mitre);
    ASSERT_TRUE(grown.has_value());
    for (const WallLine& wall : onWedge) {
        for (const GridPoint& point : wall.mLine) {
            EXPECT_NE(Locate(grown->front(), point), RingSide::Outside);
        }
    }
    // It runs from the west side to the leaning one, 14 m at north 40, with a gate of 3 m in the
    // middle of that.
    EXPECT_EQ(onWedge[0].mLine, (std::vector{AtM(38, 40), AtM(43.5, 40)}));
    EXPECT_EQ(onWedge[1].mLine, (std::vector{AtM(46.5, 40), AtM(52, 40)}));
    // On the rectangles, the wall goes from side to side as before.
    std::vector<WallLine> onFirst;
    std::ranges::copy_if(layout.mWalls, std::back_inserter(onFirst),
                         [](const WallLine& wall) { return wall.mLot == 1U; });
    ASSERT_EQ(onFirst.size(), 2U);
    EXPECT_EQ(onFirst[0].mLine, (std::vector{AtM(22, 40), AtM(28.5, 40)}));
    EXPECT_EQ(onFirst[1].mLine, (std::vector{AtM(31.5, 40), AtM(38, 40)}));
}

TEST(DistrictPlacement, DrawsAPlanOfEachOfTheFourRuleFiles) {
    std::size_t written = 0;
    for (const EraCase& each : EraCases()) {
        SCOPED_TRACE(each.mFile);
        const std::optional<Layout> layout = PlacedEra(each, nullptr);
        ASSERT_TRUE(layout.has_value());
        const PlanImage image = RasterisePlan(DrawLayout(*layout), 1600);
        const Result<std::vector<std::uint8_t>> png = EncodePng(image);
        ASSERT_TRUE(png.has_value());
        std::string name(each.mFile);
        name.replace(name.find(".toml"), 5, ".png");
        std::ofstream out(std::string(CITY_GRAMMAR_TEST_OUTPUT "/placement-") + name,
                          std::ios::binary);
        out.write(reinterpret_cast<const char*>(png->data()),
                  static_cast<std::streamsize>(png->size()));
        EXPECT_TRUE(out.good());
        ++written;
    }
    EXPECT_EQ(written, 4U);
}
