#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Geometry/Predicates.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutHash.hpp"
#include "Layout/StreetLand.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "SettlementList.hpp"
#include "fakes/RecordingLogSink.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iostream>
#include <map>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

// Old places on a river (#313): Settlements of one Pre-industrial Phase with a river, which give
// up the land of the river and what lies behind it and grow larger in return. The list of 240 that
// passes the eight checks of SettlementList.hpp, the number of Main Buildings against the same
// Settlements without a river, other widths, distances and sizes, and what lies where.

using CityGrammar::CompassSide;
using CityGrammar::RiverSettings;
using CityGrammar::SettlementSettings;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using SettlementList::Checked;
using SettlementList::Checker;

namespace {

// ---------- The list of 240 ----------

// A District Kind of the list and the Main Buildings it asks for.
struct RiverKind {
    std::string_view mDistrictKind;
    std::int64_t mMainBuildings = 0;
};

constexpr std::array<RiverKind, 4> kRiverKinds = {
    RiverKind{.mDistrictKind = "green_village", .mMainBuildings = 20},
    RiverKind{.mDistrictKind = "village", .mMainBuildings = 150},
    RiverKind{.mDistrictKind = "grown_town", .mMainBuildings = 130},
    RiverKind{.mDistrictKind = "planned_town", .mMainBuildings = 130},
};

// The widths of the water of the list, in metres, and its sides, taken in turn.
constexpr std::array<double, 3> kRiverWidthsM = {8.0, 45.0, 100.0};
constexpr std::array<CompassSide, 4> kSides = {CompassSide::North, CompassSide::East,
                                               CompassSide::South, CompassSide::West};

// How many seeds of each District Kind and width, from kFirstRiverSeed on.
constexpr std::size_t kRiverSeeds = 20;
constexpr std::uint64_t kFirstRiverSeed = 1;

// The list is cut into as many parts as the list of 200, so that CTest spreads them over all
// cores, and under the sanitizers every tenth Settlement runs, as there.
constexpr std::size_t kRiverParts = SettlementList::kParts;

// One Settlement of the list.
struct RiverListed {
    std::string mName;
    std::size_t mKind = 0;
    SettlementSettings mSettings;
};

// A side of the Centre, as a word.
std::string_view SideWord(CompassSide side) {
    switch (side) {
    case CompassSide::North:
        return "north";
    case CompassSide::East:
        return "east";
    case CompassSide::South:
        return "south";
    case CompassSide::West:
        return "west";
    }
    return "";
}

// The settings of one Pre-industrial Phase of `kind` with `river`.
SettlementSettings WithRiver(std::uint64_t seed, const RiverKind& kind,
                             std::optional<RiverSettings> river) {
    SettlementSettings settings =
        SettlementList::PreIndustrial(seed, kind.mDistrictKind, kind.mMainBuildings);
    settings.mRiver = river;
    return settings;
}

// The list of 240: for each District Kind of kRiverKinds, each of kRiverSeeds seeds and each width
// of kRiverWidthsM, a Settlement whose river lies on the next side of kSides.
const std::vector<RiverListed>& RiverList() {
    static const std::vector<RiverListed> list = [] {
        std::vector<RiverListed> all;
        for (std::size_t kind = 0; kind < kRiverKinds.size(); ++kind) {
            for (std::size_t i = 0; i < kRiverSeeds; ++i) {
                for (const double widthM : kRiverWidthsM) {
                    const CompassSide side = kSides[all.size() % kSides.size()];
                    const std::uint64_t seed = kFirstRiverSeed + i;
                    all.push_back(
                        {.mName = std::format("{}-seed-{}-river-{:.0f}-{}",
                                              kRiverKinds[kind].mDistrictKind, seed, widthM,
                                              SideWord(side)),
                         .mKind = kind,
                         .mSettings = WithRiver(seed, kRiverKinds[kind],
                                                RiverSettings{.mSide = side, .mWidthM = widthM})});
                }
            }
        }
        return all;
    }();
    return list;
}

// The indices in RiverList of part `part`, as SettlementList::IndicesOfPart picks them.
std::vector<std::size_t> RiverIndicesOfPart(std::size_t part) {
    std::vector<std::size_t> indices;
    for (std::size_t i = 0; i < RiverList().size(); ++i) {
        const bool runs = !SettlementList::kSanitizers || i % SettlementList::kSanitizerShare == 0;
        const std::size_t place =
            SettlementList::kSanitizers ? i / SettlementList::kSanitizerShare : i;
        if (runs && place % kRiverParts == part) {
            indices.push_back(i);
        }
    }
    return indices;
}

// The settings as one line for people, with the river.
std::string DescribeWithRiver(const SettlementSettings& settings) {
    std::string text = SettlementList::Describe(settings);
    if (settings.mRiver.has_value()) {
        const RiverSettings& river = *settings.mRiver;
        text += ", --river ";
        std::vector<std::string> values;
        if (river.mSide.has_value()) {
            values.push_back(std::format("side={}", SideWord(*river.mSide)));
        }
        if (river.mDistanceM.has_value()) {
            values.push_back(std::format("distance={}", *river.mDistanceM));
        }
        if (river.mWidthM.has_value()) {
            values.push_back(std::format("width={}", *river.mWidthM));
        }
        for (std::size_t i = 0; i < values.size(); ++i) {
            text += (i == 0 ? "" : ",") + values[i];
        }
    }
    return text;
}

// Runs the eight checks on `settings` with `checker` and fails for each of their failures. Returns
// the Layout, if it was made.
std::optional<Layout> ExpectEightChecks(Checker& checker, const SettlementSettings& settings,
                                        std::string_view name) {
    const Checked checked = checker.Check(settings);
    for (const std::string& failure : checked.mFailures) {
        ADD_FAILURE() << std::format("{} ({}): {}", name, DescribeWithRiver(settings), failure);
    }
    return checked.mLayout;
}

TEST(RiverSettlementList, HoldsTwentySeedsOfEachDistrictKindAndWidthWithTheSidesInTurn) {
    ASSERT_EQ(RiverList().size(), 240U);
    std::map<std::string, std::size_t> ofKind;
    std::map<double, std::size_t> ofWidth;
    std::map<CompassSide, std::size_t> ofSide;
    for (const RiverListed& listed : RiverList()) {
        ++ofKind[*listed.mSettings.mPhases.front().mDistrictKind];
        ASSERT_TRUE(listed.mSettings.mRiver.has_value());
        ++ofWidth[*listed.mSettings.mRiver->mWidthM];
        ++ofSide[*listed.mSettings.mRiver->mSide];
        EXPECT_FALSE(listed.mSettings.mRiver->mDistanceM.has_value());
    }
    EXPECT_EQ(
        ofKind,
        (std::map<std::string, std::size_t>{
            {"green_village", 60}, {"village", 60}, {"grown_town", 60}, {"planned_town", 60}}));
    EXPECT_EQ(ofWidth, (std::map<double, std::size_t>{{8.0, 80}, {45.0, 80}, {100.0, 80}}));
    for (const CompassSide side : kSides) {
        EXPECT_EQ(ofSide[side], 60U);
    }
}

TEST(RiverSettlementList, ThePartsHoldEverySettlementOnce) {
    std::vector<std::size_t> all;
    for (std::size_t part = 0; part < kRiverParts; ++part) {
        const std::vector<std::size_t> indices = RiverIndicesOfPart(part);
        EXPECT_FALSE(indices.empty()) << part;
        all.insert(all.end(), indices.begin(), indices.end());
    }
    std::ranges::sort(all);
    EXPECT_TRUE(std::ranges::adjacent_find(all) == all.end());
    EXPECT_EQ(all.size(), SettlementList::kSanitizers ? 24U : 240U);
}

class TheListOfRiverSettlements : public testing::TestWithParam<std::size_t> {};

// Each Settlement of this part passes the eight checks.
TEST_P(TheListOfRiverSettlements, PassesTheEightChecks) {
    Checker checker(SettlementList::BuiltInTexts());
    ASSERT_TRUE(checker.Ready()) << checker.Error();
    std::size_t checked = 0;
    for (const std::size_t index : RiverIndicesOfPart(GetParam())) {
        const RiverListed& listed = RiverList()[index];
        const std::optional<Layout> layout =
            ExpectEightChecks(checker, listed.mSettings, listed.mName);
        if (layout.has_value()) {
            EXPECT_TRUE(layout->mRiver.has_value()) << listed.mName;
        }
        ++checked;
    }
    EXPECT_GT(checked, 0U);
}

INSTANTIATE_TEST_SUITE_P(Part, TheListOfRiverSettlements,
                         testing::Range(std::size_t{0}, kRiverParts));

// ---------- The Main Buildings, against those without a river ----------

// The most Settlements of the list that may stray further than AllowedStray: 1 in 50.
constexpr double kMostStrayedShare = 1.0 / 50.0;

// How far the Main Buildings made on average of a District Kind may lie from those made without a
// river, as a share of those.
constexpr double kAverageWithin = 0.05;

// The Main Buildings made of `settings`, or none when it can't be made.
std::optional<std::int64_t> MainBuildingsMade(const SettlementSettings& settings,
                                              CityGrammar::Executor* executor) {
    const CityGrammar::Result<CityGrammar::Settlement> made =
        CityGrammar::MakeSettlement(settings, SettlementList::BuiltInTexts(), executor, nullptr);
    if (!made.has_value()) {
        ADD_FAILURE() << DescribeWithRiver(settings) << ": " << made.error().mMessage;
        return std::nullopt;
    }
    return CityGrammar::Detail::LayoutOf(*made).mPhases.front().mMainBuildingsMade;
}

// The test that needs all 240 at once doesn't run under the sanitizers, where only 24 run.
TEST(RiverStatistics, MakeAboutAsManyMainBuildingsAsWithoutARiver) {
    if (SettlementList::kSanitizers) {
        GTEST_SKIP() << "Under the sanitizers only 24 Settlements of the list run";
    }
    CityGrammar::ThreadPool pool(SettlementList::kManyThreads);
    std::array<double, kRiverKinds.size()> withRiver{};
    std::array<double, kRiverKinds.size()> without{};
    std::size_t strayed = 0;
    std::size_t made = 0;
    std::ostringstream table;
    for (const RiverListed& listed : RiverList()) {
        const std::optional<std::int64_t> mainBuildings =
            MainBuildingsMade(listed.mSettings, &pool);
        ASSERT_TRUE(mainBuildings.has_value());
        const std::int64_t asked = kRiverKinds[listed.mKind].mMainBuildings;
        withRiver[listed.mKind] += static_cast<double>(*mainBuildings);
        ++made;
        if (SettlementList::StraysBeyondLimit(asked, *mainBuildings)) {
            ++strayed;
            table << std::format("  {} ({}): {} of {}\n", listed.mName,
                                 DescribeWithRiver(listed.mSettings), *mainBuildings, asked);
        }
    }
    for (std::size_t kind = 0; kind < kRiverKinds.size(); ++kind) {
        for (std::size_t i = 0; i < kRiverSeeds; ++i) {
            const std::optional<std::int64_t> mainBuildings = MainBuildingsMade(
                WithRiver(kFirstRiverSeed + i, kRiverKinds[kind], std::nullopt), &pool);
            ASSERT_TRUE(mainBuildings.has_value());
            // Each Settlement without a river stands for the three widths.
            without[kind] += static_cast<double>(*mainBuildings) * kRiverWidthsM.size();
        }
    }
    std::cout << std::format("{} of {} stray beyond their limit, at most {:.1f}:\n{}", strayed,
                             made, kMostStrayedShare * static_cast<double>(made), table.str());
    EXPECT_LE(static_cast<double>(strayed), kMostStrayedShare * static_cast<double>(made));
    for (std::size_t kind = 0; kind < kRiverKinds.size(); ++kind) {
        const double share = (withRiver[kind] - without[kind]) / without[kind];
        std::cout << std::format("{} of {}: {:.1f} Main Buildings on average with a river, {:.1f} "
                                 "without, {:+.1f} %\n",
                                 kRiverKinds[kind].mDistrictKind, kRiverKinds[kind].mMainBuildings,
                                 withRiver[kind] / 60.0, without[kind] / 60.0, 100.0 * share);
        EXPECT_LE(std::abs(share), kAverageWithin) << kRiverKinds[kind].mDistrictKind;
    }
}

// ---------- What lies where ----------

// Whether `point` lies on the same side of the river's centre line as `centre`, by the segment
// nearest each, decided exactly.
bool OnSideOfCentre(const Path& line, const GridPoint& centre, const GridPoint& point) {
    const auto side = [&](const GridPoint& p) {
        std::size_t nearest = 0;
        CityGrammar::Detail::SquaredDistance nearestDistance =
            CityGrammar::Detail::SquaredDistanceToSegment(p, line[0], line[1]);
        for (std::size_t i = 1; i + 1 < line.size(); ++i) {
            const CityGrammar::Detail::SquaredDistance distance =
                CityGrammar::Detail::SquaredDistanceToSegment(p, line[i], line[i + 1]);
            if (distance < nearestDistance) {
                nearestDistance = distance;
                nearest = i;
            }
        }
        return CityGrammar::Detail::Orientation(line[nearest], line[nearest + 1], p);
    };
    return side(point) == side(centre);
}

// Checks that nothing of `layout` lies behind its river: no point of a street, a Block, a Lot or a
// building on the far side of the river's centre line; that every street is joined to the one
// nearest the Centre through points they share; and that neither a street's land nor a Block
// reaches into the river's land. Fails with `name`.
void ExpectNothingBehindTheRiver(const Layout& layout, std::string_view name) {
    ASSERT_TRUE(layout.mRiver.has_value()) << name;
    const Path& line = layout.mRiver->mCentreLine;
    std::size_t behind = 0;
    const auto count = [&](std::span<const GridPoint> points) {
        for (const GridPoint& point : points) {
            behind += OnSideOfCentre(line, layout.mCentre, point) ? 0U : 1U;
        }
    };
    for (const CityGrammar::Detail::Street& street : layout.mStreets) {
        count(street.mCentreLine);
    }
    for (const CityGrammar::Detail::Block& block : layout.mBlocks) {
        for (const Ring& ring : block.mArea) {
            count(ring);
        }
    }
    for (const CityGrammar::Detail::Lot& lot : layout.mLots) {
        for (const Ring& ring : lot.mArea) {
            count(ring);
        }
    }
    for (const CityGrammar::Detail::Footprint& footprint : layout.mFootprints) {
        count(footprint.mOutline);
    }
    EXPECT_EQ(behind, 0U) << name << ": points behind the river";

    // Joined: every street reached from the one nearest the Centre through shared points.
    const std::optional<std::size_t> nearest =
        CityGrammar::Detail::NearestStreet(layout.mStreets, layout.mCentre);
    ASSERT_TRUE(nearest.has_value()) << name << ": no street";
    std::vector<std::uint8_t> joined(layout.mStreets.size(), 0);
    std::vector<std::size_t> open{*nearest};
    joined[*nearest] = 1;
    while (!open.empty()) {
        const std::size_t street = open.back();
        open.pop_back();
        for (std::size_t other = 0; other < layout.mStreets.size(); ++other) {
            if (joined[other] != 0) {
                continue;
            }
            const Path& a = layout.mStreets[street].mCentreLine;
            const Path& b = layout.mStreets[other].mCentreLine;
            if (std::ranges::any_of(
                    a, [&](const GridPoint& p) { return std::ranges::find(b, p) != b.end(); })) {
                joined[other] = 1;
                open.push_back(other);
            }
        }
    }
    EXPECT_EQ(std::ranges::count(joined, 0), 0) << name << ": streets not joined to the Centre";

    const std::optional<Rings> streetLand = CityGrammar::Detail::StreetLand(layout.mStreets);
    ASSERT_TRUE(streetLand.has_value());
    const std::optional<Rings> onRiver = CityGrammar::Detail::Boolean(
        CityGrammar::Detail::BooleanOperation::Intersection, *streetLand, layout.mRiver->mLand);
    ASSERT_TRUE(onRiver.has_value());
    EXPECT_TRUE(onRiver->empty()) << name << ": a street reaches into the river's land";
    for (std::size_t i = 0; i < layout.mBlocks.size(); ++i) {
        const std::optional<Rings> blockOnRiver =
            CityGrammar::Detail::Boolean(CityGrammar::Detail::BooleanOperation::Intersection,
                                         layout.mBlocks[i].mArea, layout.mRiver->mLand);
        ASSERT_TRUE(blockOnRiver.has_value());
        EXPECT_TRUE(blockOnRiver->empty()) << name << ": Block " << i << " on the river's land";
    }
}

// The river took something: a District that the river doesn't reach would show nothing above.
bool RiverReachesDistrict(const Layout& layout) {
    const std::optional<Rings> grown = CityGrammar::Detail::OffsetRings(
        layout.mRiver->mLand, CityGrammar::Detail::MetresToGu(60.0),
        CityGrammar::Detail::OffsetJoin::Mitre);
    const std::optional<Rings> common =
        CityGrammar::Detail::Boolean(CityGrammar::Detail::BooleanOperation::Intersection,
                                     layout.mDistricts.front().mOutline, grown.value_or(Rings{}));
    return common.has_value() && !common->empty();
}

// A Settlement of the list of 240 for each District Kind and width, with the second seed: nothing
// lies behind the river, every street is joined to the Centre, and no street reaches into the
// river's land.
TEST(RiverSettlements, LeaveNothingBehindTheRiverAndNoStreetOnItsLand) {
    CityGrammar::ThreadPool pool(SettlementList::kManyThreads);
    std::size_t reached = 0;
    std::size_t checked = 0;
    for (const RiverListed& listed : RiverList()) {
        if (listed.mSettings.mSeed != kFirstRiverSeed + 1) {
            continue;
        }
        const CityGrammar::Result<CityGrammar::Settlement> made = CityGrammar::MakeSettlement(
            listed.mSettings, SettlementList::BuiltInTexts(), &pool, nullptr);
        ASSERT_TRUE(made.has_value()) << listed.mName << ": " << made.error().mMessage;
        const Layout& layout = CityGrammar::Detail::LayoutOf(*made);
        ASSERT_NO_FATAL_FAILURE(ExpectNothingBehindTheRiver(layout, listed.mName));
        reached += RiverReachesDistrict(layout) ? 1U : 0U;
        ++checked;
    }
    EXPECT_EQ(checked, kRiverKinds.size() * kRiverWidthsM.size());
    // The river reaches most of them, so the checks above see a cut.
    EXPECT_GE(reached, checked * 3 / 4);
}

// ---------- Other widths, distances and sizes ----------

// A case of other settings than those of the list of 240, with a few seeds.
struct OtherCase {
    std::string_view mName;
    RiverKind mKind;
    RiverSettings mRiver;
    bool mBorough = false;
    std::size_t mSeeds = 3;
};

const std::array<OtherCase, 7> kOtherCases = {{
    {.mName = "width-12",
     .mKind = {.mDistrictKind = "village", .mMainBuildings = 150},
     .mRiver = {.mWidthM = 12.0}},
    {.mName = "width-90",
     .mKind = {.mDistrictKind = "grown_town", .mMainBuildings = 130},
     .mRiver = {.mWidthM = 90.0}},
    {.mName = "distance-150",
     .mKind = {.mDistrictKind = "village", .mMainBuildings = 150},
     .mRiver = {.mDistanceM = 150.0}},
    {.mName = "distance-150-planned",
     .mKind = {.mDistrictKind = "planned_town", .mMainBuildings = 130},
     .mRiver = {.mDistanceM = 150.0, .mWidthM = 100.0}},
    {.mName = "distance-1500",
     .mKind = {.mDistrictKind = "grown_town", .mMainBuildings = 130},
     .mRiver = {.mDistanceM = 1500.0}},
    {.mName = "village-350",
     .mKind = {.mDistrictKind = "village", .mMainBuildings = 350},
     .mRiver = {},
     .mSeeds = SettlementList::kSanitizers ? 1U : 2U},
    {.mName = "borough",
     .mKind = {.mDistrictKind = "grown_town", .mMainBuildings = 130},
     .mRiver = {},
     .mBorough = true},
}};

class OtherRiverSettings : public testing::TestWithParam<std::size_t> {};

// Each passes the eight checks, and nothing lies behind the river.
TEST_P(OtherRiverSettings, PassTheEightChecks) {
    const OtherCase& theCase = kOtherCases[GetParam()];
    Checker checker(SettlementList::BuiltInTexts());
    ASSERT_TRUE(checker.Ready()) << checker.Error();
    for (std::size_t i = 0; i < theCase.mSeeds; ++i) {
        RiverSettings river = theCase.mRiver;
        river.mSide = kSides[i % kSides.size()];
        SettlementSettings settings = WithRiver(1 + i, theCase.mKind, river);
        settings.mBorough = theCase.mBorough;
        const std::string name = std::format("{}-seed-{}", theCase.mName, settings.mSeed);
        const std::optional<Layout> layout = ExpectEightChecks(checker, settings, name);
        ASSERT_TRUE(layout.has_value()) << name;
        ASSERT_NO_FATAL_FAILURE(ExpectNothingBehindTheRiver(*layout, name));
        EXPECT_EQ(layout->mLinesInBorough, theCase.mBorough) << name;
    }
}

INSTANTIATE_TEST_SUITE_P(Case, OtherRiverSettings,
                         testing::Range(std::size_t{0}, kOtherCases.size()),
                         [](const testing::TestParamInfo<std::size_t>& param) {
                             std::string name(kOtherCases[param.param].mName);
                             std::ranges::replace(name, '-', '_');
                             return name;
                         });

// ---------- A river that doesn't reach the place ----------

// A river 1,500 m away, of any width and on any side, leaves the Blocks, Lots and buildings of a
// village of 20 as they are without it: only the roads through the fields may end at its Bank.
TEST(RiverSettlements, ARiverFarAwayLeavesTheVillageAsItIs) {
    const RiverKind village = {.mDistrictKind = "village", .mMainBuildings = 20};
    std::size_t compared = 0;
    for (std::uint64_t seed = 1; seed <= 3; ++seed) {
        const CityGrammar::Result<CityGrammar::Settlement> without =
            CityGrammar::MakeSettlement(WithRiver(seed, village, std::nullopt),
                                        SettlementList::BuiltInTexts(), nullptr, nullptr);
        ASSERT_TRUE(without.has_value()) << without.error().mMessage;
        const Layout& plain = CityGrammar::Detail::LayoutOf(*without);
        for (const CompassSide side : kSides) {
            for (const double widthM : {8.0, 100.0}) {
                SCOPED_TRACE(std::format("seed {}, {}, width {}", seed, SideWord(side), widthM));
                const CityGrammar::Result<CityGrammar::Settlement> with =
                    CityGrammar::MakeSettlement(
                        WithRiver(
                            seed, village,
                            RiverSettings{.mSide = side, .mDistanceM = 1500.0, .mWidthM = widthM}),
                        SettlementList::BuiltInTexts(), nullptr, nullptr);
                ASSERT_TRUE(with.has_value()) << with.error().mMessage;
                const Layout& layout = CityGrammar::Detail::LayoutOf(*with);
                ASSERT_TRUE(layout.mRiver.has_value());
                EXPECT_EQ(layout.mDistricts, plain.mDistricts);
                EXPECT_EQ(layout.mBlocks, plain.mBlocks);
                EXPECT_EQ(layout.mLots, plain.mLots);
                EXPECT_EQ(layout.mFootprints, plain.mFootprints);
                EXPECT_EQ(layout.mStreets.size(), plain.mStreets.size());
                ++compared;
            }
        }
    }
    EXPECT_EQ(compared, 24U);
}

// ---------- The log ----------

// The Info lines of making `settings` that say the river had to move outwards.
std::vector<std::string> MovedOutLines(const SettlementSettings& settings) {
    CityGrammar::Testing::RecordingLogSink sink(CityGrammar::LogLevel::Info);
    const CityGrammar::Result<CityGrammar::Settlement> made =
        CityGrammar::MakeSettlement(settings, SettlementList::BuiltInTexts(), nullptr, &sink);
    EXPECT_TRUE(made.has_value()) << made.error().mMessage;
    std::vector<std::string> lines;
    for (const auto& record : sink.RecordsFrom(CityGrammar::LogSource::Settlement)) {
        if (record.mMessage.starts_with("The river had to move")) {
            EXPECT_EQ(record.mLevel, CityGrammar::LogLevel::Info);
            lines.push_back(record.mMessage);
        }
    }
    return lines;
}

// A wide river asked for close to the Centre of a village round a green, whose green reaches far
// from it, has to move outwards, away from the Amenities there, and the log says so in one line
// with the distance where it lies now; else there is no such line.
TEST(RiverSettlements, LogsInOneLineThatTheRiverHadToMoveOutwards) {
    const RiverKind green = {.mDistrictKind = "green_village", .mMainBuildings = 20};
    const RiverKind village = {.mDistrictKind = "village", .mMainBuildings = 150};
    const std::vector<std::string> lines = MovedOutLines(WithRiver(
        1, green,
        RiverSettings{.mSide = CompassSide::East, .mDistanceM = 150.0, .mWidthM = 100.0}));
    ASSERT_EQ(lines.size(), 1U);
    EXPECT_TRUE(lines.front().starts_with("The river had to move ")) << lines.front();
    EXPECT_NE(lines.front().find(" m outwards, away from the Amenities at the Centre: its middle "
                                 "lies "),
              std::string::npos)
        << lines.front();
    EXPECT_TRUE(lines.front().ends_with(" m from the Centre.")) << lines.front();
    // It moves in steps of 5 m from the 150 m asked for, and lies as far as that adds up to.
    const auto numberAfter = [&](std::string_view before) {
        const std::size_t at = lines.front().find(before) + before.size();
        return std::stoi(lines.front().substr(at));
    };
    const int movedM = numberAfter("move ");
    EXPECT_GT(movedM, 0);
    EXPECT_EQ(movedM % 5, 0);
    EXPECT_EQ(numberAfter("lies "), 150 + movedM) << lines.front();
    // The river as it is asked for in the list, and one far away, don't move.
    EXPECT_EQ(MovedOutLines(RiverList().front().mSettings), std::vector<std::string>{});
    EXPECT_EQ(MovedOutLines(WithRiver(1, village, RiverSettings{.mDistanceM = 1500.0})),
              std::vector<std::string>{});
    EXPECT_EQ(MovedOutLines(WithRiver(1, village, std::nullopt)), std::vector<std::string>{});
}

} // namespace
