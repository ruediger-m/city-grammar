#include "Growth/Phases.hpp"
#include "Growth/RiverAndRailway.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/LayoutHash.hpp"
#include "Rules/RuleFile.hpp"
#include "Settlement/SettlementAccess.hpp"
#include "fakes/FakeExecutors.hpp"
#include "fakes/RecordingLogSink.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Export.hpp>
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
#include <cstddef>
#include <cstdint>
#include <format>
#include <fstream>
#include <ios>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

// Making a Settlement with MakeSettlement: the four Settlements of the first Phase that the steps
// can make, their Plans, the same Layout on 1 and on 8 threads, progress, stopping and errors.

using CityGrammar::BuiltInRuleFile;
using CityGrammar::ErrorCode;
using CityGrammar::LogLevel;
using CityGrammar::LogSource;
using CityGrammar::MakePlan;
using CityGrammar::MakeSettlement;
using CityGrammar::PhaseSettings;
using CityGrammar::Plan;
using CityGrammar::Progress;
using CityGrammar::Rank;
using CityGrammar::Result;
using CityGrammar::Settlement;
using CityGrammar::SettlementPhase;
using CityGrammar::SettlementSettings;
using CityGrammar::Step;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutDifferences;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::LayoutOf;
using CityGrammar::Testing::RecordingLogSink;
using CityGrammar::Testing::StoppingExecutor;

namespace {

using Clock = std::chrono::steady_clock;

// How soon a stopped Settlement comes back after the flag is set (#158).
constexpr std::chrono::milliseconds kStopWithin{100};

// How often a test measures that time before it counts as too long: a busy computer may hold up any
// one run, but a stop that is really slow is slow every time.
constexpr int kStopTries = 3;

// One of the Settlements that the tests make, and what its Phase answers.
struct Case {
    std::string mName = {};
    std::int64_t mMainBuildings = 0;
    std::optional<std::string> mDistrictKind = std::nullopt;
    Rank mRank = Rank::Village;
    std::string mExpectedKind = {};
};

// A village of 20, without lanes, one of 150, with lanes, and a grown and a planned old town centre
// of 130, both small towns because they have a market square.
const std::array<Case, 4>& Cases() {
    static const std::array<Case, 4> cases = {
        Case{.mName = "village-20",
             .mMainBuildings = 20,
             .mRank = Rank::Village,
             .mExpectedKind = "village"},
        Case{.mName = "village-150",
             .mMainBuildings = 150,
             .mRank = Rank::Village,
             .mExpectedKind = "village"},
        Case{.mName = "grown-town-130",
             .mMainBuildings = 130,
             .mDistrictKind = "grown_town",
             .mRank = Rank::SmallTown,
             .mExpectedKind = "grown_town"},
        Case{.mName = "planned-town-130",
             .mMainBuildings = 130,
             .mDistrictKind = "planned_town",
             .mRank = Rank::SmallTown,
             .mExpectedKind = "planned_town"},
    };
    return cases;
}

constexpr std::uint64_t kSeed = 1;

SettlementSettings SettingsOf(const Case& theCase) {
    return {.mSeed = kSeed,
            .mBorough = false,
            .mRegion = CityGrammar::Region::CentreAndSouth,
            .mPhases = {PhaseSettings{.mEra = "Pre-industrial",
                                      .mMainBuildings = theCase.mMainBuildings,
                                      .mDistrictKind = theCase.mDistrictKind}}};
}

// The texts of the built-in Rule Files.
const std::vector<std::string_view>& BuiltInTexts() {
    static const std::vector<std::string_view> texts = [] {
        std::vector<std::string_view> all;
        for (const BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
            all.push_back(file.mText);
        }
        return all;
    }();
    return texts;
}

// The Main Buildings among the Layout's Footprints.
std::int64_t MainBuildingsOf(const Layout& layout) {
    return static_cast<std::int64_t>(
        std::ranges::count(layout.mFootprints, BuildingPart::MainBuilding, &Footprint::mPart));
}

// Writes the Plan as a PNG into the folder of the tests' pictures.
void WritePng(const Plan& plan, const std::string& name) {
    const CityGrammar::PlanImage image = CityGrammar::RasterisePlan(plan, 1600);
    const Result<std::vector<std::uint8_t>> png = CityGrammar::EncodePng(image);
    ASSERT_TRUE(png.has_value());
    std::ofstream out(std::string(CITY_GRAMMAR_TEST_OUTPUT "/") + name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(png->data()),
              static_cast<std::streamsize>(png->size()));
    EXPECT_TRUE(out.good());
}

// One call of the progress function.
struct ProgressCall {
    Progress mProgress = {};
    std::thread::id mThread = {};

    friend bool operator==(const ProgressCall&, const ProgressCall&) = default;
};

TEST(MakeSettlement, MakesEachOfTheFourSettlementsWithItsPhaseAndAPlan) {
    ThreadPool pool(8);
    for (const Case& theCase : Cases()) {
        SCOPED_TRACE(theCase.mName);
        RecordingLogSink sink;
        Result<Settlement> made = MakeSettlement(SettingsOf(theCase), BuiltInTexts(), &pool, &sink);
        ASSERT_TRUE(made.has_value()) << made.error().mMessage;
        const Layout& layout = LayoutOf(*made);

        ASSERT_EQ(made->Phases().size(), 1U);
        const SettlementPhase& phase = made->Phases().front();
        EXPECT_EQ(phase.mEra, "Pre-industrial");
        EXPECT_EQ(phase.mRank, theCase.mRank);
        EXPECT_EQ(phase.mDistrictKinds, std::vector<std::string>{theCase.mExpectedKind});
        EXPECT_EQ(phase.mMainBuildingsAsked, theCase.mMainBuildings);
        EXPECT_EQ(phase.mMainBuildingsMade, MainBuildingsOf(layout));
        EXPECT_GT(phase.mMainBuildingsMade, 0);
        EXPECT_EQ(layout.mPhases.front().mMainBuildingsMade, phase.mMainBuildingsMade);

        for (const LayoutMistake& mistake : CheckLayout(layout)) {
            ADD_FAILURE() << Describe(mistake);
        }

        const Plan plan = MakePlan(*made);
        EXPECT_FALSE(plan.mShapes.empty());
        EXPECT_TRUE(std::ranges::any_of(plan.mShapes, [](const CityGrammar::Shape& shape) {
            return shape.mLayer == CityGrammar::PlanLayer::Buildings;
        }));
        EXPECT_TRUE(std::ranges::any_of(plan.mShapes, [](const CityGrammar::Shape& shape) {
            return shape.mLayer == CityGrammar::PlanLayer::ScaleBar;
        }));
        ASSERT_NO_FATAL_FAILURE(WritePng(plan, std::format("settlement-{}.png", theCase.mName)));
        std::cout << std::format("{}: {} of {} Main Buildings, {} Lots, {} Footprints\n",
                                 theCase.mName, phase.mMainBuildingsMade, phase.mMainBuildingsAsked,
                                 layout.mLots.size(), layout.mFootprints.size());
    }
}

TEST(MakeSettlement, LogsTwoInfoRecordsAndOneDebugRecordForEachStep) {
    RecordingLogSink sink;
    const Result<Settlement> made =
        MakeSettlement(SettingsOf(Cases()[0]), BuiltInTexts(), nullptr, &sink);
    ASSERT_TRUE(made.has_value()) << made.error().mMessage;
    std::vector<std::string> debug;
    std::vector<std::string> info;
    for (const RecordingLogSink::Record& record : sink.RecordsFrom(LogSource::Settlement)) {
        if (record.mLevel == LogLevel::Info) {
            info.push_back(record.mMessage);
        }
        if (record.mLevel == LogLevel::Debug &&
            record.mMessage.find(" took ") != std::string::npos) {
            debug.push_back(record.mMessage.substr(0, record.mMessage.find(" took ")));
        }
    }
    ASSERT_EQ(info.size(), 2U);
    EXPECT_TRUE(info.front().starts_with("Made Phase 1 of the Era Pre-industrial: "))
        << info.front();
    EXPECT_TRUE(info.back().starts_with("Made a Settlement of the seed 1: ")) << info.back();
    EXPECT_NE(info.back().find(" in 1 Phase, "), std::string::npos) << info.back();
    EXPECT_EQ(debug,
              (std::vector<std::string>{"Growth", "Streets", "Blocks", "Lots", "Placement"}));
    EXPECT_TRUE(sink.RecordsFrom(LogSource::Plan).empty());
}

// Check 7: the same settings give the same Layout with 1 and with 8 threads.
TEST(MakeSettlement, MakesTheSameLayoutWithOneAndWithEightThreads) {
    ThreadPool one(1);
    ThreadPool eight(8);
    for (const Case& theCase : Cases()) {
        SCOPED_TRACE(theCase.mName);
        const Result<Settlement> onOne =
            MakeSettlement(SettingsOf(theCase), BuiltInTexts(), &one, nullptr);
        const Result<Settlement> onEight =
            MakeSettlement(SettingsOf(theCase), BuiltInTexts(), &eight, nullptr);
        ASSERT_TRUE(onOne.has_value()) << onOne.error().mMessage;
        ASSERT_TRUE(onEight.has_value()) << onEight.error().mMessage;
        EXPECT_FALSE(LayoutOf(*onOne).mFootprints.empty());
        for (const std::string& difference :
             LayoutDifferences(LayoutOf(*onOne), LayoutOf(*onEight))) {
            ADD_FAILURE() << difference;
        }
    }
}

TEST(MakeSettlement, TellsTheProgressOfEachStepOnTheCallingThread) {
    std::vector<ProgressCall> calls;
    const auto progress = [&calls](const Progress& heard) {
        calls.push_back({.mProgress = heard, .mThread = std::this_thread::get_id()});
    };
    ThreadPool pool(4);
    const Result<Settlement> made =
        MakeSettlement(SettingsOf(Cases()[0]), BuiltInTexts(), &pool, nullptr, progress);
    ASSERT_TRUE(made.has_value()) << made.error().mMessage;
    std::vector<ProgressCall> expected;
    for (const Step step :
         {Step::Growth, Step::Streets, Step::Blocks, Step::Lots, Step::Placement}) {
        expected.push_back(
            {.mProgress = {.mStep = step, .mShare = 0.0}, .mThread = std::this_thread::get_id()});
        expected.push_back(
            {.mProgress = {.mStep = step, .mShare = 1.0}, .mThread = std::this_thread::get_id()});
    }
    EXPECT_EQ(calls, expected);
}

// For each call k of the progress function, a run that sets the flag in the k-th call comes back
// stopped, and soon.
TEST(MakeSettlement, StopsInEveryStepSoonAfterTheFlagIsSet) {
    ThreadPool pool(8);
    for (const Case& theCase : Cases()) {
        SCOPED_TRACE(theCase.mName);
        std::size_t calls = 0;
        const auto count = [&calls](const Progress&) {
            ++calls;
        };
        const Result<Settlement> whole =
            MakeSettlement(SettingsOf(theCase), BuiltInTexts(), &pool, nullptr, count);
        ASSERT_TRUE(whole.has_value()) << whole.error().mMessage;
        ASSERT_GT(calls, 0U);
        for (std::size_t k = 0; k < calls; ++k) {
            SCOPED_TRACE(std::format("stopped in call {} of {}", k, calls));
            Clock::duration shortest = Clock::duration::max();
            for (int tries = 0; tries < kStopTries && shortest >= kStopWithin; ++tries) {
                std::atomic<bool> stop = false;
                std::size_t call = 0;
                Clock::time_point stoppedAt;
                const auto stopping = [&](const Progress&) {
                    if (call == k) {
                        stoppedAt = Clock::now();
                        stop = true;
                    }
                    ++call;
                };
                const Result<Settlement> made = MakeSettlement(SettingsOf(theCase), BuiltInTexts(),
                                                               &pool, nullptr, stopping, &stop);
                shortest = std::min(shortest, Clock::now() - stoppedAt);
                ASSERT_FALSE(made.has_value());
                EXPECT_EQ(made.error().mCode, ErrorCode::Stopped);
                EXPECT_EQ(call, k + 1) << "no step goes on to the next once stopped";
            }
            EXPECT_LT(shortest, kStopWithin);
        }
    }
}

// The flag set while an executor task runs: the tasks after it skip their work.
TEST(MakeSettlement, StopsSoonWhenTheFlagIsSetDuringATask) {
    const Case& theCase = Cases()[1];
    std::atomic<bool> never = false;
    StoppingExecutor counting(never, static_cast<std::size_t>(-1));
    ASSERT_TRUE(
        MakeSettlement(SettingsOf(theCase), BuiltInTexts(), &counting, nullptr).has_value());
    const std::size_t tasks = counting.Tasks();
    ASSERT_GT(tasks, 10U);
    std::size_t checked = 0;
    for (std::size_t stopAt = 0; stopAt < tasks; stopAt += tasks / 7) {
        SCOPED_TRACE(std::format("stopped at task {} of {}", stopAt, tasks));
        Clock::duration shortest = Clock::duration::max();
        for (int tries = 0; tries < kStopTries && shortest >= kStopWithin; ++tries) {
            std::atomic<bool> stop = false;
            StoppingExecutor executor(stop, stopAt);
            const Result<Settlement> made =
                MakeSettlement(SettingsOf(theCase), BuiltInTexts(), &executor, nullptr, {}, &stop);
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
    EXPECT_GE(checked, 7U);
}

TEST(MakeSettlement, MakesNothingWhenStoppedBeforeItStarts) {
    const std::atomic<bool> stop = true;
    std::size_t calls = 0;
    const auto count = [&calls](const Progress&) {
        ++calls;
    };
    const Result<Settlement> made =
        MakeSettlement(SettingsOf(Cases()[0]), BuiltInTexts(), nullptr, nullptr, count, &stop);
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error().mCode, ErrorCode::Stopped);
    EXPECT_EQ(calls, 0U);
}

TEST(MakeSettlement, ReturnsAMistakeInTheSettings) {
    SettlementSettings settings = SettingsOf(Cases()[0]);
    settings.mPhases.front().mMainBuildings = 19;
    const Result<Settlement> tooFew = MakeSettlement(settings, BuiltInTexts(), nullptr, nullptr);
    ASSERT_FALSE(tooFew.has_value());
    EXPECT_EQ(tooFew.error().mCode, ErrorCode::OutOfRange);
    EXPECT_FALSE(tooFew.error().mKeyPath.empty()) << tooFew.error().mMessage;

    settings = SettingsOf(Cases()[0]);
    settings.mPhases.front().mEra = "Baroque";
    const Result<Settlement> noEra = MakeSettlement(settings, BuiltInTexts(), nullptr, nullptr);
    ASSERT_FALSE(noEra.has_value());
    EXPECT_EQ(noEra.error().mCode, ErrorCode::OutOfRange);
    EXPECT_EQ(noEra.error().mKeyPath, "phases[0].era");
}

// The settings of the first Case with a second Phase of the Gründerzeit.
SettlementSettings TwoPhases() {
    SettlementSettings settings = SettingsOf(Cases()[0]);
    settings.mPhases.push_back({.mEra = "Gründerzeit", .mMainBuildings = 140});
    return settings;
}

TEST(MakeSettlement, MakesEveryPhaseOldestFirstAndTellsEachStepOncePerPhase) {
    std::vector<Progress> calls;
    const auto progress = [&calls](const Progress& heard) {
        calls.push_back(heard);
    };
    ThreadPool pool(4);
    const Result<Settlement> made =
        MakeSettlement(TwoPhases(), BuiltInTexts(), &pool, nullptr, progress);
    ASSERT_TRUE(made.has_value()) << made.error().mMessage;
    std::vector<Progress> expected;
    for (int phase = 0; phase < 2; ++phase) {
        for (const Step step :
             {Step::Growth, Step::Streets, Step::Blocks, Step::Lots, Step::Placement}) {
            expected.push_back({.mStep = step, .mShare = 0.0});
            expected.push_back({.mStep = step, .mShare = 1.0});
        }
    }
    EXPECT_EQ(calls, expected);

    const Layout& layout = LayoutOf(*made);
    ASSERT_EQ(layout.mPhases.size(), 2U);
    EXPECT_EQ(layout.mPhases[0].mEra, "Pre-industrial");
    EXPECT_EQ(layout.mPhases[1].mEra, "Gründerzeit");
    for (const LayoutMistake& mistake : CheckLayout(layout)) {
        ADD_FAILURE() << Describe(mistake);
    }
    // Each Phase has Districts, and the Main Buildings it made are counted for it alone.
    std::array<std::int64_t, 2> counted = {};
    for (const Footprint& footprint : layout.mFootprints) {
        if (footprint.mPart == BuildingPart::MainBuilding) {
            const std::uint32_t block = layout.mLots[footprint.mLot].mBlock;
            ++counted.at(layout.mDistricts[layout.mBlocks[block].mDistrict].mPhase);
        }
    }
    const std::span<const SettlementPhase> phases = made->Phases();
    ASSERT_EQ(phases.size(), 2U);
    for (std::size_t p = 0; p < 2; ++p) {
        SCOPED_TRACE(p);
        EXPECT_FALSE(phases[p].mDistrictKinds.empty());
        EXPECT_GT(counted.at(p), 0);
        EXPECT_EQ(phases[p].mMainBuildingsMade, counted.at(p));
    }
    EXPECT_EQ(counted[0] + counted[1], MainBuildingsOf(layout));
}

TEST(MakeSettlement, LogsOneInfoRecordForEachPhaseAndOneForTheSettlement) {
    RecordingLogSink sink(LogLevel::Debug);
    const Result<Settlement> made = MakeSettlement(TwoPhases(), BuiltInTexts(), nullptr, &sink);
    ASSERT_TRUE(made.has_value()) << made.error().mMessage;
    std::vector<std::string> info;
    std::size_t steps = 0;
    for (const RecordingLogSink::Record& record : sink.RecordsFrom(LogSource::Settlement)) {
        if (record.mLevel == LogLevel::Info) {
            info.push_back(record.mMessage);
        }
        if (record.mLevel == LogLevel::Debug &&
            record.mMessage.find(" took ") != std::string::npos) {
            ++steps;
        }
    }
    ASSERT_EQ(info.size(), 3U);
    EXPECT_TRUE(info[0].starts_with("Made Phase 1 of the Era Pre-industrial: ")) << info[0];
    EXPECT_TRUE(info[1].starts_with("Made Phase 2 of the Era Gründerzeit: ")) << info[1];
    EXPECT_NE(info[1].find(std::format("of 140 Main Buildings asked for, of the District Kinds {}",
                                       made->Phases()[1].mDistrictKinds.front())),
              std::string::npos)
        << info[1];
    EXPECT_TRUE(info[2].starts_with("Made a Settlement of the seed 1: ")) << info[2];
    EXPECT_NE(info[2].find(std::format("of {} Main Buildings asked for, in 2 Phases, ",
                                       Cases()[0].mMainBuildings + 140)),
              std::string::npos)
        << info[2];
    EXPECT_EQ(steps, 10U);
}

// For each call k of the progress function in the steps of the second Phase, a run that sets the
// flag in the k-th call comes back stopped, and goes on to no other step.
TEST(MakeSettlement, StopsInEveryStepOfALaterPhase) {
    ThreadPool pool(8);
    constexpr std::size_t kCallsOfAPhase = 10;
    for (std::size_t k = kCallsOfAPhase; k < 2 * kCallsOfAPhase; ++k) {
        SCOPED_TRACE(std::format("stopped in call {}", k));
        std::atomic<bool> stop = false;
        std::size_t call = 0;
        const auto stopping = [&](const Progress&) {
            if (call == k) {
                stop = true;
            }
            ++call;
        };
        const Result<Settlement> made =
            MakeSettlement(TwoPhases(), BuiltInTexts(), &pool, nullptr, stopping, &stop);
        ASSERT_FALSE(made.has_value());
        EXPECT_EQ(made.error().mCode, ErrorCode::Stopped);
        EXPECT_EQ(call, k + 1) << "no step goes on to the next once stopped";
    }
}

// The built-in Rule Files, with that of `era` replaced by `text`, which comes last.
std::vector<std::string_view> TextsWithLast(std::string_view era, std::string_view text) {
    std::vector<std::string_view> texts;
    for (const BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        if (file.mEra != era) {
            texts.push_back(file.mText);
        }
    }
    texts.push_back(text);
    return texts;
}

TEST(MakeSettlement, SaysWhichRuleFileOfALaterPhaseHasAMistakeThatOnlyItsRulesShow) {
    // The rule Lot of every District Kind of the Gründerzeit calls itself without end, which only
    // Placement of the second Phase finds; what it was stays as a rule of another name.
    std::string endless;
    for (const BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        if (file.mEra == "Gründerzeit") {
            endless = file.mText;
        }
    }
    std::size_t replaced = 0;
    for (const std::string_view rule : {"\nLot  = [", "\nLot   = ["}) {
        for (std::size_t at = endless.find(rule); at != std::string::npos;
             at = endless.find(rule, at + 1)) {
            endless.replace(at, rule.size(), "\nLot = \"across { rest: Lot }\"\nWasLot = [");
            ++replaced;
        }
    }
    ASSERT_EQ(replaced, 3U);
    ASSERT_TRUE(CityGrammar::Detail::ReadRuleFile(endless).has_value());
    const std::vector<std::string_view> texts = TextsWithLast("Gründerzeit", endless);

    const Result<Settlement> made = MakeSettlement(TwoPhases(), texts, nullptr, nullptr);
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error().mCode, ErrorCode::RuleFileInvalid);
    EXPECT_TRUE(made.error().mKeyPath.ends_with(".placement.Lot")) << made.error().mKeyPath;
    EXPECT_EQ(made.error().mRuleFile, texts.size() - 1);
}

// Each Phase says on its own whether its Rule File is the one that ships: a changed one of the
// Gründerzeit marks the second Phase only.
TEST(MakeSettlement, KeepsForEachPhaseWhetherItsRuleFileIsTheOneThatShips) {
    std::string changed;
    for (const BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        if (file.mEra == "Gründerzeit") {
            changed = std::string(file.mText) + "\n# changed\n";
        }
    }
    const Result<Settlement> made =
        MakeSettlement(TwoPhases(), TextsWithLast("Gründerzeit", changed), nullptr, nullptr);
    ASSERT_TRUE(made.has_value()) << made.error().mMessage;
    const std::vector<CityGrammar::OriginValue> values = CityGrammar::OriginValuesOf(*made);
    const auto valueOf = [&values](std::string_view name) -> std::optional<std::string> {
        const auto found = std::ranges::find(values, name, &CityGrammar::OriginValue::mName);
        return found == values.end() ? std::nullopt : std::optional(found->mValue);
    };
    EXPECT_EQ(valueOf("Phase 1 Rule File"), std::nullopt);
    EXPECT_EQ(valueOf("Phase 2 Rule File"), std::optional<std::string>("changed"));
}

// The mistake that MakeSettlement returns for `settings` with the built-in Rule Files, or
// ErrorCode::Stopped with "made" when it makes the Settlement. No step may have begun.
CityGrammar::Error MistakeOf(const SettlementSettings& settings,
                             const std::vector<std::string_view>& texts = BuiltInTexts()) {
    std::size_t calls = 0;
    const auto count = [&calls](const Progress&) {
        ++calls;
    };
    const Result<Settlement> made = MakeSettlement(settings, texts, nullptr, nullptr, count);
    if (made.has_value()) {
        return {.mCode = ErrorCode::Stopped, .mMessage = "made"};
    }
    EXPECT_EQ(calls, 0U) << "The mistake comes before the first step.";
    return made.error();
}

// Settings of one village with `river` and `railway`.
SettlementSettings WithLines(std::optional<CityGrammar::RiverSettings> river,
                             std::optional<CityGrammar::RailwaySettings> railway) {
    SettlementSettings settings = SettingsOf(Cases()[0]);
    settings.mRiver = river;
    settings.mRailway = railway;
    return settings;
}

// A railway, with or without a river, and a river with more than one Phase or with a first Phase of
// another Era can't be made yet, each with its key path.
TEST(MakeSettlement, ReturnsWhichSettlementsWithARiverOrARailwayCantBeMadeYet) {
    using CityGrammar::RailwaySettings;
    using CityGrammar::RiverSettings;
    const std::string railwayNotYet =
        "The settings have a railway, but a Settlement with a railway can't be made yet";
    const auto expectNotYet = [](const SettlementSettings& settings, std::string_view keyPath,
                                 std::string_view message) {
        const CityGrammar::Error error = MistakeOf(settings);
        EXPECT_EQ(error.mCode, ErrorCode::OutOfRange);
        EXPECT_EQ(error.mKeyPath, keyPath);
        EXPECT_EQ(error.mMessage, message);
        EXPECT_FALSE(error.mRuleFile.has_value());
    };
    expectNotYet(WithLines(std::nullopt, RailwaySettings{}), "railway", railwayNotYet);
    expectNotYet(WithLines(RiverSettings{}, RailwaySettings{}), "railway", railwayNotYet);
    // Each value just inside its limits gets as far.
    for (const double distanceM : {150.0, 1500.0}) {
        expectNotYet(WithLines(std::nullopt, RailwaySettings{.mDistanceM = distanceM}), "railway",
                     railwayNotYet);
    }
    expectNotYet(WithLines(RiverSettings{.mWidthM = 100.0}, RailwaySettings{}), "railway",
                 railwayNotYet);

    SettlementSettings otherEra = WithLines(RiverSettings{}, std::nullopt);
    otherEra.mPhases = {{.mEra = "Gründerzeit", .mMainBuildings = 600}};
    expectNotYet(otherEra, "river",
                 "The settings have a river, but a Settlement with a river can be made yet only "
                 "of one Phase of the Era Pre-industrial, not of the Era Gründerzeit");
    // Without the river, the same settings get past the lines, to the steps.
    otherEra.mRiver = std::nullopt;
    std::size_t steps = 0;
    const auto count = [&steps](const Progress&) {
        ++steps;
    };
    const Result<Settlement> withoutRiver =
        MakeSettlement(otherEra, BuiltInTexts(), nullptr, nullptr, count);
    EXPECT_GT(steps, 0U);
    EXPECT_TRUE(withoutRiver.has_value() || withoutRiver.error().mKeyPath != "river");

    SettlementSettings twoPhases = TwoPhases();
    twoPhases.mRiver = RiverSettings{};
    expectNotYet(twoPhases, "river",
                 "The settings have a river and 2 Phases, but a Settlement with a river can be "
                 "made yet only of one Phase of the Era Pre-industrial");
    twoPhases.mRailway = RailwaySettings{};
    EXPECT_EQ(MistakeOf(twoPhases).mKeyPath, "river");
    twoPhases.mRiver = std::nullopt;
    expectNotYet(twoPhases, "railway", railwayNotYet);
    // A value out of range still comes first.
    twoPhases.mRiver = RiverSettings{.mWidthM = 200.0};
    EXPECT_EQ(MistakeOf(twoPhases).mKeyPath, "river.width");
    // A river of one Pre-industrial Phase, and nothing, pass.
    std::vector<CityGrammar::Detail::ResolvedPhase> one(1);
    one.front().mEra = "Pre-industrial";
    EXPECT_TRUE(CityGrammar::Detail::CheckLinesToMake(WithLines(RiverSettings{}, std::nullopt), one)
                    .has_value());
    EXPECT_TRUE(CityGrammar::Detail::CheckLinesToMake(WithLines(std::nullopt, std::nullopt), one)
                    .has_value());
}

// A Settlement with a river is made, with its river in the Layout, at each value at the limits.
TEST(MakeSettlement, MakesASettlementWithARiver) {
    using CityGrammar::RiverSettings;
    for (const RiverSettings& river :
         {RiverSettings{},
          RiverSettings{
              .mSide = CityGrammar::CompassSide::West, .mDistanceM = 150.0, .mWidthM = 8.0},
          RiverSettings{.mDistanceM = 1500.0, .mWidthM = 100.0}}) {
        const Result<Settlement> made =
            MakeSettlement(WithLines(river, std::nullopt), BuiltInTexts(), nullptr, nullptr);
        ASSERT_TRUE(made.has_value()) << made.error().mMessage;
        const Layout& layout = LayoutOf(*made);
        EXPECT_TRUE(layout.mRiver.has_value());
        EXPECT_FALSE(layout.mRailway.has_value());
        EXPECT_TRUE(layout.mPassages.empty());
        EXPECT_FALSE(layout.mFootprints.empty());
    }
}

// With a river, the host hears of the same steps, on the calling thread, and the work stops in
// each of them when the flag is set, as without one.
TEST(MakeSettlement, TellsTheProgressAndStopsWithARiverAsWithout) {
    const SettlementSettings settings = WithLines(CityGrammar::RiverSettings{}, std::nullopt);
    ThreadPool pool(4);
    std::vector<ProgressCall> calls;
    const auto progress = [&calls](const Progress& heard) {
        calls.push_back({.mProgress = heard, .mThread = std::this_thread::get_id()});
    };
    ASSERT_TRUE(MakeSettlement(settings, BuiltInTexts(), &pool, nullptr, progress).has_value());
    std::vector<ProgressCall> expected;
    for (const Step step :
         {Step::Growth, Step::Streets, Step::Blocks, Step::Lots, Step::Placement}) {
        expected.push_back(
            {.mProgress = {.mStep = step, .mShare = 0.0}, .mThread = std::this_thread::get_id()});
        expected.push_back(
            {.mProgress = {.mStep = step, .mShare = 1.0}, .mThread = std::this_thread::get_id()});
    }
    EXPECT_EQ(calls, expected);
    for (std::size_t k = 0; k < expected.size(); ++k) {
        SCOPED_TRACE(std::format("stopped in call {}", k));
        std::atomic<bool> stop = false;
        std::size_t call = 0;
        const auto stopping = [&](const Progress&) {
            stop = stop || call == k;
            ++call;
        };
        const Result<Settlement> made =
            MakeSettlement(settings, BuiltInTexts(), &pool, nullptr, stopping, &stop);
        ASSERT_FALSE(made.has_value());
        EXPECT_EQ(made.error().mCode, ErrorCode::Stopped);
        EXPECT_EQ(call, k + 1) << "no step goes on to the next once stopped";
    }
}

TEST(MakeSettlement, ReturnsARiverOrRailwayValueOutOfRangeWithItsKeyPath) {
    using CityGrammar::RailwaySettings;
    using CityGrammar::RiverSettings;
    const auto expectOutOfRange = [](const SettlementSettings& settings, std::string_view keyPath,
                                     std::string_view message) {
        const CityGrammar::Error error = MistakeOf(settings);
        EXPECT_EQ(error.mCode, ErrorCode::OutOfRange);
        EXPECT_EQ(error.mKeyPath, keyPath);
        EXPECT_EQ(error.mMessage, message);
    };
    // Just outside.
    expectOutOfRange(WithLines(RiverSettings{.mDistanceM = 149.9}, std::nullopt), "river.distance",
                     "The distance of the river must be from 150 to 1500 m, not 149.9");
    expectOutOfRange(WithLines(RiverSettings{.mDistanceM = 1500.1}, std::nullopt), "river.distance",
                     "The distance of the river must be from 150 to 1500 m, not 1500.1");
    expectOutOfRange(WithLines(RiverSettings{.mWidthM = 7.9}, std::nullopt), "river.width",
                     "The width of the river's water must be from 8 to 100 m, not 7.9");
    expectOutOfRange(WithLines(RiverSettings{.mWidthM = 100.1}, std::nullopt), "river.width",
                     "The width of the river's water must be from 8 to 100 m, not 100.1");
    expectOutOfRange(WithLines(std::nullopt, RailwaySettings{.mDistanceM = 149.9}),
                     "railway.distance",
                     "The distance of the railway must be from 150 to 1500 m, not 149.9");
    expectOutOfRange(WithLines(std::nullopt, RailwaySettings{.mDistanceM = 1500.1}),
                     "railway.distance",
                     "The distance of the railway must be from 150 to 1500 m, not 1500.1");
    // A value out of range comes before the railway that can't be made yet, also when it is the
    // railway's.
    expectOutOfRange(WithLines(RiverSettings{}, RailwaySettings{.mDistanceM = 2000.0}),
                     "railway.distance",
                     "The distance of the railway must be from 150 to 1500 m, not 2000");
}

TEST(MakeSettlement, ReturnsTheMistakesOfRuleFilesAndPhasesBeforeThoseOfTheLines) {
    using CityGrammar::RiverSettings;
    // Out of range, so that each mistake before it shows that it comes first.
    SettlementSettings settings = WithLines(RiverSettings{.mWidthM = 1.0}, std::nullopt);
    const std::string broken = std::string(BuiltInTexts().front()) + "\n[village\n";
    std::vector<std::string_view> texts = BuiltInTexts();
    texts.front() = broken;
    EXPECT_EQ(MistakeOf(settings, texts).mCode, ErrorCode::RuleFileInvalid);

    settings.mPhases.front().mMainBuildings = 19;
    const CityGrammar::Error tooFew = MistakeOf(settings);
    EXPECT_EQ(tooFew.mKeyPath, "phases");
    EXPECT_NE(tooFew.mMessage.find("19 Main Buildings"), std::string::npos) << tooFew.mMessage;
    settings.mPhases.front().mMainBuildings = 60;
    settings.mPhases.front().mEra = "Baroque";
    EXPECT_EQ(MistakeOf(settings).mKeyPath, "phases[0].era");
    settings = WithLines(RiverSettings{.mWidthM = 1.0}, std::nullopt);
    settings.mPhases.push_back({.mEra = "Baroque", .mMainBuildings = 100});
    EXPECT_EQ(MistakeOf(settings).mKeyPath, "phases[1].era");
    settings.mPhases.pop_back();
    EXPECT_EQ(MistakeOf(settings).mKeyPath, "river.width");
    settings.mRiver = RiverSettings{};
    settings.mRailway = CityGrammar::RailwaySettings{};
    EXPECT_EQ(MistakeOf(settings).mKeyPath, "railway");
}

TEST(MakeSettlement, ReturnsTheMistakeOfABrokenRuleFileWithItsLine) {
    const std::span<const BuiltInRuleFile> builtIn = CityGrammar::BuiltInRuleFiles();
    ASSERT_FALSE(builtIn.empty());
    const std::string broken = std::string(builtIn.back().mText) + "\n[village\n";
    std::vector<std::string_view> texts;
    for (const BuiltInRuleFile& file : builtIn.first(builtIn.size() - 1)) {
        texts.push_back(file.mText);
    }
    texts.emplace_back(broken);
    const Result<CityGrammar::Detail::RuleFile> read = CityGrammar::Detail::ReadRuleFile(broken);
    ASSERT_FALSE(read.has_value());

    const Result<Settlement> made = MakeSettlement(SettingsOf(Cases()[0]), texts, nullptr, nullptr);
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error().mCode, ErrorCode::RuleFileInvalid);
    EXPECT_GT(made.error().mLine, 0);
    EXPECT_EQ(made.error().mLine, read.error().mLine);
    EXPECT_EQ(made.error().mColumn, read.error().mColumn);
    EXPECT_EQ(made.error().mMessage, read.error().mMessage);
    EXPECT_EQ(made.error().mRuleFile, texts.size() - 1);
}

TEST(MakeSettlement, SaysWhichRuleFileHasTheMistakeByItsPlaceInTheList) {
    const std::vector<std::string_view>& builtIn = BuiltInTexts();
    ASSERT_FALSE(builtIn.empty());
    const std::string broken = std::string(builtIn.front()) + "\n[village\n";
    for (std::size_t place = 0; place <= builtIn.size(); ++place) {
        std::vector<std::string_view> texts = builtIn;
        texts.insert(texts.begin() + static_cast<std::ptrdiff_t>(place), broken);
        const Result<Settlement> made =
            MakeSettlement(SettingsOf(Cases()[0]), texts, nullptr, nullptr);
        ASSERT_FALSE(made.has_value());
        EXPECT_EQ(made.error().mCode, ErrorCode::RuleFileInvalid);
        EXPECT_EQ(made.error().mRuleFile, place);
        EXPECT_FALSE(made.error().mMessage.starts_with("Rule File ")) << made.error().mMessage;
    }
}

TEST(MakeSettlement, SaysWhichRuleFileHasAMistakeThatOnlyItsRulesShow) {
    // The rule Garden calls itself without end, which only Placement finds.
    const SettlementSettings settings = SettingsOf(Cases()[0]);
    const std::string_view rule = "\nGarden = ";
    std::string endless;
    std::vector<std::string_view> texts;
    for (const BuiltInRuleFile& file : CityGrammar::BuiltInRuleFiles()) {
        if (file.mEra == settings.mPhases.front().mEra) {
            endless = file.mText;
        } else {
            texts.push_back(file.mText);
        }
    }
    const std::size_t at = endless.find(rule);
    ASSERT_NE(at, std::string::npos);
    // What the rule was becomes a comment.
    endless.insert(at + rule.size(), "\"across { rest: Garden }\" # ");
    ASSERT_TRUE(CityGrammar::Detail::ReadRuleFile(endless).has_value());
    // Another Rule File stands first, so that its place isn't 0.
    ASSERT_FALSE(texts.empty());
    texts.emplace_back(endless);

    const Result<Settlement> made = MakeSettlement(settings, texts, nullptr, nullptr);
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error().mCode, ErrorCode::RuleFileInvalid);
    EXPECT_EQ(made.error().mKeyPath, "village.placement.Garden");
    EXPECT_EQ(made.error().mRuleFile, texts.size() - 1);
}

TEST(MakeSettlement, ASettlementMovedFromHasNoPhases) {
    Result<Settlement> made =
        MakeSettlement(SettingsOf(Cases()[0]), BuiltInTexts(), nullptr, nullptr);
    ASSERT_TRUE(made.has_value()) << made.error().mMessage;
    const Settlement moved = std::move(made).value();
    EXPECT_EQ(moved.Phases().size(), 1U);
    // NOLINTNEXTLINE(bugprone-use-after-move): reading what is left is what the test shows
    EXPECT_TRUE(made->Phases().empty());
}

TEST(Step, ToStringNamesTheStep) {
    EXPECT_EQ(CityGrammar::ToString(Step::Growth), "Growth");
    EXPECT_EQ(CityGrammar::ToString(Step::Streets), "Streets");
    EXPECT_EQ(CityGrammar::ToString(Step::Blocks), "Blocks");
    EXPECT_EQ(CityGrammar::ToString(Step::Lots), "Lots");
    EXPECT_EQ(CityGrammar::ToString(Step::Placement), "Placement");
    EXPECT_EQ(CityGrammar::ToString(static_cast<Step>(10)), "Unknown");
}

} // namespace
