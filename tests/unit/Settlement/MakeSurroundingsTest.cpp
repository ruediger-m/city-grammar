#include "Basics/Assert.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutHash.hpp"
#include "Layout/Surroundings.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "Settlement/SurroundingsAccess.hpp"
#include "fakes/FakeExecutors.hpp"
#include "fakes/RecordingLogSink.hpp"
#include "unit/Export/GlbChecks.hpp"
#include "unit/Export/Json.hpp"
#include "unit/Settlement/HostSettlements.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Export.hpp>
#include <CityGrammar/Ground.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Presets.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>
#include <CityGrammar/Surroundings.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The Surroundings of a finished Borough as a step of their own after MakeSettlement, and how the
// Plan, the Map, the GLB file and the ground take them (#400).

using CityGrammar::ErrorCode;
using CityGrammar::GroundOfSettlement;
using CityGrammar::GroupOfGround;
using CityGrammar::MakeGlb;
using CityGrammar::MakeGround;
using CityGrammar::MakeMap;
using CityGrammar::MakePlan;
using CityGrammar::MakeSurroundings;
using CityGrammar::Plan;
using CityGrammar::PlanLayer;
using CityGrammar::PlanStyle;
using CityGrammar::Progress;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::SettlementSettings;
using CityGrammar::Step;
using CityGrammar::Surroundings;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::HashLayout;
using CityGrammar::Detail::SurroundingsAccess;
using Bytes = std::vector<std::uint8_t>;
using Clock = std::chrono::steady_clock;

namespace {

// How soon stopped work comes back after the flag is set: 0.1 s, as the ticket says.
constexpr Clock::duration kStopWithin = std::chrono::milliseconds(100);
constexpr int kStopTries = 3;

ThreadPool& Pool() {
    static ThreadPool sPool(8);
    return sPool;
}

// The settings of the Preset "Borough" with `seed`, without its river and its railway, which can't
// be made yet.
SettlementSettings BoroughSettings(std::uint64_t seed) {
    const Result<std::span<const CityGrammar::Preset>> presets = CityGrammar::Presets();
    EXPECT_TRUE(presets.has_value());
    SettlementSettings settings;
    if (presets.has_value()) {
        for (const CityGrammar::Preset& preset : *presets) {
            if (preset.mTitle == "Borough") {
                settings = preset.mSettings;
            }
        }
    }
    EXPECT_TRUE(settings.mBorough);
    EXPECT_EQ(settings.mPhases.size(), 3U);
    settings.mRiver.reset();
    settings.mRailway.reset();
    settings.mSeed = seed;
    return settings;
}

// A new Borough of the three Phases of the Preset with `seed`.
std::optional<Settlement> MakeBorough(std::uint64_t seed) {
    Result<Settlement> made = CityGrammar::MakeSettlement(
        BoroughSettings(seed), HostSettlements::ShippedTexts(), &Pool(), nullptr);
    EXPECT_TRUE(made.has_value()) << made.error().mMessage;
    if (!made.has_value()) {
        return std::nullopt;
    }
    return std::move(made).value();
}

// The Borough of seed 1, made once for all tests.
const Settlement& Borough() {
    static const std::optional<Settlement> sBorough = MakeBorough(1);
    return sBorough.value();
}

// The Surroundings of `settlement`, or a failure of the test.
Surroundings SurroundingsOf(const Settlement& settlement,
                            CityGrammar::Executor* executor = &Pool()) {
    Result<Surroundings> made = MakeSurroundings(settlement, executor, nullptr);
    EXPECT_TRUE(made.has_value()) << made.error().mMessage;
    return std::move(made).value();
}

// The Surroundings of the Borough of seed 1, made once for all tests.
const Surroundings& BoroughSurroundings() {
    static const Surroundings sSurroundings = SurroundingsOf(Borough());
    return sSurroundings;
}

// A village of 150, which isn't a Borough.
const Settlement& Village() {
    return *HostSettlements::Village();
}

// The Surroundings of the village: none.
const Surroundings& VillageSurroundings() {
    static const Surroundings sSurroundings = SurroundingsOf(Village());
    return sSurroundings;
}

// Surroundings that were moved from.
const Surroundings& MovedFrom() {
    static Surroundings sSurroundings = [] {
        Surroundings moved = SurroundingsOf(Village());
        Surroundings taken = std::move(moved);
        return moved; // NOLINT(bugprone-use-after-move): what a moved-from one has is tested.
    }();
    return sSurroundings;
}

// How many shapes of `plan` are in the layer `surroundings`.
std::size_t SurroundingsShapes(const Plan& plan) {
    return static_cast<std::size_t>(std::ranges::count_if(
        plan.mShapes, [](const auto& shape) { return shape.mLayer == PlanLayer::Surroundings; }));
}

std::string TextOf(const Bytes& bytes) {
    return {bytes.begin(), bytes.end()};
}

// The names of the nodes of a GLB file, after GlbChecks has found nothing wrong with it.
std::vector<std::string> NodeNamesOf(const Bytes& bytes) {
    std::vector<std::string> problems = GlbChecks::Problems(bytes);
    for (const std::string& problem : problems) {
        ADD_FAILURE() << problem;
    }
    const std::optional<GlbChecks::GlbFile> file = GlbChecks::Split(bytes, problems);
    std::vector<std::string> names;
    if (!file.has_value()) {
        ADD_FAILURE() << "the file can't be read";
        return names;
    }
    for (const Json::Value& node : GlbChecks::ListOf(file->mJson, "nodes")) {
        const Json::Value* name = node.Find("name");
        names.push_back(name != nullptr ? name->mText : "");
    }
    return names;
}

// The triangles of a group of the ground.
std::size_t TrianglesOf(const GroupOfGround& group) {
    std::size_t triangles = 0;
    for (const CityGrammar::PartOfGround& part : group.mParts) {
        triangles += part.mTriangles.size();
    }
    return triangles;
}

// The hashes that stand for every byte of a ground, group after group, then the trees.
std::vector<std::uint64_t> HashesOf(const GroundOfSettlement& ground) {
    return {ground.mGround.mHash,  ground.mWalls.mHash,        ground.mRiver.mHash,
            ground.mRailway.mHash, ground.mSurroundings.mHash, ground.mTrees.mHash};
}

GroundOfSettlement GroundOf(const Settlement& settlement, const Surroundings* surroundings,
                            const GroundOfSettlement* last = nullptr) {
    Result<GroundOfSettlement> made =
        MakeGround(settlement, &Pool(), nullptr, last, {}, nullptr, surroundings);
    EXPECT_TRUE(made.has_value()) << made.error().mMessage;
    return made.has_value() ? std::move(made).value() : GroundOfSettlement{};
}

Bytes MapOf(const Settlement& settlement, const Surroundings* surroundings,
            PlanStyle style = PlanStyle::Coloured) {
    Result<Bytes> made = MakeMap(settlement, {.mStyle = style}, nullptr, {}, nullptr, surroundings);
    EXPECT_TRUE(made.has_value()) << made.error().mMessage;
    return made.has_value() ? std::move(made).value() : Bytes{};
}

Bytes GlbOf(const Settlement& settlement, const Surroundings* surroundings) {
    Result<Bytes> made = MakeGlb(settlement, {}, &Pool(), nullptr, {}, nullptr, surroundings);
    EXPECT_TRUE(made.has_value()) << made.error().mMessage;
    return made.has_value() ? std::move(made).value() : Bytes{};
}

TEST(MakeSurroundings, ShowsTheSurroundingsOfABoroughInThePlanTheSvgTheMapTheGlbFileAndTheGround) {
    const Surroundings& surroundings = BoroughSurroundings();
    ASSERT_TRUE(surroundings.Any());
    const CityGrammar::Detail::Surroundings* grown =
        SurroundingsAccess::Of(&surroundings, Borough());
    ASSERT_NE(grown, nullptr);
    EXPECT_GT(grown->mBuildings.size(), 50U);
    EXPECT_GT(grown->mBlocks.size(), 10U);

    const Plan without = MakePlan(Borough());
    const Plan with = MakePlan(Borough(), {}, nullptr, {}, nullptr, &surroundings);
    EXPECT_EQ(SurroundingsShapes(without), 0U);
    EXPECT_GT(SurroundingsShapes(with), 0U);
    // The area reaches as far as what is drawn of them.
    EXPECT_GT(with.mArea.mWidthM, without.mArea.mWidthM);
    EXPECT_GT(with.mArea.mHeightM, without.mArea.mHeightM);

    const Result<Bytes> svg = CityGrammar::EncodeSvg(with, 512);
    ASSERT_TRUE(svg.has_value()) << svg.error().mMessage;
    EXPECT_NE(TextOf(*svg).find("id=\"surroundings\""), std::string::npos);

    const std::string map = TextOf(MapOf(Borough(), &surroundings));
    EXPECT_NE(map.find("id=\"surroundings\""), std::string::npos);
    EXPECT_NE(map.find(">Surroundings<"), std::string::npos);
    EXPECT_EQ(TextOf(MapOf(Borough(), nullptr)).find(">Surroundings<"), std::string::npos);

    const std::vector<std::string> nodes = NodeNamesOf(GlbOf(Borough(), &surroundings));
    EXPECT_EQ(std::ranges::count(nodes, "surroundings_01"), 1);
    EXPECT_EQ(std::ranges::count(NodeNamesOf(GlbOf(Borough(), nullptr)), "surroundings_01"), 0);

    const GroundOfSettlement ground = GroundOf(Borough(), &surroundings);
    EXPECT_GT(TrianglesOf(ground.mSurroundings), 1000U);
    EXPECT_TRUE(GroundOf(Borough(), nullptr).mSurroundings.mParts.empty());
}

// For the Borough and for the village, each function gives the same without the parameter, with a
// null pointer, and with Surroundings that have none: those of the village and moved-from ones.
TEST(MakeSurroundings, GiveTheSameExportsWithoutThemWithANullPointerAndWithNone) {
    ASSERT_FALSE(VillageSurroundings().Any());
    ASSERT_FALSE(MovedFrom().Any());
    const std::array<const Surroundings*, 3> nones = {nullptr, &VillageSurroundings(),
                                                      &MovedFrom()};
    for (const Settlement* settlement : {&Borough(), &Village()}) {
        SCOPED_TRACE(settlement == &Village() ? "village" : "Borough");
        const Plan plan = MakePlan(*settlement);
        const Result<Bytes> map = MakeMap(*settlement, {});
        ASSERT_TRUE(map.has_value());
        const Result<Bytes> glb = MakeGlb(*settlement, {}, &Pool(), nullptr);
        ASSERT_TRUE(glb.has_value());
        const Result<GroundOfSettlement> ground = MakeGround(*settlement, &Pool(), nullptr);
        ASSERT_TRUE(ground.has_value());
        EXPECT_TRUE(ground->mSurroundings.mParts.empty());
        for (const Surroundings* none : nones) {
            EXPECT_EQ(MakePlan(*settlement, {}, nullptr, {}, nullptr, none), plan);
            EXPECT_EQ(MapOf(*settlement, none), *map);
            EXPECT_EQ(GlbOf(*settlement, none), *glb);
            EXPECT_EQ(HashesOf(GroundOf(*settlement, none)), HashesOf(*ground));
        }
    }
}

TEST(MakeSurroundings, GivesNoneForASettlementThatIsNotABoroughAndTellsItsStep) {
    for (const Settlement* settlement : {&Village(), HostSettlements::GrownTown().get()}) {
        std::vector<Progress> heard;
        const auto record = [&heard](const Progress& progress) {
            heard.push_back(progress);
        };
        const Result<Surroundings> none = MakeSurroundings(*settlement, &Pool(), nullptr, record);
        ASSERT_TRUE(none.has_value()) << none.error().mMessage;
        EXPECT_FALSE(none->Any());
        EXPECT_EQ(SurroundingsAccess::Of(&*none, *settlement), nullptr);
        EXPECT_EQ(heard, (std::vector<Progress>{{.mStep = Step::Surroundings, .mShare = 0.0},
                                                {.mStep = Step::Surroundings, .mShare = 1.0}}));
    }
}

TEST(MakeSurroundings, TellsOnlyItsOwnStepForABoroughAndLogsOneLine) {
    std::vector<Progress> heard;
    const auto record = [&heard](const Progress& progress) {
        heard.push_back(progress);
    };
    CityGrammar::Testing::RecordingLogSink log;
    const Result<Surroundings> made = MakeSurroundings(Borough(), &Pool(), &log, record);
    ASSERT_TRUE(made.has_value()) << made.error().mMessage;
    EXPECT_TRUE(made->Any());
    EXPECT_EQ(heard, (std::vector<Progress>{{.mStep = Step::Surroundings, .mShare = 0.0},
                                            {.mStep = Step::Surroundings, .mShare = 1.0}}));
    EXPECT_EQ(std::ranges::count_if(log.Records(),
                                    [](const auto& line) {
                                        return line.mMessage.find("Surroundings") !=
                                               std::string::npos;
                                    }),
              1);
    EXPECT_EQ(CityGrammar::ToString(Step::Surroundings), "Surroundings");
}

TEST(MakeSurroundings, LeaveTheSettlementAndWhatIsAskedOfItAsItIs) {
    const std::optional<Settlement> borough = MakeBorough(1);
    ASSERT_TRUE(borough.has_value());
    const std::uint64_t hash = HashLayout(CityGrammar::Detail::LayoutOf(*borough));
    const std::vector<CityGrammar::SettlementPhase> phases(borough->Phases().begin(),
                                                           borough->Phases().end());
    const std::vector<CityGrammar::OriginValue> values = CityGrammar::OriginValuesOf(*borough);
    const Plan plan = MakePlan(*borough);
    const Surroundings surroundings = SurroundingsOf(*borough);
    ASSERT_TRUE(surroundings.Any());
    EXPECT_EQ(HashLayout(CityGrammar::Detail::LayoutOf(*borough)), hash);
    EXPECT_TRUE(std::ranges::equal(borough->Phases(), phases));
    EXPECT_EQ(CityGrammar::OriginValuesOf(*borough), values);
    EXPECT_EQ(MakePlan(*borough), plan);
}

TEST(MakeSurroundings, CanBeUsedAfterTheSettlementIsGoneWithAnEqualOneMadeAgain) {
    std::optional<Surroundings> kept;
    {
        const std::optional<Settlement> first = MakeBorough(1);
        ASSERT_TRUE(first.has_value());
        kept = SurroundingsOf(*first);
    }
    ASSERT_TRUE(kept->Any());
    const std::optional<Settlement> again = MakeBorough(1);
    ASSERT_TRUE(again.has_value());
    const Surroundings fresh = SurroundingsOf(*again);
    EXPECT_EQ(MakePlan(*again, {}, nullptr, {}, nullptr, &*kept),
              MakePlan(*again, {}, nullptr, {}, nullptr, &fresh));
    EXPECT_EQ(HashesOf(GroundOf(*again, &*kept)), HashesOf(GroundOf(*again, &fresh)));
}

#if CITY_GRAMMAR_ASSERTIONS
TEST(MakeSurroundingsDeathTest, AssertThatTheyWereMadeOfTheSettlementTheyArePassedWith) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    const Surroundings& surroundings = BoroughSurroundings();
    ASSERT_TRUE(surroundings.Any());
    EXPECT_DEATH(static_cast<void>(MakePlan(Village(), {}, nullptr, {}, nullptr, &surroundings)),
                 "made of this Settlement");
}
#endif

TEST(MakeSurroundings, TheirGroupOfTheGroundChangesWithAnotherSeedAndNotWithoutAChange) {
    const GroundOfSettlement first = GroundOf(Borough(), &BoroughSurroundings());
    EXPECT_TRUE(first.mSurroundings.mChanged);
    const GroundOfSettlement same = GroundOf(Borough(), &BoroughSurroundings(), &first);
    EXPECT_FALSE(same.mSurroundings.mChanged);
    EXPECT_EQ(same.mSurroundings.mHash, first.mSurroundings.mHash);

    const std::optional<Settlement> other = MakeBorough(2);
    ASSERT_TRUE(other.has_value());
    const Surroundings otherSurroundings = SurroundingsOf(*other);
    const GroundOfSettlement changed = GroundOf(*other, &otherSurroundings, &first);
    EXPECT_FALSE(changed.mSurroundings.mParts.empty());
    EXPECT_TRUE(changed.mSurroundings.mChanged);
    EXPECT_NE(changed.mSurroundings.mHash, first.mSurroundings.mHash);
}

TEST(MakeSurroundings, AreTheSameOnOneThreadAndOnEight) {
    const Surroundings alone = SurroundingsOf(Borough(), nullptr);
    CityGrammar::Testing::ShuffledExecutor shuffled(3);
    const Surroundings mixed = SurroundingsOf(Borough(), &shuffled);
    const Plan eight = MakePlan(Borough(), {}, nullptr, {}, nullptr, &BoroughSurroundings());
    EXPECT_EQ(MakePlan(Borough(), {}, nullptr, {}, nullptr, &alone), eight);
    EXPECT_EQ(MakePlan(Borough(), {}, nullptr, {}, nullptr, &mixed), eight);
    const std::vector<std::uint64_t> ground = HashesOf(GroundOf(Borough(), &BoroughSurroundings()));
    EXPECT_EQ(HashesOf(GroundOf(Borough(), &alone)), ground);
    EXPECT_EQ(HashesOf(GroundOf(Borough(), &mixed)), ground);
}

TEST(MakeSurroundings, ReturnStoppedWhenStoppedBeforeTheyStartOrWhileTheHostHearsTheStep) {
    const std::atomic<bool> stopped = true;
    const Result<Surroundings> before = MakeSurroundings(Borough(), &Pool(), nullptr, {}, &stopped);
    ASSERT_FALSE(before.has_value());
    EXPECT_EQ(before.error().mCode, ErrorCode::Stopped);

    for (const double share : {0.0, 1.0}) {
        SCOPED_TRACE(std::format("stopped at the share {}", share));
        std::atomic<bool> stop = false;
        const auto stopAt = [&](const Progress& progress) {
            if (progress.mShare == share) {
                stop = true;
            }
        };
        const Result<Surroundings> made =
            MakeSurroundings(Village(), &Pool(), nullptr, stopAt, &stop);
        ASSERT_FALSE(made.has_value());
        EXPECT_EQ(made.error().mCode, ErrorCode::Stopped);
    }
}

// The flag set while an executor task runs, at several moments of the work.
TEST(MakeSurroundings, StopsSoonWhenATaskSetsTheFlag) {
    std::atomic<bool> never = false;
    CityGrammar::Testing::StoppingExecutor counting(never, static_cast<std::size_t>(-1));
    ASSERT_TRUE(MakeSurroundings(Borough(), &counting, nullptr).has_value());
    const std::size_t tasks = counting.Tasks();
    ASSERT_GT(tasks, 10U);
    std::size_t checked = 0;
    for (std::size_t stopAt = 0; stopAt < tasks; stopAt += tasks / 5) {
        SCOPED_TRACE(std::format("stopped at task {} of {}", stopAt, tasks));
        Clock::duration shortest = Clock::duration::max();
        for (int tries = 0; tries < kStopTries && shortest >= kStopWithin; ++tries) {
            std::atomic<bool> stop = false;
            CityGrammar::Testing::StoppingExecutor executor(stop, stopAt, &Pool());
            const Result<Surroundings> made =
                MakeSurroundings(Borough(), &executor, nullptr, {}, &stop);
            const Clock::time_point returned = Clock::now();
            ASSERT_FALSE(made.has_value());
            EXPECT_EQ(made.error().mCode, ErrorCode::Stopped);
            const std::optional<Clock::time_point> stoppedAt = executor.StoppedAt();
            ASSERT_TRUE(stoppedAt.has_value());
            shortest = std::min(shortest, returned - *stoppedAt);
        }
        EXPECT_LT(shortest, kStopWithin);
        ++checked;
    }
    EXPECT_GE(checked, 5U);
}

} // namespace
