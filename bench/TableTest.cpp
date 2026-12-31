#include "Table.hpp"

#include <benchmark/benchmark.h>
#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <vector>

namespace CityGrammar::Bench {
namespace {

using BenchRun = benchmark::BenchmarkReporter::Run;

// A run of `name` whose iteration took `meanS` seconds, with these counters.
BenchRun MakeRun(const std::string& name, double meanS, const benchmark::UserCounters& counters) {
    BenchRun run;
    run.run_name.function_name = name;
    run.iterations = 1;
    run.time_unit = benchmark::kMillisecond;
    run.real_accumulated_time = meanS;
    run.counters = counters;
    return run;
}

TEST(BenchTable, ReadsTheSeedsInTheOrderOfTheirNumbers) {
    const TableRow row = RowOf(MakeRun("svg/village_150/one_thread", 0.6,
                                       {{"seed_10", benchmark::Counter(0.3)},
                                        {"seed_2", benchmark::Counter(0.1)},
                                        {"seed_1", benchmark::Counter(0.2)}}));
    EXPECT_EQ(row.mName, "svg/village_150/one_thread");
    // The mean of the seeds, not the time of the iteration, which made all three.
    EXPECT_DOUBLE_EQ(row.mMeanS, 0.2);
    EXPECT_EQ(row.mSecondsOfEachSeed, (std::vector{0.2, 0.1, 0.3}));
    EXPECT_FALSE(row.mPeakHeapBytes.has_value());
    EXPECT_FALSE(row.mFileBytes.has_value());
}

TEST(BenchTable, PutsTheStepsInTheOrderInWhichTheyRun) {
    const TableRow row = RowOf(MakeRun("settlement/village_150/one_thread", 1.0,
                                       {{"step_Placement", benchmark::Counter(0.4)},
                                        {"step_Blocks", benchmark::Counter(0.1)},
                                        {"step_Unknown", benchmark::Counter(0.05)},
                                        {"step_Growth", benchmark::Counter(0.4)},
                                        {"peak_heap_bytes", benchmark::Counter(2048.0)}}));
    std::vector<std::string> steps;
    for (const StepTime& step : row.mSteps) {
        steps.push_back(step.mStep);
    }
    EXPECT_EQ(steps, (std::vector<std::string>{"Growth", "Blocks", "Placement", "Unknown"}));
    EXPECT_EQ(row.mPeakHeapBytes, std::optional(2048.0));
    // Of two that took as long, the one that runs first.
    ASSERT_TRUE(SlowestStep(row.mSteps).has_value());
    EXPECT_EQ(SlowestStep(row.mSteps)->mStep, "Growth");
    EXPECT_EQ(StepsLine(row), "settlement/village_150/one_thread: Growth 400 ms, Blocks 100 ms, "
                              "Placement 400 ms, Unknown 50.0 ms, outside them 50.0 ms");
}

TEST(BenchTable, GivesTheLeastTheMiddleAndTheMostOfTheSeeds) {
    const SeedSpread spread = SpreadOf({3.0, 1.0, 2.0});
    EXPECT_DOUBLE_EQ(spread.mLeastS, 1.0);
    EXPECT_DOUBLE_EQ(spread.mMiddleS, 2.0);
    EXPECT_DOUBLE_EQ(spread.mMostS, 3.0);
    EXPECT_DOUBLE_EQ(SpreadOf({4.0, 1.0}).mMiddleS, 4.0);
    EXPECT_DOUBLE_EQ(SpreadOf({}).mMostS, 0.0);
    EXPECT_FALSE(SlowestStep({}).has_value());
}

TEST(BenchTable, WritesTimesAndBytesForPeople) {
    EXPECT_EQ(DurationText(12.345), "12.35 s");
    EXPECT_EQ(DurationText(1.0), "1.00 s");
    EXPECT_EQ(DurationText(0.4567), "457 ms");
    EXPECT_EQ(DurationText(0.0456), "45.6 ms");
    EXPECT_EQ(DurationText(0.000789), "789 us");
    EXPECT_EQ(BytesText(512.0), "512 B");
    EXPECT_EQ(BytesText(12.0 * 1024.0), "12.0 KiB");
    EXPECT_EQ(BytesText(300.0 * 1024.0 * 1024.0), "300 MiB");
    EXPECT_EQ(BytesText(1.3 * 1024.0 * 1024.0 * 1024.0), "1.3 GiB");
}

TEST(BenchTable, WritesALineWithEveryColumn) {
    const TableRow row = RowOf(MakeRun("glb_full/village_150/all_threads", 0.6,
                                       {{"seed_1", benchmark::Counter(0.1)},
                                        {"seed_2", benchmark::Counter(0.2)},
                                        {"seed_3", benchmark::Counter(0.3)},
                                        {"step_Buildings", benchmark::Counter(0.15)},
                                        {"step_Encoding", benchmark::Counter(0.05)},
                                        {"peak_heap_bytes", benchmark::Counter(3.0 * 1048576.0)},
                                        {"file_bytes", benchmark::Counter(2048.0)}}));
    EXPECT_EQ(LineOf(row, 34), "glb_full/village_150/all_threads      200 ms    100 ms    200 ms "
                               "   300 ms    3.0 MiB    2.0 KiB  Buildings 75 %");
    EXPECT_EQ(HeadLine(34).find("mean"), LineOf(row, 34).find("200 ms") + 2);
}

TEST(BenchTable, SaysWhyARunFailed) {
    BenchRun run = MakeRun("map/village_350/one_thread", 0.0, {});
    run.skipped = benchmark::internal::SkippedWithError;
    run.skip_message = "seed 2: too large";
    const TableRow row = RowOf(run);
    EXPECT_EQ(row.mError, "seed 2: too large");
    EXPECT_EQ(LineOf(row, 30), "map/village_350/one_thread     ERROR: seed 2: too large");
    EXPECT_EQ(StepsLine(row), "");
}

TEST(BenchTable, ShowsTheSharesOfAnAggregateAsPercentages) {
    BenchRun run = MakeRun(
        "plan/village_150/one_thread", 0.05,
        {{"seed_1", benchmark::Counter(0.02)}, {"peak_heap_bytes", benchmark::Counter(0.0)}});
    run.run_type = BenchRun::RT_Aggregate;
    run.aggregate_name = "cv";
    run.aggregate_unit = benchmark::kPercentage;
    const TableRow row = RowOf(run);
    EXPECT_TRUE(row.mShares);
    EXPECT_EQ(row.mName, "plan/village_150/one_thread_cv");
    EXPECT_EQ(LineOf(row, 30), "plan/village_150/one_thread_cv     5.0 %     2.0 %     2.0 % "
                               "    2.0 %          -          -  -");
}

} // namespace
} // namespace CityGrammar::Bench
